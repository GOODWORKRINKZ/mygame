// Бот симулятора: ТРОН: заглядывает на два хода вперёд за обоих
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/tron.cpp"
#undef private

// Сколько проживёт гонщик p, если держать руль по плану a, а потом b.
static float survive(TronGame& g, int p, bool a, bool b, float split) {
  float x = g.r[p].x, y = g.r[p].y, ang = g.r[p].ang;
  for (float s = 3; s < 60; s += 1.0f) {
    ang += (s < split ? a : b) ? TURN / g.speed : -TURN / g.speed;
    x += cosf(ang);
    y += sinf(ang);
    if (g.solid((int)lroundf(x + cosf(ang) * 1.3f), (int)lroundf(y + sinf(ang) * 1.3f))) return s;
  }
  return 60;
}
static void bot(BotIo& io) {
  TronGame& g = s_game;
  static uint32_t next[2] = {0, 0};
  bool* b[2] = { &io.p1, &io.p2 };
  for (int p = 0; p < 2; p++) {
    if (io.ms < next[p]) continue;
    next[p] = io.ms + (uint32_t)random(60, 130);          // человек решает не чаще
    float best = -1;
    bool pick = *b[p];
    const float splits[4] = { 4, 9, 16, 28 };
    for (int a = 0; a < 2; a++)
      for (float s : splits) {
        float v = survive(g, p, a, !a, s) + random(0, 60) / 10.0f + (a == (int)*b[p] ? 1.0f : 0);
        if (v > best) { best = v; pick = a; }
      }
    *b[p] = pick;
  }
}
static BotReg s_reg("tron", bot);
