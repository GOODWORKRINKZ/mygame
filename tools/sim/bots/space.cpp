// Бот симулятора: КОСМОС: держится под врагом, ищет просвет между пулями, бросает бомбы
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/space.cpp"
#undef private

static Eyes<SpaceGame> eyes;
static uint32_t g_now = 0;                                   // время того кадра, на который он смотрит

// Сколько угроз упадёт в точку x, если дойти туда и стоять.
static float danger(const SpaceGame& g, float x) {
  float sum = 0;
  for (auto& s : g.shots) {
    if (!s.on || !s.foe || s.vy <= 0) continue;
    float t = (SHIP_Y - s.y) / s.vy;
    if (t < -0.1f || t > 1.3f) continue;
    float miss = fabsf(s.x + s.vx * t - x);
    if (miss < 9) sum += (9 - miss) / 9 * (1.6f - t);
  }
  if (const auto* b = g.boss())                              // замах видно: веер летит по известным линиям
    if (g.aiming(g_now)) {
      float t = 18.0f / g.fanSpeed();
      for (int i = -g.fan(); i <= g.fan(); i++) {
        float miss = fabsf(b->x + i * 8 + i * 19.0f * t - x);
        if (miss < 9) sum += (9 - miss) / 9;
      }
    }
  for (auto& f : g.foes) {
    if (!f.on || (f.mode != DIVE && f.mode != ROCK) || f.y < 24) continue;
    float miss = fabsf(f.x - x);
    if (miss < 14) sum += (14 - miss) / 14 * (f.y - 20) / 30;
  }
  return sum;
}
// sim run space --log: на чём теряются жизни.
static void report(const BotIo& io) {
  static int was = 3;
  if (hw.logSerial && s_game.lives < was) {
    static const char* MODE[] = { "FORM", "LOOP", "DIVE", "ROCK", "BOSS" };
    const char* why = "прорыв";
    float best = 16;
    for (auto& s : s_game.shots) if (s.foe && fabsf(s.x - s_game.x) < 7 && fabsf(s.y - SHIP_Y) < 6) why = "пуля";
    if (!strcmp(why, "прорыв"))
      for (auto& f : s_game.foes) {
        float d = hypotf(f.x - s_game.x, f.y - SHIP_Y);
        if (d < best) { best = d; why = MODE[f.mode]; }
      }
    fprintf(stderr, "потеря: волна %d, %s, %u мс\n", s_game.wave, why, io.ms);
  }
  was = s_game.lives;
}
static void bot(BotIo& io) {
  io.p1 = io.p2 = false;
  report(io);
  if (botRestart(io, s_game.run)) return;
  SpaceGame& g = eyes.look(s_game, io.ms);
  g_now = io.ms - (uint32_t)human.react;
  if (human.on()) {                                          // полёт пули глаз достраивает сам
    for (auto& s : g.shots) { s.x += s.vx * human.react / 1000.0f; s.y += s.vy * human.react / 1000.0f; }
    g.x = s_game.x;
    g.bombs = s_game.bombs;
  }
  float aim = g.x, best = 1e9f;
  for (auto& f : g.foes) {
    if (!f.on || f.y < SKY - 6) continue;
    float d = fabsf(f.x - g.x) - f.y;
    if (d < best) { best = d; aim = f.x + (f.mode == FORM ? g.formV * 0.4f : 0); }
  }
  for (auto& p : g.perks) if (p.on && p.y > 30) aim = p.x;
  float want = g.x, low = 1e9f;
  for (float x = 6; x <= 121; x += 3) {
    float cost = danger(g, x) * 60 + fabsf(x - aim) * 0.5f + fabsf(x - g.x) * 0.2f;
    if (cost < low) { low = cost; want = x; }
  }
  if (danger(g, want) > 1.2f && g.bombs > 0 && io.skill > 0.5f) { io.p1 = io.p2 = true; return; }
  if (io.skill < 1 && (io.ms / 300) % 10 >= (uint32_t)(io.skill * 10)) return;
  if (want > g.x + 3) io.p1 = true;
  if (want < g.x - 3) io.p2 = true;
}
static BotReg s_reg("space", bot);
