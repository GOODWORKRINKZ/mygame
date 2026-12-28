#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  БОЙ — удар, блок, обман (2 игрока)
// ============================================================
//  Тап — удар: светлячок летит к сопернику почти полсекунды, и этого
//  ровно хватает, чтобы среагировать. Удержание — блок: он отражает
//  удар и оглушает бьющего, но жрёт силы, а бить из блока нельзя.
//  Кончились силы — блок ломается, и ты открыт. Отсюда весь смысл:
//  блефовать, выманивать блок и наказывать.

namespace {

const int   HP = 4;
const float STAMINA = 3.0f;                 // запас сил
const float GUARD_DRAIN = 1.5f, REGEN = 1.0f;     // в секунду
const float BLOCK_COST = 0.9f, ATTACK_COST = 0.6f;
const uint32_t FLY_MS = 430;                // сколько летит удар
const uint32_t COOLDOWN_MS = 240, STUN_MS = 720;
const uint32_t GUARD_MS = 170;              // держишь дольше — блок, короче — удар

const float LANE_LO = HP + 0.5f, LANE_HI = LED_COUNT - 1.0f - HP - 0.5f;

const Note T_FIGHT[] = {
  {294, 150}, {294, 150}, {349, 150}, {294, 150}, {440, 300}, {392, 150}, {349, 150},
  {330, 150}, {294, 150}, {262, 150}, {294, 150}, {220, 300}, {0, 300},
};
const MusicTrack MUSIC = makeTrack(T_FIGHT);
const Note S_HIT[]   = { {180, 60}, {140, 80} };
const Note S_BLOCK[] = { {1200, 30}, {1600, 30} };
const Note S_BREAK[] = { {200, 90}, {0, 40}, {160, 130} };
const SfxOverride BANK_ITEMS[] = { SFX_MEL(Hit, S_HIT), SFX_MEL(Bounce, S_BLOCK), SFX_MEL(Error, S_BREAK) };
const SfxBank BANK = makeBank(BANK_ITEMS);

class FightGame : public Game {
public:
  const char* name() const override { return "БОЙ"; }
  const char* id() const override { return "fight"; }
  const uint16_t* icon() const override { return ICON_FIGHT; }
  const char* hint() const override { return "ТАП - УДАР ДЕРЖИ - БЛОК"; }
  Color theme() const override { return rgb(255, 80, 140); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "ТАП = УДАР",
      "ДЕРЖИ = БЛОК",
      "УДАР В БЛОК =",
      "СТУПОР У БЬЮЩЕГО",
      "БЛОК ТРАТИТ СИЛЫ",
      "НЕТ СИЛ - ОТКРЫТ",
      "4 ПОПАДАНИЯ = РАУНД",
      "МАТЧ ДО 3 ПОБЕД",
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

    const BtnState* btn[2] = { &in.p1, &in.p2 };
    for (int p = 0; p < 2; p++) {
      Man& q = man[p];
      bool stunned = c.now < q.stun;
      raising[p] = btn[p]->held && !stunned;
      bool wants = !stunned && btn[p]->held && btn[p]->heldMs >= GUARD_MS;
      if (wants && q.power > 0) {
        if (!q.guard) c.out.tone((uint16_t)(900 + p * 120), 25);
        q.guard = true;
        q.power -= GUARD_DRAIN * c.dt;
        if (q.power <= 0) {
          q.power = 0;
          q.guard = false;
          q.stun = c.now + STUN_MS / 2;
          c.out.sfx(Sfx::Error);
          event = "ВЫДОХСЯ!";
        }
      } else {
        q.guard = false;
        q.power = min(STAMINA, q.power + REGEN * c.dt);
      }
      if (btn[p]->released && btn[p]->lastHeldMs < GUARD_MS && !stunned && c.now >= q.cd) {
        if (q.power >= ATTACK_COST) launch(p, c);
        else c.out.tone(150, 40);                            // нет сил даже махнуть
      }
    }
    for (auto& s : punch)
      if (s.on && c.now - s.start >= FLY_MS) land(s, c);
    render(c);
    oled(c);
  }

  // Консоль бьёт вразнобой и поднимает блок, если успела заметить удар.
  // Слабая замечает каждый пятый и подолгу собирается с духом.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (c.now < startAt || !m.playing()) { me.planAt = 0; return false; }
    bool busy = me.busy(c.now);
    for (auto& s : punch) {
      if (!s.on || s.owner == p || s.start == me.seen) continue;
      me.seen = s.start;
      me.planAt = random(100) < rival.scale(5, 80) ? s.start + (uint32_t)max(120.0f, rival.scale(235, 200) + gauss(35)) : 0;
    }
    if (me.planAt && c.now >= me.planAt) {
      me.planAt = 0;
      me.press(c.now, 270, 60);                              // держать до самого удара
    } else if (!busy && !me.planAt && c.now >= me.thinkAt) {
      bool open = c.now < man[1 - p].stun;                   // соперник в ступоре — наказать
      if (man[p].power > ATTACK_COST) me.press(c.now, (uint32_t)random(50, 110), 40);
      me.thinkAt = c.now + (uint32_t)(open ? rival.scale(900, 190) : random((int)rival.scale(2300, 350), (int)rival.scale(4000, 800)));
    }
    return me.down;
  }

private:
  struct Man   { int hp; float power; bool guard; uint32_t stun, cd, hurt, swing; };
  struct Punch { uint32_t start; int8_t owner; bool on; };

  Match    m;
  Man      man[2];
  Punch    punch[4];
  bool     raising[2] = {false, false};
  const char* event = "";
  uint32_t startAt = 0;

  void newRound(uint32_t now) {
    for (auto& q : man) q = { HP, STAMINA, false, 0, 0, 0, 0 };
    for (auto& s : punch) s.on = false;
    event = "";
    startAt = now + 1500;
  }

  void launch(int p, Ctx& c) {
    for (auto& s : punch) {
      if (s.on) continue;
      s = { c.now, (int8_t)p, true };
      man[p].power -= ATTACK_COST;
      man[p].cd = c.now + COOLDOWN_MS;
      man[p].swing = c.now + 200;
      c.out.tone((uint16_t)(420 + p * 90), 40);
      return;
    }
  }

  void land(Punch& s, Ctx& c) {
    s.on = false;
    Man& a = man[s.owner];
    Man& d = man[1 - s.owner];
    float edge = s.owner == 1 ? 1.0f : LED_COUNT - 2.0f;     // край защищающегося
    if (d.guard) {
      d.power -= BLOCK_COST;
      a.stun = c.now + STUN_MS;
      c.out.sfx(Sfx::Bounce);
      c.out.buzz(25);
      c.fx.burst(edge, rgb(255, 255, 255), 6, 16.0f);
      event = "БЛОК!";
      if (d.power <= 0) {
        d.power = 0;
        d.guard = false;
        d.stun = c.now + STUN_MS;
        c.out.sfx(Sfx::Error);
        event = "БЛОК СЛОМАН!";
      }
      return;
    }
    d.hp--;
    d.hurt = c.now + 280;
    c.out.sfx(Sfx::Hit);
    c.out.buzz(45);
    c.fx.burst(edge, s.owner == 0 ? COL_P1 : COL_P2, 10, 20.0f);
    event = c.now < d.stun ? "НАКАЗАЛ!" : "ЕСТЬ!";
    if (d.hp <= 0) m.winRound(s.owner + 1, c.now, c);
  }

  static float laneAt(int owner, float t) {
    return owner == 0 ? LANE_LO + t * (LANE_HI - LANE_LO) : LANE_HI - t * (LANE_HI - LANE_LO);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int p = 0; p < 2; p++) {
      const Man& q = man[p];
      Color col = p == 0 ? COL_P1 : COL_P2;
      for (int k = 0; k < HP; k++)
        L.set(p == 0 ? k : LED_COUNT - 1 - k, k < q.hp ? colScale(col, c.now < q.hurt ? 255 : 150) : rgb(16, 0, 0));
      // точка перед базой: щит белый, ступор красный, иначе — остаток сил
      float shield = p == 0 ? LANE_LO : LANE_HI, k = q.power / STAMINA;
      if (q.guard)             L.addAA(shield, colScale(rgb(255, 255, 255), (uint8_t)(90 + 165 * k)));
      else if (c.now < q.stun) L.addAA(shield, ((c.now / 70) & 1) ? rgb(200, 0, 0) : rgb(40, 0, 0));
      else                     L.addAA(shield, colScale(col, (uint8_t)(16 + 60 * k)));
    }
    for (auto& s : punch) {
      if (!s.on) continue;
      float t = min(1.0f, (float)(c.now - s.start) / FLY_MS);
      Color col = s.owner == 0 ? COL_P1 : COL_P2;
      L.addAA(laneAt(s.owner, t) + (s.owner == 0 ? -1.0f : 1.0f), colScale(col, 90));
      L.addAA(laneAt(s.owner, t), rgb(255, 255, 255));
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[12];

    // ---- жёлтая полоса, как в файтингах: здоровье сегментами, под ним силы ----
    for (int p = 0; p < 2; p++) {
      const Man& q = man[p];
      for (int k = 0; k < HP; k++) {
        int x = p == 1 ? 2 + k * 12 : 117 - k * 12;          // убывает от центра к краю
        bool on = k < q.hp;
        if (on && !(c.now < q.hurt && ((c.now / 50) & 1))) g.fillRect(x, 0, 10, 7, SSD1306_WHITE);
        else g.drawRect(x, 0, 10, 7, SSD1306_WHITE);
      }
      int w = (int)(46 * q.power / STAMINA);
      if (w > 0) g.fillRect(p == 1 ? 2 : 127 - w, 9, w, 2, SSD1306_WHITE);
      for (int k = 0; k < m.score[p]; k++) g.fillRect(p == 1 ? 2 + k * 6 : 123 - k * 6, 12, 4, 3, SSD1306_WHITE);
    }
    snprintf(s, sizeof s, "Р%d", m.round);
    c.dpy.textCentered(4, s, 1);

    // ---- ринг ----
    g.drawFastHLine(8, 61, 112, SSD1306_WHITE);
    g.drawFastHLine(8, 63, 112, SSD1306_WHITE);
    for (int r = 0; r < 2; r++) for (int x = 10; x < 120; x += 6) g.drawPixel(x, 40 + r * 9, SSD1306_WHITE);

    for (int p = 0; p < 2; p++) {
      const Man& q = man[p];
      int face = p == 1 ? 1 : -1;
      float x = p == 1 ? 40.0f : 87.0f;
      bool stunned = c.now < q.stun;
      int bounce = (int)((c.now / 180 + p) & 1);
      Gfx::Pose pose = { 6, (int16_t)(78 + bounce * 8), 48, 22, -18 };           // стойка
      if (c.now < q.swing)       pose = { 22, 92, 20, 34, -30 };                 // выпад
      else if (q.guard)          pose = { -4, 132, 118, 14, -16 };
      else if (stunned)          pose = { (int16_t)(-14 + bounce * 8), 6, -10, 8, -6 };
      else if (c.now < q.hurt)   pose = { -28, 20, -40, 6, -30 };
      else if (raising[p])       pose = { 2, 112, 90, 16, -16 };                 // поднимает руки
      if (m.winner) {
        if (m.winner == p + 1) pose = { 0, (int16_t)(128 + bounce * 16), (int16_t)(-128 - bounce * 16), 14, -14 };
        else                   pose = { -90, 90, 60, 80, 88 };
      }
      if (c.now < q.swing) x += face * 4;
      Gfx::man(g, x, 60, face, pose);
      if (q.guard) {                                         // щит дугой, редеет вместе с силами
        for (int a = -5; a <= 5; a++) {
          if (((a + 5) & 3) >= 1 + (int)(q.power * 1.1f)) continue;
          float t = a * 0.2f;
          int sx = (int)(x + face * (6 + cosf(t) * 7)), sy = (int)(46 + sinf(t) * 13);
          g.fillRect(sx, sy, 2, 2, SSD1306_WHITE);
        }
      }
      if (stunned && !m.winner)
        for (int k = 0; k < 3; k++) {
          float t = c.now * 0.008f + k * 2.09f;
          g.fillRect((int)(x + cosf(t) * 8), (int)(35 + sinf(t) * 2.5f), 2, 2, SSD1306_WHITE);
        }
    }
    for (auto& s2 : punch) {                                 // удар летит кулаком с хвостом
      if (!s2.on) continue;
      float t = min(1.0f, (float)(c.now - s2.start) / FLY_MS);
      int dir = s2.owner == 1 ? 1 : -1;
      int x = 64 + (int)(dir * (-14 + 28 * t));
      g.fillCircle(x, 44, 3, SSD1306_WHITE);
      g.drawFastHLine(dir > 0 ? x - 9 : x + 4, 43, 6, SSD1306_WHITE);
      g.drawFastHLine(dir > 0 ? x - 7 : x + 4, 45, 4, SSD1306_WHITE);
    }

    const char* say = event;
    if (m.over())      say = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner) say = "НОКАУТ!";
    if (c.now < startAt) say = "ПРИГОТОВЬСЯ";
    if (say[0]) c.dpy.textCentered(18, say, 1);
    c.dpy.flush();
  }
};

FightGame s_game;
}  // namespace

Game* gameFight() { return &s_game; }
