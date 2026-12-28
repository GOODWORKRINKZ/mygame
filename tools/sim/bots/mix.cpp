// Бот симулятора: МИКС: играет во все двенадцать микроигр с человеческой погрешностью
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/mix.cpp"
#undef private

static void bot(BotIo& io) {
  MixGame& g = s_game;
  bool* b[2] = { &io.p1, &io.p2 };
  static uint32_t up[2] = {0, 0}, next[2] = {0, 0}, round = 0;
  static float slip[2] = {0, 0};
  if (g.goAt != round) {                                   // новая микроигра
    round = g.goAt;
    for (int p = 0; p < 2; p++) { slip[p] = random(-100, 101) / 100.0f * (1 + human.clumsy() * 0.4f); next[p] = 0; *b[p] = false; }
    if (hw.logSerial) fprintf(stderr, "микро %d в %u мс\n", (int)g.cur, millis());
  }
  if (!g.started || !g.m.playing()) {
    if (g.cur == CHICKEN && io.ms + 500 > g.goAt) io.p1 = io.p2 = true;       // взяться заранее
    return;
  }
  uint32_t el = io.ms - g.t0;
  const int late = human.on() ? (int)human.react - 255 : 0;                      // на сколько живой медленнее бота
  for (int p = 0; p < 2; p++) {
    if (g.cur == CHICKEN) { *b[p] = (int)el < 3900 + (int)(slip[p] * 1200); continue; }
    if (*b[p]) { if (io.ms >= up[p]) *b[p] = false; continue; }
    if (io.ms < next[p]) continue;
    bool hit = false;
    uint32_t rest = 120;
    switch (g.cur) {
      case MASH:  hit = true; rest = 60 + (uint32_t)(random(50) + human.clumsy() * 60); break;
      case REACT: hit = io.ms > g.signalAt + 230 + late + (int)(slip[p] * 60); break;
      case COLOR: hit = g.value == p && io.ms + (uint32_t)(760 / g.k) > g.nextAt + 260 + late + (int)(slip[p] * 90); break;
      case STOP: {
        float a = RING.ahead(p == 0 ? RING_GATE_P1 : RING_GATE_P2, g.pos[p]);
        float left = p == 0 ? RING.len - a : a;              // огни бегут навстречу друг другу
        hit = !g.done[p] && el > 900 && left < 0.8f + slip[p] * 0.7f;
        break;
      }
      case TIMER: hit = !g.done[p] && (int)el > g.target + (int)(slip[p] * 420); break;
      case COUNT: hit = g.phase && !g.done[p] && g.n[p] < g.target + (slip[p] > 0.6f ? 1 : 0); rest = 150 + (uint32_t)random(90); break;
      case JUMP:  hit = !g.done[p] && 8.0f - g.pos[0] < 1.6f + slip[p] * 0.9f && g.pos[0] < 8.4f; break;
      case SUM:   hit = g.n[0] + g.n[1] == 5 && io.ms + (uint32_t)(1150 / g.k) > g.nextAt + 380 + late * 2 + (int)(slip[p] * 150); break;
      case TRUTH: hit = g.value && io.ms + (uint32_t)(2100 / g.k) > g.nextAt + 900 + late * 4 + (int)(slip[p] * 400); break;
      case TEMPO: hit = g.step >= 4 && g.n[p] < 4 && io.ms >= g.signalAt + (uint32_t)((4 + g.n[p]) * g.target + slip[p] * 40); break;
      case MAJOR: hit = g.value == p && el > 900; break;
      default: break;
    }
    if (hit) { *b[p] = true; up[p] = io.ms + 45; next[p] = io.ms + 45 + rest; }
  }
}
static BotReg s_reg("mix", bot);
