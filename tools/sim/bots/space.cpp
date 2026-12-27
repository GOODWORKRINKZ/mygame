// Бот симулятора: КОСМОС: держится под врагом, уворачивается, бросает бомбы
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/space.cpp"
#undef private

static void bot(BotIo& io) {
  SpaceGame& g = s_game;
  io.p1 = io.p2 = false;
  if (botRestart(io, g.run)) return;
  float want = g.x, best = 1e9f;
  for (auto& f : g.foes) {
    if (!f.on || f.y < SKY - 6) continue;
    float d = fabsf(f.x - g.x) - f.y;
    if (d < best) { best = d; want = f.x + (f.mode == FORM ? g.formV * 0.4f : 0); }
  }
  for (auto& p : g.perks) if (p.on && p.y > 30) want = p.x;
  // уворот
  int near = 0;
  for (auto& s : g.shots) {
    if (!s.on || !s.foe || s.y < SHIP_Y - 24) continue;
    if (fabsf(s.x - g.x) < 9) { want = g.x + (s.x > g.x ? -24 : 24); near++; if (want < 6) want = s.x + 24; if (want > 121) want = s.x - 24; }
  }
  for (auto& f : g.foes)
    if (f.on && (f.mode == DIVE || f.mode == ROCK) && f.y > 34 && fabsf(f.x - g.x) < 13) { want = g.x + (f.x > g.x ? -30 : 30); if (want < 6) want = f.x + 30; if (want > 121) want = f.x - 30; near++; }
  if (near >= 2 && g.bombs > 0 && io.skill > 0.5f) { io.p1 = io.p2 = true; return; }
  if (io.skill < 1 && (io.ms / 300) % 10 >= (uint32_t)(io.skill * 10)) return;
  if (want > g.x + 3) io.p1 = true;
  if (want < g.x - 3) io.p2 = true;
}
static BotReg s_reg("space", bot);
