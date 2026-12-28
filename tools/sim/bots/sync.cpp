// Бот симулятора: СИНХРОН: двое жмут по звуку, каждый со своим разбросом
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/sync.cpp"
#undef private

static void bot(BotIo& io) {
  SyncGame& g = s_game;
  static BotTap finger[2];
  static uint32_t plannedFor = 0, pressAt[2] = {0, 0};
  bool* key[2] = { &io.p1, &io.p2 };
  if (botRestart(io, g.run)) return;
  if (g.ph == SyncGame::Ph::Fly && plannedFor != g.meetAt) {
    plannedFor = g.meetAt;
    for (auto& at : pressAt) at = g.meetAt + (int32_t)botGauss(22 + 40 * (1 - io.skill));
  }
  for (int p = 0; p < 2; p++) {
    if (finger[p].busy(io, *key[p])) continue;
    if (g.ph == SyncGame::Ph::Fly && !g.fired[p] && io.ms >= pressAt[p]) finger[p].press(io, *key[p], 70, 120);
  }
}
static BotReg s_reg("sync", bot);
