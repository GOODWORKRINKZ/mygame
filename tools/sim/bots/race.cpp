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
    const float clumsy = human.clumsy();
    next[p] = io.ms + (uint32_t)(random(35, 95) + clumsy * 90);              // реакция человека
    auto& q = g.car[p];
    float ahead = q.x + q.v * (0.42f - clumsy * 0.1f);
    float want = g.road(g.mid, ahead) + (p ? 4.0f : -4.0f) * (1 + clumsy) * sinf(io.ms * 0.0011f + p);
    bool danger = false;
    for (auto& t : g.traffic)
      if (t.on && t.x > q.x - 6 && t.x < q.x + 62 && fabsf(t.y - q.y) < 11 && (int)(t.y * 41) % 100 >= clumsy * 25) {
        want = t.y + (t.y > g.road(g.mid, t.x) ? -13 : 13);
        danger = true;
      }
    for (auto& d : g.pads)
      if (d.on && !danger && d.x > q.x + 8 && d.x < q.x + 60 && (int)(d.y * 47) % 100 < 75 - clumsy * 35) want = d.y;
    *b[p] = q.y + q.vy * 0.16f > want;
  }
}
static BotReg s_reg("race", bot);
