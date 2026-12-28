#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  САЙМОН — запомни и повтори (1 игрок)
// ============================================================
//  Консоль играет серию, ты повторяешь. Символов три: зелёная половина,
//  синяя и — с пятого шага — вся лента белым: это обе кнопки сразу.
//  Благодаря третьему серия перестаёт быть "орлом и решкой".

namespace {

const int      MAX_LEN = 60;
const uint32_t THINK_MS = 4000, CHORD_MS = 110;
const uint16_t TONE[3] = { 440, 659, 880 };

class SimonGame : public Game {
public:
  const char* name() const override { return "САЙМОН"; }
  const char* id() const override { return "simon"; }
  const uint16_t* icon() const override { return ICON_SIMON; }
  const char* hint() const override { return "ЗАПОМНИ СЕРИЮ И ПОВТОРИ"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(160, 0, 255); }
  bool  fullCanvas() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "СМОТРИ И СЛУШАЙ",
      "ПОТОМ ПОВТОРИ",
      "БЕЛЫЙ = ОБЕ КНОПКИ",
      "ДУМАЙ ДО 4 СЕКУНД",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    len = shown = typed = 0;
    flash = waiting = -1;
    ph = Ph::Rest;
    until = gameMillis() + 900;
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "СЕРИЯ ИЗ %d", len);
      if (run.result(in, c, "САЙМОН", line, theme())) reset();
      return;
    }
    switch (ph) {
      case Ph::Rest:                                         // пауза, затем серия длиннее на один
        if (c.now < until) break;
        if (len < MAX_LEN) seq[len++] = (uint8_t)random(len >= 4 ? 3 : 2);
        shown = 0;
        ph = Ph::Show;
        until = c.now;
        break;
      case Ph::Show: {
        if (c.now < until) break;
        int ms = max(190, 480 - len * 14);
        if (flash >= 0) { flash = -1; until = c.now + (uint32_t)(ms * 4 / 10); break; }
        if (shown >= len) {
          ph = Ph::Input;
          typed = 0;
          waiting = -1;
          until = c.now + THINK_MS;
          c.out.sfx(Sfx::Beep);
          break;
        }
        flash = seq[shown++];
        until = c.now + (uint32_t)(ms * 6 / 10);
        c.out.tone(TONE[flash], (uint16_t)(ms * 6 / 10));
        break;
      }
      case Ph::Input: {
        if (flash >= 0 && c.now >= flashUntil) flash = -1;
        int key = -1;
        if (in.p1.pressed && in.p2.pressed) key = 2;
        else if (in.p1.pressed || in.p2.pressed) {
          int k = in.p1.pressed ? 0 : 1;
          if (waiting >= 0 && waiting != k) key = 2;         // вторая догнала первую
          else { waiting = k; waitUntil = c.now + CHORD_MS; }
        }
        if (key < 0 && waiting >= 0 && c.now >= waitUntil) key = waiting;
        if (key >= 0) { waiting = -1; type(key, c); }
        else if (c.now >= until) fail(c);
        break;
      }
      case Ph::Bad:
        if (c.now >= until) { run.finish(c); return; }
        break;
    }
    render(c);
    oled(c);
  }

private:
  enum class Ph : uint8_t { Rest, Show, Input, Bad };
  SoloRun  run;
  Ph       ph = Ph::Rest;
  uint8_t  seq[MAX_LEN];
  int      len = 0, shown = 0, typed = 0, flash = -1, waiting = -1;
  uint32_t until = 0, flashUntil = 0, waitUntil = 0;

  void type(int key, Ctx& c) {
    flash = key;
    flashUntil = c.now + 170;
    c.out.tone(TONE[key], 150);
    c.out.buzz(20);
    if (seq[typed] != key) { fail(c); return; }
    typed++;
    until = c.now + THINK_MS;
    if (typed < len) return;
    run.score = len;
    ph = Ph::Rest;
    until = c.now + 900;
    c.out.sfx(Sfx::LevelUp);
    c.fx.flash(rgb(0, 160, 60), 250);
  }

  void fail(Ctx& c) {
    ph = Ph::Bad;
    until = c.now + 1300;
    flash = seq[typed];                                      // показываем, что надо было нажать
    flashUntil = until;
    c.out.sfx(Sfx::Error);
    c.out.buzz(160);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    const int HALF = LED_COUNT / 2;
    uint8_t on = ph == Ph::Bad && ((c.now / 110) & 1) ? 60 : 255;
    for (int i = 0; i < LED_COUNT; i++) {
      int side = i < HALF ? 0 : 1;
      Color col = side == 0 ? COL_P1 : COL_P2;
      if (flash == 2)         L.set(i, colScale(rgb(255, 255, 255), (uint8_t)(on * 3 / 4)));
      else if (flash == side) L.set(i, colScale(col, on));
      else                    L.set(i, colScale(col, ph == Ph::Input ? 22 : 10));
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    const char* say = ph == Ph::Show ? "СМОТРИ" : ph == Ph::Input ? "ПОВТОРИ" : ph == Ph::Bad ? "ОШИБКА!" : len ? "ВЕРНО!" : "ГОТОВ?";
    c.dpy.text(0, 1, say, 2);
    snprintf(s, sizeof s, "Р%d", run.best);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 4, s, 1);

    // две половины круга, как у настоящего Саймона
    const int X = 64, Y = 38, R = 19;
    for (int side = 0; side < 2; side++) {
      bool lit = (flash == side || flash == 2) && !(ph == Ph::Bad && ((c.now / 110) & 1));
      for (int dx = 2; dx <= R; dx++) {
        int h = (int)sqrtf((float)(R * R - dx * dx));
        int x = side == 1 ? X - dx : X + dx;                 // синяя слева
        if (lit) g.drawFastVLine(x, Y - h, h * 2 + 1, SSD1306_WHITE);
        else { g.drawPixel(x, Y - h, SSD1306_WHITE); g.drawPixel(x, Y + h, SSD1306_WHITE); }
      }
      if (!lit) g.drawFastVLine(side == 1 ? X - 2 : X + 2, Y - R + 1, R * 2 - 1, SSD1306_WHITE);
    }
    snprintf(s, sizeof s, "%d", max(1, len));
    int w = Display::textWidth(s, 2);
    g.fillCircle(X, Y, 11, SSD1306_BLACK);
    g.drawCircle(X, Y, 11, SSD1306_WHITE);
    c.dpy.text(X - w / 2 + 1, Y - 7, s, 2);

    // сколько уже повторил
    int n = min(len, 21), done = ph == Ph::Input ? typed : ph == Ph::Rest ? len : 0;
    for (int i = 0; i < n; i++) {
      int x = 64 - n * 3 + i * 6;
      if (i < done) g.fillRect(x, 60, 4, 4, SSD1306_WHITE);
      else g.drawPixel(x + 1, 62, SSD1306_WHITE);
    }
    c.dpy.flush();
  }
};

SimonGame s_game;
}  // namespace

Game* gameSimon() { return &s_game; }
