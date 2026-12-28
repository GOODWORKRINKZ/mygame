#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ГЕКСАГОН — проскочи в щель (1 игрок)
// ============================================================
//  Стены сходятся к центру, ты — стрелка на орбите вокруг него.
//  СИНЯЯ крутит влево, ЗЕЛЁНАЯ вправо, больше ничего не нужно.
//  Мир вертится, пульсирует в такт и раз в несколько секунд меняет
//  направление. Каждая ступень быстрее предыдущей. Первые полминуты —
//  разминка: щели шире, стены реже, маячок показывает, куда бежать.
//
//  Экран вдвое шире, чем выше, поэтому на тоннель смотрим под углом:
//  круг мира на экране — овал, и стена видна целиком, едва появилась.
//  Раньше щель сверху или снизу выезжала из-за края за 0,7 с до удара,
//  а перебежать напротив стоило 0,56 с: успеть было нельзя.
//
//  Кольцо матрицы показывает ближайшую стену в том же повороте, что и
//  экран: цвет — стена, темно — щель, белое — ты. Боковым зрением
//  этого хватает, чтобы понять, куда крутиться.

namespace {

const float CX = 64.0f, CY = 32.0f;          // сцена на весь экран
const float TILT = 1.9f;                      // во сколько раз мир растянут по ширине
const float R_ME = 9.0f, R_CORE = 4.5f, R_FAR = 34.0f;
const float TURN = 5.0f;                      // рад/с
const float SECT = 1.0471976f;                // 60 градусов
const float GRACE = 0.17f;                    // задел угол стены — соскользнул в щель
const int   MAX_WALLS = 10;
const float WARM_UP = 30.0f;                  // секунд разминки

struct Step { uint16_t at; const char* name; float v; float spin; };
const Step STEPS[] = {                        // at — десятые доли секунды
  {   0, "ТОЧКА",      10.5f, 0.25f },
  { 200, "ЛИНИЯ",      11.8f, 0.40f },
  { 400, "ТРЕУГОЛЬНИК", 13.2f, 0.65f },
  { 600, "КВАДРАТ",    15.0f, 0.90f },
  { 850, "ПЕНТАГОН",   17.0f, 1.15f },
  { 1100, "ГЕКСАГОН",  19.0f, 1.40f },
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
    if (fresh) { fresh = false; flipAt = c.now + 3500; bannerUntil = c.now + 1800; }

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
      if (w.r < R_CORE - TH) w.on = false;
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
        if (w.on && w.r < R_ME + 1.4f && w.r + TH > R_ME - 1.4f && (w.mask >> sector(to) & 1)) side = true;
      if (!side) me = to;
      if ((in.p1.pressed || in.p2.pressed)) c.out.tone(1200, 8);
    }

    // ---- лоб в лоб ----
    for (auto& w : walls) {
      if (!w.on || !(w.mask >> sector(me) & 1)) continue;
      if (w.r < R_ME + 1.1f && w.r + TH > R_ME) {
        if (slip(w)) { c.out.tone(330, 12); continue; }
        c.out.buzzPattern(2, 90, 50);
        run.finish(c);
        return;
      }
    }
    render(c);
    oled(c);
  }

private:
  static constexpr float TH = 3.2f;            // толщина стены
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

  // Щель совсем рядом — стрелка соскальзывает в неё, а не гибнет.
  bool slip(const Wall& w) {
    for (float d : { GRACE, -GRACE }) {
      if (w.mask >> sector(me + d) & 1) continue;
      float edge = sector(me + d) * SECT;                    // ближний край открытого сектора
      me = norm(d > 0 ? edge + 0.02f : edge + SECT - 0.02f);
      return true;
    }
    return false;
  }

  void push(uint8_t mask, float need) { if (qn < 12) { queue[qn] = mask; space[qn] = need; qn++; } }

  // Узоры. need — на сколько секторов в худшем случае придётся перебежать.
  void pattern() {
    qn = qi = 0;
    int g = (int)random(6), d = random(2) ? 1 : 5;
    auto gap = [](int s) { return (uint8_t)(0x3F & ~(1 << (s % 6))); };
    if (time < WARM_UP * 0.7f) {                             // щель в три сектора, потом в два
      bool half = time < WARM_UP * 0.35f;
      for (int i = 0; i < 2; i++) {
        int s = g + i * d * 2;
        push((uint8_t)(gap(s) & gap(s + 1) & (half ? gap(s + 2) : 0x3F)), i ? 2 : 3);
      }
      return;
    }
    int kind = (int)random(level < 2 ? 3 : level < 4 ? 5 : 6);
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
    untilNext = TH + v * (need * SECT / TURN + 0.32f + 0.55f * max(0.0f, 1.0f - time / WARM_UP));
  }

  // Маячок разминки: кружок в той щели, до которой ближе.
  void beacon(Adafruit_SSD1306& g, const Wall& w) const {
    float best = 9, at = 0;
    for (int s = 0; s < 6; s++) {
      if (w.mask >> s & 1) continue;
      float mid = (s + 0.5f) * SECT, d = fabsf(remainderf(mid - me, 6.2831853f));
      if (d < best) { best = d; at = mid; }
    }
    float r = w.r + TH / 2;
    g.fillCircle((int)(CX + cosf(at + rot) * r * TILT), (int)(CY + sinf(at + rot) * r), 2, SSD1306_WHITE);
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
        float k = min(1.0f, 1.0f - (near->r - R_ME) / (R_FAR - R_ME));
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
    float pulse = 1.0f + 0.05f * (1.0f - (c.now % 400) / 400.0f);
    float cs[6], sn[6];                                      // лучи секторов уже в пикселях экрана
    for (int i = 0; i < 6; i++) { cs[i] = cosf(i * SECT + rot) * TILT; sn[i] = sinf(i * SECT + rot); }

    // границы секторов пунктиром
    for (int i = 0; i < 6; i++)
      for (float r = R_CORE + 4 + (float)((c.now / 60) % 4); r < R_FAR; r += 4)
        g.drawPixel((int)(CX + cs[i] * r), (int)(CY + sn[i] * r), SSD1306_WHITE);

    const Wall* near = nullptr;
    for (auto& w : walls) {
      if (!w.on) continue;
      if (w.r > R_ME && (!near || w.r < near->r)) near = &w;
      float r0 = w.r * pulse, r1 = (w.r + TH) * pulse;
      if (r0 < R_CORE) r0 = R_CORE;
      if (r1 <= r0) continue;
      for (int s = 0; s < 6; s++) {
        if (!(w.mask >> s & 1)) continue;
        int n = (s + 1) % 6;
        Gfx::quad(g, CX + cs[s] * r0, CY + sn[s] * r0, CX + cs[n] * r0, CY + sn[n] * r0,
                  CX + cs[n] * r1, CY + sn[n] * r1, CX + cs[s] * r1, CY + sn[s] * r1, SSD1306_WHITE);
      }
    }
    if (near && time < WARM_UP && ((c.now / 140) & 1)) beacon(g, *near);

    // сердце мира
    float rc = R_CORE * pulse;
    for (int s = 0; s < 6; s++) {
      int n = (s + 1) % 6;
      g.fillTriangle((int)CX, (int)CY, (int)(CX + cs[s] * rc), (int)(CY + sn[s] * rc), (int)(CX + cs[n] * rc), (int)(CY + sn[n] * rc), SSD1306_BLACK);
      g.drawLine((int)(CX + cs[s] * rc), (int)(CY + sn[s] * rc), (int)(CX + cs[n] * rc), (int)(CY + sn[n] * rc), SSD1306_WHITE);
    }
    // стрелка игрока смотрит наружу и на любом боку одного размера
    float dx = cosf(me + rot) * TILT, dy = sinf(me + rot);
    float px = CX + dx * R_ME * pulse, py = CY + dy * R_ME * pulse, len = sqrtf(dx * dx + dy * dy);
    dx /= len;
    dy /= len;
    g.fillCircle((int)lroundf(px), (int)lroundf(py), 4, SSD1306_BLACK);
    g.fillTriangle((int)lroundf(px + dx * 4), (int)lroundf(py + dy * 4), (int)lroundf(px - dx * 2 - dy * 3), (int)lroundf(py - dy * 2 + dx * 3),
                   (int)lroundf(px - dx * 2 + dy * 3), (int)lroundf(py - dy * 2 - dx * 3), SSD1306_WHITE);

    char t[8];
    snprintf(t, sizeof t, "%d", run.score);
    int w = Display::textWidth(t, 1);
    g.fillRect(0, 0, w + 3, 9, SSD1306_BLACK);
    c.dpy.text(1, 0, t, 1);
    // справа — рекорд, а в начале ступени её имя: щели внизу оно не заслоняет
    snprintf(t, sizeof t, "%d", run.best);
    const char* right = c.now < bannerUntil ? STEPS[level].name : run.best ? t : "";
    if (right[0]) {
      w = Display::textWidth(right, 1);
      g.fillRect(OLED_WIDTH - w - 2, 0, w + 2, 9, SSD1306_BLACK);
      c.dpy.text(OLED_WIDTH - w, 0, right, 1);
    }
    c.dpy.flush();
  }
};

HexagonGame s_game;
}  // namespace

Game* gameHexagon() { return &s_game; }
