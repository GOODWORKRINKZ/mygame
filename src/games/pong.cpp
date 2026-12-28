#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ПОНГ — настоящий, во весь экран (2 игрока)
// ============================================================
//  Держишь кнопку — ракетка едет вверх, отпустил — вниз, с разгоном:
//  удержать её на месте можно только частыми нажатиями. Край ракетки
//  отбивает круче, движущаяся ракетка подкручивает. Каждый удар
//  ускоряет мяч. Пропустил — мяч вылетает из экрана в твой рукав
//  ленты и взрывается у самой кнопки.
//
//  Заменяет сразу два прежних понга: одномерный со "шпингалетом"
//  и клеточный 4x4 — там было не угадать, куда летит мяч.

namespace {

const int   AW = OLED_WIDTH, AH = Gfx::H, AY = Gfx::TOP;
const float PAD_H = 13.0f, PAD_V = 100.0f, PAD_X = 4.0f;
const float BALL0 = 66.0f, BALL_UP = 1.09f, BALL_MAX = 190.0f;
const int   GOALS = 5;

const Note T_PONG[] = { {523, 90}, {0, 60}, {523, 90}, {784, 140}, {0, 80}, {659, 90}, {523, 180} };
const MusicTrack MUSIC = makeTrack(T_PONG);

class PongGame : public Game {
public:
  const char* name() const override { return "ПОНГ"; }
  const char* id() const override { return "pong"; }
  const uint16_t* icon() const override { return ICON_PONG; }
  const char* hint() const override { return "ДЕРЖИ - ВВЕРХ ОТПУСТИ - ВНИЗ"; }
  Color theme() const override { return rgb(0, 255, 200); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "ДЕРЖИШЬ - ВВЕРХ",
      "ОТПУСТИЛ - ВНИЗ",
      "КРАЙ БЬЕТ КРУЧЕ",
      "МЯЧ ВСЕ БЫСТРЕЕ",
      "МАТЧ ДО 5 ГОЛОВ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override { m.target = GOALS; m.reset(); y[0] = y[1] = (AH - PAD_H) / 2; serve(gameMillis(), random(2) ? 1 : -1); }

  void update(const Inputs& in, Ctx& c) override {
    if (!m.playing()) {
      if (m.tick(c.now)) serve(c.now, m.winner == 1 ? 1 : -1);
      else {
        drawCelebration(c, m.winner, m.over());
        oled(c);
        return;
      }
    }
    const bool held[2] = { in.p1.held, in.p2.held };
    for (int p = 0; p < 2; p++) {
      float want = held[p] ? -PAD_V : PAD_V;
      v[p] += (want - v[p]) * (1.0f - expf(-11.0f * c.dt));
      y[p] += v[p] * c.dt;
      if (y[p] < 1)               { y[p] = 1;               v[p] = 0; }
      if (y[p] > AH - 1 - PAD_H)  { y[p] = AH - 1 - PAD_H;  v[p] = 0; }
    }
    if (c.now < serveAt) { render(c); oled(c); return; }

    if (goalAt) {                              // мяч летит по рукаву пропустившего
      if (c.now - goalAt > 520) {
        const Path& arm = loser == 1 ? ARM_P1 : ARM_P2;
        c.fx.burst(0, rgb(255, 150, 0), 12, 18.0f, &arm);
        c.out.sfx(Sfx::Explode);
        goalAt = 0;
        int scorer = 3 - loser;
        serveDir = scorer == 1 ? 1 : -1;
        m.winRound(scorer, c.now, c);
      }
      render(c);
      oled(c);
      return;
    }

    bx += vx * c.dt;
    by += vy * c.dt;
    if (by < 2 && vy < 0)      { by = 2;      vy = -vy; c.out.tone(330, 14); }
    if (by > AH - 3 && vy > 0) { by = AH - 3; vy = -vy; c.out.tone(330, 14); }

    tryHit(1, vx < 0 && bx <= PAD_X + 3, c);
    tryHit(0, vx > 0 && bx >= AW - 1 - PAD_X - 3, c);
    if (bx < -2 || bx > AW + 2) {
      loser = bx < 0 ? 2 : 1;
      goalAt = c.now;
      c.out.slide(700, 180, 480);
      c.out.buzz(90);
    }
    render(c);
    oled(c);
  }

  // Консоль ведёт ракетку за мячом и после каждого удара заново решает, на
  // сколько промахнётся: чем длиннее розыгрыш, тем больше.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.seen != (uint32_t)rally) {
      me.seen = (uint32_t)rally;
      me.err = random(-100, 101) / 100.0f * (rival.scale(13, 4.5f) + rally * rival.scale(0.9f, 0.4f));
    }
    if (!me.think(c.now, (uint32_t)rival.scale(130, 30))) return me.down;
    bool mine = p == 0 ? vx > 0 : vx < 0;
    float want = mine ? by + me.err : AH / 2;
    me.down = y[p] + PAD_H / 2 + v[p] * 0.07f > want;
    return me.down;
  }

private:
  Match    m;
  float    y[2] = {17, 17}, v[2] = {0, 0};      // верх ракетки; 0 зелёный справа, 1 синий слева
  float    bx = 64, by = 24, vx = 0, vy = 0, speed = BALL0;
  int      rally = 0, loser = 0, serveDir = 1;
  uint32_t serveAt = 0, goalAt = 0, hitUntil[2] = {0, 0};

  void serve(uint32_t now, int dir) {
    bx = AW / 2;
    by = AH / 2 + (float)random(-8, 9);
    speed = BALL0;
    float a = (float)random(-60, 61) / 100.0f;
    vx = dir * speed * cosf(a);
    vy = speed * sinf(a);
    rally = 0;
    goalAt = 0;
    serveAt = now + 1000;
  }

  void tryHit(int p, bool reach, Ctx& c) {
    if (!reach) return;
    float off = (by - (y[p] + PAD_H / 2)) / (PAD_H / 2);
    if (fabsf(off) > 1.25f) return;
    float edge = p == 1 ? PAD_X + 3 : AW - 1 - PAD_X - 3;
    if ((p == 1 && bx < edge - 5) || (p == 0 && bx > edge + 5)) return;     // уже за ракеткой
    rally++;
    speed *= BALL_UP;
    if (speed > BALL_MAX) speed = BALL_MAX;
    float a = off * 0.85f + v[p] / PAD_V * 0.18f;
    vx = (p == 1 ? 1 : -1) * speed * cosf(a);
    vy = speed * sinf(a);
    bx = edge;
    hitUntil[p] = c.now + 120;
    c.out.tone((uint16_t)(420 + rally * 28), 28);
    c.out.buzz(18);
    c.fx.spark(7.0f, -14.0f, p == 0 ? COL_P1 : COL_P2, 0.35f, p == 0 ? &ARM_P1 : &ARM_P2);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    // матрица: крайние колонки — ракетки, белое — мяч
    for (int p = 0; p < 2; p++) {
      Color col = p == 0 ? COL_P1 : COL_P2;
      int gx = p == 0 ? MATRIX_COL0 + 3 : MATRIX_COL0;
      float cy = (y[p] + PAD_H / 2) / AH * 4 - 0.5f;
      if (cy < 0) cy = 0;
      if (cy > 3) cy = 3;
      L.addAAXY(gx, cy, c.now < hitUntil[p] ? rgb(255, 255, 255) : col);
      const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
      float lit = (speed - BALL0) / (BALL_MAX - BALL0) * arm.len;
      for (int i = 0; i < arm.len; i++)
        L.set(arm, i, i < lit ? colLerp(colScale(col, 90), rgb(200, 60, 0), (uint8_t)(i * 30)) : colScale(col, 7));
      for (int k = 0; k < m.score[p]; k++) L.set(arm, k, col);
    }
    if (goalAt) {
      const Path& arm = loser == 1 ? ARM_P1 : ARM_P2;
      float t = (c.now - goalAt) / 520.0f * 8.0f;
      L.addAA(arm, 7.5f - t, rgb(255, 255, 255));
      L.addAA(arm, 8.5f - t, rgb(120, 60, 0));
    } else {
      Gfx::minimap(L, bx, by, AW, AH, c.now < serveAt ? colScale(COL_BALL, sin8((uint8_t)(c.now / 2))) : COL_BALL);
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    if (m.over()) c.dpy.textCentered(2, m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН", 1);
    else {
      char s[8];
      snprintf(s, sizeof s, "%d", m.score[1]);
      c.dpy.text(38, 0, s, 2);
      snprintf(s, sizeof s, "%d", m.score[0]);
      c.dpy.text(80, 0, s, 2);
      c.dpy.textCentered(4, ":", 1);
    }
    g.drawFastHLine(0, AY, AW, SSD1306_WHITE);
    g.drawFastHLine(0, OLED_HEIGHT - 1, AW, SSD1306_WHITE);
    for (int yy = AY + 3; yy < OLED_HEIGHT; yy += 6) g.drawFastVLine(AW / 2, yy, 3, SSD1306_WHITE);
    g.fillRect((int)PAD_X - 2, AY + (int)lroundf(y[1]), 4, (int)PAD_H, SSD1306_WHITE);
    g.fillRect(AW - 1 - (int)PAD_X - 1, AY + (int)lroundf(y[0]), 4, (int)PAD_H, SSD1306_WHITE);
    if (!goalAt && (c.now >= serveAt || ((c.now / 100) & 1)))
      g.fillRect((int)lroundf(bx) - 2, AY + (int)lroundf(by) - 2, 4, 4, SSD1306_WHITE);
    c.dpy.flush();
  }
};

PongGame s_game;
}  // namespace

Game* gamePong() { return &s_game; }
