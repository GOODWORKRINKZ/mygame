// Бот симулятора: САЙМОН: помнит серию, но на длинных начинает путаться
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/simon.cpp"
#undef private

static void bot(BotIo& io) {
  SimonGame& g = s_game;
  static BotTap green, blue;
  static BotChord both;
  static uint32_t nextAt = 0;
  if (botRestart(io, g.run)) return;
  if (both.busy(io)) return;
  bool busyG = green.busy(io, io.p1), busyB = blue.busy(io, io.p2);
  if (busyG || busyB || io.ms < nextAt) return;
  if (g.ph != SimonGame::Ph::Input || g.waiting >= 0) return;
  int key = g.seq[g.typed];
  float skill = human.on() ? 1.0f - human.slip / 90.0f : io.skill;
  if (random(10000) < (int)(g.len * (6 + 40 * (1 - skill)))) key = (key + 1) % 2;        // забыл
  if (key == 2) both.press(io, 70, 60);
  else if (key == 0) green.press(io, io.p1, 70, 60);
  else blue.press(io, io.p2, 70, 60);
  nextAt = io.ms + (uint32_t)random(260, 520);
}
static BotReg s_reg("simon", bot);
