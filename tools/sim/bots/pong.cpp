// Бот симулятора: ПОНГ: ведёт мяч, ошибается тем чаще, чем длиннее розыгрыш
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/pong.cpp"
#undef private

static void bot(BotIo& io) {
  PongGame& g = s_game;
  bool* b[2] = { &io.p1, &io.p2 };
  static float err[2] = {0, 0};
  static int rally = -1;
  if (g.rally != rally) { rally = g.rally; for (float& e : err) e = random(-100, 101) / 100.0f * (4.0f + rally * 0.55f + (1 - io.skill) * 5); }
  for (int p = 0; p < 2; p++) {
    bool mine = p == 0 ? g.vx > 0 : g.vx < 0;
    float want = mine ? g.by + err[p] : AH / 2;
    *b[p] = g.y[p] + PAD_H / 2 + g.v[p] * 0.07f > want;
  }
}
static BotReg s_reg("pong", bot);
