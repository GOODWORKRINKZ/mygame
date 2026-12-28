#include "games.h"
#include "gfx.h"

// ============================================================
//  2048 — поле этой игры ровно 4x4, как наша матрица (1 игрок)
// ============================================================
//  СИНЯЯ: тап — сдвинуть всё влево, удержание — вверх.
//  ЗЕЛЁНАЯ: тап — вправо, удержание — вниз.
//  Одинаковые плитки складываются. На матрице у каждого числа свой
//  цвет, на экране — сами числа. Рукава показывают, сколько
//  свободных клеток осталось: оба погасли — ходов почти нет.

namespace {

const uint32_t HOLD_MS = 230;

const Note T_2048[] = { {392, 90}, {494, 90}, {587, 90}, {784, 180} };
const MusicTrack MUSIC = makeTrack(T_2048);

class G2048 : public Game {
public:
  const char* name() const override { return "2048"; }
  const char* id() const override { return "g2048"; }
  const uint16_t* icon() const override { return ICON_G2048; }
  const char* hint() const override { return "ТАП - ВБОК ДЕРЖИ - ВВЕРХ ИЛИ ВНИЗ"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 150, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ ТАП = ВЛЕВО",
      "ЗЕЛЕНАЯ ТАП = ВПРАВО",
      "СИНЯЯ ДЕРЖИ = ВВЕРХ",
      "ЗЕЛЕНАЯ ДЕРЖИ = ВНИЗ",
      "ОДИНАКОВЫЕ ПЛИТКИ",
      "СКЛАДЫВАЮТСЯ",
      "СОБЕРИ 2048!",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    memset(v, 0, sizeof v);
    memset(born, 0, sizeof born);
    usedHold[0] = usedHold[1] = false;
    won = false;
    lostAt = 0;
    drop();
    drop();
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ЛУЧШАЯ ПЛИТКА %d", 1 << top());
      if (run.result(in, c, "2048", line, theme())) reset();
      return;
    }
    if (lostAt) {
      if (c.now - lostAt > 1100) run.finish(c);
      render(c);
      oled(c);
      return;
    }
    const BtnState* b[2] = { &in.p1, &in.p2 };        // 0 зелёная, 1 синяя
    for (int p = 0; p < 2; p++) {
      if (b[p]->pressed) usedHold[p] = false;
      if (b[p]->held && b[p]->heldMs >= HOLD_MS && !usedHold[p]) {
        usedHold[p] = true;
        move(p == 0 ? 1 : 3, c);                       // вниз / вверх
      }
      if (b[p]->released && !usedHold[p]) move(p == 0 ? 0 : 2, c);   // вправо / влево
    }
    render(c);
    oled(c);
  }

private:
  SoloRun  run;
  uint8_t  v[4][4];                                    // степень двойки, 0 — пусто
  uint32_t born[4][4];                                 // когда плитка появилась/слилась
  bool     usedHold[2] = {false, false}, won = false;
  uint32_t lostAt = 0;

  int top() const { int t = 0; for (auto& r : v) for (uint8_t x : r) if (x > t) t = x; return t; }
  int empties() const { int n = 0; for (auto& r : v) for (uint8_t x : r) if (!x) n++; return n; }

  void drop() {
    int n = empties();
    if (!n) return;
    int k = (int)random(n);
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)
      if (!v[y][x] && k-- == 0) { v[y][x] = random(10) ? 1 : 2; born[y][x] = gameMillis(); return; }
  }

  bool canMove() const {
    if (empties()) return true;
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)
      if ((x < 3 && v[y][x] == v[y][x + 1]) || (y < 3 && v[y][x] == v[y + 1][x])) return true;
    return false;
  }

  // dir: 0 вправо, 1 вниз, 2 влево, 3 вверх
  void move(int dir, Ctx& c) {
    bool changed = false;
    int gained = 0, best = 0;
    for (int line = 0; line < 4; line++) {
      uint8_t* cell[4];
      uint32_t* when[4];
      for (int i = 0; i < 4; i++) {                    // cell[0] — у той стенки, куда сдвигаем
        int k = (dir == 0 || dir == 1) ? 3 - i : i;
        int y = (dir & 1) ? k : line, x = (dir & 1) ? line : k;
        cell[i] = &v[y][x];
        when[i] = &born[y][x];
      }
      uint8_t out_[4] = {0, 0, 0, 0};
      bool merged[4] = {false, false, false, false};
      int n = 0;
      for (int i = 0; i < 4; i++) {
        uint8_t a = *cell[i];
        if (!a) continue;
        if (n && out_[n - 1] == a && !merged[n - 1]) {
          out_[n - 1]++;
          merged[n - 1] = true;
          gained += 1 << out_[n - 1];
          if (out_[n - 1] > best) best = out_[n - 1];
        } else out_[n++] = a;
      }
      for (int i = 0; i < 4; i++) {
        if (*cell[i] != out_[i]) changed = true;
        *cell[i] = out_[i];
        if (merged[i]) *when[i] = c.now;
      }
    }
    if (!changed) { c.out.tone(160, 40); return; }     // туда нельзя
    run.score += gained;
    if (gained) {
      c.out.slide((uint16_t)(260 + best * 60), (uint16_t)(420 + best * 95), 90);
      c.out.buzz((uint16_t)(12 + best * 6));
      if (best >= 7) c.fx.flash(colScale(tileColor((uint8_t)best), 150), 180);
    } else c.out.tone(520, 12);
    if (best >= 11 && !won) { won = true; c.out.sfx(Sfx::Fanfare); c.fx.flash(rgb(255, 200, 0), 700); }
    drop();
    if (!canMove()) { lostAt = c.now; c.out.sfx(Sfx::Lose); }
  }

  static Color tileColor(uint8_t p) {
    static const uint8_t H[] = { 0, 0, 0, 34, 22, 10, 250, 225, 195, 170, 128, 96, 64, 40 };
    if (p == 0) return rgb(3, 3, 4);
    if (p == 1) return rgb(70, 70, 80);                // 2 — серая
    if (p == 2) return rgb(170, 160, 120);             // 4 — тёплая белая
    return colHsv(H[p > 13 ? 13 : p], 255, 255);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
      Color cc = tileColor(v[y][x]);
      if (v[y][x] && c.now - born[y][x] < 160) cc = colLerp(rgb(255, 255, 255), cc, (uint8_t)((c.now - born[y][x]) * 255 / 160));
      if (lostAt && ((c.now / 120) & 1)) cc = colScale(cc, 60);
      L.setXY(MATRIX_COL0 + x, y, cc);
    }
    int e = empties();
    for (int i = 0; i < 8; i++) {
      Color cc = colHsv((uint8_t)(e * 6), 255, 90);    // зелёный -> красный
      L.set(ARM_P1, i, i < e / 2 + (e & 1) ? cc : 0);
      L.set(ARM_P2, i, i < e / 2 ? cc : 0);
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(0, 1, s, 2);
    snprintf(s, sizeof s, "Р%d", run.best > run.score ? run.best : run.score);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 4, s, 1);
    // поле 4x4: клетка 26x12, справа и слева — подсказка управления
    const int X0 = 12, Y0 = 16;
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
      int sx = X0 + x * 26, sy = Y0 + y * 12;
      g.drawRect(sx, sy, 27, 13, SSD1306_WHITE);
      if (!v[y][x]) continue;
      bool pop = c.now - born[y][x] < 140;
      bool big = v[y][x] >= 7 || pop;                  // 128 и дальше — на светлом
      if (big) g.fillRect(sx + 2, sy + 2, 23, 9, SSD1306_WHITE);
      snprintf(s, sizeof s, "%d", 1 << v[y][x]);
      g.setTextColor(big ? SSD1306_BLACK : SSD1306_WHITE);
      c.dpy.text(sx + 14 - Display::textWidth(s, 1) / 2, sy + 3, s, 1);
      g.setTextColor(SSD1306_WHITE);
    }
    g.fillTriangle(1, 40, 7, 35, 7, 45, SSD1306_WHITE);
    g.fillTriangle(126, 40, 120, 35, 120, 45, SSD1306_WHITE);
    g.drawTriangle(1, 28, 7, 28, 4, 21, SSD1306_WHITE);
    g.drawTriangle(120, 53, 126, 53, 123, 60, SSD1306_WHITE);
    c.dpy.flush();
  }
};

G2048 s_game;
}  // namespace

Game* game2048() { return &s_game; }
