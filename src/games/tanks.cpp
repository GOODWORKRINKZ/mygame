#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ТАНКИ — бой сверху (2 игрока)
// ============================================================
//  Пока кнопка отпущена, танк крутится на месте. Нажал — замер и
//  смотрит, куда смотрел: быстро отпустил — выстрел, держишь — едешь.
//  После каждого нажатия башня крутится в другую сторону: промахнулся
//  на волосок — цель тут же вернётся под пунктир прицела.
//  Снаряд один раз отскакивает от стали и разбивает кирпич, поэтому
//  можно стрелять из-за угла (и попасть в себя). Карта каждый раунд
//  новая, но всегда одинакова для обоих: она симметрична. Затянули
//  раунд — броня держит одно попадание, а стены рушатся пара за парой,
//  пока прятаться не станет негде.

namespace {

const int   AW = OLED_WIDTH, AH = Gfx::H, AY = Gfx::TOP;
const int   CELL = 8, GW = AW / CELL, GH = AH / CELL;     // 16 x 6
const float SPIN = 2.35f, DRIVE = 27.0f, SHELL = 82.0f;
const uint32_t TAP_MS = 170, RELOAD_MS = 420;
const float ASSIST = 0.09f;                  // на столько радиан снаряд сам доворачивает к цели
const int   HP = 3, MAX_SHELLS = 6;
const uint32_t RUST_MS = 20000, CRUMBLE_MS = 900;     // с 20-й секунды: броня на одно попадание, стены сыплются

const Note T_TANKS[] = {
  {131, 110}, {131, 110}, {0, 110}, {131, 110}, {156, 220}, {131, 110}, {117, 110},
  {131, 110}, {131, 110}, {0, 110}, {131, 110}, {175, 220}, {156, 110}, {117, 110},
};
const MusicTrack MUSIC = makeTrack(T_TANKS);

struct Tank  { float x, y, ang; int hp; uint32_t reload, hurt, dead; bool driving; int8_t spin; };
struct Shell { float x, y, vx, vy; int8_t owner; uint8_t bounces; uint32_t born; bool on; };

class TanksGame : public Game {
public:
  const char* name() const override { return "ТАНКИ"; }
  const char* id() const override { return "tanks"; }
  const uint16_t* icon() const override { return ICON_TANKS; }
  const char* hint() const override { return "ТАП - ОГОНЬ ДЕРЖИ - ВПЕРЕД"; }
  Color theme() const override { return rgb(255, 190, 40); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "ТАП = ВЫСТРЕЛ",
      "ДЕРЖИ = ЕДЕШЬ",
      "КРУТИТСЯ САМ, КАЖДЫЙ",
      "РАЗ В ДРУГУЮ СТОРОНУ",
      "СНАРЯД ОТСКОЧИТ РАЗ",
      "КИРПИЧ ЛОМАЕТСЯ",
      "3 ПОПАДАНИЯ = РАУНД",
      "СИНИЙ - ЗАКРАШЕН",
      "ЧЕРЕЗ 20 С - ДО 1",
      "ПУЛИ, СТЕНЫ РУШАТСЯ",
      "МАТЧ ДО 3 ПОБЕД",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override { m.reset(); newRound(gameMillis()); }

  void update(const Inputs& in, Ctx& c) override {
    if (!m.playing()) {
      if (m.tick(c.now)) { newRound(c.now); playMusic(c); }
      else {
        drawCelebration(c, m.winner, m.over());
        oled(c);
        return;
      }
    }
    if (c.now < startAt) { render(c); oled(c); return; }

    const BtnState* btn[2] = { &in.p1, &in.p2 };
    for (int p = 0; p < 2; p++) {
      Tank& t = tank[p];
      if (t.dead) continue;
      const BtnState& b = *btn[p];
      t.driving = b.held && b.heldMs >= TAP_MS;
      if (t.driving) drive(t, c.dt);
      else if (!b.held) t.ang += t.spin * SPIN * c.dt;
      if (b.released) {
        if (b.lastHeldMs < TAP_MS) fire(p, c);
        t.spin = (int8_t)-t.spin;
      }
    }
    if (!rust && c.now - startAt > RUST_MS) {
      rust = true;
      for (auto& t : tank) if (t.hp > 1) t.hp = 1;
      c.out.melody(ALARM, 4);
      c.out.buzz(200);
      c.fx.flash(rgb(200, 60, 0), 400);
      crumbleAt = c.now + CRUMBLE_MS;
    }
    if (rust && c.now >= crumbleAt) crumble(c);
    moveShells(c);

    if (tank[0].dead || tank[1].dead) {
      uint32_t d = tank[0].dead ? tank[0].dead : tank[1].dead;
      if (c.now - d > 800) {
        if (tank[0].dead && tank[1].dead) { newRound(c.now); playMusic(c); }
        else m.winRound(tank[0].dead ? 2 : 1, c.now, c);
      }
    }
    render(c);
    oled(c);
  }

  // Консоль стреляет, когда башня проходит через соперника, а если его не
  // видно — едет туда, где просторно и ближе к нему. Сильная ещё и уезжает
  // из-под снаряда.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.busy(c.now) || c.now < startAt || tank[p].dead) return me.down;
    const Tank& t = tank[p];
    const Tank& o = tank[1 - p];
    if (const Shell* s = threat(p)) {
      if (me.seen != s->born) { me.seen = s->born; me.planAt = random(100) < rival.scale(-20, 95); }
      float side = (cosf(t.ang) * s->vy - sinf(t.ang) * s->vx) / SHELL;         // насколько поперёк стоим
      if (me.planAt && fabsf(side) > 0.5f) { me.press(c.now, 460, 60); return true; }
    }
    if (c.now >= t.reload && reaches(p, t.ang + me.err)) {
      me.press(c.now, 70, (uint32_t)rival.scale(1700, 120));
      me.err = gauss(rival.scale(0.42f, 0.03f));
      return true;
    }
    float off = fabsf(remainderf(atan2f(o.y - t.y, o.x - t.x) - t.ang, 6.28319f));
    if (random(1000) >= (off < 0.9f ? 150 : off < 1.8f ? 24 : 3)) return false;
    float cs = cosf(t.ang), sn = sinf(t.ang), room = 0;
    while (room < 40 && !blocked(t.x + cs * (room + 2), t.y + sn * (room + 2))) room += 2;
    if (room < 12) return false;
    me.press(c.now, TAP_MS + (uint32_t)(room / DRIVE * 1000 * random(50, 95) / 100), (uint32_t)rival.scale(500, 200));
    return true;
  }

private:
  const Shell* threat(int p) const {           // чужой снаряд, который попадёт, если стоять
    for (auto& s : sh) {
      if (!s.on || s.owner == p) continue;
      float dx = tank[p].x - s.x, dy = tank[p].y - s.y;
      float along = (dx * s.vx + dy * s.vy) / SHELL, off = (dx * s.vy - dy * s.vx) / SHELL;
      if (along > 12 && along < 75 && fabsf(off) < 5.5f) return &s;
    }
    return nullptr;
  }
  bool reaches(int p, float ang) const {       // долетит ли снаряд до соперника; кирпич не помеха
    const Tank& o = tank[1 - p];
    float x = tank[p].x, y = tank[p].y, dx = cosf(ang) * 2, dy = sinf(ang) * 2;
    for (int i = 0; i < 68; i++) {
      x += dx;
      y += dy;
      if (at(x, y) == 1) return false;
      if ((x - o.x) * (x - o.x) + (y - o.y) * (y - o.y) < 16.0f) return true;
    }
    return false;
  }

  Match    m;
  Tank     tank[2];
  Shell    sh[MAX_SHELLS];
  uint8_t  map[GH][GW];                      // 0 пусто, 1 сталь, 2 кирпич
  uint32_t startAt = 0, crumbleAt = 0;
  bool     rust = false;
  static const Note ALARM[4];

  void newRound(uint32_t now) {
    rust = false;
    // случайная половина и её отражение относительно центра
    memset(map, 0, sizeof map);
    for (int n = 0; n < 9; n++) {
      int x = (int)random(2, GW / 2 + 1), y = (int)random(0, GH);
      if (x < 4 && y >= 1 && y <= 4) continue;            // не запираем старт
      uint8_t k = random(100) < 45 ? 1 : 2;
      map[y][x] = k;
      map[GH - 1 - y][GW - 1 - x] = k;
    }
    tank[0] = { AW - 12.0f, AH / 2.0f, 3.14159f, HP, 0, 0, 0, false, 1 };
    tank[1] = { 12.0f,      AH / 2.0f, 0.0f,     HP, 0, 0, 0, false, 1 };
    for (auto& s : sh) s.on = false;
    startAt = now + 1500;
  }

  void crumble(Ctx& c) {                       // случайный блок и его отражение
    crumbleAt = c.now + CRUMBLE_MS;
    int from = (int)random(GW * GH);
    for (int i = 0; i < GW * GH; i++) {
      int k = (from + i) % (GW * GH), x = k % GW, y = k / GW;
      if (!map[y][x]) continue;
      map[y][x] = map[GH - 1 - y][GW - 1 - x] = 0;
      c.out.tone(90, 60);
      c.out.buzz(20);
      return;
    }
  }

  uint8_t at(float x, float y) const {
    if (x < 1 || y < 1 || x > AW - 2 || y > AH - 2) return 1;
    return map[(int)y / CELL][(int)x / CELL];
  }
  bool blocked(float x, float y) const {
    const float R = 3.4f;
    return at(x - R, y - R) || at(x + R, y - R) || at(x - R, y + R) || at(x + R, y + R);
  }

  void drive(Tank& t, float dt) {
    float nx = t.x + cosf(t.ang) * DRIVE * dt, ny = t.y + sinf(t.ang) * DRIVE * dt;
    Tank& o = &t == &tank[0] ? tank[1] : tank[0];
    float dx = nx - o.x, dy = ny - o.y;
    if (!o.dead && dx * dx + dy * dy < 64.0f) return;     // танки друг сквозь друга не ездят
    if (!blocked(nx, t.y)) t.x = nx;
    if (!blocked(t.x, ny)) t.y = ny;
  }

  void fire(int p, Ctx& c) {
    Tank& t = tank[p];
    if (c.now < t.reload) { c.out.tone(180, 15); return; }
    int mine = 0;
    Shell* slot = nullptr;
    for (auto& s : sh) {
      if (s.on && s.owner == p) mine++;
      if (!s.on && !slot) slot = &s;
    }
    if (!slot || mine >= 2) return;
    float ang = t.ang, off = remainderf(atan2f(tank[1 - p].y - t.y, tank[1 - p].x - t.x) - ang, 6.28319f);
    if (fabsf(off) < 0.25f) ang += constrain(off, -ASSIST, ASSIST);          // помогаем только почти точным
    float cs = cosf(ang), sn = sinf(ang);
    *slot = { t.x + cs * 6, t.y + sn * 6, cs * SHELL, sn * SHELL, (int8_t)p, 0, c.now, true };
    t.reload = c.now + RELOAD_MS;
    c.out.slide(p ? 700 : 900, 160, 80);
    c.out.buzz(25);
  }

  void hit(int p, Ctx& c) {
    Tank& t = tank[p];
    t.hp--;
    t.hurt = c.now + 500;
    c.out.sfx(Sfx::Hit);
    c.fx.flash(rgb(140, 40, 0), 140);
    if (t.hp <= 0) {
      t.dead = c.now;
      c.out.musicStop();
      c.out.sfx(Sfx::Explode);
      c.out.buzz(200);
    }
  }

  void moveShells(Ctx& c) {
    for (auto& s : sh) {
      if (!s.on) continue;
      int n = (int)ceilf(SHELL * c.dt / 1.5f);
      for (int k = 0; k < n && s.on; k++) {
        float dt = c.dt / n;
        float nx = s.x + s.vx * dt, ny = s.y + s.vy * dt;
        uint8_t ax = at(nx, s.y), ay = at(s.x, ny);
        if (ax || ay) {
          bool brick = false;
          if (ax == 2) { map[(int)s.y / CELL][(int)nx / CELL] = 0; brick = true; }
          if (ay == 2) { map[(int)ny / CELL][(int)s.x / CELL] = 0; brick = true; }
          if (brick) { s.on = false; c.out.tone(120, 40); break; }
          if (s.bounces++ >= 1) { s.on = false; break; }
          if (ax) s.vx = -s.vx;
          if (ay) s.vy = -s.vy;
          c.out.tone(1500, 12);
          continue;
        }
        s.x = nx;
        s.y = ny;
        for (int p = 0; p < 2; p++) {
          if (tank[p].dead || (p == s.owner && c.now - s.born < 180)) continue;
          float dx = s.x - tank[p].x, dy = s.y - tank[p].y;
          if (dx * dx + dy * dy < 18.0f) { s.on = false; hit(p, c); break; }
        }
      }
      if (c.now - s.born > 2600) s.on = false;
    }
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int i = 0; i < RING.len; i++) L.set(RING, i, rgb(8, 6, 2));
    for (int p = 0; p < 2; p++) {
      Color col = p == 0 ? COL_P1 : COL_P2;
      const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
      if (!tank[p].dead) {
        bool hurt = c.now < tank[p].hurt && ((c.now / 60) & 1);
        Gfx::minimap(L, tank[p].x, tank[p].y, AW, AH, hurt ? rgb(255, 0, 0) : col);
      }
      // рукав: по два светодиода на жизнь, два крайних — перезарядка
      for (int i = 0; i < arm.len; i++) L.set(arm, i, colScale(col, 8));
      for (int h = 0; h < tank[p].hp; h++) { L.set(arm, h * 2, colScale(col, 190)); L.set(arm, h * 2 + 1, colScale(col, 190)); }
      bool ready = c.now >= tank[p].reload;
      L.set(arm, 7, ready ? rgb(255, 200, 60) : rgb(40, 0, 0));
    }
    for (auto& s : sh) if (s.on) Gfx::minimap(L, s.x, s.y, AW, AH, rgb(150, 130, 60));
  }

  void drawTank(Adafruit_SSD1306& g, int p, uint32_t now) {
    const Tank& t = tank[p];
    float x = t.x, y = AY + t.y;
    if (t.dead) {
      int r_ = (int)((now - t.dead) / 45);
      if (r_ < 14) { g.drawCircle((int)x, (int)y, r_, SSD1306_WHITE); g.drawCircle((int)x, (int)y, r_ / 2, SSD1306_WHITE); }
      return;
    }
    if (now < t.hurt && ((now / 70) & 1)) return;
    float cs = cosf(t.ang), sn = sinf(t.ang);
    const float A = 3.9f, B = 3.3f;
    float px[4], py[4];
    const float ux[4] = { A, A, -A, -A }, uy[4] = { -B, B, B, -B };
    for (int k = 0; k < 4; k++) { px[k] = x + ux[k] * cs - uy[k] * sn; py[k] = y + ux[k] * sn + uy[k] * cs; }
    Gfx::quad(g, px[0], py[0], px[1], py[1], px[2], py[2], px[3], py[3], p == 1 ? SSD1306_WHITE : SSD1306_BLACK);
    for (int k = 0; k < 4; k++) {
      int n = (k + 1) & 3;
      g.drawLine((int)lroundf(px[k]), (int)lroundf(py[k]), (int)lroundf(px[n]), (int)lroundf(py[n]), SSD1306_WHITE);
    }
    g.drawLine((int)lroundf(x), (int)lroundf(y), (int)lroundf(x + cs * 8), (int)lroundf(y + sn * 8), SSD1306_WHITE);
    for (int k = 13; k < 40 && !at(t.x + cs * k, t.y + sn * k); k += 5)                    // пунктир прицела
      g.drawPixel((int)lroundf(x + cs * k), (int)lroundf(y + sn * k), SSD1306_WHITE);
    if (p == 1) g.drawPixel((int)lroundf(x), (int)lroundf(y), SSD1306_BLACK);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    const char* mid = "ТАНКИ";
    if (m.over())      mid = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner) mid = m.winner == 1 ? "ЗЕЛЕНЫЙ!" : "СИНИЙ!";
    else if (rust)     mid = ((c.now / 300) & 1) ? "ДО 1 ПУЛИ" : "";
    if (m.over()) c.dpy.textCentered(2, mid, 1);
    else          Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid);
    g.drawRect(0, AY, AW, AH, SSD1306_WHITE);
    for (int y = 0; y < GH; y++)
      for (int x = 0; x < GW; x++) {
        int sx = x * CELL, sy = AY + y * CELL;
        if (map[y][x] == 1) g.fillRect(sx, sy, CELL, CELL, SSD1306_WHITE);
        else if (map[y][x] == 2) {                       // кладка
          g.drawRect(sx, sy, CELL, CELL, SSD1306_WHITE);
          g.drawFastHLine(sx, sy + 3, CELL, SSD1306_WHITE);
          g.drawFastVLine(sx + 4, sy, 3, SSD1306_WHITE);
          g.drawFastVLine(sx + 2, sy + 3, 5, SSD1306_WHITE);
          g.drawFastVLine(sx + 6, sy + 3, 5, SSD1306_WHITE);
        }
      }
    drawTank(g, 0, c.now);
    drawTank(g, 1, c.now);
    for (auto& s : sh) if (s.on) g.fillRect((int)s.x - 1, AY + (int)s.y - 1, 3, 3, SSD1306_WHITE);
    if (c.now < startAt && m.playing()) drawCountdown(c, startAt - c.now);
    c.dpy.flush();
  }
};

const Note TanksGame::ALARM[4] = { {880, 90}, {0, 60}, {880, 90}, {587, 160} };

TanksGame s_game;
}  // namespace

Game* gameTanks() { return &s_game; }
