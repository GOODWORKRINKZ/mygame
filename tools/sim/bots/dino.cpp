// Бот симулятора: ДИНО: смотрит на два ряда вперёд, бревно перепрыгивает
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/dino.cpp"
#undef private

static Eyes<DinoGame> eyes;
static void bot(BotIo& io) {
  if (botRestart(io, s_game.run)) return;
  DinoGame& g = eyes.look(s_game, io.ms);
  if (human.on()) {                                          // движение ряда глаз достраивает сам
    for (auto& o : g.obs) o.y += g.speed * human.react / 1000.0f * (o.on ? 1 : 0);
    g.lane = s_game.lane;
    g.jumpAt = s_game.jumpAt;
  }
  static BotTap left, right;
  static BotChord both;
  static uint32_t thinkAt = 0;
  if (both.busy(io)) return;
  bool busyL = left.busy(io, io.p2), busyR = right.busy(io, io.p1);
  if (busyL || busyR || io.ms < thinkAt) return;
  thinkAt = io.ms + (uint32_t)random(20, 90);

  // ряды от ближнего к дальнему: занятые полосы и яйца
  struct Row { float y; uint8_t mask, eggs; bool log; } rows[MAX_OBS];
  int n = 0;
  for (auto& o : g.obs) {
    if (!o.on || o.judged) continue;
    int k = 0;
    while (k < n && fabsf(rows[k].y - o.y) > 0.4f) k++;
    if (k == n) rows[n++] = { o.y, 0, 0, false };
    if (o.kind == LOG) rows[k].log = true;
    else if (o.kind == EGG) rows[k].eggs |= (uint8_t)(1 << o.col);
    else rows[k].mask |= (uint8_t)(1 << o.col);
  }
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && rows[j].y > rows[j - 1].y; j--) std::swap(rows[j], rows[j - 1]);
  if (!n) return;

  float eta = (FLOOR_Y - 0.5f - rows[0].y) / g.speed;
  if (rows[0].log && eta < 0.32f && !g.flying(io.ms)) {
    if (random(1000) < 40 + 100 * (1 - io.skill)) { thinkAt = io.ms + 350; return; }   // проспал
    both.press(io, 60, 60);
    return;
  }
  // ценность полосы: от дальнего ряда к ближнему
  float value[N] = {0, 0, 0, 0};
  for (int i = n - 1; i >= 0; i--) {
    float here[N];
    for (int x = 0; x < N; x++) {
      float best = value[x];
      if (x > 0) best = std::max(best, value[x - 1] - 0.1f);
      if (x < N - 1) best = std::max(best, value[x + 1] - 0.1f);
      if (!rows[i].log && (rows[i].mask >> x & 1)) best -= 100;
      if (rows[i].eggs >> x & 1) best += 2;
      here[x] = best;
    }
    memcpy(value, here, sizeof value);
  }
  int target = g.lane;
  for (int x = 0; x < N; x++)
    if (value[x] - 0.1f * abs(x - g.lane) > value[target] - 0.1f * abs(target - g.lane)) target = x;
  if (target == g.lane) return;
  if (target > g.lane) right.press(io, io.p1, 60, (uint32_t)random(40, 110));
  else left.press(io, io.p2, 60, (uint32_t)random(40, 110));
}
static BotReg s_reg("dino", bot);
