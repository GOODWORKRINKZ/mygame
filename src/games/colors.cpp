#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ЦВЕТА — три в ряд прямо на матрице (1 игрок)
// ============================================================
//  Сверху падает цветной блок. СИНЯЯ двигает его влево, ЗЕЛЁНАЯ —
//  вправо, обе сразу роняют. Три одного цвета подряд, по горизонтали
//  или столбиком, исчезают; верхние проседают, и если сложилась новая
//  линия — это цепочка с множителем. Белый блок — джокер: подходит к
//  любому цвету.
//
//  Экран показывает то же поле значками, чтобы играть мог и тот, кто
//  плохо различает цвета.

namespace {

const int N = MATRIX_SIZE;
const int JOKER = 5;
const uint32_t CLEAR_MS = 380, CHORD_MS = 110;

const Note T_COLORS[] = {
  {659, 150}, {494, 150}, {523, 150}, {587, 150}, {523, 150}, {494, 150}, {440, 300},
  {440, 150}, {523, 150}, {659, 300}, {587, 150}, {523, 150}, {494, 300},
};
const MusicTrack MUSIC = makeTrack(T_COLORS);
const Note S_LAND[]  = { {330, 18} };
const Note S_MATCH[] = { {1047, 40}, {1319, 40}, {1568, 70} };
const Note S_CHAIN[] = { {1047, 40}, {1319, 40}, {1568, 40}, {2093, 120} };
const Note S_MOVE[]  = { {1200, 10} };
const SfxOverride BANK_ITEMS[] = {
  SFX_MEL(Tick, S_LAND), SFX_MEL(Pickup, S_MATCH), SFX_MEL(LevelUp, S_CHAIN), SFX_MEL(Click, S_MOVE),
};
const SfxBank BANK = makeBank(BANK_ITEMS);

Color blockColor(int k) {
  switch (k) {
    case 1:  return rgb(255, 20, 20);
    case 2:  return rgb(255, 190, 0);
    case 3:  return rgb(0, 190, 255);
    case 4:  return rgb(200, 0, 255);
    case JOKER: return rgb(255, 255, 255);
    default: return 0;
  }
}

class ColorsGame : public Game {
public:
  const char* name() const override { return "ЦВЕТА"; }
  const char* id() const override { return "colors"; }
  const uint16_t* icon() const override { return ICON_COLORS; }
  const char* hint() const override { return "СОБЕРИ ТРИ ОДНОГО ЦВЕТА В РЯД"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 0, 200); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ = ВЛЕВО",
      "ЗЕЛЕНАЯ = ВПРАВО",
      "ОБЕ = УРОНИТЬ",
      "ТРИ В РЯД ИСЧЕЗАЮТ",
      "ЦЕПОЧКА = МНОЖИТЕЛЬ",
      "БЕЛЫЙ = ЛЮБОЙ ЦВЕТ",
      "СИНИЙ РУКАВ =",
      "СЛЕДУЮЩИЙ БЛОК",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    memset(grid, 0, sizeof grid);
    chain = bestChain = blocks = 0;
    marks = 0;
    popAt = 0;
    next = (uint8_t)random(1, 4);
    ph = Ph::Fall;
    spawn();
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ЛУЧШАЯ ЦЕПЬ X%d", max(1, bestChain));
      if (run.result(in, c, "ЦВЕТА", line, theme())) { reset(); playMusic(c); }
      return;
    }
    if (ph == Ph::Clear) {
      if (c.now >= clearUntil) { collapse(); resolve(c); if (run.over) return; }
    } else {
      if (!drop && (in.p1.pressed || in.p2.pressed)) {
        bool both = (in.p1.pressed && in.p2.pressed) || (in.p1.pressed ? in.p2.held : in.p1.held);
        if (both) {                                          // пальцы не попадают в один кадр:
          if (c.now - shiftAt <= CHORD_MS) fcol -= lastDx;   // шаг от первой кнопки отменяем
          drop = true;
        } else shift(in.p1.pressed ? 1 : -1, c);
      }
      fy += (drop ? 22.0f : speed()) * c.dt;
      int rest = restRow(fcol);
      if (rest < 0 || fy >= rest) { land(c); if (run.over) return; }
    }
    render(c);
    oled(c);
  }

private:
  enum class Ph : uint8_t { Fall, Clear };
  SoloRun  run;
  uint8_t  grid[N][N];                                       // [ряд][столбец], 0 — пусто
  Ph       ph = Ph::Fall;
  int      fcol = 0, lastDx = 0, chain = 0, bestChain = 0, blocks = 0, popPts = 0;
  float    fy = 0;
  uint8_t  kind = 1, next = 1;
  bool     drop = false;
  uint16_t marks = 0;
  uint32_t clearUntil = 0, popAt = 0, shiftAt = 0;

  float speed() const { return min(3.4f, 1.5f + blocks * 0.018f); }

  int restRow(int col) const {
    for (int r = N - 1; r >= 0; r--) if (!grid[r][col]) return r;
    return -1;
  }

  bool spawn() {
    int open[N], n = 0;
    for (int x = 0; x < N; x++) if (!grid[0][x]) open[n++] = x;
    if (!n) return false;
    fcol = open[random(n)];
    fy = -0.9f;
    kind = next;
    drop = false;
    lastDx = 0;
    blocks++;
    next = random(100) < 6 ? (uint8_t)JOKER : (uint8_t)random(1, blocks > 28 ? 5 : 4);
    ph = Ph::Fall;
    return true;
  }

  void shift(int dx, Ctx& c) {
    lastDx = 0;
    shiftAt = c.now;
    int x = fcol + dx, r = constrain((int)floorf(fy + 1.0f), 0, N - 1);
    if (x < 0 || x >= N || grid[r][x] || (r > 0 && grid[r - 1][x])) return;
    fcol = x;
    lastDx = dx;
    c.out.sfx(Sfx::Click);
  }

  // Линии из трёх и больше; джокер подходит к любому цвету.
  int findMatches() {
    marks = 0;
    const int dx[2] = { 1, 0 }, dy[2] = { 0, 1 };
    for (int d = 0; d < 2; d++)
      for (int r = 0; r < N; r++)
        for (int x = 0; x < N; x++) {
          int color = 0, len = 0;
          uint16_t line = 0;
          for (int i = 0; r + dy[d] * i < N && x + dx[d] * i < N; i++) {
            int k = grid[r + dy[d] * i][x + dx[d] * i];
            if (!k || (k != JOKER && color && k != color)) break;
            if (k != JOKER) color = k;
            line |= (uint16_t)(1u << ((r + dy[d] * i) * N + x + dx[d] * i));
            len++;
          }
          if (len >= 3) marks |= line;
        }
    int n = 0;
    for (int i = 0; i < N * N; i++) if (marks >> i & 1) n++;
    return n;
  }

  void collapse() {
    for (int x = 0; x < N; x++) {
      int w = N - 1;
      for (int r = N - 1; r >= 0; r--)
        if (grid[r][x] && !(marks >> (r * N + x) & 1)) grid[w--][x] = grid[r][x];
      while (w >= 0) grid[w--][x] = 0;
    }
    marks = 0;
  }

  void land(Ctx& c) {
    grid[max(0, restRow(fcol))][fcol] = kind;
    c.out.sfx(Sfx::Tick);
    c.out.buzz(drop ? 30 : 12);
    chain = 0;
    resolve(c);
  }

  void resolve(Ctx& c) {
    int n = findMatches();
    if (n) {
      chain++;
      if (chain > bestChain) bestChain = chain;
      popPts = (n >= 5 ? 10 : n == 4 ? 6 : 3) * chain;
      run.score += popPts;
      popAt = c.now;
      ph = Ph::Clear;
      clearUntil = c.now + CLEAR_MS;
      c.out.sfx(chain > 1 ? Sfx::LevelUp : Sfx::Pickup);
      c.out.buzz(chain > 1 ? 60 : 25);
      if (chain > 1) c.fx.flash(rgb(120, 60, 120), 200);
      return;
    }
    if (!spawn()) run.finish(c);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int r = 0; r < N; r++)
      for (int x = 0; x < N; x++) {
        int k = grid[r][x];
        Color cc = k ? colScale(blockColor(k), 180) : rgb(3, 3, 5);
        if (k && (marks >> (r * N + x) & 1)) cc = ((c.now / 60) & 1) ? rgb(255, 255, 255) : colScale(blockColor(k), 90);
        L.setXY(MATRIX_COL0 + x, r, cc);
      }
    if (ph == Ph::Fall) L.addAAXY((float)MATRIX_COL0 + fcol, fy, blockColor(kind));
    for (int i = 0; i < 8; i++) L.set(ARM_P2, i, i < 4 ? colScale(blockColor(next), 150) : 0);
    float lit = run.best > 0 ? min(1.0f, (float)run.score / run.best) * 8 : 0;
    for (int i = 0; i < 8; i++) L.set(ARM_P1, i, i < lit ? rgb(120, 120, 130) : rgb(4, 4, 5));
  }

  // Значок цвета в клетке 11x11: квадрат, круг, ромб, треугольник, звезда.
  static void glyph(Adafruit_SSD1306& g, int x, int y, int k) {
    switch (k) {
      case 1: g.fillRect(x + 2, y + 2, 7, 7, SSD1306_WHITE); break;
      case 2: g.drawCircle(x + 5, y + 5, 4, SSD1306_WHITE); g.drawCircle(x + 5, y + 5, 3, SSD1306_WHITE); break;
      case 3: g.fillTriangle(x + 1, y + 5, x + 9, y + 5, x + 5, y + 1, SSD1306_WHITE); g.fillTriangle(x + 1, y + 5, x + 9, y + 5, x + 5, y + 9, SSD1306_WHITE); break;
      case 4: g.drawTriangle(x + 1, y + 9, x + 9, y + 9, x + 5, y + 1, SSD1306_WHITE); g.drawPixel(x + 5, y + 6, SSD1306_WHITE); break;
      case JOKER: g.drawLine(x + 2, y + 2, x + 8, y + 8, SSD1306_WHITE); g.drawLine(x + 8, y + 2, x + 2, y + 8, SSD1306_WHITE);
                  g.drawFastHLine(x + 1, y + 5, 9, SSD1306_WHITE); g.drawFastVLine(x + 5, y + 1, 9, SSD1306_WHITE); break;
      default: break;
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(0, 1, s, 2);
    snprintf(s, sizeof s, "РЕКОРД %d", run.best);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 4, s, 1);

    const int X0 = 41, Y0 = 17, P = 11;
    g.drawRect(X0 - 2, Y0 - 1, P * N + 4, P * N + 3, SSD1306_WHITE);
    for (int r = 0; r < N; r++)
      for (int x = 0; x < N; x++) {
        int k = grid[r][x];
        if (!k) { g.drawPixel(X0 + x * P + 5, Y0 + r * P + 5, SSD1306_WHITE); continue; }
        if ((marks >> (r * N + x) & 1) && ((c.now / 60) & 1)) g.fillRect(X0 + x * P, Y0 + r * P, P, P, SSD1306_WHITE);
        else glyph(g, X0 + x * P, Y0 + r * P, k);
      }
    if (ph == Ph::Fall && fy > -0.6f) {
      int y = Y0 + (int)(fy * P);
      g.fillRect(X0 + fcol * P, y, P, P, SSD1306_BLACK);
      glyph(g, X0 + fcol * P, y, kind);
    }
    c.dpy.text(0, 22, "ДАЛЬШЕ", 1);
    g.drawRect(12, 33, 15, 15, SSD1306_WHITE);
    glyph(g, 14, 35, next);
    if (popAt && c.now - popAt < 900) {
      snprintf(s, sizeof s, "+%d", popPts);
      c.dpy.text(94, 26, s, 2);
      if (chain > 1) { snprintf(s, sizeof s, "ЦЕПЬ%d", chain); c.dpy.text(92, 46, s, 1); }
    }
    c.dpy.flush();
  }
};

ColorsGame s_game;
}  // namespace

Game* gameColors() { return &s_game; }
