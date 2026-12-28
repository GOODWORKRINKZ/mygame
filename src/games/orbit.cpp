#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ОРБИТА — отбей комету (2 игрока)
// ============================================================
//  Игра, написанная под форму этой консоли. Комета вылетает от кнопки
//  одного игрока, бежит по его рукаву, влетает в кольцо матрицы, делает
//  там до двух кругов в любую сторону и вылетает к сопернику. Отбить её
//  можно, только когда она в последних трёх светодиодах у твоей кнопки.
//  Сердцевина подсказывает, сколько кругов осталось. Каждый отбой —
//  быстрее, а долгий розыгрыш поджигает фитиль: с двенадцатого удара
//  подсказка гаснет, и остаётся только следить.
//
//  Геометрия — Route из canvas.h: рукав, кольцо, рукав в одной
//  координате.

namespace {

const int      ZONE = 3;                     // последние светодиоды у кнопки
const float    SPEED0 = 12.5f, SPEED_MUL = 1.09f;
const int      LAPS = 2, FUSE_AT = 12;
const uint32_t STUN_MS = 450;                // за удар вхолостую

const Note T_ORBIT[] = {
  {262, 150}, {330, 150}, {392, 150}, {523, 150}, {392, 150}, {330, 150},
  {294, 150}, {349, 150}, {440, 150}, {587, 150}, {440, 150}, {349, 150},
  {247, 150}, {294, 150}, {392, 150}, {494, 150},
};
const MusicTrack MUSIC = makeTrack(T_ORBIT);
const Note S_SERVE[] = { {523, 40}, {784, 40}, {1047, 60} };
const Note S_BOOM[]  = { {300, 60}, {200, 80}, {120, 160} };
const Note S_MISS[]  = { {200, 80}, {0, 30}, {180, 120} };
const SfxOverride BANK_ITEMS[] = { SFX_MEL(Beep, S_SERVE), SFX_MEL(Explode, S_BOOM), SFX_MEL(Error, S_MISS) };
const SfxBank BANK = makeBank(BANK_ITEMS);

class OrbitGame : public Game {
public:
  const char* name() const override { return "ОРБИТА"; }
  const char* id() const override { return "orbit"; }
  const uint16_t* icon() const override { return ICON_ORBIT; }
  const char* hint() const override { return "ОТБЕЙ КОМЕТУ У СВОЕЙ КНОПКИ"; }
  Color theme() const override { return rgb(255, 170, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "КОМЕТА ЛЕТИТ К ТЕБЕ",
      "ЧЕРЕЗ МАТРИЦУ",
      "ЖМИ, КОГДА ОНА В 3",
      "ОГНЯХ ОТ КНОПКИ",
      "ЦЕНТР: ЗЕЛЕНЫЙ - ПОРА",
      "ЖЕЛТЫЙ - ЕЩЕ КРУГ",
      "КАЖДЫЙ УДАР БЫСТРЕЕ",
      "МАТЧ ДО 3 ПОБЕД",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override { m.reset(); lastLoser = -1; newRound(gameMillis()); }

  void update(const Inputs& in, Ctx& c) override {
    if (!m.playing()) {
      if (m.tick(c.now)) { newRound(c.now); playMusic(c); }
      else {
        drawCelebration(c, m.winner, m.over());
        oled(c);
        return;
      }
    }
    if (serveAt) {                                           // комета мигает у подающего
      if (c.now >= serveAt) { serveAt = 0; c.out.sfx(Sfx::Beep); }
      render(c);
      oled(c);
      return;
    }
    const BtnState* btn[2] = { &in.p1, &in.p2 };
    for (int p = 0; p < 2; p++) {
      if (!btn[p]->pressed || c.now < stun[p]) continue;
      if (p == 1 - from && inZone()) {
        float len = (float)route.length();
        c.fx.burst(len - 1.0f - pos, p == 0 ? COL_P1 : COL_P2, 6, 16.0f, p == 0 ? &ARM_P1 : &ARM_P2);
        c.out.tone((uint16_t)min(2400, 700 + volleys * 60), 45);
        c.out.buzz(35);
        volleys++;
        speed *= SPEED_MUL;
        c.out.musicTempo(min(2.0f, 1.0f + volleys * 0.06f));
        if (volleys == FUSE_AT) { c.out.slide(300, 1500, 300); c.fx.flash(rgb(200, 60, 0), 250); }
        from = p;
        buildRoute();
        pos = max(0.0f, len - 1.0f - pos);
      } else {
        stun[p] = c.now + STUN_MS;
        c.out.sfx(Sfx::Error);
      }
    }
    pos += speed * c.dt;
    if (pos > route.length() - 0.5f) {
      int loser = 1 - from;
      lastLoser = loser;
      c.fx.burst(0.0f, rgb(255, 120, 0), 12, 24.0f, loser == 0 ? &ARM_P1 : &ARM_P2);
      c.out.sfx(Sfx::Explode);
      c.out.musicStop();
      m.winRound(from + 1, c.now, c);
    }
    render(c);
    oled(c);
  }

  // Консоль бьёт в середину зоны с человеческим разбросом: чем быстрее
  // комета, тем дороже та же ошибка во времени.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.busy(c.now)) return me.down;
    if (serveAt || !m.playing() || p == from) { me.seen = 0; return false; }
    if (!me.seen) { me.seen = 1; me.err = speed * gauss(rival.scale(0.11f, 0.036f)); }
    if (pos >= route.length() - 2.1f + me.err) me.press(c.now, 70, 160);
    return me.down;
  }

private:
  Match    m;
  Route    route;
  float    pos = 0, speed = SPEED0;
  int      from = 0, laps = 0, volleys = 0;                  // from: 0 зелёный, 1 синий
  int      lastLoser = -1;
  uint32_t serveAt = 0, stun[2] = {0, 0};

  void buildRoute() {
    laps = (int)random(0, LAPS + 1);
    int dir = random(2) ? 1 : -1;
    const Path& a = from == 0 ? ARM_P1 : ARM_P2;
    const Path& b = from == 0 ? ARM_P2 : ARM_P1;
    int gateA = from == 0 ? RING_GATE_P1 : RING_GATE_P2, gateB = from == 0 ? RING_GATE_P2 : RING_GATE_P1;
    int half = dir > 0 ? gateB - gateA : gateA - gateB;
    while (half < 0) half += RING.len;
    route.clear();
    route.add(a, 0, a.len, 1);                               // от кнопки к матрице
    route.add(RING, gateA, RING.len * laps + half + 1, dir); // по кольцу до чужих ворот
    route.add(b, b.len - 1, b.len, -1);                      // от матрицы к чужой кнопке
  }

  void newRound(uint32_t now) {
    speed = SPEED0;
    volleys = 0;
    stun[0] = stun[1] = 0;
    from = lastLoser >= 0 ? lastLoser : (int)random(2);      // подаёт проигравший
    buildRoute();
    pos = ZONE - 0.5f;
    serveAt = now + 1000;
  }

  bool inZone() const { return pos >= route.length() - ZONE - 0.5f; }

  int lapsLeft() const {
    int seg = route.segOf((int)pos);
    if (seg != 1) return seg < 1 ? laps : 0;
    float left = route.segStart(1) + route.segs[1].count - pos - 1.0f;
    return left > 0 ? (int)(left / RING.len) : 0;
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    bool zone = inZone() && !serveAt;
    for (int p = 0; p < 2; p++) {
      const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
      Color col = p == 0 ? COL_P1 : COL_P2;
      bool hot = zone && p == 1 - from;
      for (int i = 0; i < arm.len; i++) L.set(arm, i, colScale(col, (uint8_t)(i < ZONE ? (hot ? 160 : 42) : 14)));
      if (c.now < stun[p]) for (int i = 0; i < ZONE; i++) L.set(arm, i, ((c.now / 60) & 1) ? rgb(150, 0, 0) : rgb(30, 0, 0));
    }
    for (int i = 0; i < RING.len; i++) L.set(RING, i, rgb(5, 5, 8));
    int ll = lapsLeft();
    bool inRing = route.segOf((int)pos) == 1;
    Color core = ll >= 2 ? rgb(255, 40, 0) : ll == 1 ? rgb(255, 170, 0) : rgb(0, 220, 90);
    if (volleys >= FUSE_AT) core = rgb(60, 0, 20);           // фитиль: подсказки больше нет
    L.fill(CORE, colScale(core, (uint8_t)(inRing ? 90 + sin8((uint8_t)(c.now / 3)) / 2 : 22)));

    Color head = colLerp(rgb(255, 120, 0), rgb(255, 255, 220), sin8((uint8_t)(c.now / 4)));
    if (serveAt) { L.addAA(route, pos, colScale(head, (uint8_t)(60 + sin8((uint8_t)(c.now / 2)) / 2))); return; }
    L.addAA(route, pos, head);
    L.addAA(route, pos - 1.0f, colScale(head, 110));
    L.addAA(route, pos - 2.0f, colScale(head, 50));
  }

  // Точка маршрута на экране.
  void spot(float at, float& x, float& y) const {
    if (at < 0) at = 0;
    int seg = max(0, route.segOf((int)at));
    const RouteSeg& s = route.segs[seg];
    Gfx::place(*s.path, s.start + s.dir * (at - route.segStart((uint8_t)seg)), x, y);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    snprintf(s, sizeof s, volleys ? "УДАР %d" : "ОРБИТА", volleys);
    const char* mid = s;
    if (m.over())      mid = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner) mid = m.winner == 1 ? "ЗЕЛЕНЫЙ!" : "СИНИЙ!";
    if (m.over()) c.dpy.textCentered(4, mid, 1);
    else Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid);

    Gfx::board(g);
    g.fillCircle(Gfx::BOARD_X, Gfx::BOARD_Y, 8, SSD1306_WHITE);           // планета с кратерами
    g.fillCircle(Gfx::BOARD_X - 3, Gfx::BOARD_Y - 2, 2, SSD1306_BLACK);
    g.fillCircle(Gfx::BOARD_X + 3, Gfx::BOARD_Y + 3, 1, SSD1306_BLACK);
    float x, y;
    for (int p = 0; p < 2; p++) {                            // зоны отбоя — рамки у кнопок
      Gfx::place(p == 0 ? ARM_P1 : ARM_P2, 1.0f, x, y);
      bool hot = !serveAt && inZone() && p == 1 - from && m.playing();
      if (hot) g.fillRect(p == 0 ? 107 : 0, (int)y - 6, 21, 13, SSD1306_WHITE);
      else     g.drawRect(p == 0 ? 107 : 0, (int)y - 6, 21, 13, SSD1306_WHITE);
      if (c.now < stun[p]) {
        g.drawLine(p == 0 ? 107 : 0, (int)y - 6, p == 0 ? 127 : 20, (int)y + 6, SSD1306_WHITE);
        g.drawLine(p == 0 ? 107 : 0, (int)y + 6, p == 0 ? 127 : 20, (int)y - 6, SSD1306_WHITE);
      }
    }
    if (m.playing() && !(serveAt && ((c.now / 90) & 1))) {
      for (int k = 5; k >= 0; k--) {
        spot(pos - k * 0.7f, x, y);
        int r = k == 0 ? 3 : k < 3 ? 1 : 0;
        bool dark = k == 0 && inZone();
        g.fillCircle((int)lroundf(x), (int)lroundf(y), r, dark ? SSD1306_BLACK : SSD1306_WHITE);
        if (dark) g.drawCircle((int)lroundf(x), (int)lroundf(y), r + 1, SSD1306_BLACK);
      }
      int ll = lapsLeft();
      if (ll > 0 && volleys < FUSE_AT) {
        snprintf(s, sizeof s, "+%d", ll);
        g.setTextColor(SSD1306_BLACK);
        c.dpy.text(Gfx::BOARD_X - 5, Gfx::BOARD_Y - 3, s, 1);
        g.setTextColor(SSD1306_WHITE);
      }
    }
    c.dpy.flush();
  }
};

OrbitGame s_game;
}  // namespace

Game* gameOrbit() { return &s_game; }
