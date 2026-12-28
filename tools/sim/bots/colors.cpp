// Бот симулятора: ЦВЕТА: примеряет блок к каждому столбцу и роняет в лучший
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/colors.cpp"
#undef private

static float rate(ColorsGame& g, int col) {
  int row = g.restRow(col);
  if (row < 0) return -1e9f;
  uint8_t keep[N][N];
  memcpy(keep, g.grid, sizeof keep);
  uint16_t marks = g.marks;
  g.grid[row][col] = g.kind;
  float value = g.findMatches() * 10.0f + row * 1.5f;
  const int DX[3] = { -1, 1, 0 }, DY[3] = { 0, 0, 1 };
  for (int d = 0; d < 3; d++) {                              // соседи того же цвета — задел на потом
    int x = col + DX[d], y = row + DY[d];
    if (x < 0 || x >= N || y >= N || !keep[y][x]) continue;
    value += keep[y][x] == g.kind || keep[y][x] == JOKER || g.kind == JOKER ? 3 : -1;
  }
  memcpy(g.grid, keep, sizeof keep);
  g.marks = marks;
  return value;
}
static void bot(BotIo& io) {
  ColorsGame& g = s_game;
  static BotTap left, right;
  static BotChord both;
  static int planned = -1, target = 0;
  static uint32_t thinkAt = 0;
  if (botRestart(io, g.run)) return;
  if (both.busy(io)) return;
  bool busyL = left.busy(io, io.p2), busyR = right.busy(io, io.p1);
  if (busyL || busyR || g.ph != ColorsGame::Ph::Fall || g.drop) return;
  if (planned != g.blocks) {                                 // новый блок — подумать
    planned = g.blocks;
    thinkAt = io.ms + (uint32_t)(random(180, 380) + human.react);
    target = g.fcol;
    for (int x = 0; x < N; x++) if (rate(g, x) > rate(g, target)) target = x;
    if (random(100) < (int)(human.on() ? human.slip * 0.35f : 60 * (1 - io.skill))) target = (int)random(N);
  }
  if (io.ms < thinkAt) return;
  if (target > g.fcol) right.press(io, io.p1, 60, (uint32_t)random(50, 120));
  else if (target < g.fcol) left.press(io, io.p2, 60, (uint32_t)random(50, 120));
  else both.press(io, 60, 100);
}
static BotReg s_reg("colors", bot);
