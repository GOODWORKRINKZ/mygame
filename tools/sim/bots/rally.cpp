// Бот симулятора: РАЛЛИ: держит полосу, где дальше всего свободно, и ловит снос в поворотах
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/rally.cpp"
#undef private

static float s_target = 0;                                    // куда бот сейчас метит, для журнала
static void journal(RallyGame& g) {
  static uint32_t crash = 0;
  static int stage = 0;
  if (!hw.logSerial) return;
  if (g.hurtUntil != crash) {
    crash = g.hurtUntil;
    if (crash) {
      int who = 0;
      for (int i = 1; i < MAX_CARS; i++)
        if (g.traffic[i].on && fabsf(g.traffic[i].d - g.dist - CAR_Z) < fabsf(g.traffic[who].d - g.dist - CAR_Z)) who = i;
      fprintf(stderr, "потеря: столкновение, этап %d, %.0f м, x %.1f, машина %.1f -> %.1f, цель %.1f, кривизна %.4f, нитро %d\n",
              g.stage + 1, g.dist, g.x, g.traffic[who].x, g.traffic[who].to, s_target, g.curve(g.dist + CAR_Z), (int)(gameMillis() < g.boostUntil + 300));
    }
  }
  if (g.stage != stage) {
    stage = g.stage;
    fprintf(stderr, "этап %d, %u мс, осталось %.1f с, обгонов %d\n", stage + 1, gameMillis(), g.left, g.passed);
  }
}
static void bot(BotIo& io) {
  RallyGame& live = s_game;
  static Eyes<RallyGame> eyes;
  static uint32_t next = 0;
  journal(live);
  if (botRestart(io, live.run)) return;
  RallyGame& g = eyes.look(live, io.ms);
  if (io.ms < next) return;
  const float clumsy = human.clumsy();
  next = io.ms + (uint32_t)(random(40, 90) + clumsy * 130);
  const float late = human.react / 1000;

  // цель — полоса, до которой доедем и в которой дальше всего никого не заденем
  static float target = 0;
  const float v = live.v, ahead = 4.0f - clumsy * 1.6f;       // на сколько секунд вперёд смотрит
  const float myX = g.x + g.slide * late * 0.6f;             // где машина, видно с опозданием, дорисовываем по рулю
  float best = -1e9f, pick = target;
  for (int lane = -1; lane <= 1; lane++) {
    float clear = ahead, x = myX;
    for (float t = 0; t < ahead && clear == ahead; t += 0.1f) {
      float step = lane * LANE - x;
      x += step > 0.85f ? 0.85f : step < -0.85f ? -0.85f : step;
      for (auto& o : g.traffic) {
        if (!o.on) continue;
        float z = o.d - g.dist - CAR_Z + (o.v - v) * (t + late);
        float side = o.x + (o.to > o.x ? 1 : o.to < o.x ? -1 : 0) * fminf(fabsf(o.to - o.x), 2.2f * t);
        if (fabsf(z) < 4 && fabsf(side - x) < TOUCH + 0.35f) clear = t;
      }
    }
    float score = clear * 10 - fabsf(lane * LANE - myX) + (lane * LANE == target ? 3 : 0) + random(0, 1 + (int)(clumsy * 90)) / 10.0f;
    if (score > best) { best = score; pick = lane * LANE; }
  }
  target = pick;
  s_target = target;
  // поворот виден заранее, но новичок его недооценивает
  float k = live.curve(live.dist + CAR_Z + v * 0.25f);
  float error = target - (myX + live.slide * 0.12f) + k * v * v * DRIFT * (0.45f - clumsy * 0.15f);
  float dead = 0.55f + clumsy * 0.5f;
  io.p1 = error > dead;
  io.p2 = error < -dead;
  bool straight = true;
  for (float z = 0; z < 90; z += 15) if (fabsf(live.curve(live.dist + z)) > 0.006f) straight = false;
  if (live.charge >= 1 && straight && best > 36 - clumsy * 16 && fabsf(error) < 2 && io.ms > live.boostUntil) io.p1 = io.p2 = true;
}
static BotReg s_reg("rally", bot);
