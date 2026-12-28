#include "games.h"
#include "gfx.h"
#include "sprites.h"
#include <math.h>

// ============================================================
//  ДУЭЛЬ — кто быстрее (2 игрока)
// ============================================================
//  Лента тлеет красным. Стрелять можно только на БЕЛУЮ вспышку: до неё
//  мелькают цветные обманки, и дёрнувшийся раньше времени проигрывает
//  раунд. Время реакции берётся из прерывания кнопки, а не из кадра,
//  поэтому решаются даже миллисекундные споры, а совпало до
//  миллисекунды — перестрелка. Лучший выстрел консоль помнит всегда.

namespace {

const uint32_t WAIT_MIN = 1400, WAIT_MAX = 5200;

// низкий гул без ритма: по музыке момент вспышки не угадать
const Note T_DUEL[] = { {220, 900}, {233, 900}, {220, 900}, {196, 900} };
const MusicTrack MUSIC = makeTrack(T_DUEL);
const Note S_MISFIRE[] = { {260, 80}, {0, 40}, {220, 140} };
const SfxOverride BANK_ITEMS[] = { SFX_MEL(Error, S_MISFIRE) };
const SfxBank BANK = makeBank(BANK_ITEMS);

class DuelGame : public Game {
public:
  const char* name() const override { return "ДУЭЛЬ"; }
  const char* id() const override { return "duel"; }
  const uint16_t* icon() const override { return ICON_DUEL; }
  const char* hint() const override { return "ЖДИ БЕЛУЮ ВСПЫШКУ И СТРЕЛЯЙ"; }
  Color theme() const override { return rgb(255, 255, 255); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "ЖДИ БЕЛУЮ ВСПЫШКУ",
      "ЖМИ ПЕРВЫМ",
      "ЦВЕТНЫЕ - ОБМАН!",
      "РАНЬШЕ = ПРОИГРЫШ",
      "МАТЧ ДО 3 ПОБЕД",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    m.reset();
    tieUntil = 0;
    best = store.get("duel_ms", 0);
    arm(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (!m.playing()) {
      if (m.tick(c.now)) arm(c.now);
      else {
        drawCelebration(c, m.winner, m.over());
        oled(c);
        return;
      }
    }
    // кто нажал раньше внутри одного кадра
    int first = 0;
    bool tie = false;
    if (in.p1.pressed && in.p2.pressed) {
      tie = in.p1.pressedAt == in.p2.pressedAt;
      first = in.p1.pressedAt < in.p2.pressedAt ? 1 : 2;
    }
    else if (in.p1.pressed) first = 1;
    else if (in.p2.pressed) first = 2;
    if (tie && (ph == Ph::Wait || ph == Ph::Go)) {           // оба в одну миллисекунду: раунд заново
      arm(c.now);
      tieUntil = armUntil;
      c.out.sfx(Sfx::Bounce);
      c.out.buzz(60);
    }

    if (ph == Ph::Arm) {
      if (c.now >= armUntil) {
        ph = Ph::Wait;
        goAt = c.now + (uint32_t)random(WAIT_MIN, WAIT_MAX);
        decoyAt = c.now + (uint32_t)random(500, 1500);
      }
    } else if (ph == Ph::Wait) {
      if (first) {
        foul = first;
        c.out.sfx(Sfx::Error);
        c.fx.flash(rgb(200, 0, 0), 350);
        finish(3 - first, c);
      } else if (c.now >= goAt) {
        ph = Ph::Go;
        c.out.musicStop();
        c.out.tone(2200, 110);
        c.out.buzz(70);
      } else if (c.now >= decoyAt && c.now + 520 < goAt) {
        static const Color FAKE[] = { rgb(255, 0, 0), rgb(255, 90, 0), rgb(200, 0, 255), rgb(255, 180, 0) };
        decoy = FAKE[random(4)];
        decoyUntil = c.now + 170;
        decoyAt = c.now + (uint32_t)random(420, 1400);
        c.out.tone((uint16_t)random(160, 420), 60);
      }
    } else if (ph == Ph::Go) {
      if (in.p1.pressed) rt[0] = max(0, (int)(in.p1.pressedAt - goAt));
      if (in.p2.pressed) rt[1] = max(0, (int)(in.p2.pressedAt - goAt));
      if (first) {
        int ms = rt[first - 1];
        bool person = !rival.plays(first - 1);               // рекорд реакции — только человеческий
        if (person && ms > 60 && (best == 0 || ms < best)) { best = ms; fresh = true; store.put("duel_ms", ms); }
        c.fx.burst(first == 1 ? 1.0f : LED_COUNT - 2.0f, first == 1 ? COL_P1 : COL_P2, 12, 26.0f);
        finish(first, c);
      } else if (c.now - goAt > 4000) {
        arm(c.now);                                          // уснули оба
      }
    }
    render(c);
    oled(c);
  }

  // Консоль реагирует не быстрее человека и иногда срывается на обманку.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.busy(c.now)) return me.down;
    if (ph != Ph::Wait && ph != Ph::Go) { me.planAt = 0; return false; }
    if (ph == Ph::Go && me.seen != goAt) {
      me.seen = goAt;
      me.planAt = goAt + (uint32_t)max(140.0f, rival.scale(430, 200) + gauss(rival.scale(60, 22)));
    } else if (ph == Ph::Wait && c.now < decoyUntil && me.seen != decoyUntil) {
      me.seen = decoyUntil;
      if (random(1000) < rival.scale(120, 10)) me.planAt = c.now + 230;
    }
    if (me.planAt && c.now >= me.planAt) { me.planAt = 0; me.press(c.now, 80, 300); }
    return me.down;
  }

private:
  enum class Ph : uint8_t { Arm, Wait, Go, Done };
  Match    m;
  Ph       ph = Ph::Arm;
  int      rt[2] = {-1, -1}, foul = 0, best = 0;
  bool     fresh = false;
  Color    decoy = 0;
  uint32_t armUntil = 0, goAt = 0, decoyAt = 0, decoyUntil = 0, doneAt = 0, tieUntil = 0;

  void arm(uint32_t now) {
    ph = Ph::Arm;
    armUntil = now + 1100;
    goAt = decoyUntil = doneAt = 0;
    rt[0] = rt[1] = -1;
    foul = 0;
    fresh = false;
  }

  void finish(int winner, Ctx& c) {
    ph = Ph::Done;
    doneAt = c.now;
    m.winRound(winner, c.now, c);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    if (ph == Ph::Arm) {
      L.fillAll(colScale(rgb(255, 130, 0), (uint8_t)(24 + sin8((uint8_t)(c.now / 6)) / 3)));
    } else if (ph == Ph::Wait) {
      L.fillAll(c.now < decoyUntil ? colScale(decoy, 200) : rgb(46, 0, 0));
    } else if (ph == Ph::Go) {
      uint32_t el = c.now - goAt;
      uint8_t b = el > 600 ? 70 : (uint8_t)(255 - el * 185 / 600);
      L.fillAll(colScale(rgb(255, 255, 255), b));
    }
    for (int p = 0; p < 2; p++)                              // победы — у своей кнопки
      for (int k = 0; k < m.score[p]; k++) L.set(p == 0 ? ARM_P1 : ARM_P2, k, p == 0 ? COL_P1 : COL_P2);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];

    // ---- жёлтая полоса ----
    const char* mid = "";
    if (m.over())            mid = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (foul)           mid = "ФАЛЬСТАРТ!";
    else if (m.winner)       mid = m.winner == 1 ? "ЗЕЛЕНЫЙ!" : "СИНИЙ!";
    else if (c.now < tieUntil) mid = "НИЧЬЯ!";
    else if (ph == Ph::Arm)  mid = "К БАРЬЕРУ";
    else if (ph == Ph::Go)   mid = "ОГОНЬ!";
    else                     mid = "ЖДИ БЕЛЫЙ";
    if (m.over()) c.dpy.textCentered(4, mid, 1);
    else Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid);

    // ---- полдень: солнце, кактусы, пыльная улица ----
    g.drawFastHLine(0, 61, OLED_WIDTH, SSD1306_WHITE);
    for (int x = 3; x < OLED_WIDTH; x += 9) g.drawPixel(x + (x / 9) % 3, 63, SSD1306_WHITE);
    if (m.winner && best) {                                  // вместо солнца — рекорд консоли
      c.dpy.textCentered(27, fresh ? "НОВЫЙ РЕКОРД" : "ЛУЧШИЙ", 1);
      snprintf(s, sizeof s, "%d МС", best);
      c.dpy.textCentered(36, s, 1);
    } else {
      g.fillCircle(64, 27, 5, SSD1306_WHITE);
      for (int a = 0; a < 8; a++) {
        float t = a * 0.7854f + (c.now % 6000) * 0.00105f;
        g.drawLine(64 + (int)(cosf(t) * 8), 27 + (int)(sinf(t) * 8), 64 + (int)(cosf(t) * 10), 27 + (int)(sinf(t) * 10), SSD1306_WHITE);
      }
    }
    g.drawBitmap(44, 45, SPR_CACTUS_L, 8, 16, SSD1306_WHITE);
    g.drawBitmap(82, 53, SPR_CACTUS_S, 4, 8, SSD1306_WHITE);

    // ---- стрелки ----
    uint32_t el = doneAt ? c.now - doneAt : 0;
    for (int p = 0; p < 2; p++) {
      float x = p == 1 ? 20.0f : 107.0f;
      int face = p == 1 ? 1 : -1;
      bool won = m.winner == p + 1, lost = m.winner && !won;
      Gfx::Pose pose = { 0, 24, -14, 10, -10 };                       // рука у кобуры
      if (ph == Ph::Wait && ((c.now / 500 + p) & 1)) pose.armA = 32;  // пальцы подрагивают
      if (won && !foul) pose = { -6, 90, -30, 16, -16 };
      if (won && foul)  pose = { 0, 122, -122, 12, -12 };             // соперник опозорился
      if (lost) {
        int fall = (int)min(90UL, (unsigned long)el / 4);
        pose = { (int16_t)-fall, (int16_t)(40 + fall), (int16_t)(-20 - fall), (int16_t)(10 + fall * 8 / 10), (int16_t)(-10 + fall) };
        if (foul) pose = { 10, 30, 20, 8, -8 };                       // стоит понурый
      }
      Gfx::man(g, x, 60, face, pose, true);
      if (won && !foul && el < 130) {                                  // вспышка и пуля
        int mx = (int)x + face * 13;
        g.fillCircle(mx, 45, 3, SSD1306_WHITE);
        g.drawFastHLine(face > 0 ? mx : 20, 45, 87 - 13, SSD1306_WHITE);
      }
      // время реакции над головой
      if (rt[p] >= 0) {
        snprintf(s, sizeof s, "%d", rt[p]);
        c.dpy.textCenteredIn((int)x - 20, (int)x + 20, 18, s, 1);
      }
    }
    if (ph == Ph::Go) {
      g.fillRect(34, 34, 60, 19, SSD1306_WHITE);
      g.setTextColor(SSD1306_BLACK);
      c.dpy.textCentered(37, "БАХ!", 2);
      g.setTextColor(SSD1306_WHITE);
    }
    c.dpy.flush();
  }
};

DuelGame s_game;
}  // namespace

Game* gameDuel() { return &s_game; }
