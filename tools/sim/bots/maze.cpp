// Бот симулятора: ЛАБИРИНТ: кратчайшим путём к кристаллам и порталу
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/maze.cpp"
#undef private

static void bot(BotIo& io) {
  MazeGame& g = s_game;
  if (botRestart(io, g.run)) return;
  static uint8_t map[MAX_N * MAX_N];
  int tx = g.exitX, ty = g.exitY, best = 999;
  Ray::flow(cellAt, s_n, s_n, g.bx, g.by, map);
  if (g.gemGot < g.gemN)
    for (int i = 0; i < g.gemN; i++)
      if (g.gems[i].on && map[g.gems[i].y * s_n + g.gems[i].x] < best) { best = map[g.gems[i].y * s_n + g.gems[i].x]; tx = g.gems[i].x; ty = g.gems[i].y; }
  Ray::flow(cellAt, s_n, s_n, tx, ty, map);
  int dir = g.dir, low = map[g.by * s_n + g.bx];
  for (int d = 0; d < 4; d++) {
    int nx = g.bx + DX[d], ny = g.by + DY[d];
    if (!cellAt(nx, ny) && map[ny * s_n + nx] < low) { low = map[ny * s_n + nx]; dir = d; }
  }
  static uint32_t busy = 0;
  if (io.ms < busy) return;
  int turn = (dir - g.dir + 4) & 3;
  if (g.stepping) { io.p1 = io.p2 = turn == 0; if (turn) busy = io.ms + 60; return; }
  if (turn == 0) { io.p1 = io.p2 = true; return; }
  // тап в нужную сторону, пауза на доворот
  bool right = turn != 3;
  if (io.p1 || io.p2) { io.p1 = io.p2 = false; busy = io.ms + (uint32_t)(260 - 100 * io.skill); return; }
  (right ? io.p1 : io.p2) = true;
  busy = io.ms + 110;
}
static BotReg s_reg("maze2", bot);
