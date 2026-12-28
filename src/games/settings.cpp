#include "games.h"
#include "gfx.h"

// ============================================================
//  НАСТРОЙКИ — яркость, звук, вибрация, тест железа, сброс рекордов
// ============================================================
//  Зелёная — следующая строка, синяя — изменить, MENU — выход.
//  Сохраняется во флеш при выходе из строки.

void runDiagnostics();                      // main.cpp

namespace {

class SettingsApp : public Game {
public:
  const char* name() const override { return "НАСТРОЙКИ"; }
  const char* id() const override { return "setup"; }
  const uint16_t* icon() const override { return ICON_SETTINGS; }
  const char* hint() const override { return "ЯРКОСТЬ, ЗВУК, ВИБРО, ТЕСТ"; }
  Cat     category() const override { return Cat::System; }
  uint8_t players() const override { return 1; }
  bool    fullCanvas() const override { return true; }
  bool    pausable() const override { return false; }
  const char* recordUnit() const override { return nullptr; }

  void reset() override { row = 0; wipeArm = 0; }

  void update(const Inputs& in, Ctx& c) override {
    Settings& s = store.settings();
    if (in.p1.pressed) { row = (row + 1) % ROWS; wipeArm = 0; c.out.sfx(Sfx::Click); store.saveSettings(); }
    if (in.p2.pressed) {
      switch (row) {
        case 0: s.light = (uint8_t)((s.light + 1) % 5); c.leds.setLevel(LED_LEVELS[s.light]); break;
        case 1: s.volume = (uint8_t)((s.volume + 1) % 3); c.out.setVolume(s.volume); break;
        case 2: s.vibro = !s.vibro; c.out.setVibro(s.vibro); c.out.buzz(80); break;
        case 3: runDiagnostics(); c.leds.setFullCanvas(true); break;
        case 4:                               // стираем только вторым нажатием
          if (wipeArm && c.now - wipeArm < 2500) { store.wipe(); wipeArm = 0; c.out.sfx(Sfx::Explode); done = c.now; }
          else { wipeArm = c.now; c.out.sfx(Sfx::Error); }
          break;
      }
      store.saveSettings();
      if (row < 3) c.out.sfx(Sfx::Beep);
    }
    if (wipeArm && c.now - wipeArm >= 2500) wipeArm = 0;

    // лента показывает выбранную яркость на всех цветах сразу
    LedStrip& L = c.leds;
    for (int i = 0; i < 8; i++) { L.set(ARM_P1, i, COL_P1); L.set(ARM_P2, i, COL_P2); }
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++) L.setXY(MATRIX_COL0 + x, y, y == 0 ? rgb(255, 0, 0) : y == 1 ? rgb(255, 170, 0) : y == 2 ? rgb(255, 255, 255) : rgb(180, 0, 255));

    if (!c.dpy.ready()) return;
    c.dpy.clear();
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.text(0, 1, "НАСТРОЙКИ", 1);
    char ma[48];
    snprintf(ma, sizeof ma, "%uМА", c.leds.lastMa());
    c.dpy.text(OLED_WIDTH - Display::textWidth(ma, 1), 1, ma, 1);
    static const char* VOL[3] = { "ВЫКЛ", "ТИХО", "ГРОМКО" };
    const char* nm[ROWS] = { "ЯРКОСТЬ", "ЗВУК", "ВИБРО", "ТЕСТ ЖЕЛЕЗА", "СТЕРЕТЬ РЕКОРДЫ" };
    for (int i = 0; i < ROWS; i++) {
      int y = 16 + i * 8;
      bool cur = i == row;
      if (cur) g.fillRect(0, y - 1, OLED_WIDTH, 9, SSD1306_WHITE);
      g.setTextColor(cur ? SSD1306_BLACK : SSD1306_WHITE);
      c.dpy.text(3, y, nm[i], 1);
      if (i == 0) for (int k = 0; k < 5; k++) {
        uint16_t col = cur ? SSD1306_BLACK : SSD1306_WHITE;
        if (k <= s.light) g.fillRect(84 + k * 8, y, 6, 7, col); else g.drawRect(84 + k * 8, y, 6, 7, col);
      }
      if (i == 1) c.dpy.text(88, y, VOL[s.volume], 1);
      if (i == 2) c.dpy.text(88, y, s.vibro ? "ВКЛ" : "ВЫКЛ", 1);
    }
    g.setTextColor(SSD1306_WHITE);
    const char* foot = "СИН=МЕНЯТЬ ЗЕЛ=ДАЛЕЕ";
    if (wipeArm) foot = "СИНЯЯ ЕЩЕ РАЗ = ДА";
    else if (done && c.now - done < 1500) foot = "СТЕРТО";
    c.dpy.textCentered(57, foot, 1);
    c.dpy.flush();
  }

private:
  static const int ROWS = 5;
  int      row = 0;
  uint32_t wipeArm = 0, done = 0;
};

SettingsApp s_app;
}  // namespace

Game* gameSettings() { return &s_app; }
