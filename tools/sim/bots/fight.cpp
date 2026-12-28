// Бот симулятора: БОЙ: бьёт вразнобой, половину ударов успевает закрыть
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/fight.cpp"
#undef private

static void bot(BotIo& io) {
  FightGame& g = s_game;
  static BotTap finger[2];
  static uint32_t seen[2] = {0, 0}, blockAt[2] = {0, 0}, nextHit[2] = {0, 0};
  bool* key[2] = { &io.p1, &io.p2 };
  for (int p = 0; p < 2; p++) {
    bool busy = finger[p].busy(io, *key[p]);
    for (auto& s : g.punch) {                                // увидел чужой удар
      if (!s.on || s.owner == p || s.start == seen[p]) continue;
      seen[p] = s.start;
      float react = human.on() ? human.react - 25 : 215 + botGauss(35);         // у живого разброс добавит палец
      blockAt[p] = random(100) < 35 + (int)(25 * io.skill) - human.clumsy() * 25 ? s.start + (uint32_t)std::max(120.0f, react) : 0;
    }
    if (blockAt[p] && io.ms >= blockAt[p]) {
      blockAt[p] = 0;
      finger[p].press(io, *key[p], 270, 60);                 // держать до самого удара
      continue;
    }
    if (busy || io.ms < nextHit[p] || blockAt[p]) continue;
    bool open = io.ms < g.man[1 - p].stun;
    if (g.man[p].power > ATTACK_COST) finger[p].press(io, *key[p], (uint32_t)random(50, 110), 40);
    nextHit[p] = io.ms + (uint32_t)((open ? random(180, 280) : random(420, 1100)) * (1 + human.clumsy() * 0.7f));
  }
}
static BotReg s_reg("fight", bot);
