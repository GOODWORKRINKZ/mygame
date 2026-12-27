// Бот симулятора: 2048: собирает в левый нижний угол
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/g2048.cpp"
#undef private

static bool slides(const uint8_t v[4][4], int dir) {
  for (int l = 0; l < 4; l++) {
    int prev = -1;
    bool gap = false;
    for (int i = 0; i < 4; i++) {
      int k = dir < 2 ? 3 - i : i, a = (dir & 1) ? v[k][l] : v[l][k];
      if (!a) { gap = true; continue; }
      if (gap || a == prev) return true;
      prev = a;
    }
  }
  return false;
}
static void bot(BotIo& io) {
  G2048& g = s_game;
  static uint32_t until = 0;
  static bool down = false;
  if (botRestart(io, g.run)) return;
  if (io.ms < until) return;
  if (down) { io.p1 = io.p2 = false; down = false; until = io.ms + 130; return; }
  const int order[4] = { 2, 1, 0, 3 };                 // в левый нижний угол
  for (int d : order) {
    if (!slides(g.v, d)) continue;
    bool hold = d & 1;
    (d < 2 ? io.p1 : io.p2) = true;
    down = true;
    until = io.ms + (hold ? 260 : 60);
    return;
  }
}
static BotReg s_reg("g2048", bot);
