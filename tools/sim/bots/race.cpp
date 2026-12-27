// Бот симулятора: ГОНКА: держит дорогу, объезжает встречных, ловит стрелки
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/race.cpp"
#undef private

static void bot(BotIo& io) {
  RaceGame& g = s_game;
  bool* b[2] = { &io.p1, &io.p2 };
  static uint32_t next[2] = {0, 0};
  for (int p = 0; p < 2; p++) {
    if (io.ms < next[p]) continue;
    next[p] = io.ms + (uint32_t)random(35, 95);              // реакция человека
    auto& q = g.car[p];
    float ahead = q.x + q.v * 0.42f;
    float want = g.road(g.mid, ahead) + (p ? 4.0f : -4.0f) * sinf(io.ms * 0.0011f + p);
    for (auto& t : g.traffic)
      if (t.on && t.x > q.x - 6 && t.x < q.x + 62 && fabsf(t.y - q.y) < 11) want = t.y + (t.y > g.road(g.mid, t.x) ? -13 : 13);
    for (auto& d : g.pads) if (d.on && d.x > q.x + 8 && d.x < q.x + 60 && random(100) < 70) want = d.y;
    *b[p] = q.y + q.vy * 0.16f > want;
  }
}
static BotReg s_reg("race", bot);
