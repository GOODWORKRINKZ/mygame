// Бот симулятора: ГЕКСАГОН: крутится к ближайшей щели
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/hexagon.cpp"
#undef private

static void bot(BotIo& io) {
  HexagonGame& g = s_game;
  io.p1 = io.p2 = false;
  if (botRestart(io, g.run)) return;
  const Wall* near = nullptr;
  for (auto& w : g.walls) if (w.on && w.r + 5.5f > R_ME && (!near || w.r < near->r)) near = &w;
  if (!near) return;
  float best = 9, go = 0;
  for (int s = 0; s < 6; s++) {
    if (near->mask >> s & 1) continue;
    float mid = (s + 0.5f) * SECT, d = remainderf(mid - g.me, 6.2831853f);
    if (fabsf(d) < best) { best = fabsf(d); go = d; }
  }
  float dead = 0.12f + (1.0f - io.skill) * 0.25f;
  if (io.skill < 1 && (io.ms / 200) % 10 >= (uint32_t)(5 + io.skill * 5)) return;
  if (go > dead) io.p1 = true;
  if (go < -dead) io.p2 = true;
}
static BotReg s_reg("hexagon", bot);
