// Бот симулятора: ОСАДА: каждый держит свой рукав и ворота, волну жмут вместе
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/siege.cpp"
#undef private

static void bot(BotIo& io) {
  SiegeGame& g = s_game;
  static BotTap finger[2];
  static BotChord both;
  bool* key[2] = { &io.p1, &io.p2 };
  if (botRestart(io, g.run)) return;
  if (both.busy(io)) return;
  int ringFoes = 0, all = 0;
  for (auto& f : g.foes) {
    if (!f.on) continue;
    all++;
    ringFoes += f.ring;
  }
  bool busy[2] = { finger[0].busy(io, io.p1), finger[1].busy(io, io.p2) };
  if (!busy[0] && !busy[1] && g.charge >= CHARGE_FULL && (ringFoes >= 2 || all >= 5)) {
    both.press(io, 60, 120);
    return;
  }
  for (int p = 0; p < 2; p++) {
    if (busy[p]) continue;
    bool aim = false;
    for (auto& f : g.foes) {
      if (!f.on) continue;
      if (f.ring ? g.gateDist(p, f) < REACH * 0.8f : f.side == p && f.pos > 0.4f) aim = true;
    }
    if (aim) finger[p].press(io, *key[p], 55, (uint32_t)random(150, 260 + (int)(260 * (1 - io.skill))));
  }
}
static BotReg s_reg("siege", bot);
