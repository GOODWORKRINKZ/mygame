// Бот симулятора: ГЕКСАГОН: крутится к ближайшей щели
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/hexagon.cpp"
#undef private

static Eyes<HexagonGame> eyes;

// Живой игрок знает только то, что помещается на экран 128x64.
static bool onScreen(const HexagonGame& g, const Wall& w, int s) {
  float a = (s + 0.5f) * SECT + g.rot;
  return fabsf(cosf(a) * w.r * TILT) < 63 && fabsf(sinf(a) * w.r) < 31;
}
static void bot(BotIo& io) {
  io.p1 = io.p2 = false;
  if (botRestart(io, s_game.run)) return;
  HexagonGame& g = eyes.look(s_game, io.ms);
  g.me = s_game.me;                                        // где он сам, рука помнит
  float ago = STEPS[g.level].v * human.react / 1000.0f;
  const Wall* near = nullptr;
  for (auto& w : g.walls) if (w.on && w.r - ago + HexagonGame::TH > R_ME && (!near || w.r < near->r)) near = &w;
  if (!near) return;
  float best = 9, go = 0;
  for (int s = 0; s < 6; s++) {
    if (near->mask >> s & 1) continue;
    if (human.on() && !onScreen(g, *near, s)) continue;
    float mid = (s + 0.5f) * SECT, d = remainderf(mid - g.me, 6.2831853f);
    if (fabsf(d) < best) { best = fabsf(d); go = d; }
  }
  float dead = 0.12f + (1.0f - io.skill) * 0.25f;
  if (io.skill < 1 && (io.ms / 200) % 10 >= (uint32_t)(5 + io.skill * 5)) return;
  if (go > dead) io.p1 = true;
  if (go < -dead) io.p2 = true;
}
static BotReg s_reg("hexagon", bot);
