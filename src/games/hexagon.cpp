#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ГЕКСАГОН — проскочи в щель (1 игрок)
// ============================================================
//  Стены сходятся к центру, ты — стрелка на орбите вокруг него.
//  СИНЯЯ крутит влево, ЗЕЛЁНАЯ вправо, больше ничего не нужно.
//  Мир вертится, пульсирует в такт и раз в несколько секунд меняет
//  направление. Каждая ступень быстрее предыдущей. Первые секунды —
//  разминка: щели в полкруга и стены пореже. Без неё новичок погибал
//  на первой же стене, не успев понять, чем управляет.
//
//  Кольцо матрицы показывает ближайшую стену в том же повороте, что и
//  экран: цвет — стена, темно — щель, белое — ты. Боковым зрением
//  этого хватает, чтобы понять, куда крутиться.

namespace {

const float CX = 64.0f, CY = 32.0f;          // сцена на весь экран
const float R_ME = 10.5f, R_CORE = 6.0f, R_FAR = 76.0f;
const float TURN = 5.6f;                      // рад/с
const float SECT = 1.0471976f;                // 60 градусов
const int   MAX_WALLS = 10;
const float WARM_UP = 12.0f;                  // секунд разминки

struct Step { uint16_t at; const char* name; float v; float spin; };
const Step STEPS[] = {                        // at — десятые доли секунды
  {   0, "ТОЧКА",      27.0f, 0.5f },
  { 100, "ЛИНИЯ",      31.0f, 0.8f },
  { 200, "ТРЕУГОЛЬНИК", 35.0f, 1.1f },
  { 300, "КВАДРАТ",    39.0f, 1.3f },
  { 450, "ПЕНТАГОН",   43.0f, 1.6f },
  { 600, "ГЕКСАГОН",   48.0f, 1.9f },
};
const int STEP_N = sizeof(STEPS) / sizeof(STEPS[0]);

const Note T_HEX[] = {
  {220, 100}, {330, 100}, {440, 100}, {330, 100}, {220, 100}, {330, 100}, {523, 100}, {440, 100},
  {175, 100}, {262, 100}, {349, 100}, {262, 100}, {175, 100}, {262, 100}, {440, 100}, {349, 100},
  {196, 100}, {294, 100}, {392, 100}, {294, 100}, {196, 100}, {294, 100}, {494, 100}, {392, 100},
  {165, 100}, {247, 100}, {330, 100}, {247, 100}, {330, 100}, {415, 100}, {494, 100}, {659, 100},
};
const MusicTrack MUSIC = makeTrack(T_HEX);

struct Wall { float r; uint8_t mask; bool on; };

class HexagonGame : public Game {
public:
  const char* name() const override { return "ГЕКСАГОН"; }
  const char* id() const override { return "hexagon"; }
  const uint16_t* icon() const override { return ICON_HEX; }
  const char* hint() const override { return "КРУТИСЬ И ЛЕТИ В ЩЕЛЬ"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 0, 110); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "СТЕНЫ СХОДЯТСЯ",
      "СИНЯЯ = ВЛЕВО",
      "ЗЕЛЕНАЯ = ВПРАВО",
      "ДЕРЖИ И КРУТИСЬ",
      "УСПЕЙ В ЩЕЛЬ",
      "ОЧКИ - ДЕСЯТЫЕ",
      "ДОЛИ СЕКУНДЫ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    for (auto& w : walls) w.on = false;
    me = 0.0f;
    rot = 0.0f;
    dir = random(2) ? 1.0f : -1.0f;
    flipAt = 0;
    time = 0;
    level = 0;
    qn = qi = 0;
    untilNext = 6.0f;
    bannerUntil = 0;
    fresh = true;
    // углы клеток кольца матрицы на экране: 0 — вправо, растёт по часовой
    for (int i = 0; i < RING.len; i++) {
      for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)
        if (LED_GRID[y][MATRIX_COL0 + x] == RING.idx[i]) ringAng[i] = atan2f(y - 1.5f, x - 1.5f);
    }
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "%s", STEPS[level].name);
      if (run.result(in, c, "ГЕКСАГОН", line, theme())) { reset(); playMusic(c); }
      return;
    }
    if (fresh) { fresh = false; flipAt = c.now + 3500; bannerUntil = c.now + 1100; }

    time += c.dt;
    run.score = (int)(time * 10.0f);
    if (level + 1 < STEP_N && run.score >= STEPS[level + 1].at) {
      level++;
      bannerUntil = c.now + 1100;
      c.out.sfx(Sfx::LevelUp);
      c.fx.flash(colHsv((uint8_t)(level * 42), 255, 160), 220);
      c.out.musicTempo(1.0f + level * 0.11f);
    }
    const Step& s = STEPS[level];

    // ---- мир вертится и меняет направление ----
    if (c.now >= flipAt) { dir = -dir; flipAt = c.now + (uint32_t)random(2200, 5200); }
    rot = norm(rot + dir * s.spin * c.dt);

    // ---- стены едут к центру ----
    float v = s.v;
    for (auto& w : walls) {
      if (!w.on) continue;
      w.r -= v * c.dt;
      if (w.r < R_CORE - 4) w.on = false;
    }
    untilNext -= v * c.dt;
    if (untilNext <= 0) spawn(v);

    // ---- поворот; в стену сбоку упираешься, а не гибнешь ----
    float turn = 0;
    if (in.p1.held) turn += TURN * c.dt;
    if (in.p2.held) turn -= TURN * c.dt;
    if (in.p1.held != in.p2.held) {
      float to = norm(me + turn);
      bool side = false;
      for (auto& w : walls)
        if (w.on && w.r < R_ME + 2.0f && w.r + TH > R_ME - 2.5f && (w.mask >> sector(to) & 1)) side = true;
      if (!side) me = to;
      if ((in.p1.pressed || in.p2.pressed)) c.out.tone(1200, 8);
    }

    // ---- лоб в лоб ----
    for (auto& w : walls) {
      if (!w.on || !(w.mask >> sector(me) & 1)) continue;
      if (w.r < R_ME + 1.6f && w.r + TH > R_ME) {
        c.out.buzzPattern(2, 90, 50);
        run.finish(c);
        return;
      }
    }
    render(c);
    oled(c);
  }

private:
  static constexpr float TH = 5.5f;            // толщина стены
  SoloRun  run;
  Wall     walls[MAX_WALLS];
  float    me = 0, rot = 0, dir = 1, time = 0, untilNext = 0;
  float    ringAng[12];
  int      level = 0;
  uint8_t  queue[12];
  float    space[12];                          // сколько секторов надо успеть пройти
  int      qn = 0, qi = 0;
  uint32_t flipAt = 0, bannerUntil = 0;
  bool     fresh = true;

  static float norm(float a) {
    while (a >= 6.2831853f) a -= 6.2831853f;
    while (a < 0) a += 6.2831853f;
    return a;
  }
  static int sector(float a) { int s = (int)(norm(a) / SECT); return s > 5 ? 5 : s; }

  void push(uint8_t mask, float need) { if (qn < 12) { queue[qn] = mask; space[qn] = need; qn++; } }

  // Узоры. need — на сколько секторов в худшем случае придётся перебежать.
  void pattern() {
    qn = qi = 0;
    int g = (int)random(6), d = random(2) ? 1 : 5;
    auto gap = [](int s) { return (uint8_t)(0x3F & ~(1 << (s % 6))); };
    if (time < WARM_UP * 0.75f) {                            // щель в три сектора, потом в два
      bool half = time < WARM_UP * 0.4f;
      for (int i = 0; i < 2; i++) {
        int s = g + i * d * 2;
        push((uint8_t)(gap(s) & gap(s + 1) & (half ? gap(s + 2) : 0x3F)), i ? 2 : 3);
      }
      return;
    }
    int kind = (int)random(level < 1 ? 3 : level < 3 ? 5 : 6);
    switch (kind) {
      case 0: push(gap(g), 3); push(gap(g + 3), 3); break;                       // щель напротив
      case 1: for (int i = 0; i < 4; i++) push(gap(g + i * d), i ? 1 : 3); break; // лесенка
      case 2: push(0x15, 1.5f); push(0x2A, 1); push(0x15, 1); break;             // через одну
      case 3: for (int i = 0; i < 3; i++) push((uint8_t)(gap(g) & gap(g + 3)), i ? 0.4f : 1.5f);
              push(gap(g + 1), 2); break;                                        // коридор и поворот
      case 4: for (int i = 0; i < 6; i++) push(gap(g + i * d), i ? 1 : 3); break; // спираль
      default: push(gap(g), 3); push(gap(g + 2), 2); push(gap(g + 4), 2); push(gap(g + 1), 3); break;
    }
  }

  void spawn(float v) {
    if (qi >= qn) pattern();
    for (auto& w : walls) {
      if (w.on) continue;
      w.on = true;
      w.r = R_FAR;
      w.mask = queue[qi];
      break;
    }
    qi++;
    float need = qi < qn ? space[qi] : 3.0f;
    // время на перебежку + запас на реакцию, переведённые в путь стены
    untilNext = TH + v * (need * SECT / TURN + 0.20f + 0.5f * max(0.0f, 1.0f - time / WARM_UP));
    if (untilNext < TH * 1.6f) untilNext = TH * 1.6f;
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    uint8_t hue = (uint8_t)(c.now / 40 + level * 40);
    // ближайшая ещё не пройденная стена
    const Wall* near = nullptr;
    for (auto& w : walls) if (w.on && w.r > R_ME - 3 && (!near || w.r < near->r)) near = &w;
    for (int i = 0; i < RING.len; i++) {
      Color cc = rgb(3, 3, 4);
      if (near && (near->mask >> sector(ringAng[i] - rot) & 1)) {
        float k = 1.0f - (near->r - R_ME) / (R_FAR - R_ME);
        cc = colHsv(hue, 255, (uint8_t)(20 + 200 * k * k));
      }
      L.set(RING, i, cc);
    }
    // я — ближайшая по углу клетка
    int bi = 0;
    float bd = 9;
    for (int i = 0; i < RING.len; i++) {
      float d = fabsf(remainderf(ringAng[i] - rot - me, 6.2831853f));
      if (d < bd) { bd = d; bi = i; }
    }
    L.set(RING, bi, rgb(255, 255, 255));
    uint8_t beat = (uint8_t)(255 - (c.now % 400) * 255 / 400);
    L.fill(CORE, colHsv(hue, 255, (uint8_t)(20 + beat / 3)));
    // рукава — сколько до следующей ступени
    float k = 1.0f;
    if (level + 1 < STEP_N) k = (float)(run.score - STEPS[level].at) / (STEPS[level + 1].at - STEPS[level].at);
    for (int i = 0; i < 8; i++) {
      Color cc = i < k * 8 ? colHsv((uint8_t)(hue + i * 6), 255, 120) : rgb(3, 3, 5);
      L.set(ARM_P1, i, cc);
      L.set(ARM_P2, i, cc);
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    float pulse = 1.0f + 0.10f * (1.0f - (c.now % 400) / 400.0f);
    float cs[6], sn[6];
    for (int i = 0; i < 6; i++) { cs[i] = cosf(i * SECT + rot); sn[i] = sinf(i * SECT + rot); }

    // лучи-границы секторов пунктиром
    for (int i = 0; i < 6; i++)
      for (float r = R_CORE + 6 + (float)((c.now / 40) % 5); r < 74; r += 5)
        g.drawPixel((int)(CX + cs[i] * r), (int)(CY + sn[i] * r), SSD1306_WHITE);

    for (auto& w : walls) {
      if (!w.on) continue;
      float r0 = w.r * pulse, r1 = (w.r + TH) * pulse;
      if (r0 < R_CORE) r0 = R_CORE;
      if (r1 <= r0) continue;
      for (int s = 0; s < 6; s++) {
        if (!(w.mask >> s & 1)) continue;
        int n = (s + 1) % 6;
        float x[4] = { cs[s] * r0, cs[n] * r0, cs[n] * r1, cs[s] * r1 };
        float y[4] = { sn[s] * r0, sn[n] * r0, sn[n] * r1, sn[s] * r1 };
        bool seen = false;
        for (int k = 0; k < 4; k++) if (fabsf(x[k]) < 70 && fabsf(y[k]) < 38) seen = true;
        if (!seen) continue;
        Gfx::quad(g, CX + x[0], CY + y[0], CX + x[1], CY + y[1], CX + x[2], CY + y[2], CX + x[3], CY + y[3], SSD1306_WHITE);
      }
    }

    // сердце мира
    float rc = R_CORE * pulse;
    for (int s = 0; s < 6; s++) {
      int n = (s + 1) % 6;
      g.fillTriangle((int)CX, (int)CY, (int)(CX + cs[s] * rc), (int)(CY + sn[s] * rc), (int)(CX + cs[n] * rc), (int)(CY + sn[n] * rc), SSD1306_BLACK);
      g.drawLine((int)(CX + cs[s] * rc), (int)(CY + sn[s] * rc), (int)(CX + cs[n] * rc), (int)(CY + sn[n] * rc), SSD1306_WHITE);
    }
    // стрелка игрока
    float a = me + rot;
    float r = R_ME * pulse;
    float tx = CX + cosf(a) * (r + 2.4f), ty = CY + sinf(a) * (r + 2.4f);
    float lx = CX + cosf(a - 0.26f) * (r - 1.6f), ly = CY + sinf(a - 0.26f) * (r - 1.6f);
    float rx = CX + cosf(a + 0.26f) * (r - 1.6f), ry = CY + sinf(a + 0.26f) * (r - 1.6f);
    g.fillTriangle((int)lroundf(tx), (int)lroundf(ty), (int)lroundf(lx), (int)lroundf(ly), (int)lroundf(rx), (int)lroundf(ry), SSD1306_WHITE);

    char t[8];
    snprintf(t, sizeof t, "%d", run.score);
    int w = Display::textWidth(t, 1);
    g.fillRect(0, 0, w + 3, 9, SSD1306_BLACK);
    c.dpy.text(1, 0, t, 1);
    if (run.best) {
      snprintf(t, sizeof t, "%d", run.best);
      w = Display::textWidth(t, 1);
      g.fillRect(OLED_WIDTH - w - 2, 0, w + 2, 9, SSD1306_BLACK);
      c.dpy.text(OLED_WIDTH - w, 0, t, 1);
    }
    if (c.now < bannerUntil) {
      int bw = Display::textWidth(STEPS[level].name, 1) + 8;
      g.fillRect(64 - bw / 2, 52, bw, 12, SSD1306_WHITE);
      g.setTextColor(SSD1306_BLACK);
      c.dpy.textCentered(54, STEPS[level].name, 1);
      g.setTextColor(SSD1306_WHITE);
    }
    c.dpy.flush();
  }
};

HexagonGame s_game;
}  // namespace

Game* gameHexagon() { return &s_game; }
