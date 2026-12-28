#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ЛУНОЛЕТ — один корабль на двоих (кооператив)
// ============================================================
//  Синяя кнопка — левый двигатель, зелёная — правый. Оба — вверх, один
//  — корабль кренится и уходит вбок. Договариваться придётся вслух.
//  Одному тоже можно: два пальца вместо двух друзей.
//
//  На каждой площадке ждёт космонавт. Сел мягко — он в корабле, а баки
//  полнее. Собрал всех — следующая луна: уже площадки, сильнее ветер.
//
//  Рукава — топливо, бегущее от кнопки к двигателю. Кольцо — компас на
//  площадку: зелёный огонёк — скорость годится для посадки, красный —
//  разобьёшься.

namespace {

const int   TOP = Gfx::TOP;
const int   NODES = 17, STEP = 8;           // рельеф: узел каждые 8 px
const int   MAX_PADS = 3;
const float SAFE_VY = 12.0f, SAFE_VX = 8.0f, SAFE_ANG = 0.36f;

const Note T_LANDER[] = { {196, 200}, {294, 200}, {392, 200}, {494, 200}, {587, 420} };
const MusicTrack MUSIC = makeTrack(T_LANDER);

class LanderGame : public Game {
public:
  const char* name() const override { return "ЛУНОЛЕТ"; }
  const char* id() const override { return "lander"; }
  const uint16_t* icon() const override { return ICON_LANDER; }
  const char* hint() const override { return "У КАЖДОГО СВОЙ ДВИГАТЕЛЬ"; }
  bool  coop() const override { return true; }
  Color theme() const override { return rgb(120, 180, 255); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "ОДИН КОРАБЛЬ НА ДВОИХ",
      "СИНЯЯ=ЛЕВЫЙ МОТОР",
      "ЗЕЛЕНАЯ=ПРАВЫЙ МОТОР",
      "ОБА = ВВЕРХ",
      "САДИСЬ РОВНО И МЯГКО",
      "СОБЕРИ КОСМОНАВТОВ",
      "ЗЕЛЕНЫЙ В КОЛЬЦЕ -",
      "МОЖНО САДИТЬСЯ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    level = 1;
    lives = 3;
    build(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ЛУНА %d  СПАСЛИ %d", level, saved);
      if (run.result(in, c, "ЛУНОЛЕТ", line, theme())) { saved = 0; reset(); playMusic(c); }
      return;
    }
    left = in.p2.held && fuel > 0;
    right = in.p1.held && fuel > 0;
    switch (ph) {
      case Ph::Fly:     fly(c); break;
      case Ph::Landed:  landed(c); break;
      case Ph::Crashed: if (c.now >= until) { if (lives <= 0) { run.finish(c); return; } spawn(c.now); } break;
      case Ph::Leave:                                        // улетаем к следующей луне
        vy -= 26.0f * c.dt;
        y += vy * c.dt;
        ang *= 0.94f;
        left = right = true;
        if (y < -14) { level++; build(c.now); }
        break;
    }
    render(c);
    oled(c);
  }

  // Консоль-напарник: прикидывает, какие двигатели нужны кораблю прямо
  // сейчас, и жмёт только свой. Второй — забота человека.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (run.over) return false;
    if (ph == Ph::Landed) return pads[at].done;              // пора взлетать, но одной тяги мало
    const Pad* pad = ph == Ph::Fly ? target() : nullptr;
    if (!pad) return false;
    if (!me.think(c.now, 80)) return me.down;
    float dx = padX(*pad) - x, top = 99;
    for (float px = x; fabsf(px - padX(*pad)) > 2; px += dx > 0 ? 2 : -2) top = min(top, terrain(px));      // рельеф по дороге
    float wantVx = constrain(dx * 0.45f, -8.0f, 8.0f);
    float lean = constrain((wantVx - vx) * 0.07f - wind * 0.09f, -0.30f, 0.30f) - (ang + om * 0.35f);
    float wantVy = fabsf(dx) < 5 ? constrain((ground[pad->node] - 5 - y) * 0.5f, 3.0f, 9.0f) : y + 12 > top ? -4.0f : 1.0f;
    bool lift = vy > wantVy;
    me.down = p == 0 ? (lift && lean < 0.09f) || lean < -0.09f : (lift && lean > -0.09f) || lean > 0.09f;
    return me.down;
  }

private:
  enum class Ph : uint8_t { Fly, Landed, Crashed, Leave };
  struct Pad { uint8_t node, width; bool done; };            // от узла node, width отрезков

  SoloRun  run;
  Ph       ph = Ph::Fly;
  float    ground[NODES];
  Pad      pads[MAX_PADS];
  int      padN = 1, level = 1, lives = 3, saved = 0, at = -1;
  float    x = 64, y = 20, vx = 0, vy = 0, ang = 0, om = 0, fuel = 100, wind = 0;
  bool     left = false, right = false, soft = false;
  uint32_t until = 0, noiseAt = 0, windAt = 0, startAt = 0, lowAt = 0;

  float gravity() const { float g = 6.6f + level * 0.35f; return g > 10.5f ? 10.5f : g; }

  float terrain(float px) const {
    if (px < 0) px = 0;
    if (px > 127) px = 127;
    int i = (int)(px / STEP);
    float t = px / STEP - i;
    return ground[i] + (ground[i + 1] - ground[i]) * t;
  }
  float padX(const Pad& p) const { return (p.node + p.width * 0.5f) * STEP; }

  void build(uint32_t now) {
    float amp = min(13.0f, 5.0f + level * 1.6f);
    float a = random(628) / 100.0f, b = random(628) / 100.0f;
    for (int i = 0; i < NODES; i++) {
      float h = 52 - amp * (0.5f + 0.35f * sinf(i * 0.8f + a) + 0.25f * sinf(i * 1.9f + b)) + random(-20, 21) / 10.0f;
      ground[i] = constrain(h, 36.0f, 61.0f);
    }
    padN = level == 1 ? 1 : level < 4 ? 2 : 3;
    int width = level < 3 ? 3 : 2;
    int zone = (NODES - 2) / padN;                           // площадки не жмутся друг к другу
    for (int i = 0; i < padN; i++) {
      Pad& p = pads[i];
      p.width = (uint8_t)width;
      p.node = (uint8_t)(1 + i * zone + random(max(1, zone - width)));
      p.done = false;
      float h = min(60.0f, ground[p.node] + 2);
      for (int k = 0; k <= width; k++) ground[p.node + k] = h;
    }
    fuel = 100;
    wind = 0;
    windAt = now + 4000;
    startAt = now;
    spawn(now);
  }

  void spawn(uint32_t now) {
    ph = Ph::Fly;
    x = 24 + (float)random(80);
    y = TOP + 6;
    vx = random(2) ? 5.0f : -5.0f;
    vy = 0;
    ang = om = 0;
    at = -1;
    if (fuel < 45) fuel = 45;
    (void)now;
  }

  void fly(Ctx& c) {
    if (level >= 3 && c.now >= windAt) {
      windAt = c.now + (uint32_t)random(5000, 9000);
      wind = random(-10, 11) / 10.0f * min(3.2f, 0.7f * (level - 2));
    }
    engines(c);
    float thrust = 9.4f * ((left ? 1 : 0) + (right ? 1 : 0));
    vx += (sinf(ang) * thrust + wind) * c.dt;
    vy += (gravity() - cosf(ang) * thrust) * c.dt;
    vx -= vx * 0.10f * c.dt;
    // двигатель толкает свой борт вверх; без перекоса корабль сам выравнивается
    float twist = (left ? 2.5f : 0) - (right ? 2.5f : 0);
    om += (twist - ang * (left == right ? 2.4f : 0.7f)) * c.dt;
    om -= om * 1.7f * c.dt;
    ang += om * c.dt;
    if (ang > 1.5f)  { ang = 1.5f;  om = 0; }
    if (ang < -1.5f) { ang = -1.5f; om = 0; }
    x += vx * c.dt;
    y += vy * c.dt;
    if (x < 5)   { x = 5;   vx = fabsf(vx) * 0.5f; }
    if (x > 122) { x = 122; vx = -fabsf(vx) * 0.5f; }
    if (y < TOP + 4) { y = TOP + 4; if (vy < 0) vy = 0; }
    touch(c);
  }

  void engines(Ctx& c) {
    int on = (left ? 1 : 0) + (right ? 1 : 0);
    if (!on) return;
    fuel -= 5.2f * on * c.dt;
    if (fuel < 0) fuel = 0;
    if (c.now >= noiseAt) {
      noiseAt = c.now + 42;
      c.out.tone((uint16_t)(on == 2 ? random(70, 120) : random(110, 170)), 30);
      if ((c.now / 42) % 3 == 0) c.out.buzz(10);
    }
    if (fuel < 20 && c.now >= lowAt) { lowAt = c.now + 900; c.out.tone(1300, 60); }
  }

  bool safe() const { return vy < SAFE_VY && fabsf(vx) < SAFE_VX && fabsf(ang) < SAFE_ANG; }

  void touch(Ctx& c) {
    float cs = cosf(ang), sn = sinf(ang);
    const float px[4] = { -5, 5, -3, 3 }, py[4] = { 5, 5, -4, -4 };
    bool hit = false;
    for (int i = 0; i < 4; i++) {
      float wx = x + px[i] * cs - py[i] * sn, wy = y + px[i] * sn + py[i] * cs;
      if (wy >= terrain(wx)) hit = true;
    }
    if (!hit) return;
    int on = -1;
    for (int i = 0; i < padN; i++) {
      float a = pads[i].node * STEP - 1.5f, b = (pads[i].node + pads[i].width) * STEP + 1.5f;
      if (x - 4 >= a && x + 4 <= b) on = i;
    }
    if (on < 0 || !safe()) { crash(c); return; }
    // ---- сели ----
    soft = vy < 5.0f;
    y = ground[pads[on].node] - 5;
    vx = vy = om = ang = 0;
    at = on;
    if (pads[on].done) { ph = Ph::Landed; until = c.now; return; }
    ph = Ph::Landed;
    until = c.now + 1500;
    c.out.sfx(Sfx::Pickup);
    c.out.buzz(60);
    c.fx.flash(rgb(0, 160, 70), 260);
  }

  void landed(Ctx& c) {
    Pad& p = pads[at];
    if (!p.done) {
      if (c.now < until) return;                             // космонавт бежит к кораблю
      p.done = true;
      saved++;
      run.score += 10 * level + (soft ? 5 : 0);
      fuel = min(100.0f, fuel + 38);
      c.out.sfx(Sfx::LevelUp);
      bool all = true;
      for (int i = 0; i < padN; i++) if (!pads[i].done) all = false;
      if (all) {
        run.score += (int)(fuel / 10) * level;
        c.out.sfx(Sfx::Win);
        c.fx.flash(theme(), 420);
        ph = Ph::Leave;
        vy = 0;
      }
      return;
    }
    if (left && right) { ph = Ph::Fly; vy = -5; }
  }

  void crash(Ctx& c) {
    lives--;
    ph = Ph::Crashed;
    until = c.now + 1300;
    c.out.sfx(Sfx::Explode);
    c.out.buzzPattern(2, 160, 60);
    c.fx.flash(rgb(255, 60, 0), 400);
  }

  const Pad* target() const {
    const Pad* best = nullptr;
    float bd = 1e9f;
    for (int i = 0; i < padN; i++) {
      if (pads[i].done) continue;
      float d = fabsf(padX(pads[i]) - x);
      if (d < bd) { bd = d; best = &pads[i]; }
    }
    return best;
  }

  // ---------------- лента ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int i = 0; i < 8; i++) {
      Color base = i < fuel * 8 / 100 ? rgb(40, 22, 0) : rgb(4, 2, 0);
      if (fuel < 20 && ((c.now / 150) & 1)) base = rgb(50, 0, 0);
      L.set(ARM_P1, i, base);
      L.set(ARM_P2, i, base);
      // топливо бежит от кнопки к матрице
      uint8_t w = sin8((uint8_t)(i * 48 - c.now / 2));
      if (right) L.add(ARM_P1, i, colScale(rgb(255, 120, 10), (uint8_t)(60 + w * 3 / 4)));
      if (left)  L.add(ARM_P2, i, colScale(rgb(255, 120, 10), (uint8_t)(60 + w * 3 / 4)));
    }
    for (int i = 0; i < RING.len; i++) L.set(RING, i, rgb(2, 4, 8));
    const Pad* p = target();
    Color cc = safe() ? rgb(0, 255, 70) : rgb(255, 0, 0);
    if (ph == Ph::Fly && p) {
      float gy = ground[p->node] - 5;
      int k = Gfx::ringAt(atan2f(gy - y, padX(*p) - x));
      L.set(RING, k, cc);
      L.set(RING, k + 1, colScale(cc, 40));
      L.set(RING, k - 1, colScale(cc, 40));
      float near = 1.0f - (gy - y) / 40.0f;
      near = near < 0 ? 0 : near > 1 ? 1 : near;
      L.fill(CORE, colScale(cc, (uint8_t)(16 + 110 * near)));
    } else if (ph == Ph::Landed) {
      L.fill(RING, colScale(rgb(0, 255, 90), (uint8_t)(40 + sin8((uint8_t)(c.now / 3)) / 2)));
      L.fill(CORE, rgb(180, 220, 255));
    } else if (ph == Ph::Crashed) {
      Bg::sparkleFill(L, rgb(20, 2, 0), 30, rgb(255, 110, 0));
    } else {
      L.fill(RING, colHsv((uint8_t)(c.now / 5), 200, 160));
    }
  }

  // ---------------- экран ----------------
  void ship(Adafruit_SSD1306& g, uint32_t now) const {
    float cs = cosf(ang), sn = sinf(ang);
    auto X = [&](float a, float b) { return (int)lroundf(x + a * cs - b * sn); };
    auto Y = [&](float a, float b) { return (int)lroundf(y + a * sn + b * cs); };
    auto line = [&](float a, float b, float d, float e) { g.drawLine(X(a, b), Y(a, b), X(d, e), Y(d, e), SSD1306_WHITE); };
    // пламя
    for (int s = 0; s < 2; s++) {
      if (!(s ? right : left)) continue;
      float len = 4 + (float)((now / 30 + s) % 4);
      float bx = s ? 3.0f : -3.0f;
      line(bx - 1, 4, bx, 4 + len);
      line(bx + 1, 4, bx, 4 + len);
    }
    // кабина, корпус, ноги
    g.fillTriangle(X(-3, 0), Y(-3, 0), X(0, -5), Y(0, -5), X(3, 0), Y(3, 0), SSD1306_WHITE);
    g.fillTriangle(X(-4, 3), Y(-4, 3), X(-4, 0), Y(-4, 0), X(4, 0), Y(4, 0), SSD1306_WHITE);
    g.fillTriangle(X(-4, 3), Y(-4, 3), X(4, 3), Y(4, 3), X(4, 0), Y(4, 0), SSD1306_WHITE);
    g.drawPixel(X(0, -2), Y(0, -2), SSD1306_BLACK);
    line(-4, 3, -6, 5);
    line(4, 3, 6, 5);
  }

  static void astronaut(Adafruit_SSD1306& g, int ax, int ay, bool wave, uint32_t now) {
    g.fillRect(ax - 1, ay - 7, 3, 3, SSD1306_WHITE);
    g.drawFastVLine(ax, ay - 4, 3, SSD1306_WHITE);
    int leg = (now / 120) & 1;
    g.drawPixel(ax - 1 + leg, ay - 1, SSD1306_WHITE);
    g.drawPixel(ax + 1, ay - 1, SSD1306_WHITE);
    g.drawPixel(ax - 2, ay - (wave && ((now / 200) & 1) ? 6 : 4), SSD1306_WHITE);
    g.drawPixel(ax + 2, ay - 4, SSD1306_WHITE);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    uint8_t* buf = g.getBuffer();
    c.dpy.clear();

    for (int i = 0; i < 22; i++) {                            // звёзды; ветер их не сносит
      int sx = (i * 47 + level * 31) % 128, sy = TOP + (i * 29 + level * 13) % 30;
      if (sy < terrain((float)sx) - 2) g.drawPixel(sx, sy, SSD1306_WHITE);
    }
    g.fillCircle(108, TOP + 8, 5, SSD1306_WHITE);              // Земля в небе
    g.fillCircle(110, TOP + 6, 4, SSD1306_BLACK);

    for (int px = 0; px < OLED_WIDTH; px++) {
      int h = (int)terrain((float)px);
      Gfx::vspan(buf, px, h, 63, 4);
      Gfx::pixel(buf, px, h);
      Gfx::vspan(buf, px, h + 7, 63, 2);
    }
    for (int i = 0; i < padN; i++) {
      const Pad& p = pads[i];
      int a = p.node * STEP, w = p.width * STEP, h = (int)ground[p.node];
      g.fillRect(a, h, w + 1, 3, SSD1306_WHITE);
      for (int k = 2; k < w; k += 4) g.drawPixel(a + k, h + 1, SSD1306_BLACK);
      // флаг показывает ветер
      int fx = a + w - 1, dir = wind < -0.2f ? -1 : 1, fl = fabsf(wind) > 0.2f ? 5 : 3;
      g.drawFastVLine(fx, h - 9, 9, SSD1306_WHITE);
      g.fillTriangle(fx, h - 9, fx, h - 5, fx + dir * fl, h - 7, SSD1306_WHITE);
      if (p.done) continue;
      float t = at == i && ph == Ph::Landed ? 1.0f - (float)(int32_t)(until - c.now) / 1500.0f : 0.0f;
      float ax = a + 3 + (x - a - 3) * (t < 0 ? 0 : t > 1 ? 1 : t);
      if (t < 0.92f) astronaut(g, (int)ax, h, t == 0.0f, c.now);
    }
    if (ph == Ph::Crashed) {
      int r = (int)(1300 - (until - c.now)) / 60;
      for (int a = 0; a < 12; a++) {
        float t = a * 0.5236f;
        g.drawLine((int)(x + cosf(t) * r * 0.5f), (int)(y + sinf(t) * r * 0.5f), (int)(x + cosf(t) * r), (int)(y + sinf(t) * r), SSD1306_WHITE);
      }
    } else {
      ship(g, c.now);
    }

    // ---- жёлтая полоса: топливо, скорость, корабли ----
    char t[48];
    g.fillRect(0, 0, 128, 15, SSD1306_BLACK);
    c.dpy.text(0, 0, "ТОПЛИВО", 1);
    Ui::bar(c.dpy, 0, 9, 50, 6, (int)fuel);
    bool fast = vy >= SAFE_VY;
    if (ph == Ph::Fly && (!fast || ((c.now / 120) & 1))) {
      snprintf(t, sizeof t, "%d", (int)fabsf(vy));
      c.dpy.text(58, 1, t, 2);
      int ax = 58 + Display::textWidth(t, 2) + 4;
      if (vy >= 0) g.fillTriangle(ax, 4, ax + 6, 4, ax + 3, 10, SSD1306_WHITE);
      else         g.fillTriangle(ax, 10, ax + 6, 10, ax + 3, 4, SSD1306_WHITE);
    }
    snprintf(t, sizeof t, "%d", run.score);
    c.dpy.text(OLED_WIDTH - Display::textWidth(t, 1), 0, t, 1);
    for (int i = 0; i < lives; i++) {
      int lx = 122 - i * 9;
      g.fillTriangle(lx - 3, 13, lx, 8, lx + 3, 13, SSD1306_WHITE);
    }
    if (c.now - startAt < 1400) {
      snprintf(t, sizeof t, "ЛУНА %d", level);
      c.dpy.textCentered(26, t, 1);
    }
    c.dpy.flush();
  }
};

LanderGame s_game;
}  // namespace

Game* gameLander() { return &s_game; }
