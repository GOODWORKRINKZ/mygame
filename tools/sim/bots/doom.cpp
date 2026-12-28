// Бот симулятора: ДУМ: крутится к ближайшему демону и подходит
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/doom.cpp"
#undef private

static Eyes<DoomGame> eyes;
static void bot(BotIo& io) {
  io.p1 = io.p2 = false;
  if (botRestart(io, s_game.run)) return;
  DoomGame& g = eyes.look(s_game, io.ms);
  if (human.on()) g.v = s_game.v;                            // свой поворот чувствует, врагов видит с задержкой
  // цель: ближайший видимый демон, иначе аптечка, иначе — по карте расстояний к ближайшему
  float best = 1e9f, tx = 0, ty = 0;
  bool any = false;
  for (auto& f : g.foes) {
    if (!f.on || f.dying) continue;
    float d = hypotf(f.x - g.v.x, f.y - g.v.y);
    if (!Ray::sees(g.v, f.x, f.y, cellAt)) d += 20;
    if (d < best) { best = d; tx = f.x; ty = f.y; any = true; }
  }
  bool see = any && best < 20;
  if (g.hp < 55 || !see)
    for (auto& i : g.items) if (i.on && Ray::sees(g.v, i.x, i.y, cellAt)) { tx = i.x; ty = i.y; best = 0; see = false; any = true; }
  float want;
  if (any && (see || best == 0)) want = atan2f(ty - g.v.y, tx - g.v.x);
  else {                                            // патруль: вперёд, у стены — вправо
    static float home = 0;
    if (Ray::cast(g.v, g.v.a, cellAt) < 1.6f) home = g.v.a + 1.2f;
    else if ((io.ms / 900) % 3 == 0) home = g.v.a;
    want = home;
  }
  float rel = Ray::wrap(want - g.v.a);
  float dead = see ? 0.10f : 0.25f;
  if (rel > dead) io.p1 = true;
  else if (rel < -dead) io.p2 = true;
  else if (!see || best > 4.5f) io.p1 = io.p2 = true;
  // слабый игрок периодически теряется
  if (io.skill < 1 && (io.ms / 400) % 10 >= (uint32_t)(io.skill * 10)) io.p1 = io.p2 = false;
}
static BotReg s_reg("doom2", bot);
