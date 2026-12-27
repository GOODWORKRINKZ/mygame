// Бот симулятора: ЛУНОЛЕТ: держит крен и скорость, садится на ближнюю площадку
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/lander.cpp"
#undef private

static void bot(BotIo& io) {
  LanderGame& g = s_game;
  io.p1 = io.p2 = false;
  if (botRestart(io, g.run)) return;
  if (g.ph == LanderGame::Ph::Landed) { io.p1 = io.p2 = g.pads[g.at].done; return; }
  if (g.ph != LanderGame::Ph::Fly) return;
  const auto* p = g.target();
  if (!p) return;
  float dx = g.padX(*p) - g.x, floor_ = g.ground[p->node] - 5 - g.y;
  float top = 99;                                        // рельеф по дороге
  for (float x = g.x; fabsf(x - g.padX(*p)) > 2; x += dx > 0 ? 2 : -2) top = fminf(top, g.terrain(x));
  float wantVx = fmaxf(-8.0f, fminf(8.0f, dx * 0.45f));
  float wantA = fmaxf(-0.30f, fminf(0.30f, (wantVx - g.vx) * 0.07f - g.wind * 0.09f));
  float wantVy = fabsf(dx) < 5 ? fmaxf(3.0f, fminf(9.0f, floor_ * 0.5f)) : (g.y + 12 > top ? -4.0f : 1.0f);
  float e = wantA - (g.ang + g.om * 0.35f);
  if (g.vy > wantVy) io.p1 = io.p2 = true;               // тяга
  if (e > 0.09f) { io.p2 = true; io.p1 = false; }
  if (e < -0.09f) { io.p1 = true; io.p2 = false; }
  if (io.skill < 1 && (io.ms / 250) % 10 >= (uint32_t)(io.skill * 10)) io.p1 = io.p2 = false;
}
static BotReg s_reg("lander", bot);
