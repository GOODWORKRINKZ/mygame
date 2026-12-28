// Бот симулятора: ДУЭЛЬ: реакция около 240 мс, иногда срывается на обманку
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/duel.cpp"
#undef private

static void bot(BotIo& io) {
  DuelGame& g = s_game;
  static BotTap finger[2];
  static uint32_t plannedFor = 0, pressAt[2] = {0, 0}, seenDecoy = 0;
  bool* key[2] = { &io.p1, &io.p2 };
  if (g.ph == DuelGame::Ph::Go && plannedFor != g.goAt) {
    plannedFor = g.goAt;
    float react = human.on() ? human.react - 10 : 240;       // палец добавит ещё немного
    for (auto& at : pressAt) at = g.goAt + (uint32_t)std::max(140.0f, react + botGauss(38));
  }
  bool decoy = g.ph == DuelGame::Ph::Wait && io.ms < g.decoyUntil && g.decoyUntil != seenDecoy;
  if (decoy) seenDecoy = g.decoyUntil;
  for (int p = 0; p < 2; p++) {
    if (finger[p].busy(io, *key[p])) continue;
    bool fooled = decoy && random(1000) < 25 + (int)(120 * (1 - io.skill) + human.clumsy() * 40);
    if (fooled || (g.ph == DuelGame::Ph::Go && io.ms >= pressAt[p])) finger[p].press(io, *key[p], 80, 300);
  }
}
static BotReg s_reg("duel", bot);
