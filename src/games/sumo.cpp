#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  СУМО — вытолкни соперника из круга (2 игрока)
// ============================================================
//  Вокруг каждого борца крутится стрелка. Нажал — стрелка замерла,
//  борец упёрся (его труднее сдвинуть) и копит силу; отпустил —
//  рывок туда, куда смотрит стрелка. Чем дольше копил, тем сильнее,
//  но и тем дальше улетишь сам, если промахнёшься. Через 12 секунд
//  круг начинает сжиматься — отсидеться не выйдет.

namespace {

const float CX = 64.0f, CY = 40.0f;           // центр круга на экране
const float RING0 = 22.5f, RING_MIN = 11.0f;
const float BODY = 4.6f;
const float SPIN = 2.7f;                      // рад/с, вращение стрелки
const float CHARGE_S = 0.75f;                 // секунд до полного заряда
const float DASH_MIN = 34.0f, DASH_MAX = 118.0f;
const float DRAG = 2.1f;

const Note T_SUMO[] = {
  {98, 160}, {0, 160}, {98, 160}, {98, 160}, {131, 160}, {0, 160}, {98, 320},
  {98, 160}, {0, 160}, {98, 160}, {98, 160}, {87, 160}, {0, 160}, {98, 320},
};
const MusicTrack MUSIC = makeTrack(T_SUMO);

struct Wrestler {
  float x, y, vx, vy, ang, charge;
  bool  braced;
  uint32_t outAt;
};

class SumoGame : public Game {
public:
  const char* name() const override { return "СУМО"; }
  const char* id() const override { return "sumo"; }
  const uint16_t* icon() const override { return ICON_SUMO; }
  const char* hint() const override { return "ДЕРЖИ - КОПИ ОТПУСТИ - РЫВОК"; }
  Color theme() const override { return rgb(255, 150, 60); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "СТРЕЛКА КРУТИТСЯ",
      "НАЖАЛ - ОНА ЗАМЕРЛА",
      "ДЕРЖИШЬ - КОПИШЬ СИЛУ",
      "ОТПУСТИЛ - РЫВОК",
      "ВЫТОЛКНИ ИЗ КРУГА",
      "КТО УПЕРСЯ - ТЯЖЕЛЕЕ",
      "КРУГ СЖИМАЕТСЯ",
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

    float t = (c.now - startAt) / 1000.0f;
    ring = t < 12.0f ? RING0 : RING0 - (t - 12.0f) * 0.9f;
    if (ring < RING_MIN) ring = RING_MIN;

    const BtnState* btn[2] = { &in.p1, &in.p2 };
    for (int p = 0; p < 2; p++) {
      Wrestler& q = w[p];
      if (q.outAt) { q.x += q.vx * c.dt; q.y += q.vy * c.dt; continue; }
      bool release = false;
      if (btn[p]->pressed) { q.braced = true; q.charge = 0; c.out.tone(p ? 170 : 210, 25); }
      if (q.braced) {
        q.charge += c.dt / CHARGE_S;
        if (q.charge >= 1.0f && !full[p]) { full[p] = true; c.out.tone(p ? 500 : 620, 30); c.out.buzz(20); }
        if (!btn[p]->held || q.charge > 2.4f) release = true;     // передержал — сорвался сам
      } else {
        q.ang += SPIN * c.dt;
      }
      if (release) {
        float k = q.charge > 1.0f ? 1.0f : q.charge;
        float v = DASH_MIN + (DASH_MAX - DASH_MIN) * k;
        q.vx += cosf(q.ang) * v;
        q.vy += sinf(q.ang) * v;
        q.braced = false;
        q.charge = 0;
        full[p] = false;
        c.out.slide(260, (uint16_t)(420 + 500 * k), 90);
      }
      float drag = q.braced ? DRAG * 2.2f : DRAG;
      float f = 1.0f - drag * c.dt;
      if (f < 0) f = 0;
      q.vx *= f;
      q.vy *= f;
      q.x += q.vx * c.dt;
      q.y += q.vy * c.dt;
    }
    if (!w[0].outAt && !w[1].outAt) collide(c);

    for (int p = 0; p < 2; p++) {
      Wrestler& q = w[p];
      if (!q.outAt && q.x * q.x + q.y * q.y > (ring + 1.5f) * (ring + 1.5f)) {
        q.outAt = c.now;
        c.out.musicStop();
        c.out.slide(900, 120, 420);
        c.out.buzz(120);
      }
    }
    uint32_t o0 = w[0].outAt, o1 = w[1].outAt;
    uint32_t first = o0 && o1 ? (o0 < o1 ? o0 : o1) : (o0 ? o0 : o1);
    if (first && c.now - first > 600) {
      if (o0 && o1 && (o0 > o1 ? o0 - o1 : o1 - o0) < 60) { newRound(c.now); playMusic(c); }   // вылетели вместе
      else m.winRound((o0 && (!o1 || o0 < o1)) ? 2 : 1, c.now, c);
    }
    render(c);
    oled(c);
  }

  // Консоль ждёт, пока стрелка пройдёт через соперника, а у края — через
  // центр круга. Слабая целится неточно и подолгу раздумывает.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.busy(c.now) || c.now < startAt || w[p].outAt) return me.down;
    const Wrestler& q = w[p];
    const Wrestler& o = w[1 - p];
    bool edge = q.x * q.x + q.y * q.y > ring * ring * 0.38f;
    float aim = edge ? atan2f(-q.y, -q.x) : atan2f(o.y - q.y, o.x - q.x);
    float past = remainderf(q.ang - aim - me.err, 6.2831853f);                  // стрелка только что прошла цель
    float slack = edge ? rival.scale(0.2f, 0.8f) : 0;
    if (past < -slack || past > slack + 0.3f) return false;
    float d = sqrtf((o.x - q.x) * (o.x - q.x) + (o.y - q.y) * (o.y - q.y));
    me.press(c.now, (uint32_t)(edge ? random(60, 160) : random(150, 300) + d * 14), (uint32_t)rival.scale(2100, 220));
    me.err = gauss(rival.scale(0.80f, 0.10f));
    return true;
  }

private:
  Match    m;
  Wrestler w[2];
  bool     full[2] = {false, false};
  float    ring = RING0;
  uint32_t startAt = 0, bumpUntil = 0;

  void newRound(uint32_t now) {
    w[0] = {  12, 0, 0, 0, 3.14159f, 0, false, 0 };       // зелёный справа
    w[1] = { -12, 0, 0, 0, 0.0f,     0, false, 0 };       // синий слева
    full[0] = full[1] = false;
    ring = RING0;
    startAt = now + 1500;
    bumpUntil = 0;
  }

  void collide(Ctx& c) {
    float dx = w[1].x - w[0].x, dy = w[1].y - w[0].y;
    float d = sqrtf(dx * dx + dy * dy);
    if (d >= BODY * 2 || d < 0.01f) return;
    float nx = dx / d, ny = dy / d;
    float m0 = w[0].braced ? 1.9f : 1.0f, m1 = w[1].braced ? 1.9f : 1.0f;
    float push = (BODY * 2 - d);
    w[0].x -= nx * push * m1 / (m0 + m1);
    w[0].y -= ny * push * m1 / (m0 + m1);
    w[1].x += nx * push * m0 / (m0 + m1);
    w[1].y += ny * push * m0 / (m0 + m1);
    float rel = (w[1].vx - w[0].vx) * nx + (w[1].vy - w[0].vy) * ny;
    if (rel > 0) return;
    float j = -(1.0f + 0.95f) * rel / (1.0f / m0 + 1.0f / m1);      // почти упругий удар
    w[0].vx -= j / m0 * nx;
    w[0].vy -= j / m0 * ny;
    w[1].vx += j / m1 * nx;
    w[1].vy += j / m1 * ny;
    float hit = -rel;
    c.out.tone((uint16_t)(140 + hit), 35);
    c.out.buzz(hit > 60 ? 45 : 18);
    bumpUntil = c.now + (hit > 60 ? 160 : 80);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    // кольцо: где борец относительно центра и насколько близко к краю
    for (int i = 0; i < RING.len; i++) L.set(RING, i, rgb(10, 5, 2));
    for (int p = 0; p < 2; p++) {
      Color col = p == 0 ? COL_P1 : COL_P2;
      float d = sqrtf(w[p].x * w[p].x + w[p].y * w[p].y) / ring;
      if (d > 1) d = 1;
      Gfx::minimap(L, w[p].x + ring, w[p].y + ring, ring * 2, ring * 2, colScale(col, (uint8_t)(110 + 145 * d)));
      // рукав — заряд, у кнопки победы
      const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
      float lit = (w[p].charge > 1 ? 1 : w[p].charge) * arm.len;
      for (int i = 0; i < arm.len; i++) {
        bool on = i < lit;
        Color cc = on ? colLerp(col, rgb(255, 255, 255), full[p] && ((c.now / 50) & 1) ? 200 : 40) : colScale(col, 10);
        L.set(arm, i, cc);
      }
    }
    if (c.now < bumpUntil) L.fill(CORE, rgb(255, 255, 255));
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    const char* mid = "СУМО";
    if (m.over())      mid = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner) mid = m.winner == 1 ? "ЗЕЛЕНЫЙ!" : "СИНИЙ!";
    if (m.over()) c.dpy.textCentered(2, mid, 1);
    else          Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid);

    int rr = (int)lroundf(ring);
    int shake = c.now < bumpUntil ? (int)random(-1, 2) : 0;
    g.drawCircle((int)CX + shake, (int)CY, rr, SSD1306_WHITE);
    if (ring < RING0 && ((c.now / 150) & 1)) g.drawCircle((int)CX, (int)CY, rr - 1, SSD1306_WHITE);
    // большие подписи по бокам, повёрнуты к своим игрокам
    side(c, 1);
    side(c, 0);

    for (int p = 0; p < 2; p++) {
      Wrestler& q = w[p];
      int x = (int)lroundf(CX + q.x) + shake, y = (int)lroundf(CY + q.y);
      int r_ = 4;
      if (q.outAt) {                             // падает и уменьшается
        r_ = 4 - (int)((c.now - q.outAt) / 130);
        if (r_ < 1) continue;
      }
      g.fillCircle(x, y, r_ + 1, SSD1306_BLACK);
      if (p == 1) g.fillCircle(x, y, r_, SSD1306_WHITE);
      else { g.drawCircle(x, y, r_, SSD1306_WHITE); g.fillRect(x - 1, y - 1, 2, 2, SSD1306_WHITE); }
      if (q.outAt) continue;
      float len = 8.0f + (q.charge > 1 ? 1 : q.charge) * 8.0f;
      if (q.braced && full[p] && ((c.now / 60) & 1)) len += 2;
      float cs = cosf(q.ang), sn = sinf(q.ang);
      int tx = (int)(x + cs * len), ty = (int)(y + sn * len);
      g.drawLine((int)(x + cs * 5.5f), (int)(y + sn * 5.5f), tx, ty, SSD1306_WHITE);
      g.drawLine(tx, ty, (int)(tx - cs * 3 - sn * 2.5f), (int)(ty - sn * 3 + cs * 2.5f), SSD1306_WHITE);
      g.drawLine(tx, ty, (int)(tx - cs * 3 + sn * 2.5f), (int)(ty - sn * 3 - cs * 2.5f), SSD1306_WHITE);
    }
    if (c.now < startAt && m.playing()) drawCountdown(c, startAt - c.now);
    c.dpy.flush();
  }

  // Полоса заряда у края экрана, со стороны игрока.
  void side(Ctx& c, int p) {
    Adafruit_SSD1306& g = c.dpy.gfx();
    float k = w[p].charge > 1 ? 1 : w[p].charge;
    int h = (int)(k * 40);
    int x = p == 1 ? 2 : OLED_WIDTH - 10;
    g.drawRect(x, 19, 8, 44, SSD1306_WHITE);
    if (h > 0) g.fillRect(x + 2, 61 - h, 4, h, SSD1306_WHITE);
  }
};

SumoGame s_game;
}  // namespace

Game* gameSumo() { return &s_game; }
