#include "gfx.h"
#include <math.h>

namespace Gfx {

void sprite16(Adafruit_GFX& g, const uint16_t* rows, int x, int y, int scale, uint16_t col) {
  for (int r = 0; r < 16; r++) {
    uint16_t bits = rows[r];
    for (int c = 0; bits; c++, bits = (uint16_t)(bits << 1)) {
      if (!(bits & 0x8000)) continue;
      int run = 1;
      while (c + run < 16 && (bits & (0x8000 >> run))) run++;
      g.fillRect(x + c * scale, y + r * scale, run * scale, scale, col);
      bits = (uint16_t)(bits << (run - 1));
      c += run - 1;
    }
  }
}

// Пороги упорядоченного растра Байера 4x4.
static const uint8_t BAYER[4][4] = {
  { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 },
};

static uint8_t columnMask(int x, int level) {
  uint8_t m = 0;
  for (int y = 0; y < 4; y++)
    if (level > BAYER[y][x & 3]) m |= (uint8_t)(1 << y);
  return (uint8_t)(m | (m << 4));
}

void vspan(uint8_t* buf, int x, int y0, int y1, int level) {
  if (x < 0 || x >= OLED_WIDTH) return;
  if (y0 < 0) y0 = 0;
  if (y1 > OLED_HEIGHT - 1) y1 = OLED_HEIGHT - 1;
  if (y0 > y1) return;
  uint8_t pat = columnMask(x, level);
  for (int p = y0 / 8; p <= y1 / 8; p++) {
    uint8_t m = 0xFF;
    if (p == y0 / 8) m &= (uint8_t)(0xFF << (y0 & 7));
    if (p == y1 / 8) m &= (uint8_t)(0xFF >> (7 - (y1 & 7)));
    uint8_t& b = buf[p * OLED_WIDTH + x];
    b = (uint8_t)((b & ~m) | (pat & m));
  }
}

void hspan(uint8_t* buf, int y, int x0, int x1, int level) {
  if (y < 0 || y >= OLED_HEIGHT) return;
  if (x0 < 0) x0 = 0;
  if (x1 > OLED_WIDTH - 1) x1 = OLED_WIDTH - 1;
  uint8_t* row = buf + (y / 8) * OLED_WIDTH;
  const uint8_t bit = (uint8_t)(1 << (y & 7));
  const uint8_t* cell = BAYER[y & 3];
  for (int x = x0; x <= x1; x++) row[x] = level > cell[x & 3] ? (uint8_t)(row[x] | bit) : (uint8_t)(row[x] & ~bit);
}

void pixel(uint8_t* buf, int x, int y) {
  if (x < 0 || x >= OLED_WIDTH || y < 0 || y >= OLED_HEIGHT) return;
  buf[(y / 8) * OLED_WIDTH + x] |= (uint8_t)(1 << (y & 7));
}

void rectDither(uint8_t* buf, int x, int y, int w, int h, int level) {
  for (int i = 0; i < w; i++) vspan(buf, x + i, y, y + h - 1, level);
}

void quad(Adafruit_GFX& g, float x0, float y0, float x1, float y1,
          float x2, float y2, float x3, float y3, uint16_t col) {
  g.fillTriangle((int)lroundf(x0), (int)lroundf(y0), (int)lroundf(x1), (int)lroundf(y1),
                 (int)lroundf(x2), (int)lroundf(y2), col);
  g.fillTriangle((int)lroundf(x0), (int)lroundf(y0), (int)lroundf(x2), (int)lroundf(y2),
                 (int)lroundf(x3), (int)lroundf(y3), col);
}

void arenaBar(Display& d, int winsBlue, int winsGreen, int target, const char* mid) {
  Adafruit_SSD1306& g = d.gfx();
  for (int i = 0; i < target; i++) {
    int xl = 4 + i * 8, xr = OLED_WIDTH - 5 - i * 8;
    if (i < winsBlue)  g.fillCircle(xl, 5, 3, SSD1306_WHITE); else g.drawCircle(xl, 5, 3, SSD1306_WHITE);
    if (i < winsGreen) g.fillCircle(xr, 5, 3, SSD1306_WHITE); else g.drawCircle(xr, 5, 3, SSD1306_WHITE);
  }
  if (mid && mid[0]) d.textCentered(2, mid, 1);
}

void minimap(LedStrip& L, float x, float y, float w, float h, Color c) {
  float cx = x / w * MATRIX_SIZE - 0.5f, cy = y / h * MATRIX_SIZE - 0.5f;
  if (cx < 0) cx = 0;
  if (cx > MATRIX_SIZE - 1) cx = MATRIX_SIZE - 1;
  if (cy < 0) cy = 0;
  if (cy > MATRIX_SIZE - 1) cy = MATRIX_SIZE - 1;
  L.addAAXY(MATRIX_COL0 + cx, cy, c);
}

// Угол каждой клетки кольца на картинке матрицы.
static const float* ringAngles() {
  static float angle[12];
  static bool ready = false;
  if (!ready) {
    ready = true;
    for (int i = 0; i < RING.len; i++)
      for (int y = 0; y < MATRIX_SIZE; y++)
        for (int x = 0; x < MATRIX_SIZE; x++)
          if (LED_GRID[y][MATRIX_COL0 + x] == RING.idx[i]) angle[i] = atan2f(y - 1.5f, x - 1.5f);
  }
  return angle;
}

int ringAt(float a) {
  const float* angle = ringAngles();
  int best = 0;
  float bestD = 9;
  for (int i = 0; i < RING.len; i++) {
    float d = fabsf(remainderf(angle[i] - a, 6.2831853f));
    if (d < bestD) { bestD = d; best = i; }
  }
  return best;
}

void heart(Adafruit_GFX& g, int x, int y, bool full) {
  if (!full) { g.drawPixel(x + 4, y + 3, SSD1306_WHITE); return; }
  g.fillCircle(x + 2, y + 2, 2, SSD1306_WHITE);
  g.fillCircle(x + 6, y + 2, 2, SSD1306_WHITE);
  g.fillTriangle(x, y + 3, x + 8, y + 3, x + 4, y + 7, SSD1306_WHITE);
}

// ------------------------------------------------------------
//  Человечек
// ------------------------------------------------------------
void man(Adafruit_GFX& g, float x, float y, int face, const Pose& p, bool hat) {
  const float K = 0.01745329f;
  auto line = [&](float x0, float y0, float x1, float y1) {
    g.drawLine((int)lroundf(x0), (int)lroundf(y0), (int)lroundf(x1), (int)lroundf(y1), SSD1306_WHITE);
    g.drawLine((int)lroundf(x0) + 1, (int)lroundf(y0), (int)lroundf(x1) + 1, (int)lroundf(y1), SSD1306_WHITE);
  };
  auto limb = [&](float x0, float y0, int deg, float len) {
    line(x0, y0, x0 + sinf(deg * K) * len * face, y0 + cosf(deg * K) * len);
  };
  const float LEG = 8.5f, BODY = 8.0f, ARM = 8.0f;
  float hip = max(cosf(p.legA * K), cosf(p.legB * K)) * LEG;      // опорная нога стоит на земле
  if (hip < 1.5f) hip = 1.5f;                                     // лежит
  float hy = y - hip;
  limb(x, hy, p.legA, LEG);
  limb(x, hy, p.legB, LEG);
  float ls = sinf(p.lean * K) * face, lc = cosf(p.lean * K);
  float sx = x + ls * BODY, sy = hy - lc * BODY;
  line(x, hy, sx, sy);
  limb(sx, sy + 1, p.armA, ARM);
  limb(sx, sy + 1, p.armB, ARM);
  int cx = (int)lroundf(sx + ls * 4), cy = (int)lroundf(sy - lc * 4);
  g.fillCircle(cx, cy, 3, SSD1306_WHITE);
  if (!hat) return;
  if (lc > 0.6f) {
    g.drawFastHLine(cx - 6, cy - 2, 13, SSD1306_WHITE);
    g.fillRect(cx - 3, cy - 6, 7, 4, SSD1306_WHITE);
  } else {                                                        // слетела с головы
    int hx = cx + 9 * face;
    g.drawFastHLine(hx - 5, (int)y - 1, 11, SSD1306_WHITE);
    g.fillRect(hx - 2, (int)y - 5, 6, 4, SSD1306_WHITE);
  }
}

// ------------------------------------------------------------
//  Консоль на экране
// ------------------------------------------------------------
void place(const Path& p, float pos, float& x, float& y) {
  const float gate = BOARD_R * 0.7071f;                           // рукава входят в углы
  // узнаём путь по первому светодиоду: таблицы led_map.h у каждого файла
  // свои, и адреса у одного и того же пути разные
  if (!p.loop && p.idx[0] == ARM_P2.idx[0]) {
    x = 2 + (BOARD_X - gate - 6 - 2) * pos / (ARM_P2.len - 1);
    y = BOARD_Y - gate;
  } else if (!p.loop) {
    x = 125 - (125 - (BOARD_X + gate + 6)) * pos / (ARM_P1.len - 1);
    y = BOARD_Y + gate;
  } else {                                                        // кольцо
    pos = RING.wrap(pos);
    const float* angle = ringAngles();
    int i = (int)pos;
    float a = angle[i % RING.len], d = remainderf(angle[(i + 1) % RING.len] - a, 6.2831853f);
    a += d * (pos - i);
    x = BOARD_X + cosf(a) * BOARD_R;
    y = BOARD_Y + sinf(a) * BOARD_R;
  }
}

void board(Adafruit_GFX& g) {
  float x, y;
  for (int i = 0; i < 15; i++) {
    place(ARM_P1, i * 0.5f, x, y);
    g.drawPixel((int)x, (int)y, SSD1306_WHITE);
    place(ARM_P2, i * 0.5f, x, y);
    g.drawPixel((int)x, (int)y, SSD1306_WHITE);
  }
  for (int i = 0; i < 24; i++) {
    place(RING, i * 0.5f, x, y);
    g.drawPixel((int)lroundf(x), (int)lroundf(y), SSD1306_WHITE);
  }
}

}  // namespace Gfx
