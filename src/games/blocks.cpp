#include "games.h"
#include "gfx.h"

// ============================================================
//  БЛОКИ — складывай ряды (1 игрок)
// ============================================================
//  СИНЯЯ — влево, ЗЕЛЁНАЯ — вправо (держи — едет сама), обе щёлкнуть —
//  повернуть, обе подержать — уронить. Сдвиг срабатывает мгновенно;
//  если через мгновение догнала вторая кнопка, он отменяется. Поворот
//  ждёт отпускания, иначе сброс ронял бы фигуру уже повёрнутой.
//  Можно держать одну и щёлкать второй: каждый щелчок — поворот.
//  Следующая фигура горит на матрице своим цветом.

namespace {

const int W = 10, H = 16, CELL = 4;
const int X0 = (OLED_WIDTH - W * CELL) / 2;
const uint32_t CHORD_MS = 90, DROP_HOLD = 260, DAS = 210, ARR = 55;

// 7 фигур x 4 поворота, биты 4x4 построчно (старший — левый верхний)
const uint16_t SHAPES[7][4] = {
  { 0x0F00, 0x2222, 0x00F0, 0x4444 },     // I
  { 0x6600, 0x6600, 0x6600, 0x6600 },     // O
  { 0x4E00, 0x4640, 0x0E40, 0x4C40 },     // T
  { 0x6C00, 0x4620, 0x06C0, 0x8C40 },     // S
  { 0xC600, 0x2640, 0x0C60, 0x4C80 },     // Z
  { 0x8E00, 0x6440, 0x0E20, 0x44C0 },     // J
  { 0x2E00, 0x4460, 0x0E80, 0xC440 },     // L
};

// "Коробейники" — народная мелодия
const Note T_BLOCKS[] = {
  {659, 300}, {494, 150}, {523, 150}, {587, 300}, {523, 150}, {494, 150},
  {440, 300}, {440, 150}, {523, 150}, {659, 300}, {587, 150}, {523, 150},
  {494, 450}, {523, 150}, {587, 300}, {659, 300}, {523, 300}, {440, 300}, {440, 300}, {0, 300},
  {587, 450}, {698, 150}, {880, 300}, {784, 150}, {698, 150},
  {659, 450}, {523, 150}, {659, 300}, {587, 150}, {523, 150},
  {494, 300}, {494, 150}, {523, 150}, {587, 300}, {659, 300}, {523, 300}, {440, 300}, {440, 300}, {0, 300},
};
const MusicTrack MUSIC = makeTrack(T_BLOCKS);

Color pieceColor(int k) {
  static const uint8_t HUE[7] = { 128, 40, 205, 85, 0, 165, 20 };
  return colHsv(HUE[k % 7], 255, 255);
}

class BlocksGame : public Game {
public:
  const char* name() const override { return "БЛОКИ"; }
  const char* id() const override { return "blocks"; }
  const uint16_t* icon() const override { return ICON_BLOCKS; }
  const char* hint() const override { return "ОБЕ СРАЗУ - ПОВОРОТ, ДЕРЖИ - СБРОС"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(120, 80, 255); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ = ВЛЕВО",
      "ЗЕЛЕНАЯ = ВПРАВО",
      "ОБЕ = ПОВОРОТ",
      "ОБЕ ДЕРЖИ = СБРОС",
      "ПОЛНЫЙ РЯД ИСЧЕЗАЕТ",
      "4 РЯДА РАЗОМ = 800",
      "МАТРИЦА = СЛЕДУЮЩАЯ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    memset(row, 0, sizeof row);
    lines = 0;
    level = 1;
    bagN = 0;
    nextK = draw();
    clearMask = 0;
    chord = turn = false;
    spawn();
    fallAt = gameMillis() + 900;
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "РЯДОВ %d  УРОВЕНЬ %d", lines, level);
      if (run.result(in, c, "БЛОКИ", line, theme())) { reset(); playMusic(c); }
      return;
    }
    if (clearMask) {                                   // ряды мигают и исчезают
      if (c.now >= clearUntil) collapse(c);
      render(c);
      oled(c);
      return;
    }

    // ---- ввод ----
    bool a = in.p1.held, b = in.p2.held;
    if (in.p1.pressed || in.p2.pressed) {
      bool sameFrame = in.p1.pressed && in.p2.pressed;
      if (sameFrame || (in.p1.pressed ? b : a)) {      // обе: щелчок — поворот, удержание — сброс
        if (!sameFrame && !chord && c.now - lastPress <= CHORD_MS && fits(px - lastDx, py, rot)) px -= lastDx;
        lastDx = 0;
        chord = turn = true;
        chordAt = c.now;
      } else {
        lastDx = in.p1.pressed ? 1 : -1;
        if (!shift(lastDx, c)) lastDx = 0;
        lastPress = c.now;
        repeatAt = c.now + DAS;
        chord = turn = false;
      }
    }
    if (turn && !(a && b)) {                           // отпустили быстро — поворот
      turn = false;
      rotate(c);
    } else if (turn && c.now - chordAt >= DROP_HOLD) { // держат — вниз, как есть
      turn = false;
      int n = 0;
      while (fits(px, py + 1, rot)) { py++; n++; }
      run.score += n;
      c.out.slide(500, 90, 80);
      c.out.buzz(40);
      lock(c);
      if (run.over) return;
    }
    if (!a && !b) chord = false;
    if (!chord && a != b && c.now >= repeatAt) { shift(a ? 1 : -1, c); repeatAt = c.now + ARR; }

    // ---- падение ----
    if (c.now >= fallAt) {
      int ms = 720 - (level - 1) * 62;
      if (ms < 90) ms = 90;
      fallAt = c.now + (uint32_t)ms;
      if (fits(px, py + 1, rot)) py++;
      else lock(c);
      if (run.over) return;
    }
    render(c);
    oled(c);
  }

private:
  SoloRun  run;
  uint16_t row[H];                                     // бит 0 — левый столбец
  uint8_t  bag[7];
  int      bagN = 0, kind = 0, nextK = 0, rot = 0, px = 0, py = 0;
  int      lines = 0, level = 1, lastDx = 0;
  bool     chord = false, turn = false;
  uint32_t fallAt = 0, lastPress = 0, chordAt = 0, repeatAt = 0, clearMask = 0, clearUntil = 0;

  int draw() {                                         // мешок из семи: без длинных засух
    if (!bagN) {
      for (int i = 0; i < 7; i++) bag[i] = (uint8_t)i;
      for (int i = 6; i > 0; i--) { int j = (int)random(i + 1); uint8_t t = bag[i]; bag[i] = bag[j]; bag[j] = t; }
      bagN = 7;
    }
    return bag[--bagN];
  }
  void spawn() { kind = nextK; nextK = draw(); rot = 0; px = 3; py = kind == 0 ? -1 : 0; lastDx = 0; }

  bool fits(int x, int y, int r) const {
    uint16_t s = SHAPES[kind][r];
    for (int i = 0; i < 16; i++) {
      if (!(s & (0x8000 >> i))) continue;
      int cx = x + i % 4, cy = y + i / 4;
      if (cx < 0 || cx >= W || cy >= H) return false;
      if (cy >= 0 && (row[cy] >> cx & 1)) return false;
    }
    return true;
  }
  bool shift(int dx, Ctx& c) {
    if (!fits(px + dx, py, rot)) return false;
    px += dx;
    c.out.tone(900, 8);
    return true;
  }
  void rotate(Ctx& c) {
    int r = (rot + 1) & 3;
    static const int KICK[5] = { 0, -1, 1, -2, 2 };
    for (int k : KICK)
      for (int up = 0; up < 2; up++)
        if (fits(px + k, py - up, r)) { px += k; py -= up; rot = r; c.out.tone(1300, 12); return; }
    c.out.tone(200, 20);
  }

  void lock(Ctx& c) {
    uint16_t s = SHAPES[kind][rot];
    bool out_ = false;
    for (int i = 0; i < 16; i++) {
      if (!(s & (0x8000 >> i))) continue;
      int cx = px + i % 4, cy = py + i / 4;
      if (cy < 0) out_ = true;
      else row[cy] |= (uint16_t)(1 << cx);
    }
    c.out.tone(170, 25);
    c.out.buzz(14);
    clearMask = 0;
    int n = 0;
    for (int y = 0; y < H; y++) if (row[y] == (1 << W) - 1) { clearMask |= 1UL << y; n++; }
    if (n) {
      static const int PTS[5] = { 0, 100, 300, 500, 800 };
      run.score += PTS[n] * level;
      lines += n;
      clearUntil = c.now + 260;
      c.out.sfx(n >= 4 ? Sfx::Fanfare : Sfx::Pickup);
      c.fx.flash(n >= 4 ? rgb(255, 255, 255) : colScale(pieceColor(kind), 140), n >= 4 ? 420 : 180);
      c.out.buzz((uint16_t)(40 * n));
      return;
    }
    if (out_) { run.finish(c); return; }
    advance(c);
  }
  void collapse(Ctx& c) {
    int w = H - 1;
    for (int y = H - 1; y >= 0; y--) if (!(clearMask >> y & 1)) row[w--] = row[y];
    while (w >= 0) row[w--] = 0;
    clearMask = 0;
    int lv = 1 + lines / 8;
    if (lv != level) { level = lv; c.out.sfx(Sfx::LevelUp); c.out.musicTempo(1.0f + (level - 1) * 0.06f); }
    advance(c);
  }
  void advance(Ctx& c) {
    spawn();
    fallAt = c.now + 400;
    if (!fits(px, py, rot)) run.finish(c);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    // следующая фигура по центру матрицы
    uint16_t s = SHAPES[nextK][0];
    int dy = nextK == 0 ? 0 : 1;
    for (int i = 0; i < 16; i++)
      if (s & (0x8000 >> i)) L.setXY(MATRIX_COL0 + i % 4, i / 4 + dy, pieceColor(nextK));
    // рукава — высота горы: чем выше, тем краснее
    int top = H;
    for (int y = 0; y < H; y++) if (row[y]) { top = y; break; }
    float k = (float)(H - top) / H * 8;
    for (int i = 0; i < 8; i++) {
      Color cc = i < k ? colHsv((uint8_t)(90 - i * 12), 255, 110) : rgb(2, 2, 4);
      if (k > 6 && ((c.now / 150) & 1) && i < k) cc = rgb(200, 0, 0);
      L.set(ARM_P1, i, cc);
      L.set(ARM_P2, i, cc);
    }
    if (clearMask && ((c.now / 50) & 1)) { L.fill(ARM_P1, rgb(120, 120, 120)); L.fill(ARM_P2, rgb(120, 120, 120)); }
  }

  void cell(Adafruit_SSD1306& g, int x, int y, bool ghost) {
    if (y < 0) return;
    int sx = X0 + x * CELL, sy = y * CELL;
    if (ghost) g.drawPixel(sx + 1, sy + 1, SSD1306_WHITE);
    else g.fillRect(sx, sy, CELL - 1, CELL - 1, SSD1306_WHITE);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    g.drawFastVLine(X0 - 2, 0, 64, SSD1306_WHITE);
    g.drawFastVLine(X0 + W * CELL, 0, 64, SSD1306_WHITE);
    for (int y = 0; y < H; y++) {
      if (clearMask >> y & 1) { if ((c.now / 45) & 1) g.fillRect(X0, y * CELL, W * CELL - 1, CELL - 1, SSD1306_WHITE); continue; }
      for (int x = 0; x < W; x++) if (row[y] >> x & 1) cell(g, x, y, false);
    }
    if (!clearMask) {
      int gy = py;
      while (fits(px, gy + 1, rot)) gy++;
      uint16_t s = SHAPES[kind][rot];
      for (int i = 0; i < 16; i++) if (s & (0x8000 >> i)) { cell(g, px + i % 4, gy + i / 4, true); cell(g, px + i % 4, py + i / 4, false); }
    }
    char s[48];
    c.dpy.text(0, 1, "СЧЕТ", 1);
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(0, 17, s, 1);
    c.dpy.text(0, 30, "РЕКОРД", 1);
    snprintf(s, sizeof s, "%d", run.best);
    c.dpy.text(0, 39, s, 1);
    snprintf(s, sizeof s, "УР %d", level);
    c.dpy.text(90, 1, s, 1);
    c.dpy.text(90, 17, "РЯДЫ", 1);
    snprintf(s, sizeof s, "%d", lines);
    c.dpy.text(90, 26, s, 1);
    uint16_t n = SHAPES[nextK][0];
    for (int i = 0; i < 16; i++) if (n & (0x8000 >> i)) g.fillRect(92 + i % 4 * 6, 42 + i / 4 * 6, 5, 5, SSD1306_WHITE);
    c.dpy.flush();
  }
};

BlocksGame s_game;
}  // namespace

Game* gameBlocks() { return &s_game; }
