#include "games.h"
#include "gfx.h"
#include <math.h>
#include <stdlib.h>

// ============================================================
//  СИНХРОН — нажмите одновременно (кооператив)
// ============================================================
//  Два огня летят с краёв навстречу друг другу. Нажать надо обоим и
//  ровно в миг встречи. Окно сужается с 260 до 45 мс, полёт каждый раз
//  разной длины, а с третьего уровня огни то разгоняются, то тормозят —
//  глазам верить нельзя. Помогает звук: он растёт и обрывается точно в
//  момент встречи.

namespace {

const int   LIVES = 3;
const float TOL0 = 260, TOL_MIN = 45, TOL_MUL = 0.88f;
const float CENTER = (LED_COUNT - 1) / 2.0f;

class SyncGame : public Game {
public:
  const char* name() const override { return "СИНХРОН"; }
  const char* id() const override { return "sync"; }
  const uint16_t* icon() const override { return ICON_SYNC; }
  const char* hint() const override { return "НАЖМИТЕ ОБА В МИГ ВСТРЕЧИ"; }
  bool  coop() const override { return true; }
  Color theme() const override { return rgb(0, 255, 220); }
  bool  fullCanvas() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "ВДВОЕМ ПРОТИВ КОНСОЛИ",
      "ОГНИ ЛЕТЯТ НАВСТРЕЧУ",
      "НАЖМИТЕ ОБА, КОГДА",
      "ОНИ СОЙДУТСЯ",
      "СЛУШАЙТЕ ЗВУК:",
      "ОН ОБОРВЕТСЯ В СРОК",
      "ОКНО ВСЕ УЖЕ",
      "3 ОШИБКИ = КОНЕЦ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    tol = TOL0;
    level = 1;
    lives = LIVES;
    streak = 0;
    arm(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ОКНО %d МС", (int)tol);
      if (run.result(in, c, "РАЗЛАД", line, theme())) reset();
      return;
    }
    const BtnState* btn[2] = { &in.p1, &in.p2 };
    if (ph == Ph::Ready && c.now >= until) {
      ph = Ph::Fly;
      startAt = c.now;
      travel = (uint32_t)random(1150, 1900);
      if (level > 6) travel = travel * 85 / 100;
      shape = level < 3 ? 1.0f : random(3) == 0 ? 1.0f : random(2) ? 1.9f : 0.55f;
      meetAt = c.now + travel;
      c.out.slide(300, 1500, (uint16_t)travel);
    } else if (ph == Ph::Fly) {
      for (int p = 0; p < 2; p++) {
        if (fired[p] || !btn[p]->pressed) continue;
        fired[p] = true;
        err[p] = (int)((int32_t)btn[p]->pressedAt - (int32_t)meetAt);
      }
      if ((fired[0] && fired[1]) || c.now > meetAt + (uint32_t)tol + 220) judge(c);
    } else if (ph == Ph::Judge && c.now >= until) {
      if (lives <= 0) { run.finish(c); return; }
      arm(c.now);
    }
    render(c);
    oled(c);
  }

  // Консоль-напарник жмёт в срок, но с человеческим разбросом.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.busy(c.now)) return me.down;
    if (run.over || ph != Ph::Fly || fired[p]) return false;
    if (me.seen != meetAt) { me.seen = meetAt; me.planAt = meetAt - 8 + (int)gauss(17); }
    if (c.now >= me.planAt) me.press(c.now, 70, 150);
    return me.down;
  }

private:
  enum class Ph : uint8_t { Ready, Fly, Judge };
  SoloRun  run;
  Ph       ph = Ph::Ready;
  float    tol = TOL0, shape = 1;
  int      level = 1, lives = LIVES, streak = 0, err[2] = {0, 0};
  bool     fired[2] = {false, false}, good = false;
  uint32_t until = 0, startAt = 0, meetAt = 0, travel = 1500;
  const char* say = "";

  void arm(uint32_t now) {
    ph = Ph::Ready;
    until = now + 900;
    fired[0] = fired[1] = false;
    err[0] = err[1] = 0;
  }

  void judge(Ctx& c) {
    good = fired[0] && fired[1] && abs(err[0]) <= tol && abs(err[1]) <= tol;
    ph = Ph::Judge;
    until = c.now + 1500;
    if (good) {
      streak++;
      int gap = abs(err[0] - err[1]);
      run.score += 10 + level + (gap <= 15 ? 10 : 0);
      level++;
      tol = max(TOL_MIN, tol * TOL_MUL);
      say = gap <= 15 ? "ДУША В ДУШУ!" : gap <= 40 ? "СИНХРОН!" : "ЕСТЬ!";
      c.out.sfx(gap <= 15 ? Sfx::Fanfare : Sfx::LevelUp);
      c.out.buzz(40);
      c.fx.burst(CENTER, rgb(0, 255, 200), 14, 24.0f);
      return;
    }
    streak = 0;
    lives--;
    if (!fired[0] && !fired[1]) say = "ПРОСПАЛИ ОБА";
    else if (!fired[0])         say = "ЗЕЛЕНЫЙ УСНУЛ";
    else if (!fired[1])         say = "СИНИЙ УСНУЛ";
    else                        say = err[0] < 0 && err[1] < 0 ? "РАНО!" : err[0] > 0 && err[1] > 0 ? "ПОЗДНО!" : "ВРАЗНОБОЙ";
    c.out.sfx(Sfx::Error);
    c.out.buzz(120);
    c.fx.flash(rgb(160, 0, 0), 260);
  }

  // Доля пути 0..1: встреча всегда в срок, но дорога к ней — разная.
  float path(uint32_t now) const {
    float t = min(1.0f, (float)(now - startAt) / travel);
    return powf(t, shape);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    if (ph == Ph::Judge) {
      for (int i = 0; i < LED_COUNT; i++) {
        float d = fabsf(i - CENTER);
        L.set(i, good ? colScale(rgb(0, 255, 180), (uint8_t)(220 / (1.0f + d * 0.4f))) : rgb((uint8_t)(((c.now / 100) & 1) ? 130 : 40), 0, 0));
      }
      return;
    }
    float half = max(0.5f, tol / travel * CENTER);           // окно — тусклая зона в центре
    for (int i = 0; i < LED_COUNT; i++) if (fabsf(i - CENTER) <= half) L.set(i, rgb(16, 22, 22));
    if (ph == Ph::Ready) {
      uint8_t b = (uint8_t)(40 + sin8((uint8_t)(c.now / 4)) / 3);
      L.set(0, colScale(COL_P1, b));
      L.set(LED_COUNT - 1, colScale(COL_P2, b));
      return;
    }
    float t = path(c.now) * CENTER;
    L.addAA(t, fired[0] ? rgb(255, 255, 255) : COL_P1);
    L.addAA(t - 1, colScale(COL_P1, 60));
    L.addAA(LED_COUNT - 1 - t, fired[1] ? rgb(255, 255, 255) : COL_P2);
    L.addAA(LED_COUNT - t, colScale(COL_P2, 60));
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    for (int i = 0; i < LIVES; i++) Gfx::heart(g, 1 + i * 11, 0, i < lives);
    snprintf(s, sizeof s, "ОКНО %d", (int)tol);
    c.dpy.text(0, 9, s, 1);
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 2), 0, s, 2);

    const int Y = 38, R = 9;
    float t = ph == Ph::Fly ? path(c.now) : ph == Ph::Judge ? 1.0f : 0.0f;
    int gap = (int)((1.0f - t) * 50);
    g.drawFastHLine(0, Y, OLED_WIDTH, SSD1306_WHITE);
    int w = max(2, (int)(tol / travel * 50));                // окно
    g.fillRect(64 - w, Y - 14, w * 2, 29, SSD1306_BLACK);
    g.drawFastVLine(64 - w, Y - 14, 29, SSD1306_WHITE);
    g.drawFastVLine(64 + w - 1, Y - 14, 29, SSD1306_WHITE);
    for (int p = 0; p < 2; p++) {                            // две половинки одного круга
      int side = p == 1 ? -1 : 1, cx = 64 + side * gap;
      for (int dx = 0; dx <= R; dx++) {
        int h = (int)sqrtf((float)(R * R - dx * dx));
        int x = p == 1 ? cx - dx - 1 : cx + dx;
        if (ph == Ph::Fly && !fired[p] && (dx & 1) && p == 0) continue;     // зелёная — штрихом
        g.drawFastVLine(x, Y - h, h * 2 + 1, SSD1306_WHITE);
      }
    }
    if (ph == Ph::Judge) {
      if (good && ((c.now / 120) & 1)) g.drawCircle(64, Y, R + 4, SSD1306_WHITE);
      c.dpy.textCentered(55, say, 1);
      for (int p = 0; p < 2; p++) {
        if (fired[p]) snprintf(s, sizeof s, "%+d", err[p]);
        else          snprintf(s, sizeof s, "-");
        int x0 = p == 1 ? 0 : 88;
        g.fillRect(x0, Y - 11, 40, 9, SSD1306_BLACK);
        c.dpy.textCenteredIn(x0, x0 + 39, Y - 10, s, 1);
      }
    } else {
      snprintf(s, sizeof s, "УРОВЕНЬ %d", level);
      c.dpy.textCentered(55, s, 1);
    }
    c.dpy.flush();
  }
};

SyncGame s_game;
}  // namespace

Game* gameSync() { return &s_game; }
