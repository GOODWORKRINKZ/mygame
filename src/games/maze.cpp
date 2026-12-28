#include "games.h"
#include "gfx.h"
#include "monsters.h"
#include "raycast.h"
#include <math.h>

// ============================================================
//  ЛАБИРИНТ — собери кристаллы и уйди от минотавра (1 игрок)
// ============================================================
//  Одна кнопка — поворот на 90 градусов, обе — бег. На изгибах коридора
//  герой сворачивает сам, решать нужно только на развилках.
//
//  Матрица — карта лабиринта: белое — ты, жёлтое — кристаллы, зелёное —
//  выход, красное — минотавр. На первых уровнях один светодиод — ровно
//  одна комната. Стрелка в жёлтой полосе показывает на ближайшую цель.
//  Минотавра сначала слышно и чувствуется: чем ближе, тем чаще сердце.

namespace {

const int MAX_ROOMS = 7;
const int MAX_N = MAX_ROOMS * 2 + 1;               // 15 блоков: карта влезает в байт
const int MAX_GEMS = 5;
const int DX[4] = { 1, 0, -1, 0 }, DY[4] = { 0, 1, 0, -1 };     // по часовой

int     s_rooms = 4, s_n = 9;
uint8_t s_wall[MAX_N * MAX_N];

uint8_t cellAt(int x, int y) {
  if (x < 0 || y < 0 || x >= s_n || y >= s_n) return 1;
  return s_wall[y * s_n + x];
}

const Note T_MAZE[] = {
  {220, 260}, {0, 60}, {262, 260}, {0, 60}, {247, 260}, {0, 60}, {208, 420}, {0, 200},
  {220, 260}, {0, 60}, {175, 260}, {0, 60}, {165, 620},
};
const MusicTrack MUSIC = makeTrack(T_MAZE);

class MazeGame : public Game {
public:
  const char* name() const override { return "ЛАБИРИНТ"; }
  const char* id() const override { return "maze2"; }
  const uint16_t* icon() const override { return ICON_MAZE; }
  const char* hint() const override { return "ОДНА=ПОВОРОТ ОБЕ=БЕЖАТЬ МАТРИЦА=КАРТА"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 190, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ = НАЛЕВО",
      "ЗЕЛЕНАЯ = НАПРАВО",
      "ОБЕ = БЕЖАТЬ",
      "БОЙСЯ МИНОТАВРА",
      "СОБЕРИ КРИСТАЛЛЫ",
      "И НАЙДИ ПОРТАЛ",
      "МАТРИЦА = КАРТА:",
      "БЕЛЫЙ ТЫ, КРАСНЫЙ ОН",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    level = 1;
    lives = 3;
    build(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "УРОВЕНЬ %d", level);
      if (run.result(in, c, "ЛАБИРИНТ", line, theme())) { reset(); playMusic(c); }
      return;
    }
    move(in, c);
    collect(c);
    if (run.over) return;
    hunt(c);
    if (run.over) return;
    render(c);
    oled(c);
  }

private:
  struct Gem { uint8_t x, y; bool on; };

  SoloRun   run;
  Ray::View v;
  int       level = 1, lives = 3;
  int       bx = 1, by = 1, dir = 0;               // блок и сторона света
  float     go = 0, ang = 0, angTo = 0, dist = 0;
  bool      stepping = false, wasBoth = false;
  float     solo[2] = {0, 0};
  int       queued = 0;                            // поворот, заказанный на бегу
  Gem       gems[MAX_GEMS];
  int       gemN = 0, gemGot = 0;
  int       exitX = 1, exitY = 1;
  bool      bull = false, bullSees = false;
  float     mx = 1, my = 1;
  int       wanderX = 1, wanderY = 1;
  uint8_t   path[MAX_N * MAX_N], bullPath[MAX_N * MAX_N];
  float     z[OLED_WIDTH];
  uint32_t  flowAt = 0, beatAt = 0, beatShow = 0, startedAt = 0, bannerUntil = 0, bullWakes = 0, hurtUntil = 0;

  // ---------------- генератор ----------------
  void build(uint32_t now) {
    s_rooms = 4 + (level - 1) / 2;
    if (s_rooms > MAX_ROOMS) s_rooms = MAX_ROOMS;
    s_n = s_rooms * 2 + 1;
    memset(s_wall, 1, sizeof s_wall);

    // случайный обход в глубину со стеком
    static uint8_t stack[MAX_ROOMS * MAX_ROOMS];
    int sp = 0;
    int cx = 0, cy = 0;
    s_wall[1 * s_n + 1] = 0;
    stack[sp++] = 0;
    while (sp > 0) {
      int cur = stack[sp - 1];
      cx = cur % s_rooms;
      cy = cur / s_rooms;
      int opts[4], n = 0;
      for (int d = 0; d < 4; d++) {
        int nx = cx + DX[d], ny = cy + DY[d];
        if (nx < 0 || ny < 0 || nx >= s_rooms || ny >= s_rooms) continue;
        if (s_wall[(ny * 2 + 1) * s_n + nx * 2 + 1]) opts[n++] = d;
      }
      if (!n) { sp--; continue; }
      int d = opts[random(n)];
      s_wall[(cy * 2 + 1 + DY[d]) * s_n + cx * 2 + 1 + DX[d]] = 0;
      cx += DX[d];
      cy += DY[d];
      s_wall[(cy * 2 + 1) * s_n + cx * 2 + 1] = 0;
      stack[sp++] = (uint8_t)(cy * s_rooms + cx);
    }
    // кольцевые проходы: от минотавра должно быть куда бежать
    for (int k = 0, t = 0; k < s_rooms && t < 200; t++) {
      int x = (int)random(1, s_n - 1), y = (int)random(1, s_n - 1);
      if (((x ^ y) & 1) == 0 || !s_wall[y * s_n + x]) continue;
      s_wall[y * s_n + x] = 0;
      k++;
    }

    bx = by = 1;
    dir = s_wall[1 * s_n + 2] ? 1 : 0;
    ang = angTo = dir * 1.5707963f;
    go = 0;
    stepping = false;
    queued = 0;

    // выход — в самой дальней комнате, кристаллы — по случайным
    Ray::flow(cellAt, s_n, s_n, bx, by, path);
    int far = -1;
    for (int y = 0; y < s_rooms; y++)
      for (int x = 0; x < s_rooms; x++) {
        int d = path[(y * 2 + 1) * s_n + x * 2 + 1];
        if (d != Ray::FAR && d > far) { far = d; exitX = x * 2 + 1; exitY = y * 2 + 1; }
      }
    gemN = 2 + level / 2;
    if (gemN > MAX_GEMS) gemN = MAX_GEMS;
    gemGot = 0;
    for (int i = 0; i < gemN; i++) {
      for (int t = 0; t < 200; t++) {
        int x = (int)random(s_rooms) * 2 + 1, y = (int)random(s_rooms) * 2 + 1;
        bool busy = (x == exitX && y == exitY) || path[y * s_n + x] < 3;
        for (int k = 0; k < i; k++) if (gems[k].x == x && gems[k].y == y) busy = true;
        gems[i] = { (uint8_t)x, (uint8_t)y, true };
        if (!busy) break;
      }
    }
    bull = level >= 2;
    mx = exitX + 0.5f;
    my = exitY + 0.5f;
    wanderX = exitX;
    wanderY = exitY;
    bullWakes = now + (level < 4 ? 9000 : 6000);
    startedAt = now;
    bannerUntil = now + 1400;
    flowAt = beatAt = 0;
    place();
  }

  void place() {
    v.x = bx + 0.5f + DX[dir] * go;
    v.y = by + 0.5f + DY[dir] * go;
    v.a = ang;
  }

  // ---------------- движение по блокам ----------------
  bool open(int d) const { return !cellAt(bx + DX[d & 3], by + DY[d & 3]); }

  void turn(int s, Ctx& c) {
    dir = (dir + s + 4) & 3;
    angTo += s * 1.5707963f;
    c.out.tone(320, 12);
  }

  void move(const Inputs& in, Ctx& c) {
    bool r = in.p1.held, l = in.p2.held;
    const BtnState* b[2] = { &in.p1, &in.p2 };
    for (int i = 0; i < 2; i++) {
      bool alone = b[i]->held && !b[1 - i]->held;
      float was = solo[i];
      if (alone) solo[i] += c.dt * 1000.0f;
      // 70 мс — вдруг это начало "обеих"; сразу после бега ждём дольше
      float first = wasBoth ? 170.0f : 70.0f;
      if (alone && was < first && solo[i] >= first) queued = i ? -1 : 1;
      if (alone && solo[i] >= first + 380.0f) { solo[i] = first; queued = i ? -1 : 1; }
      if (!b[i]->held) {
        if (b[i]->released && was > 0 && was < 70.0f && !wasBoth) queued = i ? -1 : 1;
        solo[i] = 0;
      }
    }
    if (r && l) { wasBoth = true; solo[0] = solo[1] = 0; queued = 0; }
    if (!r && !l) wasBoth = false;

    // довернуть взгляд
    float da = angTo - ang;
    float step = 10.0f * c.dt;
    ang = fabsf(da) <= step ? angTo : ang + (da > 0 ? step : -step);

    if (!stepping) {
      if (queued) { turn(queued, c); queued = 0; }
      else if (r && l && fabsf(angTo - ang) < 0.5f) {
        if (open(dir)) stepping = true;
        else {
          bool lo = open(dir + 3), ro = open(dir + 1);
          if (lo != ro) turn(ro ? 1 : -1, c);        // изгиб коридора — сворачиваем сами
          else if (in.p1.pressed || in.p2.pressed) { c.out.tone(110, 40); c.out.buzz(20); }
        }
      }
    }
    if (stepping && !(r && l) && go < 0.42f) {
      // отпустил сразу после развилки — вернуть к ней, а не тащить дальше
      go -= 3.6f * c.dt;
      if (go <= 0) { go = 0; stepping = false; }
    } else if (stepping) {
      float s = 2.7f * c.dt;
      go += s;
      dist += s;
      if (go >= 1.0f) {
        go = 0;
        bx += DX[dir];
        by += DY[dir];
        stepping = false;
        c.out.tone(90, 6);
        if (r && l && open(dir)) { stepping = true; }
      }
    }
    place();
  }

  // ---------------- кристаллы и выход ----------------
  void collect(Ctx& c) {
    for (int i = 0; i < gemN; i++) {
      if (!gems[i].on) continue;
      if (fabsf(gems[i].x + 0.5f - v.x) + fabsf(gems[i].y + 0.5f - v.y) > 0.5f) continue;
      gems[i].on = false;
      gemGot++;
      run.score += 10;
      c.out.sfx(Sfx::Pickup);
      c.out.buzz(40);
      c.fx.flash(rgb(180, 130, 0), 220);
      if (gemGot == gemN) c.out.slide(300, 1200, 400);
    }
    if (gemGot < gemN || fabsf(exitX + 0.5f - v.x) + fabsf(exitY + 0.5f - v.y) > 0.5f) return;
    int sec = (int)((c.now - startedAt) / 1000);
    run.score += 20 + level * 10 + max(0, 30 - sec / 2);
    level++;
    c.out.sfx(Sfx::LevelUp);
    c.fx.flash(rgb(0, 200, 90), 350);
    build(c.now);
  }

  // ---------------- минотавр ----------------
  void hunt(Ctx& c) {
    if (!bull) return;
    if (c.now >= flowAt) {
      flowAt = c.now + 200;
      Ray::flow(cellAt, s_n, s_n, (int)v.x, (int)v.y, path);
      Ray::flow(cellAt, s_n, s_n, wanderX, wanderY, bullPath);
    }
    int cell = (int)my * s_n + (int)mx;
    int away = path[cell];
    if (c.now < bullWakes) return;

    Ray::View eye;
    eye.x = mx;
    eye.y = my;
    bool sees = Ray::sees(eye, v.x, v.y, cellAt);
    if (sees && !bullSees) { c.out.slide(140, 60, 420); c.out.buzz(120); }
    bullSees = sees;
    bool chase = sees || away < 4 + level;
    const uint8_t* map = chase ? path : bullPath;
    if (!chase && (int)mx == wanderX && (int)my == wanderY) {
      wanderX = (int)random(s_rooms) * 2 + 1;
      wanderY = (int)random(s_rooms) * 2 + 1;
      flowAt = 0;
    }

    // к середине соседнего блока, который ближе к цели
    int fx = (int)mx, fy = (int)my;
    float tx = fx + 0.5f, ty = fy + 0.5f;
    uint8_t best = map[cell];
    for (int d = 0; d < 4; d++) {
      int nx = fx + DX[d], ny = fy + DY[d];
      if (cellAt(nx, ny)) continue;
      uint8_t nd = map[ny * s_n + nx];
      if (nd < best) { best = nd; tx = nx + 0.5f; ty = ny + 0.5f; }
    }
    if (chase && away <= 1) { tx = v.x; ty = v.y; }
    float speed = (0.95f + 0.09f * level) * (sees ? 1.25f : 1.0f);
    if (speed > 2.3f) speed = 2.3f;
    float dx = tx - mx, dy = ty - my;
    float m = sqrtf(dx * dx + dy * dy);
    if (m > 0.01f) {
      float s = speed * c.dt;
      if (s > m) s = m;
      mx += dx / m * s;
      my += dy / m * s;
    }

    // сердце: ближе — чаще
    if (away < 9 && c.now >= beatAt) {
      beatAt = c.now + 260 + (uint32_t)away * 110;
      beatShow = c.now + 130;
      c.out.tone(62, 45);
      c.out.buzz((uint16_t)(15 + (9 - away) * 4));
    }

    float px = mx - v.x, py = my - v.y;
    if (px * px + py * py > 0.36f) return;
    lives--;
    hurtUntil = c.now + 500;
    c.out.sfx(Sfx::Explode);
    c.out.buzzPattern(3, 120, 60);
    c.fx.flash(rgb(220, 0, 0), 400);
    if (lives <= 0) { run.finish(c); return; }
    // отбросило в дальний угол
    int far = -1;
    for (int y = 1; y < s_n; y += 2)
      for (int x = 1; x < s_n; x += 2) {
        int d = path[y * s_n + x];
        if (d != Ray::FAR && d > far) { far = d; mx = x + 0.5f; my = y + 0.5f; }
      }
    bullWakes = c.now + 3500;
    bullSees = false;
  }

  // ---------------- лента: карта ----------------
  void dot(LedStrip& L, float x, float y, Color c) const {
    float k = (MATRIX_SIZE - 1.0f) / (s_n - 3.0f);
    float gx = (x - 1.5f) * k, gy = (y - 1.5f) * k;
    if (s_rooms > 4) { gx = roundf(gx); gy = roundf(gy); }
    L.addAAXY(MATRIX_COL0 + gx, gy, c);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    L.fillRect(MATRIX_COL0, 0, MATRIX_SIZE, MATRIX_SIZE, rgb(2, 2, 6));
    bool all = gemGot == gemN;
    uint8_t slow = sin8((uint8_t)(c.now / 6));
    for (int i = 0; i < gemN; i++)
      if (gems[i].on) dot(L, gems[i].x + 0.5f, gems[i].y + 0.5f, colScale(rgb(255, 150, 0), (uint8_t)(70 + slow / 4)));
    dot(L, exitX + 0.5f, exitY + 0.5f, all ? colScale(rgb(0, 255, 90), (uint8_t)(80 + sin8((uint8_t)(c.now / 2)) / 2)) : rgb(0, 26, 8));
    if (bull && c.now >= bullWakes) dot(L, mx, my, rgb(255, 0, 0));
    // я: белая точка и слабый луч туда, куда смотрю
    dot(L, v.x, v.y, ((c.now / 160) & 1) ? rgb(255, 255, 255) : rgb(120, 120, 140));
    float k = 2.0f * s_rooms / 4.0f;
    float bxx = v.x + cosf(ang) * k, byy = v.y + sinf(ang) * k;
    if (bxx > 1 && byy > 1 && bxx < s_n - 1 && byy < s_n - 1) dot(L, bxx, byy, rgb(18, 18, 26));

    // рукава: синий — кристаллы, зелёный — сердце
    int away = path[(int)my * s_n + (int)mx];
    float fear = bull && c.now >= bullWakes ? 1.0f - away / 12.0f : 0;
    for (int i = 0; i < 8; i++) {
      L.set(ARM_P2, i, i * gemN < gemGot * 8 ? rgb(200, 130, 0) : rgb(6, 4, 0));
      Color h = rgb(5, 0, 2);
      if (fear > 0 && i >= 8 - fear * 9) h = c.now < beatShow ? rgb(255, 0, 20) : rgb(50, 0, 6);
      L.set(ARM_P1, i, h);
    }
  }

  // ---------------- экран ----------------
  void portal(uint8_t* buf, int bob, uint32_t now) {
    int sx;
    float depth;
    if (!Ray::project(v, exitX + 0.5f, exitY + 0.5f, sx, depth)) return;
    bool all = gemGot == gemN;
    float R = Ray::WALL_H * 0.36f / depth;
    if (R < 1.5f) return;
    int cy = Ray::HORIZON + bob;
    for (int dx = -(int)R; dx <= (int)R; dx++) {
      int x = sx + dx;
      if (x < 0 || x >= OLED_WIDTH || z[x] < depth) continue;
      float e = R * R - dx * dx;
      int hgt = (int)sqrtf(e > 0 ? e : 0);
      int y0 = cy - hgt, y1 = cy + hgt;
      Gfx::vspan(buf, x, y0 < Ray::Y0 ? Ray::Y0 : y0, y1, 0);
      // кольца бегут к центру, пока портал открыт
      float phase = all ? 1.0f - (now % 700) / 700.0f : 0.0f;
      for (int k = 0; k < 4; k++) {
        float r = R * (k + phase) / 3.0f;
        if (r > R || r < fabsf((float)dx)) continue;
        int h = (int)sqrtf(r * r - dx * dx);
        if (!all && ((dx + k) & 1)) continue;               // закрыт — кольца тусклые
        if (cy - h >= Ray::Y0) Gfx::pixel(buf, x, cy - h);
        Gfx::pixel(buf, x, cy + h);
      }
    }
  }

  void arrow(Adafruit_SSD1306& g, int cx, int cy, float a, bool solid) {
    float cs = cosf(a), sn = sinf(a);
    auto P = [&](float f, float s, int& x, int& y) { x = cx + (int)lroundf(cs * f - sn * s); y = cy + (int)lroundf(sn * f + cs * s); };
    int x0, y0, x1, y1, x2, y2, x3, y3;
    P(7, 0, x0, y0);
    P(-5, 5, x1, y1);
    P(-2, 0, x2, y2);
    P(-5, -5, x3, y3);
    if (solid) {
      g.fillTriangle(x0, y0, x1, y1, x2, y2, SSD1306_WHITE);
      g.fillTriangle(x0, y0, x3, y3, x2, y2, SSD1306_WHITE);
    } else {
      g.drawLine(x0, y0, x1, y1, SSD1306_WHITE);
      g.drawLine(x1, y1, x2, y2, SSD1306_WHITE);
      g.drawLine(x2, y2, x3, y3, SSD1306_WHITE);
      g.drawLine(x3, y3, x0, y0, SSD1306_WHITE);
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    uint8_t* buf = g.getBuffer();
    c.dpy.clear();
    int bob = stepping ? (int)lroundf(sinf(dist * 9.4f) * 1.3f) : 0;
    Ray::scene(buf, v, cellAt, z, bob);

    // дальние первыми: портал, кристаллы, минотавр
    float order[MAX_GEMS + 2];
    int8_t what[MAX_GEMS + 2];
    int n = 0;
    auto put = [&](float x, float y, int id) {
      float d = (x - v.x) * (x - v.x) + (y - v.y) * (y - v.y);
      int k = n++;
      while (k > 0 && order[k - 1] < d) { order[k] = order[k - 1]; what[k] = what[k - 1]; k--; }
      order[k] = d;
      what[k] = (int8_t)id;
    };
    put(exitX + 0.5f, exitY + 0.5f, 100);
    for (int i = 0; i < gemN; i++) if (gems[i].on) put(gems[i].x + 0.5f, gems[i].y + 0.5f, i);
    bool awake = bull && c.now >= bullWakes;
    if (awake) put(mx, my, 101);
    for (int k = 0; k < n; k++) {
      if (what[k] == 100) portal(buf, bob, c.now);
      else if (what[k] == 101) Ray::sprite(buf, v, z, mx, my, SPR_BULL, 0.95f, 0.03f * fabsf(sinf(c.now * 0.008f)), bob);
      else {
        const Gem& e = gems[what[k]];
        Ray::sprite(buf, v, z, e.x + 0.5f, e.y + 0.5f, SPR_GEM, 0.45f, 0.18f + 0.05f * sinf(c.now * 0.004f + what[k]), bob);
      }
    }
    if (c.now < hurtUntil && ((c.now / 60) & 1)) g.drawRect(0, 16, 128, 48, SSD1306_WHITE);

    // ---- жёлтая полоса: кристаллы, стрелка, жизни ----
    char t[48];
    Gfx::sprite16(g, SPR_GEM, 0, 1);
    snprintf(t, sizeof t, "%d/%d", gemGot, gemN);
    c.dpy.text(17, 1, t, 2);
    float tx = exitX + 0.5f, ty = exitY + 0.5f, bestD = 1e9f;
    if (gemGot < gemN)
      for (int i = 0; i < gemN; i++) {
        if (!gems[i].on) continue;
        float d = (gems[i].x + 0.5f - v.x) * (gems[i].x + 0.5f - v.x) + (gems[i].y + 0.5f - v.y) * (gems[i].y + 0.5f - v.y);
        if (d < bestD) { bestD = d; tx = gems[i].x + 0.5f; ty = gems[i].y + 0.5f; }
      }
    arrow(g, 70, 7, atan2f(ty - v.y, tx - v.x) - v.a - 1.5708f, gemGot == gemN);
    for (int i = 0; i < 3; i++) {
      int x = 98 + i * 11;
      if (i < lives) {
        g.fillCircle(x, 3, 2, SSD1306_WHITE);
        g.fillCircle(x + 4, 3, 2, SSD1306_WHITE);
        g.fillTriangle(x - 2, 4, x + 6, 4, x + 2, 9, SSD1306_WHITE);
      } else {
        g.drawPixel(x + 2, 5, SSD1306_WHITE);
      }
    }
    if (c.now < bannerUntil) {
      snprintf(t, sizeof t, "УРОВЕНЬ %d", level);
      int w = Display::textWidth(t, 1) + 10;
      g.fillRect(64 - w / 2, 34, w, 13, SSD1306_WHITE);
      g.setTextColor(SSD1306_BLACK);
      c.dpy.textCentered(37, t, 1);
      g.setTextColor(SSD1306_WHITE);
    }
    c.dpy.flush();
  }
};

MazeGame s_game;
}  // namespace

Game* gameMaze() { return &s_game; }
