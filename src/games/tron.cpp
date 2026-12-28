#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ТРОН — следы на общей арене (2 игрока)
// ============================================================
//  Оба гонщика всё время едут и всё время поворачивают: держишь
//  кнопку — вправо, отпустил — влево. Прямая получается только частым
//  переключением, и в этом вся красота. За каждым тянется след, врезался
//  в любой след или в стену — раунд соперника. В следе есть разрывы:
//  в них можно проскочить.
//
//  Вид строго сверху, поэтому неважно, с какой стороны стола сидишь.
//  Кто есть кто: у синего след толстый, у зелёного тонкий, а матрица
//  показывает мини-карту арены настоящими цветами.

namespace {

const int   AW = OLED_WIDTH, AH = Gfx::H, AY = Gfx::TOP;
const float SPEED0 = 17.0f, SPEED_UP = 0.7f, SPEED_MAX = 40.0f;   // пикс/с
const float TURN = 3.2f;                                          // рад/с
const uint32_t GAP_EVERY = 2300, GAP_LEN = 260;                   // мс

const Note T_TRON[] = {
  {165, 120}, {0, 60}, {165, 120}, {196, 120}, {0, 60}, {165, 120}, {147, 120}, {165, 180},
  {165, 120}, {0, 60}, {165, 120}, {220, 120}, {0, 60}, {196, 120}, {165, 120}, {147, 180},
};
const MusicTrack MUSIC = makeTrack(T_TRON);

struct Rider {
  float x, y, ang;
  bool  dead;
  uint32_t gapAt;
  int   tx, ty;                              // последний пиксель следа
};

class TronGame : public Game {
public:
  const char* name() const override { return "ТРОН"; }
  const char* id() const override { return "tron"; }
  const uint16_t* icon() const override { return ICON_TRON; }
  const char* hint() const override { return "ДЕРЖИ - ВПРАВО ОТПУСТИ - ВЛЕВО"; }
  Color theme() const override { return rgb(0, 220, 255); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "ДЕРЖИШЬ - ВПРАВО",
      "ОТПУСТИЛ - ВЛЕВО",
      "НЕ ВРЕЖЬСЯ В СЛЕД",
      "И В СТЕНУ",
      "В СЛЕДЕ ЕСТЬ ДЫРЫ",
      "СИНИЙ - ТОЛСТЫЙ СЛЕД",
      "МАТРИЦА = КАРТА",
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
    if (crashAt) {                              // даём увидеть, кто и куда въехал
      if (c.now - crashAt > 650) finish(c);
      render(c);
      oled(c);
      return;
    }

    speed += SPEED_UP * c.dt;
    if (speed > SPEED_MAX) speed = SPEED_MAX;
    c.out.musicTempo(0.9f + (speed - SPEED0) / 40.0f);

    const bool held[2] = { in.p1.held, in.p2.held };
    for (int p = 0; p < 2; p++) r[p].ang += (held[p] ? TURN : -TURN) * c.dt;

    float dist = speed * c.dt;
    int steps = (int)ceilf(dist / 0.6f);
    for (int s = 0; s < steps && !crashAt; s++) {
      for (int p = 0; p < 2; p++) step(p, dist / steps, c);
      if (r[0].dead || r[1].dead) {
        crashAt = c.now;
        c.out.musicStop();
        c.out.sfx(Sfx::Explode);
        c.fx.flash(rgb(120, 60, 0), 200);
      }
    }
    render(c);
    oled(c);
  }

  // Консоль считает, где останется больше места: примеряет руль в обе стороны
  // и продолжения «прямо» и «обратно». Слабая думает реже, видит ближе и путается.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (c.now < startAt || crashAt || !me.think(c.now, (uint32_t)rival.scale(330, 100))) return me.down;
    static const int8_t SPLIT[4] = { 4, 9, 16, 28 };
    const int far = (int)rival.scale(24, 60), fuss = (int)rival.scale(140, 20);
    const int cs = (int)(cosf(TURN / speed) * 4096), sn = (int)(sinf(TURN / speed) * 4096);
    const Ray from = ray(p), foe = ray(1 - p);
    int room[2];
    for (int side = 0; side < 2; side++) {
      room[side] = (int)random(0, fuss) + (side == (int)me.down ? 3 : 0);
      for (int split : SPLIT)
        for (int back = 0; back < 2; back++) room[side] += survive(from, foe, cs, side ? sn : -sn, back, split, far);
    }
    me.down = room[1] > room[0];
    return me.down;
  }

private:
  struct Ray { int x, y, dx, dy; };            // точка и направление, 1/4096 пикселя
  Ray ray(int p) const {
    return { (int)(r[p].x * 4096), (int)(r[p].y * 4096), (int)(cosf(r[p].ang) * 4096), (int)(sinf(r[p].ang) * 4096) };
  }
  // Сколько пикселей проедет гонщик, повернув руль на split пикселей, а потом
  // прямо или обратно (back). Путь соперника вперёд — уже стена. Считаем в
  // целых: у C3 нет своей плавающей точки, а шагов тут под тысячу.
  int survive(Ray q, const Ray& foe, int cs, int sn, bool back, int split, int far) const {
    for (int s = 0; s < far; s++) {
      if (s < split || back) {
        int k = s < split ? sn : -sn, nx = (q.dx * cs - q.dy * k) >> 12;
        q.dy = (q.dx * k + q.dy * cs) >> 12;
        q.dx = nx;
      }
      q.x += q.dx;
      q.y += q.dy;
      if (solid((q.x + q.dx * 5 / 4 + 2048) >> 12, (q.y + q.dy * 5 / 4 + 2048) >> 12)) return s;
      int rx = (q.x - foe.x) >> 8, ry = (q.y - foe.y) >> 8;                    // 1/16 пикселя
      int along = (rx * foe.dx + ry * foe.dy) >> 12, off = (rx * foe.dy - ry * foe.dx) >> 12;
      if (along > -48 && along < min(s + 6, 40) * 16 && abs(off) < 48) return s;
    }
    return far;
  }

  Match    m;
  Rider    r[2];
  uint8_t  trail[3][AH][AW / 8];             // следы зелёного и синего; 2 — второй ряд синего, только для глаз
  float    speed = SPEED0;
  uint32_t startAt = 0, crashAt = 0;

  void newRound(uint32_t now) {
    memset(trail, 0, sizeof trail);
    float dy = (random(2) ? 1 : -1) * (float)random(7, 14);   // по разным полосам: лоб в лоб не пускаем
    r[0] = { AW - 18.0f, AH / 2.0f + dy, 3.14159f, false, now + 3200, 0, 0 };   // зелёный справа
    r[1] = { 18.0f,      AH / 2.0f - dy, 0.0f,     false, now + 3200, 0, 0 };   // синий слева
    speed = SPEED0;
    startAt = now + 1500;
    crashAt = 0;
  }

  bool solid(int x, int y) const {
    if (x < 1 || x > AW - 2 || y < 1 || y > AH - 2) return true;
    uint8_t b = (uint8_t)(0x80 >> (x & 7));
    return ((trail[0][y][x >> 3] | trail[1][y][x >> 3]) & b) != 0;
  }
  void mark(int p, int x, int y) {
    if (x < 0 || x >= AW || y < 0 || y >= AH) return;
    trail[p][y][x >> 3] |= (uint8_t)(0x80 >> (x & 7));
  }
  // След без диагональных щелей: сквозь косую линию в один пиксель
  // встречная косая проходит, не задев ни одного её пикселя.
  void line(int p, int x, int y) {
    Rider& q = r[p];
    if (abs(x - q.tx) == 1 && abs(y - q.ty) == 1) mark(p, x, q.ty);
    mark(p, x, y);
    q.tx = x;
    q.ty = y;
  }

  void step(int p, float d, Ctx& c) {
    Rider& q = r[p];
    float cs = cosf(q.ang), sn = sinf(q.ang);
    q.x += cs * d;
    q.y += sn * d;
    // след ложится чуть позади носа, иначе сам в него и упрёшься
    bool gap = c.now >= q.gapAt;
    if (gap && c.now >= q.gapAt + GAP_LEN) q.gapAt = c.now + GAP_EVERY + random(0, 700);
    if (!gap) {
      line(p, (int)lroundf(q.x - cs * 2.4f), (int)lroundf(q.y - sn * 2.4f));
      // Толщина только отличает синего. В столкновениях следы равны: двойной
      // след давал хозяину 58% побед.
      if (p == 1) mark(2, (int)lroundf(q.x - cs * 2.4f - sn), (int)lroundf(q.y - sn * 2.4f + cs));
    }
    if (solid((int)lroundf(q.x + cs * 1.3f), (int)lroundf(q.y + sn * 1.3f))) q.dead = true;
  }

  void finish(Ctx& c) {
    crashAt = 0;
    if (r[0].dead && r[1].dead) { newRound(c.now); playMusic(c); return; }   // лоб в лоб — ничья
    m.winRound(r[0].dead ? 2 : 1, c.now, c);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.fade(170);
    for (int p = 0; p < 2; p++) {
      const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
      Color col = p == 0 ? COL_P1 : COL_P2;
      Gfx::minimap(L, r[p].x, r[p].y, AW, AH, col);
      // рукав: победы у кнопки, дальше — бегущие огни в темпе гонки
      for (int i = 0; i < arm.len; i++) {
        uint8_t wave = sin8((uint8_t)(c.now * (int)speed / 60 - i * 32));
        L.set(arm, i, colScale(col, (uint8_t)(8 + wave / 8)));
      }
      for (int k = 0; k < m.score[p]; k++) L.set(arm, k, col);
      if (r[p].dead && ((c.now / 60) & 1)) L.fill(arm, rgb(255, 60, 0));
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    const char* mid = "ТРОН";
    if (m.over())        mid = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner)   mid = m.winner == 1 ? "ЗЕЛЕНЫЙ!" : "СИНИЙ!";
    if (m.over()) c.dpy.textCentered(4, mid, 1);
    else          Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid);
    g.drawRect(0, AY, AW, AH, SSD1306_WHITE);

    uint8_t* buf = g.getBuffer();
    for (int y = 0; y < AH; y++)
      for (int bx = 0; bx < AW / 8; bx++) {
        uint8_t b = (uint8_t)(trail[0][y][bx] | trail[1][y][bx] | trail[2][y][bx]);
        for (int k = 0; b; k++, b = (uint8_t)(b << 1))
          if (b & 0x80) Gfx::pixel(buf, bx * 8 + k, AY + y);
      }

    for (int p = 0; p < 2; p++) {
      int x = (int)lroundf(r[p].x), y = AY + (int)lroundf(r[p].y);
      if (r[p].dead) {                          // разлетается кольцами
        int rad = (int)((c.now - crashAt) / 45) % 16;
        g.drawCircle(x, y, 2 + rad, SSD1306_WHITE);
        if (rad > 5) g.drawCircle(x, y, rad - 4, SSD1306_WHITE);
        continue;
      }
      if (p == 1) g.fillRect(x - 1, y - 1, 4, 4, SSD1306_WHITE);
      else { g.fillRect(x - 2, y - 2, 5, 5, SSD1306_BLACK); g.drawCircle(x, y, 2, SSD1306_WHITE); }
      if (c.now < startAt && ((c.now / 120) & 1))
        g.drawLine(x, y, x + (int)(cosf(r[p].ang) * 14), y + (int)(sinf(r[p].ang) * 14), SSD1306_WHITE);
    }
    if (c.now < startAt) drawCountdown(c, startAt - c.now);
    c.dpy.flush();
  }
};

TronGame s_game;
}  // namespace

Game* gameTron() { return &s_game; }
