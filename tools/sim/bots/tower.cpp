// Бот симулятора: БАШНЯ: роняет плиту с человеческой погрешностью
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/tower.cpp"
#undef private

static void bot(BotIo& io) {
  TowerGame& g = s_game;
  io.p1 = io.p2 = false;
  if (botRestart(io, g.run)) return;
  static int seen = -1;
  static float err = 0, was = 0;
  if (g.floors != seen) {
    seen = g.floors;
    was = g.off;
    float u = random(-100, 101) / 100.0f + random(-100, 101) / 100.0f + random(-100, 101) / 100.0f;
    err = u * (0.4f + (1.0f - io.skill) * 5.0f);
    if (human.on()) err = -g.dir * g.speed() * 0.025f;       // рука бьёт с упреждением; дрожь добавит палец
  }
  if ((was < err && g.off >= err) || (was > err && g.off <= err)) { if (g.floors % 2) io.p1 = true; else io.p2 = true; }
  was = g.off;
}
static BotReg s_reg("tower2", bot);
