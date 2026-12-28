#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ЗМЕЙКА — настоящая, на поле 32x12 (1 игрок)
// ============================================================
//  СИНЯЯ — поворот налево, ЗЕЛЁНАЯ — направо, как руль. Сквозь края
//  поля змея проходит насквозь. Каждые семь яблок — новый уровень со
//  своими стенами. Звезда даёт много очков, но быстро гаснет.
//  Кольцо матрицы — компас: жёлтый огонёк показывает, где еда.
//
//  Прежняя змейка жила в одну строку и умела только разворачиваться.

namespace {

const int GW = 32, GH = 12, CELL = 4;
const int MAX_LEN = 180;
const int PER_LEVEL = 7;
const int DX[4] = { 1, 0, -1, 0 }, DY[4] = { 0, 1, 0, -1 };

const Note T_SNAKE[] = { {262, 110}, {294, 110}, {330, 110}, {349, 110}, {392, 220}, {330, 110}, {392, 260} };
const MusicTrack MUSIC = makeTrack(T_SNAKE);

class SnakeGame : public Game {
public:
  const char* name() const override { return "ЗМЕЙКА"; }
  const char* id() const override { return "snake2d"; }
  const uint16_t* icon() const override { return ICON_SNAKE; }
  const char* hint() const override { return "КНОПКИ = РУЛЬ КОЛЬЦО = ГДЕ ЕДА"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(60, 255, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ = НАЛЕВО",
      "ЗЕЛЕНАЯ = НАПРАВО",
      "СКВОЗЬ КРАЯ МОЖНО",
      "В СЕБЯ НЕЛЬЗЯ",
      "7 ЯБЛОК = УРОВЕНЬ",
      "ЗВЕЗДА ГАСНЕТ!",
      "КОЛЬЦО = КОМПАС К ЕДЕ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    level = 1;
    eaten = 0;
    start(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ДЛИНА %d  УРОВЕНЬ %d", len, level);
      if (run.result(in, c, "ЗМЕЙКА", line, theme())) { reset(); playMusic(c); }
      return;
    }
    // до двух поворотов вперёд, чтобы развернуться "шпилькой"
    if (in.p2.pressed && qn < 2) q[qn++] = 3;
    if (in.p1.pressed && qn < 2) q[qn++] = 1;

    if (c.now < goAt) { render(c); oled(c); return; }
    if (starX >= 0 && c.now >= starEnd) starX = -1;

    if (c.now >= nextStep) {
      int ms = 215 - level * 12 - eaten * 3;
      if (ms < 80) ms = 80;
      nextStep = c.now + (uint32_t)ms;
      if (qn) { dir = (dir + q[0]) & 3; q[0] = q[1]; qn--; }
      if (!step(c)) return;
    }
    render(c);
    oled(c);
  }

private:
  SoloRun  run;
  uint8_t  bx[MAX_LEN], by[MAX_LEN];            // bx[0] — голова
  uint32_t wall[GH];                            // по биту на клетку
  int      len = 4, dir = 0, grow = 0, level = 1, eaten = 0, qn = 0;
  int      q[2] = {0, 0};
  int      foodX = 0, foodY = 0, starX = -1, starY = 0;
  uint32_t nextStep = 0, goAt = 0, starEnd = 0, eatFlash = 0;

  bool isWall(int x, int y) const { return wall[y] >> x & 1; }
  bool onBody(int x, int y, int from = 0) const {
    for (int i = from; i < len; i++) if (bx[i] == x && by[i] == y) return true;
    return false;
  }

  void start(uint32_t now) {
    memset(wall, 0, sizeof wall);
    auto h = [&](int x0, int x1, int y) { for (int x = x0; x <= x1; x++) wall[y] |= 1UL << x; };
    auto v = [&](int x, int y0, int y1) { for (int y = y0; y <= y1; y++) wall[y] |= 1UL << x; };
    switch ((level - 1) % 6) {
      case 0: break;                                                 // чистое поле
      case 1: h(8, 23, 3); h(8, 23, 8); break;
      case 2: v(8, 0, 4); v(8, 7, 11); v(23, 0, 4); v(23, 7, 11); break;
      case 3: h(0, 31, 0); h(0, 31, 11); v(0, 0, 11); v(31, 0, 11); break;   // коробка
      case 4: h(4, 12, 2); h(19, 27, 9); v(16, 4, 7); v(4, 6, 9); v(27, 2, 5); break;
      default: h(0, 11, 4); h(20, 31, 4); h(6, 25, 8); break;
    }
    len = 4 + (level > 1 ? 2 : 0);
    dir = 0;
    for (int i = 0; i < len; i++) { bx[i] = (uint8_t)(13 - i + 3); by[i] = 6; }
    for (int i = 0; i < len + 6; i++) wall[6] &= ~(1UL << ((16 - i + GW) % GW));       // старт свободен
    for (int i = 0; i < 6; i++) wall[6] &= ~(1UL << (17 + i));
    grow = 0;
    qn = 0;
    eaten = 0;
    starX = -1;
    food();
    goAt = now + 900;
    nextStep = goAt;
  }

  void spot(int& x, int& y) {
    for (int t = 0; t < 400; t++) {
      x = (int)random(GW);
      y = (int)random(GH);
      if (!isWall(x, y) && !onBody(x, y) && !(x == foodX && y == foodY)) return;
    }
  }
  void food() { int x = 0, y = 0; spot(x, y); foodX = x; foodY = y; }

  bool step(Ctx& c) {
    int nx = (bx[0] + DX[dir] + GW) % GW, ny = (by[0] + DY[dir] + GH) % GH;
    // хвост в этот же ход уходит, поэтому в его клетку можно
    int keep = grow > 0 ? len : len - 1;
    bool self = false;
    for (int i = 0; i < keep; i++) if (bx[i] == nx && by[i] == ny) self = true;
    if (isWall(nx, ny) || self) { c.out.buzz(200); run.finish(c); return false; }
    if (grow > 0 && len < MAX_LEN) { len++; grow--; }
    for (int i = len - 1; i > 0; i--) { bx[i] = bx[i - 1]; by[i] = by[i - 1]; }
    bx[0] = (uint8_t)nx;
    by[0] = (uint8_t)ny;

    if (nx == foodX && ny == foodY) {
      run.score += level;
      grow += 2;
      eaten++;
      eatFlash = c.now + 180;
      c.out.tone((uint16_t)(660 + eaten * 60), 45);
      c.out.buzz(22);
      food();
      if (starX < 0 && random(100) < 30) { spot(starX, starY); starEnd = c.now + 5200; }
      if (eaten >= PER_LEVEL) {
        level++;
        c.out.sfx(Sfx::LevelUp);
        c.fx.flash(rgb(40, 180, 0), 260);
        start(c.now);
      }
    } else if (starX >= 0 && nx == starX && ny == starY) {
      run.score += level * 5;
      starX = -1;
      eatFlash = c.now + 300;
      c.out.sfx(Sfx::Pickup);
      c.fx.flash(rgb(160, 120, 0), 200);
    }
    return true;
  }

  // Клетка кольца в направлении (dx, dy) с учётом сквозных краёв.
  static int compass(int dx, int dy) {
    if (dx > GW / 2) dx -= GW;
    if (dx < -GW / 2) dx += GW;
    if (dy > GH / 2) dy -= GH;
    if (dy < -GH / 2) dy += GH;
    float a = atan2f((float)dy, (float)dx);
    int best = 0;
    float bd = 9;
    for (int i = 0; i < RING.len; i++)
      for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)
        if (LED_GRID[y][MATRIX_COL0 + x] == RING.idx[i]) {
          float d = fabsf(remainderf(atan2f(y - 1.5f, x - 1.5f) - a, 6.2831853f));
          if (d < bd) { bd = d; best = i; }
        }
    return best;
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int i = 0; i < RING.len; i++) L.set(RING, i, rgb(2, 6, 0));
    int dist = abs(foodX - bx[0]) + abs(foodY - by[0]);
    uint8_t b = (uint8_t)(90 + (dist < 16 ? (16 - dist) * 10 : 0));
    L.set(RING, compass(foodX - bx[0], foodY - by[0]), colScale(rgb(255, 170, 0), b));
    if (starX >= 0 && ((c.now / 90) & 1)) L.set(RING, compass(starX - bx[0], starY - by[0]), rgb(255, 0, 180));
    L.fill(CORE, c.now < eatFlash ? rgb(255, 255, 255) : colScale(theme(), 40));
    for (int i = 0; i < 8; i++) {
      L.set(ARM_P1, i, i < eaten * 8 / PER_LEVEL ? rgb(60, 220, 0) : rgb(3, 8, 0));
      float st = starX >= 0 ? (float)(starEnd - c.now) / 5200.0f * 8 : 0;
      L.set(ARM_P2, i, i < st ? rgb(255, 0, 180) : rgb(6, 0, 4));
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(0, 0, s, 2);
    snprintf(s, sizeof s, "УРОВЕНЬ %d", level);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 0, s, 1);
    snprintf(s, sizeof s, "РЕКОРД %d", run.best);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 8, s, 1);

    uint8_t* buf = g.getBuffer();
    for (int y = 0; y < GH; y++)
      for (int x = 0; x < GW; x++)
        if (isWall(x, y)) Gfx::rectDither(buf, x * CELL, Gfx::TOP + y * CELL, CELL, CELL, 10);
    for (int i = 0; i < len; i++) {
      int x = bx[i] * CELL, y = Gfx::TOP + by[i] * CELL;
      if (i == 0) g.fillRect(x, y, 4, 4, SSD1306_WHITE);
      else if (i > len - 3) g.fillRect(x + 1, y + 1, 2, 2, SSD1306_WHITE);
      else g.fillRect(x, y, 3 + (i & 1), 3 + (i & 1), SSD1306_WHITE);
    }
    int fx = foodX * CELL, fy = Gfx::TOP + foodY * CELL;
    g.drawRoundRect(fx, fy, 4, 4, 1, SSD1306_WHITE);
    if (((c.now / 200) & 1)) g.fillRect(fx + 1, fy + 1, 2, 2, SSD1306_WHITE);
    if (starX >= 0 && ((c.now / 80) & 1)) {
      int sx = starX * CELL + 1, sy = Gfx::TOP + starY * CELL + 1;
      g.drawFastHLine(sx - 2, sy, 6, SSD1306_WHITE);
      g.drawFastVLine(sx, sy - 2, 6, SSD1306_WHITE);
      g.drawFastVLine(sx + 1, sy - 2, 6, SSD1306_WHITE);
    }
    if (c.now < goAt) {
      g.fillRect(34, 32, 60, 14, SSD1306_BLACK);
      g.drawRect(34, 32, 60, 14, SSD1306_WHITE);
      snprintf(s, sizeof s, "УРОВЕНЬ %d", level);
      c.dpy.textCentered(35, s, 1);
    }
    c.dpy.flush();
  }
};

SnakeGame s_game;
}  // namespace

Game* gameSnake() { return &s_game; }
