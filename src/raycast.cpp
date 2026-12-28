#include "raycast.h"
#include "gfx.h"
#include <math.h>

namespace Ray {

// Один пиксель в пределах сцены.
static inline void ink(uint8_t* buf, int x, int y, bool on) {
  if (x < 0 || x >= OLED_WIDTH || y < Y0 || y > Y1) return;
  uint8_t bit = (uint8_t)(1 << (y & 7));
  uint8_t& b = buf[(y >> 3) * OLED_WIDTH + x];
  b = on ? (uint8_t)(b | bit) : (uint8_t)(b & ~bit);
}

float wrap(float a) {
  while (a > 3.14159265f) a -= 6.2831853f;
  while (a < -3.14159265f) a += 6.2831853f;
  return a;
}

// ------------------------------------------------------------
//  Один луч: шагаем по клеткам, пока не упрёмся
// ------------------------------------------------------------
struct Hit {
  float   dist;      // перпендикуляр к плоскости камеры
  float   u;         // место удара вдоль стены, 0..1
  int16_t plane;     // номер плоскости стены: одинаковый у соседних клеток
  uint8_t side;
};

static Hit trace(const View& v, float rx, float ry, CellFn cell) {
  int mx = (int)floorf(v.x), my = (int)floorf(v.y);
  float ddx = rx == 0 ? 1e6f : fabsf(1.0f / rx);
  float ddy = ry == 0 ? 1e6f : fabsf(1.0f / ry);
  int sx = rx < 0 ? -1 : 1, sy = ry < 0 ? -1 : 1;
  float tx = (rx < 0 ? v.x - mx : mx + 1.0f - v.x) * ddx;
  float ty = (ry < 0 ? v.y - my : my + 1.0f - v.y) * ddy;
  Hit h;
  h.side = 0;
  for (int i = 0; i < 48; i++) {
    if (tx < ty) { tx += ddx; mx += sx; h.side = 0; }
    else         { ty += ddy; my += sy; h.side = 1; }
    if (cell(mx, my)) break;
  }
  if (h.side == 0) {
    h.dist = tx - ddx;
    h.u = v.y + ry * h.dist;
    h.plane = (int16_t)(mx * 4 + (sx > 0 ? 0 : 1));
  } else {
    h.dist = ty - ddy;
    h.u = v.x + rx * h.dist;
    h.plane = (int16_t)(my * 4 + (sy > 0 ? 2 : 3));
  }
  h.u -= floorf(h.u);
  if (h.dist < 0.06f) h.dist = 0.06f;
  return h;
}

float cast(const View& v, float a, CellFn cell) { return trace(v, cosf(a), sinf(a), cell).dist; }

bool sees(const View& v, float x, float y, CellFn cell) {
  float dx = x - v.x, dy = y - v.y;
  float d = sqrtf(dx * dx + dy * dy);
  if (d < 0.4f) return true;
  return trace(v, dx / d, dy / d, cell).dist > d - 0.25f;
}

// ------------------------------------------------------------
//  Пол: шахматка в целых числах, строка за строкой
// ------------------------------------------------------------
static void floorChecks(uint8_t* buf, const View& v, float cs, float sn, int horizon) {
  // крайние лучи экрана
  float lx = cs + sn * PLANE, ly = sn - cs * PLANE;
  float rx = cs - sn * PLANE, ry = sn + cs * PLANE;
  for (int y = horizon + 5; y <= Y1; y++) {
    float d = WALL_H * 0.5f / (float)(y - horizon);
    int32_t fx = (int32_t)((v.x + lx * d + 64.0f) * 65536.0f);
    int32_t fy = (int32_t)((v.y + ly * d + 64.0f) * 65536.0f);
    int32_t dx = (int32_t)((rx - lx) * d * (65536.0f / OLED_WIDTH));
    int32_t dy = (int32_t)((ry - ly) * d * (65536.0f / OLED_WIDTH));
    // ближе к горизонту точки реже, чтобы не рябило
    int skip = y - horizon < 9 ? 3 : 1;
    uint8_t* row = buf + (y / 8) * OLED_WIDTH;
    uint8_t bit = (uint8_t)(1 << (y & 7));
    int phase = (y & 1) ? 0 : (skip + 1) / 2;
    for (int x = 0; x < OLED_WIDTH; x++, fx += dx, fy += dy)
      if (((x + phase) & skip) == 0 && (y & skip & 1) == 0 && (((fx ^ fy) >> 16) & 1)) row[x] |= bit;
  }
}

void scene(uint8_t* buf, const View& v, CellFn cell, float* z, int bob) {
  const int horizon = HORIZON + bob;
  const float cs = cosf(v.a), sn = sinf(v.a);
  floorChecks(buf, v, cs, sn, horizon);

  int prevPlane = -30000, prevTop = 0, prevBot = 0;
  float prevDist = 0;
  for (int x = 0; x < OLED_WIDTH; x++) {
    float k = ((float)(2 * x + 1) * (1.0f / OLED_WIDTH) - 1.0f) * PLANE;
    Hit h = trace(v, cs - sn * k, sn + cs * k, cell);
    z[x] = h.dist;
    int half = (int)(WALL_H * 0.5f / h.dist);
    int top = horizon - half, bot = horizon + half;

    // освещение: сторона и расстояние
    float lum = h.side ? 6.6f - h.dist * 0.9f : 11.0f - h.dist * 1.25f;
    int level = (int)lum;
    if (level < 1) level = 1;
    int a = top < Y0 ? Y0 : top, b = bot > Y1 ? Y1 : bot;
    Gfx::vspan(buf, x, a, b, level);

    // кладка — только там, где она различима
    if (h.dist < 3.2f) {
      int full = half * 2;
      int course = (int)(h.u * 8.0f);                    // восьмушки длины
      bool jointA = h.u * 8.0f - course < 0.10f + 0.04f * h.dist && (course & 3) == 0;
      bool jointB = h.u * 8.0f - course < 0.10f + 0.04f * h.dist && (course & 3) == 2;
      for (int r = 1; r < 4; r++) {
        int y = top + full * r / 4;
        if (y > a && y < b) Gfx::vspan(buf, x, y, y, 0);
      }
      for (int r = 0; r < 4; r++) {
        if (!((r & 1) ? jointB : jointA)) continue;
        int y0 = top + full * r / 4, y1 = top + full * (r + 1) / 4;
        if (y0 < a) y0 = a;
        if (y1 > b) y1 = b;
        Gfx::vspan(buf, x, y0, y1, 0);
      }
    }
    // кромки
    if (top >= Y0) Gfx::pixel(buf, x, top);
    if (bot <= Y1) Gfx::pixel(buf, x, bot);
    // ребро, где сменилась плоскость: обводим ближнюю стену
    if (h.plane != prevPlane && x > 0) {
      bool nearIsPrev = prevDist < h.dist;
      int ex = nearIsPrev ? x - 1 : x;
      int e0 = nearIsPrev ? prevTop : top, e1 = nearIsPrev ? prevBot : bot;
      Gfx::vspan(buf, ex, e0 < Y0 ? Y0 : e0, e1 > Y1 ? Y1 : e1, 16);
    }
    prevPlane = h.plane;
    prevDist = h.dist;
    prevTop = top;
    prevBot = bot;
  }
}

bool project(const View& v, float x, float y, int& sx, float& depth) {
  float dx = x - v.x, dy = y - v.y;
  float cs = cosf(v.a), sn = sinf(v.a);
  depth = dx * cs + dy * sn;
  if (depth < 0.2f) return false;
  float side = dy * cs - dx * sn;
  sx = (int)(OLED_WIDTH * 0.5f + side / (depth * PLANE) * (OLED_WIDTH * 0.5f));
  return true;
}

int sprite(uint8_t* buf, const View& v, const float* z, float x, float y,
           const uint16_t* rows, float size, float lift, int bob) {
  int sx;
  float depth;
  if (!project(v, x, y, sx, depth)) return -999;
  int px = (int)(WALL_H * size / depth);
  if (px < 3) px = 3;
  if (px > 96) px = 96;
  int left = sx - px / 2;
  if (left > OLED_WIDTH || left + px < 0) return -999;
  int bottom = HORIZON + bob + (int)(WALL_H * (0.5f - lift) / depth);
  int top = bottom - px + 1;

  // чёрный силуэт на пиксель шире рисунка отделяет его от стены
  for (int pass = 0; pass < 2; pass++) {
    for (int dy = 0; dy < px; dy++) {
      int yy = top + dy;
      if (yy < Y0 - 1 || yy > Y1 + 1) continue;
      uint16_t bits = rows[dy * 16 / px];
      if (!bits) continue;
      int hi = 0, lo = 15;                               // края силуэта в этой строке
      while (!(bits & (0x8000 >> hi))) hi++;
      while (!(bits & (0x8000 >> lo))) lo--;
      for (int dx = hi * px / 16; dx < px; dx++) {
        int xx = left + dx;
        if (xx < 0 || xx >= OLED_WIDTH || z[xx] < depth) continue;
        int c = dx * 16 / px;
        if (c < hi) continue;
        if (c > lo) break;
        if (pass == 0) {
          ink(buf, xx, yy, false);
          ink(buf, xx - 1, yy, false);
          ink(buf, xx + 1, yy, false);
          ink(buf, xx, yy - 1, false);
          ink(buf, xx, yy + 1, false);
        } else if (bits & (0x8000 >> c)) {
          ink(buf, xx, yy, true);
        }
      }
    }
  }
  return sx;
}

// ------------------------------------------------------------
//  Ходьба и поиск пути
// ------------------------------------------------------------
void slide(float& x, float& y, float dx, float dy, float r, CellFn cell) {
  auto blocked = [&](float px, float py) {
    return cell((int)floorf(px - r), (int)floorf(py - r)) || cell((int)floorf(px + r), (int)floorf(py - r)) ||
           cell((int)floorf(px - r), (int)floorf(py + r)) || cell((int)floorf(px + r), (int)floorf(py + r));
  };
  if (!blocked(x + dx, y)) x += dx;
  if (!blocked(x, y + dy)) y += dy;
}

void flow(CellFn cell, int w, int h, int tx, int ty, uint8_t* dist) {
  static uint8_t queue[256];                             // карты не больше 16x16
  memset(dist, FAR, (size_t)(w * h));
  if (tx < 0 || ty < 0 || tx >= w || ty >= h) return;
  int head = 0, tail = 0;
  dist[ty * w + tx] = 0;
  queue[tail++] = (uint8_t)(ty * w + tx);
  while (head < tail) {
    int i = queue[head++];
    int x = i % w, y = i / w;
    const int nx[4] = { x + 1, x - 1, x, x }, ny[4] = { y, y, y + 1, y - 1 };
    for (int k = 0; k < 4; k++) {
      if (nx[k] < 0 || ny[k] < 0 || nx[k] >= w || ny[k] >= h) continue;
      int n = ny[k] * w + nx[k];
      if (dist[n] != FAR || cell(nx[k], ny[k])) continue;
      dist[n] = (uint8_t)(dist[i] + 1);
      if (tail < 256) queue[tail++] = (uint8_t)n;
    }
  }
}

}  // namespace Ray
