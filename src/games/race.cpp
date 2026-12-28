#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ГОНКА — одна дорога на двоих (2 игрока)
// ============================================================
//  Обе машины едут по одной извилистой трассе и видят друг друга.
//  Газ в полу всегда, кнопка — руль: держишь — вверх, отпустил — вниз.
//  Обочина и встречные тормозят, стрелки разгоняют, за соперником
//  можно ехать в воздушном мешке, а бортом — спихнуть его с дороги.
//  Камера держится за лидером: отстал за край экрана — раунд соперника.
//  Не отстал никто — решает финишная черта, до неё полминуты.
//
//  Каждый раунд едем в другую сторону: тем, кто сидит по торцам
//  консоли, так честно. Матрица — дорога впереди, рукав — сколько
//  осталось до края экрана.
//
//  Раньше каждый ехал по своей дороге на половинке экрана и соперника
//  почти не замечал.

namespace {

const int   AW = OLED_WIDTH, AH = Gfx::H, AY = Gfx::TOP;
const float V0 = 46.0f, V_UP = 1.5f, V_MAX = 104.0f;         // темп трассы, пикс/с
const float STEER = 250.0f, SIDE_MAX = 62.0f;                // боковое ускорение и скорость
const float CAR_L = 9.0f, CAR_W = 5.0f;
const float LEAD_X = 92.0f;                                  // где камера держит лидера
const float FINISH = 1750.0f;                                // длина раунда, пикс
const int   MAX_CARS = 5, MAX_PADS = 3;

const Note T_RACE[] = {
  {165, 110}, {165, 110}, {247, 110}, {165, 110}, {294, 110}, {165, 110}, {277, 110}, {247, 110},
  {165, 110}, {165, 110}, {247, 110}, {165, 110}, {330, 110}, {294, 110}, {277, 110}, {247, 110},
};
const MusicTrack MUSIC = makeTrack(T_RACE);
const Note S_CRASH[] = { {200, 50}, {150, 60}, {0, 20}, {120, 100} };
const SfxOverride BANK_ITEMS[] = { SFX_MEL(Error, S_CRASH) };
const SfxBank BANK = makeBank(BANK_ITEMS);

class RaceGame : public Game {
public:
  const char* name() const override { return "ГОНКА"; }
  const char* id() const override { return "race"; }
  const uint16_t* icon() const override { return ICON_RACE; }
  const char* hint() const override { return "ДЕРЖИ - ВВЕРХ ОТПУСТИ - ВНИЗ"; }
  Color theme() const override { return rgb(255, 220, 40); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "ДЕРЖИШЬ - ВВЕРХ",
      "ОТПУСТИЛ - ВНИЗ",
      "СТРЕЛКИ РАЗГОНЯЮТ",
      "ТОЛКАТЬСЯ МОЖНО!",
      "БРОСЬ СОПЕРНИКА",
      "ЗА КРАЕМ ЭКРАНА ИЛИ",
      "ФИНИШИРУЙ ПЕРВЫМ",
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

    pace = min(V_MAX, pace + V_UP * c.dt);
    c.out.musicTempo(0.8f + pace / 110.0f);
    const bool held[2] = { in.p1.held, in.p2.held };
    for (int p = 0; p < 2; p++) drive(p, held[p], c);
    bump(c);

    float lead = max(car[0].x, car[1].x) - LEAD_X;
    cam += max(pace * 0.8f * c.dt, (lead - cam) * min(1.0f, c.dt * 5.0f));   // назад камера не едет
    while (roadTo < cam + AW + 24) growRoad();
    populate(c);
    for (auto& t : traffic) if (t.on) { t.x += t.v * c.dt; if (t.x < cam - 20) t.on = false; }

    int first = car[0].x >= car[1].x ? 0 : 1;
    if (car[first].x + CAR_L / 2 >= FINISH) {
      c.out.musicStop();
      c.out.buzz(120);
      m.winRound(first + 1, c.now, c);
    } else if (car[1 - first].x < cam - 4) {
      c.out.musicStop();
      c.out.slide(500, 90, 420);
      c.out.buzz(180);
      m.winRound(first + 1, c.now, c);
    }
    render(c);
    oled(c);
  }

  // Консоль за рулём: держит середину, объезжает машины, ловит стрелки. Слабая
  // виляет, реже крутит руль, не дожимает газ и замечает не каждую машину.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (!me.think(c.now, (uint32_t)rival.scale(210, 75))) return me.down;
    const Car& q = car[p];
    float want = road(mid, q.x + q.v * rival.scale(0.30f, 0.42f)) + rival.scale(9, 4) * sinf(c.now * 0.0011f + p * 2);
    bool danger = false;
    for (auto& t : traffic) {
      if (!t.on || t.x < q.x - 6 || t.x > q.x + 62 || fabsf(t.y - q.y) > 11) continue;
      if ((int)(t.y * 37 + p * 29) % 100 < rival.scale(40, 4)) continue;           // не заметил
      want = t.y + (t.y > road(mid, t.x) ? -13 : 13);
      danger = true;
    }
    for (auto& d : pads)
      if (d.on && !danger && d.x > q.x + 8 && d.x < q.x + 60 && (int)(d.y * 53 + p * 17) % 100 < rival.scale(10, 80)) want = d.y;
    me.down = q.y + q.vy * 0.16f > want;
    return me.down;
  }

private:
  struct Car     { float x, y, vy, v; uint32_t hurt, boost; bool draft; };
  struct Traffic { float x, y, v; bool on; };
  struct Pad     { float x, y; bool on; };

  static const int SEG = 8, SEGS = 40;                       // дорога кусками по 8 px, по кругу
  Match    m;
  Car      car[2];
  Traffic  traffic[MAX_CARS];
  Pad      pads[MAX_PADS];
  int8_t   mid[SEGS], half[SEGS];
  float    cam = 0, roadTo = 0, pace = V0, aim = 24, bend = 0;
  float    nextCar = 0, nextPad = 0;
  bool     mirror = false;
  uint32_t startAt = 0, bumpAt = 0;

  // ---------------- трасса ----------------
  static int idx(float x) { return (int)(x / SEG) % SEGS; }
  float road(const int8_t* a, float x) const {
    if (x < 0) x = 0;
    float t = x / SEG - floorf(x / SEG);
    return a[idx(x)] * (1 - t) + a[idx(x + SEG)] * t;
  }

  void growRoad() {
    float w = max(12.5f, 19.0f - roadTo * 0.0016f);          // дорога постепенно сужается
    if (random(100) < 16) aim = random(120, 361) / 10.0f;
    float y = roadTo > 0 ? mid[idx(roadTo - SEG)] : 24.0f;
    float pull = constrain((aim - y) * 0.30f, -3.2f, 3.2f);
    bend += (pull - bend) * 0.5f;
    y = constrain(y + bend, w - 6.0f, AH - w + 6.0f);
    int i = idx(roadTo);
    mid[i] = (int8_t)lroundf(y);
    half[i] = (int8_t)lroundf(w);
    roadTo += SEG;
  }

  void newRound(uint32_t now) {
    cam = 0;
    roadTo = 0;
    pace = V0;
    aim = 24;
    bend = 0;
    mirror = (m.round & 1) == 0;
    for (int i = 0; i < SEGS; i++) { mid[i] = 24; half[i] = 19; }
    while (roadTo < 200) growRoad();
    for (int i = 0; i < 14; i++) mid[i] = 24;                // старт — прямая
    // кому ближе внутренняя полоса, решает номер раунда
    int up = m.round & 1;
    car[up]     = { 62, 17, 0, V0, 0, 0, false };
    car[1 - up] = { 62, 31, 0, V0, 0, 0, false };
    for (auto& t : traffic) t.on = false;
    for (auto& p : pads) p.on = false;
    nextCar = 260;
    nextPad = 190;
    startAt = now + 1500;
    bumpAt = 0;
  }

  void populate(Ctx& c) {
    float edge = cam + AW + 14;
    if (edge > nextCar) {                                    // встречный или медленный попутный
      for (auto& t : traffic) {
        if (t.on) continue;
        float h = road(half, edge) - 6;
        t = { edge, road(mid, edge) + random(-100, 101) / 100.0f * h, random(100) < 55 ? -14.0f : pace * 0.45f, true };
        break;
      }
      nextCar = edge + random(70, 150);
    }
    if (edge > nextPad) {
      for (auto& p : pads) {
        if (p.on && p.x > cam - 12) continue;
        p = { edge, road(mid, edge) + (random(2) ? 1 : -1) * (road(half, edge) - 7), true };
        break;
      }
      nextPad = edge + random(130, 260);
    }
    (void)c;
  }

  // ---------------- машины ----------------
  void drive(int p, bool up, Ctx& c) {
    Car& q = car[p];
    const Car& o = car[1 - p];
    q.vy += (up ? -STEER : STEER) * c.dt;
    q.vy = constrain(q.vy, -SIDE_MAX, SIDE_MAX);
    q.y += q.vy * c.dt;

    float want = pace;
    if (rival.plays(p)) want *= rival.scale(0.92f, 1.0f);
    float off = fabsf(q.y - road(mid, q.x)) - (road(half, q.x) - CAR_W / 2);
    if (off > 0) {                                           // обочина тянет и трясёт
      want *= off > 6 ? 0.45f : 0.68f;
      if (((c.now / 60) & 1) && c.now % 120 < 20) { c.out.tone((uint16_t)random(60, 110), 18); c.out.buzz(12); }
    }
    q.draft = o.x - q.x > 8 && o.x - q.x < 44 && fabsf(o.y - q.y) < 6;
    if (q.draft) want *= 1.13f;
    if (q.x < cam + 34) want *= 1.05f;                       // отстающему чуть легче
    if (c.now < q.boost) want *= 1.38f;
    if (c.now < q.hurt)  want *= 0.35f;
    q.v += (want - q.v) * min(1.0f, c.dt * (want < q.v ? 6.0f : 2.6f));
    q.x += q.v * c.dt;
    if (q.y < 3)      { q.y = 3;      q.vy = max(0.0f, q.vy); }
    if (q.y > AH - 4) { q.y = AH - 4; q.vy = min(0.0f, q.vy); }

    for (auto& t : traffic) {
      if (!t.on || fabsf(t.x - q.x) > CAR_L || fabsf(t.y - q.y) > CAR_W || c.now < q.hurt) continue;
      t.on = false;
      q.hurt = c.now + 750;
      c.out.sfx(Sfx::Error);
      c.out.buzzPattern(2, 60, 50);
      c.fx.burst(2.0f, p == 0 ? COL_P1 : COL_P2, 8, 14.0f, p == 0 ? &ARM_P1 : &ARM_P2);
    }
    for (auto& d : pads) {
      if (!d.on || fabsf(d.x - q.x) > 9 || fabsf(d.y - q.y) > 6 || c.now < q.boost) continue;
      q.boost = c.now + 850;
      c.out.slide(500, 1900, 160);
      c.out.buzz(40);
    }
  }

  // Борт в борт: легче тому, кто наваливается быстрее.
  void bump(Ctx& c) {
    float dx = car[1].x - car[0].x, dy = car[1].y - car[0].y;
    if (fabsf(dx) >= CAR_L || fabsf(dy) >= CAR_W + 1) return;
    if (fabsf(dx) / CAR_L > fabsf(dy) / CAR_W) {             // догнал сзади — передаёт скорость
      int back = dx > 0 ? 0 : 1;
      float gap = (CAR_L - fabsf(dx)) / 2;
      car[back].x -= gap;
      car[1 - back].x += gap;
      float v = car[back].v;
      car[back].v = min(v, car[1 - back].v * 0.94f);
      car[1 - back].v = max(car[1 - back].v, v);
    } else {
      float s = dy >= 0 ? 1.0f : -1.0f, push = (CAR_W + 1 - fabsf(dy)) / 2 + 0.2f;
      float a = car[0].vy, b = car[1].vy;
      car[0].y -= s * push;
      car[1].y += s * push;
      car[0].vy = b * 0.9f - s * 22;
      car[1].vy = a * 0.9f + s * 22;
    }
    if (c.now - bumpAt > 140) { bumpAt = c.now; c.out.tone(240, 25); c.out.buzz(30); }
  }

  // ---------------- лента ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    // матрица: кусок трассы вокруг машин, 32 px на столбец
    for (int gx = 0; gx < 4; gx++) {
      float x = cam + 16 + gx * 32.0f;
      int sx = mirror ? 3 - gx : gx;
      for (int gy = 0; gy < 4; gy++) {
        bool on = fabsf(gy * 12.0f + 6 - road(mid, x)) < road(half, x);
        L.setXY(MATRIX_COL0 + sx, gy, on ? rgb(9, 9, 11) : rgb(0, 14, 2));
      }
    }
    auto dot = [&](float x, float y, Color cc) {
      float gx = x - cam;
      if (gx < 0 || gx > AW) return;
      Gfx::minimap(L, mirror ? AW - gx : gx, y, AW, AH, cc);
    };
    for (auto& t : traffic) if (t.on) dot(t.x, t.y, rgb(150, 40, 0));
    for (auto& d : pads) if (d.on) dot(d.x, d.y, rgb(90, 80, 0));
    for (int p = 0; p < 2; p++) {
      Color col = p == 0 ? COL_P1 : COL_P2;
      dot(car[p].x, car[p].y, c.now < car[p].hurt && ((c.now / 60) & 1) ? rgb(255, 0, 0) : col);
      // рукав тает от матрицы к кнопке: сколько места до края экрана
      const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
      float lit = constrain((car[p].x - cam) / LEAD_X * 8, 0.0f, 8.0f);
      for (int i = 0; i < 8; i++) {
        Color cc = i < lit ? colScale(col, 110) : rgb(4, 2, 0);
        if (lit < 2.6f) cc = ((c.now / 90) & 1) ? rgb(220, 0, 0) : rgb(40, 0, 0);
        else if (c.now < car[p].boost && i < lit) cc = colLerp(cc, rgb(255, 230, 80), (uint8_t)(sin8((uint8_t)(c.now - i * 40))));
        L.set(arm, i, cc);
      }
    }
    if (c.now < startAt) L.fill(CORE, colScale(rgb(255, 255, 255), (uint8_t)((startAt - c.now) % 500 / 3)));
  }

  // ---------------- экран ----------------
  int px(float x) const { int v = (int)lroundf(x - cam); return mirror ? AW - 1 - v : v; }

  void drawCar(Adafruit_SSD1306& g, int p, uint32_t now) const {
    const Car& q = car[p];
    if (now < q.hurt && ((now / 60) & 1)) return;
    int x = px(q.x), y = AY + (int)lroundf(q.y), f = mirror ? -1 : 1;
    int tilt = q.vy < -24 ? -1 : q.vy > 24 ? 1 : 0;          // нос чуть смотрит туда, куда рулим
    g.fillRect(x - 6, y - 4, 13, 9, SSD1306_BLACK);
    if (p == 1) g.fillRoundRect(x - 5, y - 2, 11, 5, 1, SSD1306_WHITE);
    else        g.drawRoundRect(x - 5, y - 2, 11, 5, 1, SSD1306_WHITE);
    g.fillRect(x + (f > 0 ? 3 : -4), y - 2 + tilt, 2, 5, SSD1306_WHITE);
    for (int w = -3; w <= 3; w += 6) {                       // колёса
      g.drawFastHLine(x + w - 1, y - 3, 3, SSD1306_WHITE);
      g.drawFastHLine(x + w - 1, y + 3, 3, SSD1306_WHITE);
    }
    g.drawPixel(x, y, p == 1 ? SSD1306_BLACK : SSD1306_WHITE);
    if (now < q.boost)
      for (int k = 0; k < 3; k++) g.drawFastHLine(x - f * (8 + k * 4) - (f > 0 ? 2 : 0), y - 1 + (int)((now / 40 + k) % 3), 3, SSD1306_WHITE);
    else if (q.draft)
      for (int k = 0; k < 2; k++) g.drawPixel(x + f * (8 + (int)((now / 50 + k * 3) % 6)), y - 2 + k * 4, SSD1306_WHITE);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    uint8_t* buf = g.getBuffer();
    c.dpy.clear();
    char s[48];
    int left = (int)((FINISH - max(car[0].x, car[1].x)) / 4);
    if (left < 150) snprintf(s, sizeof s, "ФИНИШ %dМ", max(0, left));
    else            snprintf(s, sizeof s, "%d КМ/Ч", (int)(pace * 2.4f));
    const char* mid_ = s;
    if (m.over())      mid_ = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner) mid_ = m.winner == 1 ? "ЗЕЛЕНЫЙ!" : "СИНИЙ!";
    if (m.over()) c.dpy.textCentered(4, mid_, 1);
    else Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid_);

    // трава растром, бордюр полосами, разметка пунктиром — всё едет вместе с дорогой
    for (int sx = 0; sx < AW; sx++) {
      float x = cam + (mirror ? AW - 1 - sx : sx);
      float my = road(mid, x), h = road(half, x);
      int top = AY + (int)lroundf(my - h), bot = AY + (int)lroundf(my + h);
      if (((int)x / 3 * 7) % 5 < 2) Gfx::vspan(buf, sx, AY, top - 2, 3);
      if (((int)x / 3 * 7) % 5 < 2) Gfx::vspan(buf, sx, bot + 2, 63, 3);
      bool curb = ((int)x / 4) & 1;
      if (top >= AY) { Gfx::pixel(buf, sx, top); if (curb) Gfx::pixel(buf, sx, top - 1); }
      if (bot <= 63) { Gfx::pixel(buf, sx, bot); if (curb) Gfx::pixel(buf, sx, bot + 1); }
      if ((int)x % 16 < 7) Gfx::pixel(buf, sx, AY + (int)lroundf(my));
      if ((x > 71 && x < 78) || (x > FINISH && x < FINISH + 7))                                                  // старт и финиш
        for (int y = top; y <= bot; y++) if (((int)x / 2 + y / 2) & 1) Gfx::pixel(buf, sx, y);
    }
    for (auto& d : pads) {
      if (!d.on) continue;
      int x = px(d.x), y = AY + (int)d.y, f = mirror ? -1 : 1, blink = (int)(c.now / 90) % 3;
      for (int k = 0; k < 3; k++) {
        if (k == blink) continue;
        int ax = x + f * (k * 5 - 5);
        g.drawLine(ax, y - 3, ax + f * 3, y, SSD1306_WHITE);
        g.drawLine(ax, y + 3, ax + f * 3, y, SSD1306_WHITE);
      }
    }
    for (auto& t : traffic) {
      if (!t.on) continue;
      int x = px(t.x), y = AY + (int)lroundf(t.y);
      g.fillRect(x - 6, y - 4, 13, 9, SSD1306_BLACK);
      g.drawRect(x - 5, y - 3, 11, 7, SSD1306_WHITE);        // фургон с полосой по крыше
      g.drawFastHLine(x - 3, y, 7, SSD1306_WHITE);
    }
    drawCar(g, 0, c.now);
    drawCar(g, 1, c.now);
    for (int p = 0; p < 2; p++) {                            // у края экрана — тревога
      if (!m.playing() || car[p].x - cam > 24 || !((c.now / 90) & 1)) continue;
      int x = mirror ? AW - 4 : 1, y = AY + (int)car[p].y;
      g.fillRect(x, max(AY, y - 5), 2, 6, SSD1306_WHITE);
      g.fillRect(x, min(61, y + 3), 2, 2, SSD1306_WHITE);
    }
    if (c.now < startAt && m.playing()) drawCountdown(c, startAt - c.now);
    c.dpy.flush();
  }
};

RaceGame s_game;
}  // namespace

Game* gameRace() { return &s_game; }
