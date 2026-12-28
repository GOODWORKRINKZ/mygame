// Бот симулятора: ОРБИТА: бьёт у кнопки, но чем быстрее комета, тем чаще мимо
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/orbit.cpp"
#undef private

static void bot(BotIo& io) {
  OrbitGame& g = s_game;
  static BotTap finger[2];
  static int plannedFor = -1;
  static float hitAt = 0;
  bool* key[2] = { &io.p1, &io.p2 };
  int plan = g.volleys * 8 + g.m.round * 1000 + g.from;
  if (plannedFor != plan) {
    plannedFor = plan;
    float sigma = human.on() ? 0.02f : 0.045f + 0.04f * (1 - io.skill);        // у живого разброс добавит палец
    hitAt = g.route.length() - 2.1f + g.speed * botGauss(sigma);
    if (g.laps && random(100) < human.clumsy() * 9) hitAt -= RING.len;            // обсчитался на круг
  }
  for (int p = 0; p < 2; p++) {
    if (finger[p].busy(io, *key[p])) continue;
    if (p == 1 - g.from && !g.serveAt && g.m.playing() && g.pos >= hitAt) finger[p].press(io, *key[p], 60, 150);
  }
}
static BotReg s_reg("orbit", bot);
