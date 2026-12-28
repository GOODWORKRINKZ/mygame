#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  ПТИЦА — между труб (1 игрок)
// ============================================================
//  ЗЕЛЁНАЯ — взмах, СИНЯЯ — камнем вниз. Второй жест превращает
//  известную всем забаву в игру на выбор: успеть нырнуть или обойтись.
//  Монета в щели всегда висит у края: безопасно или с монетой.
//  Каждые десять труб — ночь или день, дальше трубы начинают ездить.
//  Жизней три: задел трубу — теряешь перо и секунду летишь насквозь.
//  С одной жизнью новичок играл шесть секунд и бросал.
//
//  Матрица — тот же полёт в четыре столбца: птица слева, трубы едут.

namespace {

const float BX = 26.0f;                    // где на экране птица
const float GRAV = 230.0f, FLAP = -77.0f, DIVE = 140.0f;
const int   PIPE_W = 11, PIPES = 4, FEATHERS = 3;
const uint32_t SAFE_MS = 1500;             // столько после удара летим сквозь трубы
const float GROUND = 61.0f;

const Note T_BIRD[] = { {784, 80}, {988, 80}, {1175, 80}, {0, 80}, {988, 80}, {1175, 200} };
const MusicTrack MUSIC = makeTrack(T_BIRD);

const uint16_t SPR_BIRD[3][9] = {          // 13x9: крыло вверх, прямо, вниз
  { 0x0F80, 0x3060, 0x7030, 0xC8F0, 0xC848, 0xFFF8, 0x47F0, 0x3060, 0x0F80 },
  { 0x0F80, 0x1060, 0x2030, 0x7CF0, 0xC448, 0xFFF8, 0x47F0, 0x3060, 0x0F80 },
  { 0x0F80, 0x1060, 0x2030, 0x40F0, 0x7C48, 0xC7F8, 0xC7F0, 0x7860, 0x0F80 },
};

class BirdGame : public Game {
public:
  const char* name() const override { return "ПТИЦА"; }
  const char* id() const override { return "bird"; }
  const uint16_t* icon() const override { return ICON_BIRD; }
  const char* hint() const override { return "ЗЕЛЕНАЯ=ВЗМАХ СИНЯЯ=НЫРОК"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 210, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "ЗЕЛЕНАЯ = ВЗМАХ",
      "СИНЯЯ = КАМНЕМ ВНИЗ",
      "ЛЕТИ МЕЖДУ ТРУБ",
      "МОНЕТА = +2 ОЧКА",
      "10 ТРУБ = ЖИЗНЬ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    y = 32;
    vy = 0;
    flying = false;
    passed = 0;
    ground = 0;
    flapAt = diveAt = deadAt = safeUntil = 0;
    dead = false;
    lives = FEATHERS;
    for (int i = 0; i < PIPES; i++) { pipe[i].x = 150.0f + i * SPACING; fill(pipe[i], i); }
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ТРУБ %d", passed);
      if (run.result(in, c, "ПТИЦА", line, theme())) { reset(); playMusic(c); }
      return;
    }
    if (!flying && (in.p1.pressed || in.p2.pressed)) flying = true;
    if (!dead && in.p1.pressed) {
      vy = FLAP;
      flapAt = c.now;
      c.out.slide(700, 1000, 45);
    }
    if (!dead && in.p2.pressed) {
      vy = DIVE;
      diveAt = c.now;
      c.out.slide(900, 450, 70);
    }
    if (flying) {
      vy += GRAV * c.dt;
      if (vy > 190) vy = 190;
      y += vy * c.dt;
      if (y < 3) { y = 3; if (vy < 0) vy = 0; }
    } else {
      y = 32 + 3 * sinf(c.now * 0.005f);
    }
    float v = speed();
    if (!dead) {
      ground += v * c.dt;
      if (flying) movePipes(v, c);
    }
    if (y >= GROUND - 4) {
      y = GROUND - 4;
      crash(c);
      if (!dead) vy = FLAP * 1.15f;                          // отскочила от земли
    }
    if (dead && c.now >= deadAt + 700) { run.finish(c); return; }
    render(c);
    oled(c);
  }

private:
  static constexpr float SPACING = 54.0f;
  struct Pipe { float x, gy, amp, ph; uint8_t gap; bool counted, coin; int8_t coinSide; };

  SoloRun  run;
  Pipe     pipe[PIPES];
  float    y = 32, vy = 0, ground = 0;
  int      passed = 0, lives = FEATHERS;
  bool     flying = false, dead = false;
  uint32_t flapAt = 0, diveAt = 0, deadAt = 0, safeUntil = 0;

  float speed() const { float s = 36.0f + passed * 0.6f; return s > 72 ? 72 : s; }
  float centre(const Pipe& p, uint32_t now) const { return p.gy + p.amp * sinf(now * 0.0017f + p.ph); }

  void fill(Pipe& p, int order) {
    int n = passed + order, g = n < 4 ? 42 - n * 2 : 34 - n / 4;             // первые четыре — пошире
    p.gap = (uint8_t)(g < 22 ? 22 : g);
    p.amp = passed + order >= 14 ? min(10.0f, 3.0f + (passed - 10) * 0.25f) : 0;
    p.ph = random(628) / 100.0f;
    float lo = p.gap / 2 + 4 + p.amp, hi = GROUND - p.gap / 2 - 4 - p.amp;
    p.gy = lo + random((long)((hi - lo) * 10) + 1) / 10.0f;
    p.counted = false;
    p.coin = passed + order > 1 && random(100) < 45;
    p.coinSide = random(2) ? 1 : -1;
  }

  void movePipes(float v, Ctx& c) {
    for (auto& p : pipe) {
      p.x -= v * c.dt;
      if (p.x < -PIPE_W - 2) {
        float far = 0;
        for (auto& o : pipe) far = max(far, o.x);
        p.x = far + SPACING;
        fill(p, 3);
      }
      float cy = centre(p, c.now), half = p.gap / 2.0f;
      if (p.coin && fabsf(p.x + PIPE_W / 2.0f - BX) < 8 && fabsf(cy + p.coinSide * (half - 6) - y) < 7) {
        p.coin = false;
        run.score += 2;
        c.out.sfx(Sfx::Pickup);
        c.fx.flash(rgb(120, 90, 0), 120);
      }
      if (!p.counted && p.x + PIPE_W < BX - 5) {
        p.counted = true;
        passed++;
        run.score++;
        c.out.tone((uint16_t)(880 + (passed % 10) * 60), 40);
        c.out.buzz(14);
        if (passed % 10 == 0) {                              // десяток — перо обратно
          lives = min(FEATHERS, lives + 1);
          c.out.sfx(Sfx::LevelUp);
          c.fx.flash(theme(), 300);
        }
      }
      bool inX = BX + 5 > p.x && BX - 5 < p.x + PIPE_W;
      if (inX && (y - 3.5f < cy - half || y + 3.5f > cy + half)) crash(c);
    }
  }

  void crash(Ctx& c) {
    if (dead || c.now < safeUntil) return;
    if (--lives > 0) {                                       // потеряла перо, но летит дальше
      safeUntil = c.now + SAFE_MS;
      vy = FLAP * 0.8f;
      c.out.sfx(Sfx::Error);
      c.out.buzzPattern(2, 70, 50);
      c.fx.flash(rgb(160, 0, 0), 200);
      return;
    }
    dead = true;
    deadAt = c.now;
    vy = -60;
    c.out.sfx(Sfx::Explode);
    c.out.buzz(180);
    c.fx.flash(rgb(255, 255, 255), 160);
  }

  // ---------------- лента ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    bool night = (passed / 10) & 1;
    L.fillRect(MATRIX_COL0, 0, MATRIX_SIZE, MATRIX_SIZE, night ? rgb(2, 2, 14) : rgb(0, 8, 14));
    for (auto& p : pipe) {
      float col = (p.x + PIPE_W / 2.0f - BX) / 26.0f;         // 26 px экрана на столбец
      if (col < -0.6f || col > 3.6f) continue;
      float cy = centre(p, c.now) / 16.0f - 0.5f;             // 16 px на ряд
      for (int r = 0; r < 4; r++) {
        float open = 1.0f - fabsf(r - cy) / 0.95f;
        if (open < 0) open = 0;
        Color g = colScale(rgb(0, 200, 30), (uint8_t)(170 * (1 - open)));
        L.addAAXY(MATRIX_COL0 + col, (float)r, g);
      }
    }
    float by = y / 16.0f - 0.5f;
    by = by < 0 ? 0 : by > 3 ? 3 : by;
    bool blink = c.now < safeUntil && ((c.now / 80) & 1);
    L.addAAXY(MATRIX_COL0, by, dead || blink ? rgb(255, 0, 0) : rgb(255, 190, 0));
    // зелёный рукав вспыхивает взмахом, синий — нырком; фон: жизни и путь к десятку
    int ten = passed % 10;
    for (int i = 0; i < 8; i++) {
      float a = 1.0f - (c.now - flapAt) / 260.0f - i * 0.10f, d = 1.0f - (c.now - diveAt) / 260.0f - i * 0.10f;
      Color base = i < ten * 8 / 10 ? rgb(40, 28, 0) : rgb(3, 2, 0);
      L.set(ARM_P1, i, i < lives ? rgb(110, 14, 14) : rgb(3, 2, 0));
      L.set(ARM_P2, i, base);
      if (flapAt && a > 0) L.add(ARM_P1, i, colScale(COL_P1, (uint8_t)(a * 200)));
      if (diveAt && d > 0) L.add(ARM_P2, i, colScale(COL_P2, (uint8_t)(d * 200)));
    }
  }

  // ---------------- экран ----------------
  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    uint8_t* buf = g.getBuffer();
    c.dpy.clear();

    // дальние холмы и облака едут медленнее — глубина
    for (int x = 0; x < OLED_WIDTH; x++) {
      float w = (x + ground * 0.25f) * 0.05f;
      int h = (int)(6 + 4 * sinf(w) + 3 * sinf(w * 2.3f));
      Gfx::vspan(buf, x, (int)GROUND - h, (int)GROUND - 1, 3);
    }
    for (int i = 0; i < 3; i++) {
      int x = (int)fmodf(i * 61.0f + 400.0f - fmodf(ground * 0.4f, 183.0f), 183.0f) - 24;
      int yy = 18 + i * 7;
      g.fillRoundRect(x, yy, 18, 5, 2, SSD1306_WHITE);
      g.fillCircle(x + 7, yy, 4, SSD1306_WHITE);
      Gfx::rectDither(buf, x + 2, yy + 1, 14, 3, 6);
    }

    for (auto& p : pipe) {
      int x = (int)p.x;
      if (x > OLED_WIDTH || x < -PIPE_W - 2) continue;
      float cy = centre(p, c.now);
      int t = (int)(cy - p.gap / 2.0f), b = (int)(cy + p.gap / 2.0f);
      drawPipe(g, buf, x, 0, t - 1, t - 5);
      drawPipe(g, buf, x, b, (int)GROUND - 1, b);
      if (p.coin) {
        int cx = x + PIPE_W / 2, yy = (int)(cy + p.coinSide * (p.gap / 2 - 6));
        int w = 1 + abs((int)((c.now / 90) % 6) - 3);
        g.fillRoundRect(cx - w, yy - 3, w * 2 + 1, 7, w > 1 ? 2 : 0, SSD1306_WHITE);
      }
    }
    // земля с бегущей штриховкой
    g.drawFastHLine(0, (int)GROUND, OLED_WIDTH, SSD1306_WHITE);
    for (int x = -((int)ground % 6); x < OLED_WIDTH; x += 6) g.drawLine(x, 63, x + 2, 62, SSD1306_WHITE);

    // птица: чёрная подложка, рисунок, наклон — смещением носа
    int f = dead ? 1 : c.now - flapAt < 90 ? 2 : (c.now / 110) & 1;
    int by = (int)y;
    bool ghost = !dead && c.now < safeUntil && ((c.now / 80) & 1);
    for (int pass = 0; pass < (ghost ? 1 : 2); pass++)
      for (int r = 0; r < 9; r++) {
        uint16_t bits = SPR_BIRD[f][r];
        int a = 0, b = 12;
        while (a < 13 && !(bits & (0x8000 >> a))) a++;
        while (b > 0 && !(bits & (0x8000 >> b))) b--;
        for (int i = a; i <= b; i++) {
          int tilt = (int)((i - 6) * vy / 700.0f);
          int px = (int)BX - 6 + i, py = by - 4 + r + tilt;
          if (pass == 0) { g.fillRect(px - 1, py - 1, 3, 3, SSD1306_BLACK); }
          else if (bits & (0x8000 >> i)) g.drawPixel(px, py, SSD1306_WHITE);
        }
      }
    if (diveAt && c.now - diveAt < 160 && !dead)
      for (int i = -1; i <= 1; i++) g.drawFastVLine((int)BX + i * 4, by - 14, 6, SSD1306_WHITE);

    // счёт
    char t[10];
    snprintf(t, sizeof t, "%d", run.score);
    int w = Display::textWidth(t, 2);
    g.fillRect(64 - w / 2 - 2, 0, w + 3, 16, SSD1306_BLACK);
    c.dpy.textCentered(1, t, 2);
    g.fillRect(0, 0, 31, 10, SSD1306_BLACK);
    for (int i = 0; i < FEATHERS; i++) Gfx::heart(g, 1 + i * 10, 1, i < lives);
    if (!flying) {
      g.fillRect(44, 22, 84, 21, SSD1306_BLACK);
      c.dpy.text(48, 24, "ЗЕЛЕНАЯ=ВЗМАХ", 1);
      c.dpy.text(48, 33, "СИНЯЯ=НЫРОК", 1);
    }
    // ночь — весь кадр в негатив
    if ((passed / 10) & 1) for (int i = 0; i < OLED_WIDTH * OLED_HEIGHT / 8; i++) buf[i] = (uint8_t)~buf[i];
    c.dpy.flush();
  }

  static void drawPipe(Adafruit_SSD1306& g, uint8_t* buf, int x, int y0, int y1, int lipY) {
    if (y1 < y0) return;
    g.fillRect(x + 1, y0, PIPE_W - 2, y1 - y0 + 1, SSD1306_BLACK);
    Gfx::rectDither(buf, x + 2, y0, 3, y1 - y0 + 1, 12);
    Gfx::rectDither(buf, x + 5, y0, 3, y1 - y0 + 1, 5);
    g.drawFastVLine(x + 1, y0, y1 - y0 + 1, SSD1306_WHITE);
    g.drawFastVLine(x + PIPE_W - 2, y0, y1 - y0 + 1, SSD1306_WHITE);
    g.fillRect(x, lipY, PIPE_W, 5, SSD1306_WHITE);
    g.drawFastHLine(x + 2, lipY + 2, PIPE_W - 4, SSD1306_BLACK);
  }
};

BirdGame s_game;
}  // namespace

Game* gameBird() { return &s_game; }
