// Бот симулятора: ЗМЕЙКА: волна от еды по полю
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/snake.cpp"
#undef private

static void plan(BotIo& io, SnakeGame& g) {
  static uint32_t busy = 0;
  static int planned = -1, headWas = -1;
  if (botRestart(io, s_game.run)) return;
  if (io.p1 || io.p2) { if (io.ms >= busy) io.p1 = io.p2 = false; return; }
  int head = g.by[0] * GW + g.bx[0];
  if (head == headWas) return;
  headWas = head;
  // волна от еды; звезда дороже
  static int16_t d[GH][GW];
  for (auto& r : d) for (auto& x : r) x = 9999;
  static int16_t q[GW * GH];
  int h = 0, t = 0;
  int fx = g.starX >= 0 ? g.starX : g.foodX, fy = g.starX >= 0 ? g.starY : g.foodY;
  d[fy][fx] = 0;
  q[t++] = (int16_t)(fy * GW + fx);
  while (h < t) {
    int c = q[h++], x = c % GW, y = c / GW;
    for (int k = 0; k < 4; k++) {
      int nx = (x + DX[k] + GW) % GW, ny = (y + DY[k] + GH) % GH;
      if (d[ny][nx] != 9999 || g.isWall(nx, ny) || g.onBody(nx, ny)) continue;
      d[ny][nx] = (int16_t)(d[y][x] + 1);
      q[t++] = (int16_t)(ny * GW + nx);
    }
  }
  int best = 0, bestV = 1 << 30;
  const int turns[3] = { 0, 1, 3 };
  for (int k : turns) {
    int dir = (g.dir + k) & 3, nx = (g.bx[0] + DX[dir] + GW) % GW, ny = (g.by[0] + DY[dir] + GH) % GH;
    if (g.isWall(nx, ny) || g.onBody(nx, ny)) continue;
    int v = d[ny][nx] == 9999 ? 5000 : d[ny][nx];
    if (v < bestV) { bestV = v; best = k; }
  }
  if (best && human.on() && random(100) < 5) best = 4 - best;            // перепутал лево и право
  if (best) { (best == 1 ? io.p1 : io.p2) = true; busy = io.ms + 40; }
  (void)planned;
}
static Eyes<SnakeGame> eyes;
static void bot(BotIo& io) {
  SnakeGame& g = s_game;
  if (human.on()) {                                          // яблоко на новом месте замечает не сразу
    SnakeGame& seen = eyes.look(s_game, io.ms);
    static SnakeGame mind;
    mind = s_game;
    mind.foodX = seen.foodX; mind.foodY = seen.foodY;
    mind.starX = seen.starX; mind.starY = seen.starY;
    plan(io, mind);
    return;
  }
  plan(io, g);
}
static BotReg s_reg("snake2d", bot);
