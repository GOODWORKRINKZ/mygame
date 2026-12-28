// Бот симулятора: СУМО: ловит стрелку на сопернике, у края спасается
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/sumo.cpp"
#undef private

static void bot(BotIo& io) {
  SumoGame& g = s_game;
  static uint32_t until[2] = {0, 0};
  static float err[2] = {0, 0};
  bool* b[2] = { &io.p1, &io.p2 };
  const float clumsy = human.clumsy();
  for (int p = 0; p < 2; p++) {
    if (*b[p]) { if (io.ms >= until[p]) *b[p] = false; continue; }
    if (io.ms < until[p] + 200 + (uint32_t)(clumsy * 300)) continue;
    auto& me = g.w[p];
    auto& he = g.w[1 - p];
    float r = hypotf(me.x, me.y);
    float slack = r > g.ring * 0.62f ? 0.5f : 0.22f;         // спасаясь, никто не ждёт идеального угла
    // у края спасаемся к центру, иначе метим в соперника
    float aim = r > g.ring * 0.62f ? atan2f(-me.y, -me.x) : atan2f(he.y - me.y, he.x - me.x);
    if (fabsf(remainderf(aim + err[p] - me.ang, 6.2831853f)) > slack) continue;
    float d = hypotf(he.x - me.x, he.y - me.y);
    *b[p] = true;
    err[p] = botGauss(clumsy * 0.2f);
    until[p] = io.ms + (uint32_t)(r > g.ring * 0.62f ? random(60, 160) : random(150, 300) + d * 14);
  }
}
static BotReg s_reg("sumo", bot);
