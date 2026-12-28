// Бот симулятора: ТАНКИ: стреляет, когда линия чиста, иногда переезжает
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/tanks.cpp"
#undef private

static bool clear(TanksGame& g, int p, float a) {        // долетит ли снаряд до врага
  float x = g.tank[p].x, y = g.tank[p].y;
  for (int i = 0; i < 90; i++) {
    x += cosf(a) * 1.5f;
    y += sinf(a) * 1.5f;
    if (g.at(x, y) == 1) return false;
    float dx = x - g.tank[1 - p].x, dy = y - g.tank[1 - p].y;
    if (dx * dx + dy * dy < 16) return true;
  }
  return false;
}
static void bot(BotIo& io) {
  TanksGame& g = s_game;
  static uint32_t until[2] = {0, 0}, rest[2] = {0, 0};
  bool* b[2] = { &io.p1, &io.p2 };
  for (int p = 0; p < 2; p++) {
    if (*b[p]) { if (io.ms >= until[p]) { *b[p] = false; rest[p] = io.ms + 250 + (uint32_t)(human.clumsy() * 450); } continue; }
    if (io.ms < rest[p]) continue;
    if (clear(g, p, g.tank[p].ang + random(-8, 9) / 100.0f)) { *b[p] = true; until[p] = io.ms + 70; continue; }
    // линии нет — едет туда, где просторно и ближе к врагу
    float a = g.tank[p].ang, room = 0;
    while (room < 40 && !g.blocked(g.tank[p].x + cosf(a) * (room + 2), g.tank[p].y + sinf(a) * (room + 2))) room += 2;
    float to = atan2f(g.tank[1 - p].y - g.tank[p].y, g.tank[1 - p].x - g.tank[p].x);
    float off = fabsf(remainderf(to - a, 6.28319f));
    if (room >= 12 && random(1000) < (off < 0.9f ? 60 : off < 1.8f ? 8 : 1)) {
      *b[p] = true;
      until[p] = io.ms + 170 + (uint32_t)(room / DRIVE * 1000 * random(50, 95) / 100);
    }
  }
}
static BotReg s_reg("tanks", bot);
