// Бот симулятора: СТРЕЛОК: стреляет вразнобой, копит заряд и отбивает у дула
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/shooter.cpp"
#undef private

static void bot(BotIo& io) {
  ShooterGame& g = s_game;
  static BotTap finger[2];
  static uint32_t attackAt[2] = {0, 0};
  static float early[2] = {1.6f, 1.6f};
  static bool charging[2] = {false, false};
  bool* key[2] = { &io.p1, &io.p2 };
  for (int p = 0; p < 2; p++) {
    float closest = 99, speed = 1;
    for (auto& s : g.shots)
      if (s.on && s.owner != p && g.gap(p, s.pos) < closest) { closest = g.gap(p, s.pos); speed = fabsf(s.vel) * g.pace; }
    if (finger[p].busy(io, *key[p])) {
      if (charging[p] && closest < early[p]) { finger[p].upAt = io.ms; charging[p] = false; }   // отпустить в отбой
      continue;
    }
    charging[p] = false;
    if (closest < early[p]) {
      finger[p].press(io, *key[p], 60, 60);
      early[p] = 1.6f + speed * botGauss(human.on() ? 0.025f : 0.045f + 0.05f * (1 - io.skill));
      continue;
    }
    if (io.ms < attackAt[p] || closest < 6) continue;
    if (human.on()) early[p] = random(100) < human.clumsy() * 22 ? -9 : 1.6f;       // засмотрелся — следующий снаряд прозевал
    attackAt[p] = io.ms + (uint32_t)(random(350, 1100) * (1 + human.clumsy() * 0.8f));
    charging[p] = random(100) < 30;
    finger[p].press(io, *key[p], charging[p] ? CHARGE_MS + (uint32_t)random(20, 250) : (uint32_t)random(50, 100), 60);
  }
}
static BotReg s_reg("shooter", bot);
