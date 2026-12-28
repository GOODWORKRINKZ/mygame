// Бот симулятора: ТРОН: выбирает, куда рулить, по тому, сколько путей там остаётся
#include <cmath>
#include <cstring>
#include "sim.h"
#define private public
#include "../../../src/games/tron.cpp"
#undef private

// Сколько пикселей проедет гонщик p: сначала руль first, через split — back
// (-1, 0 — прямо, частыми переключениями, +1).
static float survive(TronGame& g, int p, int first, int back, float split, float far) {
  float x = g.r[p].x, y = g.r[p].y, ang = g.r[p].ang;
  const Rider& o = g.r[1 - p];                               // соперник тоже едет: его путь впереди — уже стена
  const float ox = cosf(o.ang), oy = sinf(o.ang);
  for (float s = 0; s < far; s += 1.0f) {
    ang += (s < split ? first : back) * TURN / g.speed;
    x += cosf(ang);
    y += sinf(ang);
    if (g.solid((int)lroundf(x + cosf(ang) * 1.3f), (int)lroundf(y + sinf(ang) * 1.3f))) return s;
    float along = (x - o.x) * ox + (y - o.y) * oy, off = (x - o.x) * oy - (y - o.y) * ox;
    if (along > -3 && along < s + 6 && along < 40 && fabsf(off) < 3) return s;
  }
  return far;
}
static void journal(TronGame& g, const BotIo& io) {
  static uint32_t logged = 0;
  if (!hw.logSerial || !g.crashAt || logged == g.crashAt) return;
  logged = g.crashAt;
  for (int p = 0; p < 2; p++) {
    if (!g.r[p].dead) continue;
    int x = (int)lroundf(g.r[p].x + cosf(g.r[p].ang) * 1.3f), y = (int)lroundf(g.r[p].y + sinf(g.r[p].ang) * 1.3f);
    const char* what = x < 1 || x > AW - 2 || y < 1 || y > AH - 2 ? "wall"
                     : (g.trail[p][y][x >> 3] & (0x80 >> (x & 7))) ? "own" : "enemy";
    fprintf(stderr, "потеря: гонщик %d, %.1f с, %s\n", p, (g.crashAt - g.startAt) / 1000.0f, what);
  }
}
static void bot(BotIo& io) {
  TronGame& g = s_game;
  static uint32_t next[2] = {0, 0};
  bool* b[2] = { &io.p1, &io.p2 };
  journal(g, io);
  const float clumsy = human.clumsy();
  for (int p = 0; p < 2; p++) {
    if (io.ms < next[p]) continue;
    next[p] = io.ms + (uint32_t)(random(60, 130) + clumsy * 130);          // человек решает не чаще
    const float splits[4] = { 4, 9, 16, 28 }, far = 60 - clumsy * 24;
    float room[2];
    for (int a = 0; a < 2; a++) {
      room[a] = random(0, 100) / 10.0f * (1 + clumsy * 2) + (a == (int)*b[p] ? 3.0f : 0);
      for (float s : splits)
        for (int back = 0; back < 2; back++) room[a] += survive(g, p, a ? 1 : -1, back ? (a ? -1 : 1) : 0, s, far);
    }
    *b[p] = room[1] > room[0];
  }
}
static BotReg s_reg("tron", bot);
