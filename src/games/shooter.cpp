#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  СТРЕЛОК — дуэль пушек по всей ленте (2 игрока)
// ============================================================
//  База игрока — его жизни, выложенные светодиодами от своей кнопки.
//  Тап — снаряд, удержание — заряд: бьёт на двоих и летит быстрее.
//  Встречные снаряды друг другу не мешают. Защита одна: нажать, когда
//  чужой снаряд уже у самого дула, — он сгорит, а твой ответный уйдёт с
//  ускорением. После выстрела пушка перезаряжается, поэтому медленный
//  снаряд и догнавший его быстрый пробивают любую оборону. С каждой
//  секундой раунда всё летит быстрее.
//
//  Раньше встречные снаряды гасли. На одной дорожке они встречаются
//  всегда, и у двух внимательных игроков матч не кончался никогда.

namespace {

const int      HP = 5, MAX_SHOTS = 8, PER_PLAYER = 3;
const float    V_SMALL = 13.0f, V_BIG = 21.0f;               // светодиодов в секунду
const float    GUARD = 3.2f, COUNTER = 1.35f;                // зона отбоя перед базой; ускорение ответа
const float    PACE_UP = 0.03f, PACE_MAX = 2.4f;             // темп растёт на 3% в секунду
const uint32_t COOLDOWN_MS = 380, PARRY_MS = 200, CHARGE_MS = 650;

const Note T_SHOOTER[] = {
  {220, 150}, {220, 150}, {262, 150}, {220, 150}, {330, 150}, {220, 150}, {392, 150}, {349, 150},
  {220, 150}, {220, 150}, {262, 150}, {220, 150}, {330, 150}, {294, 150}, {262, 150}, {247, 150},
};
const MusicTrack MUSIC = makeTrack(T_SHOOTER);
const Note S_HIT[]  = { {220, 60}, {160, 80} };
const Note S_PARRY[] = { {1568, 25}, {2349, 45} };
const SfxOverride BANK_ITEMS[] = {
  SFX_SLIDE(Shoot, 2600, 1200, 50),
  SFX_SLIDE(ShootCharged, 3000, 600, 180),
  SFX_MEL(Hit, S_HIT),
  SFX_MEL(Bounce, S_PARRY),
};
const SfxBank BANK = makeBank(BANK_ITEMS);

class ShooterGame : public Game {
public:
  const char* name() const override { return "СТРЕЛОК"; }
  const char* id() const override { return "shooter"; }
  const uint16_t* icon() const override { return ICON_SHOOTER; }
  const char* hint() const override { return "СТРЕЛЯЙ И ОТБИВАЙ СНАРЯДЫ У ДУЛА"; }
  Color theme() const override { return rgb(255, 40, 40); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "ТАП = ВЫСТРЕЛ",
      "ДЕРЖИ = ЗАРЯД X2",
      "5 ПОПАДАНИЙ = РАУНД",
      "МАТЧ ДО 3 ПОБЕД",
      "ЧУЖОЙ СНАРЯД",
      "У ТВОЕГО ДУЛА?",
      "ЖМИ - ОТОБЬЕШЬ!",
      "ТЕМП ВСЕ ВЫШЕ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override { m.reset(); newRound(gameMillis()); }

  void update(const Inputs& in, Ctx& c) override {
    if (!m.playing()) {
      if (m.tick(c.now)) { newRound(c.now); playMusic(c); }
      else {
        drawCelebration(c, m.winner, m.over());
        oled(c);
        return;
      }
    }
    if (c.now < startAt) { render(c); oled(c); return; }

    pace = min(PACE_MAX, 1.0f + (c.now - startAt) / 1000.0f * PACE_UP);
    c.out.musicTempo(0.9f + (pace - 1.0f) * 0.6f);

    const BtnState* btn[2] = { &in.p1, &in.p2 };
    for (int p = 0; p < 2; p++) {
      const BtnState& b = *btn[p];
      if (b.pressed) spent[p] = parry(p, 1, c);              // отбой — сразу, не дожидаясь отпускания
      charge[p] = b.held && !spent[p] ? min(1.0f, (float)b.heldMs / CHARGE_MS) : 0;
      if (charge[p] >= 1.0f && !ready[p]) { ready[p] = true; c.out.tone(2000, 45); c.out.buzz(30); }
      if (b.released) {
        int power = b.lastHeldMs >= CHARGE_MS ? 2 : 1;
        if (!spent[p] && !parry(p, power, c)) fire(p, power, c);
        ready[p] = spent[p] = false;
      }
    }
    for (auto& s : shots) {
      if (!s.on) continue;
      s.pos += s.vel * pace * c.dt;
      int v = 1 - s.owner;
      if (gap(v, s.pos) > 0) continue;
      s.on = false;
      hp[v] = max(0, hp[v] - s.power);
      hurt[v] = c.now + 300;
      c.fx.burst(s.pos, v == 0 ? COL_P1 : COL_P2, 10, 18.0f);
      c.fx.flash(rgb(120, 0, 0), 120);
      c.out.sfx(Sfx::Hit);
      c.out.buzz(40);
      if (hp[v] == 0) {
        c.fx.shock(v == 0 ? 0.0f : LED_COUNT - 1.0f, rgb(255, 200, 0), 45.0f, 500);
        m.winRound(v == 0 ? 2 : 1, c.now, c);
        break;
      }
    }
    render(c);
    oled(c);
  }

  // Консоль постреливает, иногда копит заряд и отбивает снаряды у дула:
  // me.err — на каком расстоянии она решится нажать.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (c.now < startAt || !m.playing()) return false;
    float closest = 99, v = V_SMALL;
    for (auto& s : shots)
      if (s.on && s.owner != p && gap(p, s.pos) < closest) { closest = gap(p, s.pos); v = fabsf(s.vel) * pace; }
    if (closest > 6) me.err = 1.6f + v * gauss(rival.scale(0.15f, 0.034f));
    bool incoming = closest < me.err;
    if (me.busy(c.now)) {
      if (me.seen && incoming) { me.upAt = c.now; me.seen = 0; }               // копила заряд — отпустит в отбой
      return me.down;
    }
    me.seen = 0;
    if (incoming) {
      me.press(c.now, 60, 60);
      me.err = 1.6f + v * gauss(rival.scale(0.15f, 0.034f));
    } else if (c.now >= me.thinkAt && closest > 6) {
      me.seen = random(100) < 30;
      me.press(c.now, me.seen ? CHARGE_MS + (uint32_t)random(20, 250) : (uint32_t)random(50, 100), 60);
      me.thinkAt = c.now + (uint32_t)random((int)rival.scale(1700, 320), (int)rival.scale(3200, 850));
    }
    return me.down;
  }

private:
  struct Shot { float pos, vel; int8_t owner; uint8_t power; bool on; };

  Match    m;
  int      hp[2] = {HP, HP};
  Shot     shots[MAX_SHOTS];
  float    charge[2] = {0, 0}, pace = 1;
  bool     ready[2] = {false, false}, spent[2] = {false, false};
  uint32_t cd[2] = {0, 0}, hurt[2] = {0, 0}, parryAt[2] = {0, 0}, startAt = 0;

  void newRound(uint32_t now) {
    hp[0] = hp[1] = HP;
    for (auto& s : shots) s.on = false;
    cd[0] = cd[1] = hurt[0] = hurt[1] = parryAt[0] = parryAt[1] = 0;
    ready[0] = ready[1] = spent[0] = spent[1] = false;
    charge[0] = charge[1] = 0;
    pace = 1;
    startAt = now + 1200;
  }

  // Сколько светодиодов осталось снаряду до базы игрока p.
  float gap(int p, float pos) const { return p == 0 ? pos - (hp[0] - 0.5f) : LED_COUNT - hp[1] - 0.5f - pos; }
  bool  danger(int p) const {
    for (auto& s : shots) if (s.on && s.owner != p && gap(p, s.pos) <= GUARD) return true;
    return false;
  }

  void launch(int p, int power, float boost, Ctx& c) {
    int mine = 0;
    Shot* slot = nullptr;
    for (auto& s : shots) {
      if (s.on && s.owner == p) mine++;
      if (!s.on && !slot) slot = &s;
    }
    if (!slot || mine >= PER_PLAYER) return;
    bool  big = power > 1;
    float v = (p == 0 ? 1.0f : -1.0f) * (big ? V_BIG : V_SMALL) * boost;
    *slot = { p == 0 ? (float)hp[0] : (float)(LED_COUNT - 1 - hp[1]), v, (int8_t)p, (uint8_t)power, true };
    c.fx.jet(slot->pos, p == 0 ? -1 : 1, big ? rgb(255, 150, 0) : rgb(180, 180, 180), 3, 9.0f);
  }

  void fire(int p, int power, Ctx& c) {
    if (c.now < cd[p]) { c.out.sfx(Sfx::Click); return; }
    cd[p] = c.now + COOLDOWN_MS;
    c.out.sfx(power > 1 ? Sfx::ShootCharged : Sfx::Shoot);
    launch(p, power, 1.0f, c);
  }

  // Чужой снаряд у самого дула: гасим его силой своего и отвечаем быстрее.
  bool parry(int p, int power, Ctx& c) {
    if (c.now < cd[p]) return false;
    Shot* near = nullptr;
    for (auto& s : shots)
      if (s.on && s.owner != p && gap(p, s.pos) <= GUARD && (!near || gap(p, s.pos) < gap(p, near->pos))) near = &s;
    if (!near) return false;
    c.fx.burst(near->pos, rgb(255, 255, 255), 8, 18.0f);
    near->on = near->power > power;                          // заряд одним тапом не сбить — только ослабить
    near->power = (uint8_t)max(0, near->power - power);
    cd[p] = c.now + PARRY_MS;
    parryAt[p] = c.now;
    c.out.sfx(Sfx::Bounce);
    c.out.buzz(30);
    launch(p, power, COUNTER, c);
    return true;
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int p = 0; p < 2; p++) {
      Color base = p == 0 ? COL_P1 : COL_P2;
      for (int k = 0; k < HP; k++) {
        int i = p == 0 ? k : LED_COUNT - 1 - k;
        if (k >= hp[p]) { L.set(i, rgb(16, 0, 0)); continue; }
        uint8_t b = (uint8_t)(120 + 135 * (hp[p] - k) / hp[p]);        // дуло ярче
        if (ready[p]) b = (uint8_t)(120 + sin8((uint8_t)(c.now / 2)) / 2);
        L.set(i, colScale(colLerp(base, rgb(255, 255, 255), (uint8_t)(charge[p] * 190)), b));
      }
    }
    for (int p = 0; p < 2; p++) {                            // зона отбоя: горит — жми, погасла — перезарядка
      Color col = p == 0 ? COL_P1 : COL_P2;
      uint8_t b = c.now < cd[p] ? 0 : danger(p) ? 150 : 16;
      for (int k = 0; k < 3; k++) L.set(p == 0 ? hp[0] + k : LED_COUNT - 1 - hp[1] - k, colScale(col, b));
    }
    for (auto& s : shots) {
      if (!s.on) continue;
      Color own = s.owner == 0 ? COL_P1 : COL_P2;
      L.addAA(s.pos, s.power > 1 ? rgb(255, 140, 0) : colLerp(own, rgb(255, 255, 255), 120));
      L.addAA(s.pos - (s.vel > 0 ? 0.9f : -0.9f), colScale(own, 90));
    }
  }

  static int screenX(float pos) { return 113 - (int)((pos - 2) * 98.0f / (LED_COUNT - 5)); }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    const char* mid = "СТРЕЛОК";
    if (m.over())            mid = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner)       mid = "БАЗА ПАЛА!";
    else if (c.now < startAt) mid = "К ОРУДИЯМ!";
    if (m.over()) c.dpy.textCentered(4, mid, 1);
    else Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid);

    // звёздное поле
    for (int i = 0; i < 20; i++) g.drawPixel((i * 53) % 128, 18 + (i * 31) % 44, SSD1306_WHITE);

    for (int p = 0; p < 2; p++) {
      int face = p == 1 ? 1 : -1, x = p == 1 ? 11 : 116;
      bool blink = c.now < hurt[p] && ((c.now / 50) & 1);
      bool dead = m.winner && m.winner != p + 1;
      if (!blink && !dead) {                                 // пушка: башня, ствол, гусеница
        g.fillCircle(x, 38, 7, SSD1306_WHITE);
        g.fillRect(face > 0 ? x + 6 : x - 14, 36, 9, 5, SSD1306_WHITE);
        g.fillCircle(x, 38, 3, SSD1306_BLACK);
        g.fillRect(x - 9, 46, 19, 4, SSD1306_WHITE);
        for (int k = -8; k <= 8; k += 4) g.drawPixel(x + k, 48, SSD1306_BLACK);
      } else if (dead) {
        for (int k = 0; k < 10; k++) g.fillRect(x - 9 + (k * 37) % 19, 44 - (k * 23) % 12, 2, 2, SSD1306_WHITE);
        g.fillRect(x - 9, 47, 19, 3, SSD1306_WHITE);
      }
      for (int k = 0; k < HP; k++) {                         // жизни под пушкой
        int hx = (p == 1 ? 1 : 106) + k * 5;
        if (k < hp[p]) g.fillRect(hx, 55, 4, 6, SSD1306_WHITE);
        else g.drawPixel(hx + 1, 58, SSD1306_WHITE);
      }
      if (charge[p] > 0.12f && !dead) {                      // заряд растёт у дула
        int mx = x + face * 18, r = 1 + (int)(charge[p] * 5);
        if (ready[p] && ((c.now / 60) & 1)) g.fillCircle(mx, 38, r, SSD1306_WHITE);
        else g.drawCircle(mx, 38, r, SSD1306_WHITE);
      }
    }
    for (int p = 0; p < 2; p++) {                            // щит у дула: сплошной — пора отбивать
      if (m.winner) break;
      int x = screenX(p == 0 ? hp[0] - 0.5f + GUARD : LED_COUNT - hp[1] - 0.5f - GUARD);
      if (danger(p) && c.now >= cd[p]) g.fillRect(x - 1, 29, 3, 19, SSD1306_WHITE);
      else if (c.now >= cd[p]) for (int y = 29; y < 48; y += 4) g.drawFastVLine(x, y, 2, SSD1306_WHITE);
      if (parryAt[p] && c.now - parryAt[p] < 450) c.dpy.text(p == 1 ? 24 : 78, 19, "ОТБИЛ", 1);
    }
    for (auto& s : shots) {
      if (!s.on) continue;
      int x = screenX(s.pos), dir = s.vel > 0 ? -1 : 1;
      g.fillCircle(x, 38, s.power > 1 ? 4 : 2, SSD1306_WHITE);
      for (int k = 1; k <= (s.power > 1 ? 4 : 2); k++) g.drawFastHLine(x - dir * (3 + k * 3), 38 + ((k & 1) ? 1 : -1), 2, SSD1306_WHITE);
    }
    if (c.now < startAt && m.playing()) drawCountdown(c, startAt - c.now);
    c.dpy.flush();
  }
};

ShooterGame s_game;
}  // namespace

Game* gameShooter() { return &s_game; }
