#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  БАШНЯ — ставь этаж на этаж (1 игрок)
// ============================================================
//  Плита ездит над башней то вдоль одной стороны, то вдоль другой.
//  Любая кнопка роняет её; что свесилось — отваливается. Точное
//  попадание не режет, а три подряд отращивают плиту обратно.
//
//  Лента повторяет главное: полная плита — ровно ширина матрицы. Она
//  проезжает по рукавам, и ронять надо, когда свет целиком в матрице.

namespace {

const float FULL = 26.0f;                 // сторона целой плиты
const float REACH = 36.0f;                // размах качания
const float PERFECT = 1.8f;               // допуск "идеально"
const int   FLOOR_H = 6;
const int   KEEP = 7;                     // сколько верхних этажей рисуем

const Note T_TOWER[] = { {262, 90}, {330, 90}, {392, 90}, {523, 90}, {659, 90}, {784, 220} };
const MusicTrack MUSIC = makeTrack(T_TOWER);

struct Slab { float u, v, w, d; };         // ближний к началу угол и размеры

class TowerGame : public Game {
public:
  const char* name() const override { return "БАШНЯ"; }
  const char* id() const override { return "tower2"; }
  const uint16_t* icon() const override { return ICON_TOWER; }
  const char* hint() const override { return "ЖМИ, КОГДА ПЛИТА НАД БАШНЕЙ"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 130, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "ПЛИТА ЕЗДИТ НАД",
      "БАШНЕЙ",
      "ЛЮБАЯ КНОПКА=УРОНИТЬ",
      "ЛИШНЕЕ ОТРЕЖЕТ",
      "3 ТОЧНЫХ ПОДРЯД -",
      "ПЛИТА РАСТЕТ",
      "ЖМИ, КОГДА СВЕТ",
      "ЦЕЛИКОМ В МАТРИЦЕ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    for (int i = 0; i < KEEP; i++) stack[i] = { 0, 0, FULL, FULL };
    floors = 0;
    combo = 0;
    cam = 0;
    fall.t = -1;
    perfectAt = 0;
    endAt = 0;
    launch();
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ЭТАЖЕЙ %d", floors);
      if (run.result(in, c, "БАШНЯ", line, theme())) { reset(); playMusic(c); }
      return;
    }
    if (endAt) {                                       // последняя плита улетает вниз
      if (c.now >= endAt) { run.finish(c); return; }
    } else {
      off += dir * speed() * c.dt;
      if (off > REACH)  { off = REACH;  dir = -1; }
      if (off < -REACH) { off = -REACH; dir = 1; }
      if (in.p1.pressed || in.p2.pressed) land(c);
    }
    cam += (0.0f - cam) * min(1.0f, c.dt * 9.0f);
    if (fall.t >= 0) { fall.t += c.dt; if (fall.t > 0.8f) fall.t = -1; }
    render(c);
    oled(c);
  }

private:
  struct Falling { Slab s; float t; float side; };

  SoloRun  run;
  Slab     stack[KEEP];                    // stack[0] — верхний этаж
  Slab     move;                           // что сейчас едет
  Falling  fall;
  bool     alongU = true;
  float    off = 0, dir = 1, cam = 0;
  int      floors = 0, combo = 0;
  uint32_t perfectAt = 0, endAt = 0;

  float speed() const { float s = 26.0f + floors * 0.55f; return s > 68 ? 68 : s; }

  void launch() {
    alongU = floors % 2 == 0;
    move = stack[0];
    dir = (floors / 2) % 2 ? -1.0f : 1.0f;
    off = -dir * REACH;
  }

  void land(Ctx& c) {
    Slab top = stack[0], cut = move;
    float size = alongU ? top.w : top.d;
    bool perfect = fabsf(off) <= PERFECT;
    if (perfect) {
      combo++;
      run.score += 2;
      perfectAt = c.now;
      c.out.tone((uint16_t)(523 * powf(2.0f, min(combo, 14) / 12.0f)), 130);
      c.out.buzz(30);
      c.fx.flash(rgb(120, 90, 30), 160);
      if (combo >= 3) {
        // награда: плита отрастает на обе стороны
        move.w = min(FULL, move.w + 2);
        move.d = min(FULL, move.d + 2);
      }
    } else {
      combo = 0;
      float left = size - fabsf(off);
      if (left <= 0.8f) {                               // мимо башни целиком
        shift(cut, off);
        fall = { cut, 0, off > 0 ? 1.0f : -1.0f };
        endAt = c.now + 650;
        c.out.slide(400, 60, 500);
        c.out.buzz(220);
        return;
      }
      Slab rest = move;
      cut = move;
      if (alongU) {
        rest.w = left;
        cut.w = size - left;
        if (off > 0) { rest.u += off; cut.u = rest.u + left; } else { cut.u += off; }
      } else {
        rest.d = left;
        cut.d = size - left;
        if (off > 0) { rest.v += off; cut.v = rest.v + left; } else { cut.v += off; }
      }
      move = rest;
      fall = { cut, 0, off > 0 ? 1.0f : -1.0f };
      c.out.tone(196, 60);
      c.out.buzz(55);
    }
    floors++;
    run.score++;
    for (int i = KEEP - 1; i > 0; i--) stack[i] = stack[i - 1];
    stack[0] = move;
    // башня остаётся посреди экрана, даже если этажи сползли
    float cu = stack[0].u + stack[0].w / 2 - FULL / 2, cv = stack[0].v + stack[0].d / 2 - FULL / 2;
    for (auto& s : stack) { s.u -= cu; s.v -= cv; }
    if (fall.t >= 0) { fall.s.u -= cu; fall.s.v -= cv; }
    cam = 1.0f;
    launch();
  }

  void shift(Slab& s, float by) const { if (alongU) s.u += by; else s.v += by; }

  // ---------------- лента ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    uint8_t hue = (uint8_t)(floors * 9 + 16);
    float size = alongU ? stack[0].w : stack[0].d;
    float half = size / FULL * 2.0f;                     // полуширина в столбцах
    // башня — тускло, ряды цвета последних этажей
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++) {
        float d = fabsf(x - 1.5f);
        float k = half - d + 0.5f;
        k = k < 0 ? 0 : k > 1 ? 1 : k;
        L.setXY(MATRIX_COL0 + x, y, colScale(colHsv((uint8_t)(hue - y * 9), 255, 255), (uint8_t)(3 + 26 * k)));
      }
    if (endAt) return;
    // плита — ярко, на всех двадцати столбцах
    float s = alongU ? 1.0f : -1.0f;                     // вторая ось едет с другой стороны
    float cx = 9.5f + s * off * (9.5f + 2.0f) / REACH;
    Color bright = colHsv((uint8_t)(hue + 9), 200, 255);
    for (int x = 0; x < LED_GRID_COLS; x++) {
      float k = half - fabsf(x - cx) + 0.5f;
      if (k <= 0) continue;
      if (k > 1) k = 1;
      for (int y = 0; y < 4; y++) L.addXY(x, y, colScale(bright, (uint8_t)(200 * k)));
    }
  }

  // ---------------- экран ----------------
  // Изометрический брусок по столбцам: верхняя грань, под ней боковая.
  void box(uint8_t* buf, const Slab& s, float z, int top, int left, int right) const {
    const float ox = 64.0f, oy = 26.0f;                  // куда ложится угол (0, 0)
    int x0 = (int)ceilf(s.u - (s.v + s.d)), x1 = (int)floorf(s.u + s.w - s.v);
    for (int X = x0; X <= x1; X++) {
      float lo = max(s.v, s.u - X), hi = min(s.v + s.d, s.u + s.w - X);
      if (hi < lo) continue;
      int sx = (int)ox + X;
      int yb = (int)floorf(oy + X * 0.5f + lo - z), yf = (int)floorf(oy + X * 0.5f + hi - z);
      bool isLeft = hi >= s.v + s.d - 0.01f;
      span(buf, sx, yb, yf, top);
      span(buf, sx, yf + 1, yf + FLOOR_H, isLeft ? left : right);
      // кромки: дальняя, ближняя и низ
      dot(buf, sx, yb);
      span(buf, sx, yf, yf, top >= 12 ? 0 : 16);
      dot(buf, sx, yf + FLOOR_H);
      if (X == x0 || X == x1 || fabsf(X - (s.u + s.w - s.v - s.d)) < 0.5f) span(buf, sx, yf + 1, yf + FLOOR_H, 16);
    }
  }
  static void span(uint8_t* buf, int x, int y0, int y1, int level) {
    if (y1 < Gfx::TOP) return;
    Gfx::vspan(buf, x, y0 < Gfx::TOP ? Gfx::TOP : y0, y1, level);
  }
  static void dot(uint8_t* buf, int x, int y) { if (y >= Gfx::TOP) Gfx::pixel(buf, x, y); }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    uint8_t* buf = g.getBuffer();
    c.dpy.clear();
    float lift = cam * FLOOR_H;                          // камера догоняет новый этаж
    if (fall.t >= 0 && fall.side < 0) drawFall(buf, lift);
    for (int i = KEEP - 1; i >= 0; i--) box(buf, stack[i], -(float)i * FLOOR_H + lift, ((floors - i) & 1) ? 13 : 9, 6, 2);
    if (!endAt) {
      Slab m = move;
      shift(m, off);
      box(buf, m, FLOOR_H + lift + 1, 16, 8, 3);
    }
    if (fall.t >= 0 && fall.side > 0) drawFall(buf, lift);
    // волна от точного попадания
    if (perfectAt && c.now - perfectAt < 420) {
      float k = 1.0f + (c.now - perfectAt) / 420.0f * 0.6f;
      const Slab& s = stack[0];
      float w = s.w * k, d = s.d * k, u = s.u + s.w / 2 - w / 2, vv = s.v + s.d / 2 - d / 2;
      auto P = [&](float a, float b, int& x, int& y) { x = 64 + (int)(a - b); y = 26 + (int)((a + b) * 0.5f - lift); };
      int x[4], y[4];
      P(u, vv, x[0], y[0]);
      P(u + w, vv, x[1], y[1]);
      P(u + w, vv + d, x[2], y[2]);
      P(u, vv + d, x[3], y[3]);
      for (int i = 0; i < 4; i++) g.drawLine(x[i], y[i], x[(i + 1) % 4], y[(i + 1) % 4], SSD1306_WHITE);
    }

    // ---- жёлтая полоса ----
    char t[48];
    g.fillRect(0, 0, 128, 16, SSD1306_BLACK);
    snprintf(t, sizeof t, "%d", floors);
    c.dpy.textCentered(1, t, 2);
    snprintf(t, sizeof t, "%d", run.score);
    c.dpy.text(0, 0, t, 1);
    c.dpy.text(0, 8, "ОЧКИ", 1);
    snprintf(t, sizeof t, "%d", run.best);
    c.dpy.text(OLED_WIDTH - Display::textWidth(t, 1), 0, t, 1);
    c.dpy.text(OLED_WIDTH - Display::textWidth("РЕКОРД", 1), 8, "РЕКОРД", 1);
    if (combo >= 2 && c.now - perfectAt < 900) {
      snprintf(t, sizeof t, "ТОЧНО X%d", combo);
      g.fillRect(0, 53, Display::textWidth(t, 1) + 2, 11, SSD1306_BLACK);     // плита проезжает и здесь
      c.dpy.text(0, 55, t, 1);
    }
    c.dpy.flush();
  }

  void drawFall(uint8_t* buf, float lift) const {
    Slab s = fall.s;
    float a = fall.side * fall.t * 16.0f;
    if (alongFall()) s.u += a; else s.v += a;
    box(buf, s, lift - fall.t * fall.t * 130.0f, 12, 6, 2);
  }
  // отрезок отлетает вдоль той оси, по которой ехала прошлая плита
  bool alongFall() const { return endAt ? alongU : !alongU; }
};

TowerGame s_game;
}  // namespace

Game* gameTower() { return &s_game; }
