// Бот симулятора: КАНАТ: два игрока, у каждого силы то есть, то нет
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/tug.cpp"
#undef private

static void bot(BotIo& io) {
  static uint32_t flip[2] = {0, 0};
  static float mood[2] = { random(628) / 100.0f, random(628) / 100.0f };
  bool* b[2] = { &io.p1, &io.p2 };
  for (int p = 0; p < 2; p++) {
    if (io.ms < flip[p]) continue;
    *b[p] = !*b[p];
    int period = 66 + (int)(22 * sinf(io.ms * 0.0009f + mood[p]));      // ~7 нажатий в секунду, новичок — 5
    if (human.on()) period = (int)((58 + human.clumsy() * 40) * (1 + 0.2f * sinf(io.ms * 0.0009f + mood[p])));
    flip[p] = io.ms + (uint32_t)(period + random(-12, 13));
  }
}
static BotReg s_reg("tug", bot);
