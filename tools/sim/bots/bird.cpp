// Бот симулятора: ПТИЦА: держится у нижней трети щели
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/bird.cpp"
#undef private

static void bot(BotIo& io) {
  BirdGame& g = s_game;
  static uint32_t busy = 0;
  if (botRestart(io, g.run)) return;
  if (io.p1 || io.p2) { if (io.ms >= busy) io.p1 = io.p2 = false; return; }
  if (!g.flying) { if (io.ms > busy + 400) { io.p1 = true; busy = io.ms + 50; } return; }
  float want = 32, near = 1e9f;
  for (auto& p : g.pipe) if (p.x + PIPE_W > BX - 7 && p.x < near) { near = p.x; want = g.centre(p, io.ms) + p.gap * 0.14f; }
  want += (1.0f - io.skill) * 9.0f * sinf(io.ms * 0.0031f);
  if (io.ms < busy + 40) return;
  if (g.y > want && g.vy > -20) { io.p1 = true; busy = io.ms + 50; }
  else if (g.y < want - 17 && g.vy > -30 && near > BX + 6) { io.p2 = true; busy = io.ms + 50; }
}
static BotReg s_reg("bird", bot);
