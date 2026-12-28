// Бот симулятора: БЛОКИ: перебирает все повороты и столбцы, роняет в лучший
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/blocks.cpp"
#undef private

// Оценка поля после падения: ниже гора, меньше дыр и ступенек.
static float rate(BlocksGame& g, int x, int r) {
  int y = g.py;
  if (!g.fits(x, y, r)) return -1e9f;
  while (g.fits(x, y + 1, r)) y++;
  uint16_t field[H];
  memcpy(field, g.row, sizeof field);
  for (int i = 0; i < 16; i++)
    if ((SHAPES[g.kind][r] & (0x8000 >> i)) && y + i / 4 >= 0) field[y + i / 4] |= (uint16_t)(1 << (x + i % 4));
  int full = 0, w = H - 1;
  for (int i = H - 1; i >= 0; i--) {
    if (field[i] == (1 << W) - 1) { full++; continue; }
    field[w--] = field[i];
  }
  while (w >= 0) field[w--] = 0;
  int height[W], sum = 0, holes = 0, bumps = 0;
  for (int c = 0; c < W; c++) {
    int top = 0;
    while (top < H && !(field[top] >> c & 1)) top++;
    height[c] = H - top;
    sum += height[c];
    for (int i = top; i < H; i++) holes += !(field[i] >> c & 1);
  }
  for (int c = 0; c + 1 < W; c++) bumps += abs(height[c] - height[c + 1]);
  return full * 0.76f - sum * 0.51f - holes * 0.36f * 4 - bumps * 0.18f;
}
static void bot(BotIo& io) {
  BlocksGame& g = s_game;
  static BotTap left, right;
  static BotChord both;
  static int wantX = 0, wantRot = 0, seenKind = -1, seenLines = -1, seenScore = -1;
  static uint32_t thinkAt = 0;
  float skill = human.on() ? 1.0f - human.slip / 110.0f : io.skill;
  if (botRestart(io, g.run)) return;
  if (both.busy(io)) return;
  bool busyL = left.busy(io, io.p2), busyR = right.busy(io, io.p1);
  if (busyL || busyR || g.clearMask) return;
  if (seenKind != g.kind || seenLines != g.lines || seenScore != g.run.score) {
    seenKind = g.kind;
    seenLines = g.lines;
    seenScore = g.run.score;
    float best = -1e9f;
    for (int r = 0; r < 4; r++)
      for (int x = -2; x < W; x++) {
        float value = rate(g, x, r) + botGauss(0.8f * (1 - skill));
        if (value > best) { best = value; wantX = x; wantRot = r; }
      }
    thinkAt = io.ms + (uint32_t)(human.react * 2.2f);         // куда бы её пристроить
  }
  if (io.ms < thinkAt) return;
  uint32_t slow = (uint32_t)(human.react * 0.4f);
  if (g.rot != wantRot) both.press(io, 40, slow + (uint32_t)random(60, 120));
  else if (g.px < wantX) right.press(io, io.p1, 50, slow + (uint32_t)random(50, 100));
  else if (g.px > wantX) left.press(io, io.p2, 50, slow + (uint32_t)random(50, 100));
  else both.press(io, 320, 90);                              // подержать — уронить
}
static BotReg s_reg("blocks", bot);
