// Бот симулятора: РИТМ: жмёт ноты с заданным разбросом
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/rhythm.cpp"
#undef private

static void bot(BotIo& io) {
  RhythmGame& g = s_game;
  static uint32_t until[2] = {0, 0};
  static int last[2] = {-1, -1};
  static uint32_t song = 0;
  bool* b[2] = { &io.p1, &io.p2 };
  if (botRestart(io, g.run)) return;
  if (song != g.t0) { song = g.t0; last[0] = last[1] = -1; }
  int32_t t = (int32_t)(io.ms - g.t0);
  for (int a = 0; a < 2; a++) {
    if (*b[a] && io.ms >= until[a]) *b[a] = false;
    if (*b[a]) continue;
    for (int i = last[a] + 1; i < g.count; i++) {
      auto& n = g.items[i];
      if (n.lane == AUTO || (n.lane != BOTH && n.lane != a)) continue;
      int jitter = human.on() ? -25 : (int)((1.0f - io.skill) * 170.0f * sinf(i * 12.9898f + a));
      if (t < (int32_t)n.at + jitter) break;
      last[a] = i;
      *b[a] = true;
      until[a] = io.ms + 60;
      break;
    }
  }
}
static BotReg s_reg("rhythm2", bot);
