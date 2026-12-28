#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ОСАДА — крепость на двоих (кооператив)
// ============================================================
//  База — сердцевина матрицы. Враги ползут от кнопок по рукавам к
//  воротам: зелёный стережёт свой рукав, синий — свой. Прорвавшийся
//  выходит на кольцо и идёт вокруг базы: прошёл круг — ударил. На
//  кольце его добивает в упор тот, мимо чьих ворот он сейчас идёт, то
//  есть чужая ошибка через полкруга становится твоей работой.
//
//  За каждые десять убитых копится ВОЛНА: база светится золотом —
//  нажмите оба разом, и она сметёт кольцо и ошпарит рукава.

namespace {

const int      LIVES = 5, MAX_FOES = 10, MAX_BULLETS = 8;
const int      PER_WAVE = 8, CHARGE_FULL = 10;
const uint32_t COOLDOWN_MS = 200, CHORD_MS = 130;
const float    RING_SPEED = 1.4f, REACH = 0.9f, BULLET_V = 22.0f;

const Note T_SIEGE[] = {
  {147, 300}, {147, 150}, {147, 150}, {175, 300}, {165, 300}, {147, 300}, {147, 150}, {147, 150},
  {196, 300}, {175, 300}, {220, 300}, {196, 300}, {175, 300}, {165, 300},
};
const MusicTrack MUSIC = makeTrack(T_SIEGE);
const Note S_HIT[]  = { {180, 50} };
const Note S_BOOM[] = { {100, 70}, {80, 90}, {55, 180} };
const Note S_WAVE[] = { {294, 80}, {392, 80}, {587, 160} };
const SfxOverride BANK_ITEMS[] = {
  SFX_SLIDE(Shoot, 700, 250, 70), SFX_MEL(Hit, S_HIT), SFX_MEL(Explode, S_BOOM), SFX_MEL(LevelUp, S_WAVE),
};
const SfxBank BANK = makeBank(BANK_ITEMS);

const Path& armOf(int p) { return p == 0 ? ARM_P1 : ARM_P2; }
int gateOf(int p) { return p == 0 ? RING_GATE_P1 : RING_GATE_P2; }

class SiegeGame : public Game {
public:
  const char* name() const override { return "ОСАДА"; }
  const char* id() const override { return "siege"; }
  const uint16_t* icon() const override { return ICON_SIEGE; }
  const char* hint() const override { return "ДЕРЖИТЕ ВОРОТА ВМЕСТЕ"; }
  bool  coop() const override { return true; }
  Color theme() const override { return rgb(255, 90, 40); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "ВМЕСТЕ ЗА ОДНУ БАЗУ",
      "СТРЕЛЯЙ В СВОЙ РУКАВ",
      "ВРАГА НА КОЛЬЦЕ БЕЙ",
      "У СВОИХ ВОРОТ",
      "ЦЕНТР ЗОЛОТОЙ -",
      "ЖМИТЕ РАЗОМ: ВОЛНА!",
      "5 УДАРОВ = КОНЕЦ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    for (auto& f : foes) f.on = false;
    for (auto& b : bullets) b.on = false;
    lives = LIVES;
    wave = 1;
    kills = charge = 0;
    spawnIn = 1.2f;
    cd[0] = cd[1] = hurtUntil = blastAt = waveAt = 0;
    pressAt[0] = pressAt[1] = 0;
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ВОЛНА %d", wave);
      if (run.result(in, c, "БАЗА ПАЛА", line, theme())) { reset(); playMusic(c); }
      return;
    }
    const BtnState* btn[2] = { &in.p1, &in.p2 };
    for (int p = 0; p < 2; p++) if (btn[p]->pressed) { pressAt[p] = c.now; shoot(p, c); }
    if (charge >= CHARGE_FULL && pressAt[0] && pressAt[1]) {
      uint32_t gap = pressAt[0] > pressAt[1] ? pressAt[0] - pressAt[1] : pressAt[1] - pressAt[0];
      if (gap <= CHORD_MS) blast(c);
    }
    spawnIn -= c.dt;
    if (spawnIn <= 0) {
      spawn();
      spawnIn = max(0.28f, random(70, 150) / 100.0f * (1.9f / (1.0f + wave * 0.20f)));
    }
    moveBullets(c);
    moveFoes(c);
    if (run.over) return;
    render(c);
    oled(c);
  }

  // Консоль-напарник держит свой рукав и ворота, а волну жмёт сразу вслед
  // за человеком.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (run.over) return false;
    uint32_t mate = pressAt[1 - p];
    if (charge >= CHARGE_FULL && mate && c.now - mate < CHORD_MS && c.now - pressAt[p] > CHORD_MS && !me.down) {
      me.press(c.now, 60, 150);
      return true;
    }
    if (me.busy(c.now)) return me.down;
    for (auto& f : foes) {
      if (!f.on || (f.ring ? gateDist(p, f) > REACH * 0.8f : f.side != p || f.pos < 0.6f)) continue;
      me.press(c.now, 55, (uint32_t)random(170, 330));
      break;
    }
    return me.down;
  }

private:
  struct Foe {
    float pos, vel, ringPos, travel;
    int8_t hp, side, dir;                                    // side: 0 зелёный рукав, 1 синий
    uint8_t kind;                                            // 0 мелкий, 1 толстый, 2 босс
    bool on, ring;
    uint32_t flash;
  };
  struct Bullet { float pos; int8_t side; bool on; };

  SoloRun  run;
  Foe      foes[MAX_FOES];
  Bullet   bullets[MAX_BULLETS];
  int      lives = LIVES, wave = 1, kills = 0, charge = 0;
  float    spawnIn = 1;
  uint32_t cd[2] = {0, 0}, hurtUntil = 0, blastAt = 0, waveAt = 0, pressAt[2] = {0, 0};

  void spawn() {
    for (auto& f : foes) {
      if (f.on) continue;
      int roll = (int)random(100);
      f = Foe();
      f.on = true;
      f.kind = wave >= 4 && roll >= 95 ? 2 : wave >= 2 && roll < 28 ? 1 : 0;
      f.side = (int8_t)random(2);
      f.dir = random(2) ? 1 : -1;
      float v = min(5.5f, 1.2f + wave * 0.17f);
      f.hp = (int8_t)(f.kind == 2 ? 7 + wave : f.kind == 1 ? 3 : 1);
      f.vel = v * (f.kind == 2 ? 0.45f : f.kind == 1 ? 0.7f : 1.0f);
      return;
    }
  }

  void kill(Foe& f, Ctx& c) {
    f.on = false;
    kills++;
    if (charge < CHARGE_FULL && ++charge == CHARGE_FULL) c.out.melody(S_WAVE, 3);
    run.score += f.kind == 2 ? 100 : f.kind == 1 ? 25 : 10;
    if (f.ring) c.fx.burst(f.ringPos, rgb(255, 140, 0), 8, 16.0f, &RING);
    else        c.fx.burst(f.pos, rgb(255, 140, 0), 8, 16.0f, &armOf(f.side));
    if (kills % PER_WAVE == 0) {
      wave++;
      waveAt = c.now;
      c.out.sfx(Sfx::LevelUp);
      c.fx.flash(rgb(60, 60, 120), 220);
    }
  }

  float gateDist(int p, const Foe& f) const {
    float d = RING.ahead((float)gateOf(p), f.ringPos);
    return d > RING.len / 2.0f ? RING.len - d : d;
  }

  void shoot(int p, Ctx& c) {
    if (c.now < cd[p]) return;
    cd[p] = c.now + COOLDOWN_MS;
    for (auto& f : foes) {                                   // в упор у своих ворот
      if (!f.on || !f.ring || gateDist(p, f) > REACH) continue;
      f.hp = (int8_t)(f.hp - 2);
      f.flash = c.now + 120;
      c.out.sfx(Sfx::Hit);
      c.out.buzz(20);
      if (f.hp <= 0) kill(f, c);
      return;
    }
    for (auto& b : bullets) {
      if (b.on) continue;
      b = { (float)(armOf(p).len - 1), (int8_t)p, true };
      c.out.sfx(Sfx::Shoot);
      return;
    }
  }

  void blast(Ctx& c) {
    charge = 0;
    blastAt = c.now;
    pressAt[0] = pressAt[1] = 0;
    c.out.slide(1400, 90, 450);
    c.out.buzz(280);
    c.fx.flash(rgb(255, 210, 90), 350);
    for (auto& f : foes) {
      if (!f.on) continue;
      f.hp = (int8_t)(f.hp - (f.ring ? 20 : 2));
      f.flash = c.now + 200;
      if (f.hp <= 0) kill(f, c);
    }
    charge = 0;
  }

  void moveBullets(Ctx& c) {
    for (auto& b : bullets) {
      if (!b.on) continue;
      b.pos -= BULLET_V * c.dt;
      if (b.pos < -1) { b.on = false; continue; }
      for (auto& f : foes) {
        if (!f.on || f.ring || f.side != b.side || fabsf(f.pos - b.pos) > (f.kind == 2 ? 1.2f : 0.8f)) continue;
        b.on = false;
        f.hp--;
        f.flash = c.now + 120;
        c.out.sfx(Sfx::Hit);
        if (f.hp <= 0) kill(f, c);
        break;
      }
    }
  }

  void moveFoes(Ctx& c) {
    for (auto& f : foes) {
      if (!f.on) continue;
      if (!f.ring) {
        f.pos += f.vel * c.dt;
        if (f.pos < armOf(f.side).len - 1) continue;
        f.ring = true;
        f.ringPos = (float)gateOf(f.side);
        f.travel = 0;
        c.out.tone(260, 60);
        c.out.buzz(20);
        continue;
      }
      float step = f.vel * RING_SPEED * c.dt;
      f.ringPos = RING.wrap(f.ringPos + f.dir * step);
      f.travel += step;
      if (f.travel < RING.len) continue;
      f.on = false;
      lives--;
      hurtUntil = c.now + 400;
      c.out.sfx(Sfx::Explode);
      c.out.buzzPattern(2, 90, 60);
      c.fx.flash(rgb(120, 0, 0), 200);
      if (lives <= 0) { run.finish(c); return; }
    }
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int i = 0; i < RING.len; i++) L.set(RING, i, rgb(4, 4, 8));
    for (int p = 0; p < 2; p++) {
      const Path& arm = armOf(p);
      Color col = p == 0 ? COL_P1 : COL_P2;
      for (int i = 0; i < arm.len; i++) L.set(arm, i, colScale(col, 10));
      L.set(arm, arm.len - 1, colScale(col, (uint8_t)(c.now < cd[p] ? 60 : 180)));
      for (auto& f : foes)                                   // "бей сейчас"
        if (f.on && f.ring && gateDist(p, f) <= REACH) L.set(arm, arm.len - 1, ((c.now / 70) & 1) ? rgb(255, 255, 255) : colScale(col, 120));
    }
    Color base = charge >= CHARGE_FULL ? rgb(255, 190, 0) : rgb(180, 180, 255);
    uint8_t bb = (uint8_t)(50 + lives * 170 / LIVES);
    if (charge >= CHARGE_FULL) bb = (uint8_t)(110 + sin8((uint8_t)(c.now / 3)) / 2);
    if (c.now < hurtUntil) { base = rgb(255, 40, 0); bb = ((c.now / 60) & 1) ? 255 : 80; }
    L.fill(CORE, colScale(base, bb));
    for (auto& f : foes) {
      if (!f.on) continue;
      Color cc = c.now < f.flash ? rgb(255, 255, 255) : f.kind == 1 ? rgb(190, 0, 255) : f.kind == 2 ? rgb(255, 120, 0) : rgb(255, 20, 20);
      if (f.ring) {
        L.addAA(RING, f.ringPos, colLerp(cc, rgb(255, 255, 255), (uint8_t)(f.travel / RING.len * 120)));
        L.addAA(RING, f.ringPos - f.dir * 0.9f, colScale(cc, 70));
      } else {
        L.addAA(armOf(f.side), f.pos, cc);
        if (f.kind == 2) L.addAA(armOf(f.side), f.pos - 1, colScale(cc, 150));
      }
    }
    for (auto& b : bullets) if (b.on) L.addAA(armOf(b.side), b.pos, rgb(255, 240, 160));
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    // ---- жёлтая полоса ----
    for (int i = 0; i < LIVES; i++) Gfx::heart(g, 1 + i * 10, 0, i < lives);
    Ui::bar(c.dpy, 0, 10, 50, 5, charge * 100 / CHARGE_FULL);
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 2), 0, s, 2);

    Gfx::board(g);
    const int X = Gfx::BOARD_X, Y = Gfx::BOARD_Y;            // крепость с зубцами
    int jolt = c.now < hurtUntil ? (int)random(-1, 2) : 0;
    g.fillRect(X - 7 + jolt, Y - 5, 15, 12, SSD1306_WHITE);
    for (int i = 0; i < 4; i++) g.fillRect(X - 7 + i * 4 + jolt, Y - 8, 3, 3, SSD1306_WHITE);
    g.fillRect(X - 2 + jolt, Y + 1, 5, 6, SSD1306_BLACK);
    if (charge >= CHARGE_FULL && ((c.now / 150) & 1)) g.drawCircle(X, Y, 12, SSD1306_WHITE);

    float x, y;
    for (int p = 0; p < 2; p++) {
      Gfx::place(armOf(p), 7, x, y);
      g.fillRect((int)x - 1, (int)y - 3, 3, 7, SSD1306_WHITE);              // ворота
    }
    for (auto& f : foes) {
      if (!f.on || (c.now < f.flash && ((c.now / 30) & 1))) continue;
      if (f.ring) Gfx::place(RING, f.ringPos, x, y);
      else        Gfx::place(armOf(f.side), f.pos, x, y);
      int r = f.kind == 2 ? 5 : f.kind == 1 ? 3 : 2, ix = (int)x, iy = (int)y;
      g.fillCircle(ix, iy, r + 1, SSD1306_BLACK);
      g.fillCircle(ix, iy, r, SSD1306_WHITE);
      if (r > 2) { g.drawPixel(ix - 1, iy - 1, SSD1306_BLACK); g.drawPixel(ix + 1, iy - 1, SSD1306_BLACK); }
      if ((c.now / 160) & 1) { g.drawPixel(ix - r, iy + r + 1, SSD1306_WHITE); g.drawPixel(ix + r - 1, iy + r, SSD1306_WHITE); }
      else                   { g.drawPixel(ix - r + 1, iy + r, SSD1306_WHITE); g.drawPixel(ix + r, iy + r + 1, SSD1306_WHITE); }
    }
    for (auto& b : bullets) {
      if (!b.on) continue;
      Gfx::place(armOf(b.side), b.pos, x, y);
      g.drawFastHLine((int)x - 2, (int)y, 4, SSD1306_WHITE);
    }
    if (blastAt && c.now - blastAt < 450) {
      int r = 10 + (int)(c.now - blastAt) / 8;
      g.drawCircle(X, Y, r, SSD1306_WHITE);
      g.drawCircle(X, Y, r + 2, SSD1306_WHITE);
    }
    if (charge >= CHARGE_FULL) c.dpy.text(0, 55, "РАЗОМ!", 1);
    snprintf(s, sizeof s, "ВОЛНА %d", wave);
    if (!waveAt || c.now - waveAt > 1500 || ((c.now / 120) & 1)) c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 18, s, 1);
    c.dpy.flush();
  }
};

SiegeGame s_game;
}  // namespace

Game* gameSiege() { return &s_game; }
