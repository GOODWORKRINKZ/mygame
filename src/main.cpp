#include <Arduino.h>
#include "esp_system.h"
#include "esp_sleep.h"
#include "config.h"
#include "hardware.h"
#include "fx.h"
#include "gfx.h"
#include "ui.h"
#include "game.h"
#include "games.h"
#include "sound.h"
#include "log.h"

// ============================================================
//  LED ARCADE — точка входа
// ============================================================
//  Состояния:
//    Menu    — карусель игр. Зелёная — дальше, синяя — назад, обе сразу —
//              следующий раздел, MENU — играть, удержание MENU — правила.
//    Help    — "как играть". Само показывается только перед первым запуском.
//    Seats   — "кто играет?" перед игрой на двоих: каждый жмёт свою кнопку,
//              за того, кто не нажал, играет консоль — соперник или напарник.
//    Play    — идёт игра. MENU — пауза.
//    Pause   — сцена замерла. Зелёная — дальше, синяя — заново, MENU — выход.
//    Attract — витрина в простое: рекорды и игры, в которые консоль играет
//              сама; дальше гаснет экран, потом глубокий сон.
//
//  Кадр фиксированный (FRAME_MS). Фронты кнопок ловит прерывание и
//  складывает в очередь; каждый проход loop() разбирает её и
//  "защёлкивает" фронты до следующего кадра — так быстрые нажатия
//  между кадрами не теряются, даже если цикл где-то постоял. Кадр OLED
//  уходит по I2C кусками (Display::pump), а не одним 25-мс блоком.

LedStrip    leds;
Display     dpy;
Output      out;
Fx          fx;
Button      btnP1, btnP2, btnMenu;
GameManager manager;

enum class AppState : uint8_t { Menu, Help, Seats, Play, Pause, Attract };
static AppState state = AppState::Menu;

static uint32_t lastFrame = 0;
static uint32_t lastInput = 0;      // для витрины и сна
static bool     menuLongUsed = false;
static uint8_t  helpPage = 0;       // текущая страница экрана "как играть"
static uint32_t resumeAt = 0;       // снятие с паузы: игра оживёт в этот момент
static int      slideDx = 0;        // карточка меню въезжает сбоку

// ---- «кто играет?» ----
static const uint32_t SEATS_WAIT_MS = 4000;      // столько ждём второго
static bool     seatReady[2] = {false, false};   // 0 зелёный, 1 синий
static uint32_t seatAt = 0;                      // когда сел первый
static uint32_t seatFrom = 0;                    // когда экран открылся
static bool     seatAgain = false;               // после матча с консолью: сразу реванш

// ---- защёлки фронтов между кадрами ----
struct Latch {
  bool     pressed = false;
  bool     released = false;
  bool     swallow = false;         // нажатие, сделанное для меню, игре не отдаём
  uint32_t lastHeld = 0;
  uint32_t pressedAt = 0;
};
static Latch latchP1, latchP2, latchMenu;

static void pollButton(Button& b, Latch& l) {
  b.update();
  if (b.pressed())  { l.pressed = true; l.pressedAt = b.pressedAt(); }
  if (b.released()) { l.released = true; l.lastHeld = b.lastHeldMs(); }
}

static void fillBtn(BtnState& s, Button& b, Latch& l) {
  s.pressed    = l.pressed;
  s.released   = l.released;
  s.held       = b.held();
  s.heldMs     = b.heldMs();
  s.lastHeldMs = l.lastHeld;
  s.pressedAt  = gameTime(l.pressedAt);
  l.pressed = l.released = false;
  if (l.swallow) {
    if (!s.held) l.swallow = false;
    s.pressed = s.released = s.held = false;
    s.heldMs = 0;
  }
}

// Кнопка, нажатая в меню или на паузе, в игру не "протекает", пока её не отпустят.
static void swallowButtons() {
  latchP1.swallow = btnP1.held();
  latchP2.swallow = btnP2.held();
  latchP1.pressed = latchP1.released = latchP2.pressed = latchP2.released = false;
}

static void applySettings() {
  const Settings& s = store.settings();
  leds.setLevel(LED_LEVELS[s.light]);
  out.setVolume(s.volume);
  out.setVibro(s.vibro);
}

void runDiagnostics();
static void runButtonTest();
static void playBootAnimation();

// ============================================================
//  setup
// ============================================================
void setup() {
  Serial.begin(115200);

  LOG_I("BOOT", "===== LED ARCADE =====");
  LOG_I("BOOT", "ESP32-C3 @%u MHz, flash %u, heap %u",
        (unsigned)ESP.getCpuFreqMHz(), (unsigned)ESP.getFlashChipSize(), (unsigned)ESP.getFreeHeap());
  LOG_I("BOOT", "pins: LED=%d I2C=%d/%d BTN=%d/%d/%d BUZZ=%d VIBRO=%d",
        PIN_LED, PIN_OLED_SDA, PIN_OLED_SCL,
        PIN_BTN_P1, PIN_BTN_P2, PIN_BTN_MENU, PIN_BUZZER, PIN_VIBRO);

  randomSeed(esp_random());

  leds.begin();
  dpy.begin();
  out.begin();
  store.begin();
  applySettings();
  fx.reset();

  btnP1.begin(PIN_BTN_P1);
  btnP2.begin(PIN_BTN_P2);
  btnMenu.begin(PIN_BTN_MENU);
  LOG_I("BTN", "idle levels P1=%d P2=%d MENU=%d (1=released)",
        digitalRead(PIN_BTN_P1), digitalRead(PIN_BTN_P2), digitalRead(PIN_BTN_MENU));

#if DIAG_ON_BOOT
  runDiagnostics();
#endif

  // консоль помнит, во что играли в прошлый раз
  manager.select(store.get("last", 0));

  playBootAnimation();
  leds.setFullCanvas(true);
  out.music(&MUSIC_MENU);
  lastInput = lastFrame = millis();
  LOG_I("BOOT", "ready in %lu ms, %d games", (unsigned long)millis(), manager.count());
}

// ============================================================
//  Заставка: заряды бегут от обеих кнопок, сталкиваются в матрице,
//  буквы логотипа съезжаются вместе с ними. ~1.2 с, раньше было ~6.
// ============================================================
static void playBootAnimation() {
  leds.setFullCanvas(true);
  out.sfx(Sfx::Fanfare);
  for (int f = 0; f <= 12; f++) {
    leds.fade(150);
    float p = f * 0.75f;
    leds.addAA(ARM_P1, p, COL_P1);
    leds.addAA(ARM_P2, p, COL_P2);
    leds.show();
    Ui::logo(dpy, f);
    out.update();
    delay(6);
  }
  for (int f = 0; f < 26; f++) {
    leds.fade(215);
    if (f == 0) leds.fill(CORE, rgb(255, 255, 255));
    for (int k = 0; k < 2; k++) {
      leds.addAA(RING, RING_GATE_P1 + f * 0.5f, colScale(COL_P1, (uint8_t)(250 - f * 9)));
      leds.addAA(RING, RING_GATE_P2 + f * 0.5f, colScale(COL_P2, (uint8_t)(250 - f * 9)));
    }
    leds.show();
    out.update();
    delay(16);
  }
}

// ============================================================
//  Диагностика ленты (НАСТРОЙКИ -> ТЕСТ ЖЕЛЕЗА)
// ============================================================
void runDiagnostics() {
  LOG_I("DIAG", "strip diagnostics start");
  out.musicStop();
  char l1[48], l2[48];
  snprintf(l1, sizeof l1, "ФИЗ %d  ИГРА %d", LED_PHYSICAL_COUNT, LED_COUNT);
  snprintf(l2, sizeof l2, "СТЕНЫ %d", LED_PHYSICAL_COUNT - LED_COUNT);

  // 1) цвета по всей физической ленте — жива ли она вообще
  dpy.clear();
  dpy.textCentered(6, "ТЕСТ ЛЕНТЫ", 2);
  dpy.textCentered(30, "1/3 ЦВЕТА (ФИЗ)", 1);
  dpy.textCentered(44, l1, 1);
  dpy.flushNow();
  leds.colorTest();

  // 2) бегущий пиксель по физическим номерам — для сборки карты
  dpy.clear();
  dpy.textCentered(6, "ТЕСТ ЛЕНТЫ", 2);
  dpy.textCentered(30, "2/3 СКАН (ФИЗ)", 1);
  dpy.textCentered(44, "РОЗОВЫЙ = СТЕНА", 1);
  dpy.flushNow();
  leds.physicalScanTest();

  // 3) бегущий пиксель по логическим номерам — проверка карты
  dpy.clear();
  dpy.textCentered(6, "ТЕСТ ЛЕНТЫ", 2);
  dpy.textCentered(30, "3/3 СКАН (ЛОГ)", 1);
  dpy.textCentered(44, l2, 1);
  dpy.flushNow();
  leds.oneByOneTest();

  LOG_I("DIAG", "strip diagnostics done");

  // 4) живой тест кнопок — пока не отпустят удержанием MENU
  runButtonTest();
}

// ============================================================
//  Тест кнопок: сырой уровень на ноге, счётчик нажатий и длительность
//  последнего. Нужен, чтобы отличить железное залипание (уровень на
//  ноге остаётся LOW после отпускания) от программного.
//  Рукав зелёного горит, пока нога P1 читается LOW; рукав синего — P2;
//  середина — MENU. Выход — удержание MENU.
// ============================================================
static void runButtonTest() {
  LOG_I("DIAG", "button test: P1=GPIO%d P2=GPIO%d MENU=GPIO%d, hold MENU to exit",
        PIN_BTN_P1, PIN_BTN_P2, PIN_BTN_MENU);

  // мы попали сюда удержанием MENU — дождёмся, пока её отпустят
  while (digitalRead(PIN_BTN_MENU) == LOW) delay(5);
  btnMenu.update();
  btnMenu.longPress();

  Button* btn[3] = { &btnP1, &btnP2, &btnMenu };
  const char* nm[3] = { "ЗЕЛ", "СИН", "МЕНЮ" };
  for (int i = 0; i < 3; i++) btn[i]->resetStats();
  uint32_t cnt[3] = {0, 0, 0}, lastDur[3] = {0, 0, 0};
  uint32_t relAt[3] = {0, 0, 0};              // когда отпустили в последний раз
  uint32_t minDown = 9999, minUp = 9999;      // самое короткое нажатие / пауза (P1+P2)
  uint32_t lastDraw = 0;

  for (;;) {
    uint32_t t = millis();
    for (int i = 0; i < 3; i++) {
      btn[i]->update();
      if (btn[i]->pressed()) {
        cnt[i]++;
        // пауза между отпусканием и новым нажатием — это предел скорости долбежа
        if (i < 2 && relAt[i] && t - relAt[i] < minUp) minUp = t - relAt[i];
        LOG_D("BTN", "%s down (gap %lu ms)", nm[i], relAt[i] ? (unsigned long)(t - relAt[i]) : 0UL);
      }
      if (btn[i]->released()) {
        lastDur[i] = btn[i]->lastHeldMs();
        relAt[i] = t;
        if (i < 2 && lastDur[i] < minDown) minDown = lastDur[i];
        LOG_D("BTN", "%s up after %lu ms", nm[i], (unsigned long)lastDur[i]);
      }
    }
    if (btnMenu.longPress()) break;

    bool r1 = digitalRead(PIN_BTN_P1) == LOW;
    bool r2 = digitalRead(PIN_BTN_P2) == LOW;
    bool rm = digitalRead(PIN_BTN_MENU) == LOW;

    leds.setFullCanvas(true);
    leds.clear();
    leds.fill(ARM_P1, r1 ? COL_P1 : colScale(COL_P1, 18));
    leds.fill(ARM_P2, r2 ? COL_P2 : colScale(COL_P2, 18));
    leds.fill(CORE,   rm ? rgb(255, 255, 255) : rgb(12, 12, 12));
    // антидребезг согласен с ногой? если нет — кольцо подсвечивает рассинхрон
    bool mismatch = (r1 != btnP1.held()) || (r2 != btnP2.held());
    leds.fill(RING, mismatch ? rgb(120, 60, 0) : rgb(4, 4, 6));
    leds.show();

    uint32_t now = millis();
    if (now - lastDraw >= 100) {
      lastDraw = now;
      dpy.clear();
      dpy.textCentered(1, "ТЕСТ КНОПОК", 1);
      dpy.gfx().drawFastHLine(0, 15, OLED_WIDTH, SSD1306_WHITE);
      bool raw[3] = { r1, r2, rm };
      for (int i = 0; i < 3; i++) {
        char line[48];
        snprintf(line, sizeof line, "%-4s %s N%-3lu %4luМС", nm[i],
                 raw[i] ? "НАЖ" : "---", (unsigned long)cnt[i], (unsigned long)lastDur[i]);
        dpy.text(2, 18 + i * 9, line, 1);
      }
      char mm[48];
      uint32_t gl = btnP1.holdGlitches() + btnP2.holdGlitches();
      if (minDown == 9999) snprintf(mm, sizeof mm, "НАЖ = НОГА НА GND");
      else snprintf(mm, sizeof mm, "МИН %lu/%luМС РАЗРЫВ %lu",
                    (unsigned long)minDown, (unsigned long)(minUp == 9999 ? 0 : minUp),
                    (unsigned long)gl);
      dpy.textCentered(45, mismatch ? "ДРЕБЕЗГ/РАССИНХРОН" : mm, 1);
      dpy.textCentered(57, "УДЕРЖИ МЕНЮ = ВЫХОД", 1);
      dpy.flush();
    }
    dpy.pump();
    delay(1);
  }

  leds.setFullCanvas(false);
  leds.clear();
  leds.show();
  LOG_I("DIAG", "button test done: P1=%lu P2=%lu MENU=%lu presses, dropped IRQ events=%lu",
        (unsigned long)cnt[0], (unsigned long)cnt[1], (unsigned long)cnt[2],
        (unsigned long)Button::droppedEvents());
}

// ============================================================
//  Переходы между состояниями
// ============================================================
static Game* demo = nullptr;        // игра, которую показывает витрина

static void stopDemo() {
  demo = nullptr;
  rival.off();
  dpy.setBanner(nullptr);
  leds.setFullCanvas(true);
  applySettings();                  // витрина играла молча
}

static void enterMenu() {
  gamePause(false);
  stopDemo();
  state = AppState::Menu;
  fx.reset();
  out.silence();
  out.setBank(nullptr);
  out.music(&MUSIC_MENU);
  applySettings();
  leds.setFullCanvas(true);
  dpy.setPower(true);
  dpy.setContrast(0xCF);
  lastInput = millis();
}

static void enterHelp() {
  state = AppState::Help;
  helpPage = 0;
  fx.reset();
  out.silence();
  // на экране правил звучит заставка выбранной игры — так её можно "послушать"
  out.setBank(manager.now()->sounds());
  out.music(manager.now()->music());
  lastInput = millis();
}

static void enterPlay() {
  Game* g = manager.now();
  state = AppState::Play;
  gamePause(false);
  fx.reset();
  swallowButtons();
  if (rival.on()) rival.against(*g, rival.human());          // «заново» с паузы — счёт консоли с нуля
  leds.resetWall();
  leds.setFullCanvas(g->fullCanvas());
  out.silence();
  out.setBank(g->sounds());
  out.music(g->music(), g->musicLoops());
  store.markSeen(g->id());
  store.put("last", manager.index());
  randomSeed(esp_random());
  manager.resetCurrent();
  LOG_I("APP", "start %s", g->id());
}

// human — кто уже сидит (реванш с консолью), -1 — никто.
static void enterSeats(int human) {
  state = AppState::Seats;
  seatAgain = human >= 0;
  for (int p = 0; p < 2; p++) seatReady[p] = p == human;
  seatAt = seatFrom = millis();
  fx.reset();
  if (!seatAgain) {
    out.silence();
    out.setBank(nullptr);
  }
  leds.setFullCanvas(true);
  if (!seatAgain) lastInput = millis();                      // брошенная консоль сама с собой не играет
}

static bool forTwo(const Game* g) { return g->category() == Cat::Versus || g->category() == Cat::Coop; }

// MENU на карточке: в игру на двоих — через «кто играет?».
static void startGame() {
  rival.off();
  if (forTwo(manager.now())) enterSeats(-1);
  else enterPlay();
}

static void enterPause() {
  state = AppState::Pause;
  gamePause(true);
  resumeAt = 0;
  out.silence();
  out.sfx(Sfx::Back);
}

// ============================================================
//  Лента в меню: рисунок зависит от раздела, цвет — от игры
// ============================================================
static void previewLeds(Ctx& c, Game* g) {
  LedStrip& L = c.leds;
  Color th = g->theme();
  L.fade(214);
  float t = (float)(c.now % 1500) / 1500.0f;
  switch (g->category()) {
    case Cat::Versus: {
      // два заряда летят навстречу и сталкиваются в центре
      float p = t * 11.0f;
      if (p < 8) { L.addAA(ARM_P1, p, COL_P1); L.addAA(ARM_P2, p, COL_P2); }
      else if (p < 9.2f) L.fill(CORE, th);
      else {
        int k = (int)((p - 9.2f) * 2.5f);
        for (int s = -1; s <= 1; s += 2) {
          L.add(RING, RING_GATE_P1 + s * k, colScale(th, 90));
          L.add(RING, RING_GATE_P2 + s * k, colScale(th, 90));
        }
      }
      break;
    }
    case Cat::Solo: {
      // заряд от зелёной кнопки закручивается по кольцу и гаснет в сердцевине
      float p = t * 30.0f;
      if (p < 8)       L.addAA(ARM_P1, p, th);
      else if (p < 20) L.addAA(RING, RING_GATE_P1 + p - 8, th);
      else if (p < 28) L.addAA(ARM_P2, 27.5f - p, th);
      L.fill(CORE, colScale(th, (uint8_t)(20 + sin8((uint8_t)(c.now / 8)) / 4)));
      break;
    }
    case Cat::Coop: {
      // два цвета кружат вместе, рукава дышат
      float p = t * RING.len;
      L.addAA(RING, p, COL_P1);
      L.addAA(RING, p + RING.len / 2.0f, COL_P2);
      uint8_t b = (uint8_t)(8 + sin8((uint8_t)(c.now / 9)) / 7);
      L.fill(ARM_P1, colScale(COL_P1, b));
      L.fill(ARM_P2, colScale(COL_P2, b));
      break;
    }
    default:
      L.fill(CORE, colScale(rgb(255, 255, 255), (uint8_t)(20 + sin8((uint8_t)(c.now / 10)) / 5)));
      break;
  }
}

static const char* catLabel(Cat k) {
  switch (k) {
    case Cat::Versus: return "1-2";
    case Cat::Solo:   return "ОДИН";
    case Cat::Coop:   return "КООП";
    default:          return "ЕЩЕ";
  }
}

// ============================================================
//  Карусель
// ============================================================
static void updateMenu(const Inputs& in, Ctx& c) {
  static uint32_t movedAt = 0;
  static int      movedFrom = 0;
  bool both = (in.p1.pressed && btnP2.held()) || (in.p2.pressed && btnP1.held());
  if (both) {
    // пальцы не попадают в один кадр: шаг от первой кнопки отменяем, иначе
    // с крайней карточки "следующий раздел" уводит не туда или возвращает назад
    if (millis() - movedAt <= 130) manager.select(movedFrom);
    manager.nextCategory();
    slideDx = OLED_WIDTH;
    out.sfx(Sfx::Select);
  } else {
    int step = 0;
    if (btnP1.repeat(in.p1.pressed) && !btnP2.held()) step = 1;
    if (btnP2.repeat(in.p2.pressed) && !btnP1.held()) step = -1;
    if (step) {
      movedFrom = manager.index();
      movedAt = millis();
      if (step > 0) manager.next(); else manager.prev();
      slideDx = step * 60;
      out.sfx(Sfx::Click);
    }
  }
  slideDx = slideDx * 5 / 8;

  Game* g = manager.now();
  previewLeds(c, g);

  char stat[48] = "";
  int cpuLevel = g->category() == Cat::Versus ? Rival::levelOf(g->id()) : 0;
  if (cpuLevel && (c.now / 2000) & 1) {
    snprintf(stat, sizeof stat, "КОНСОЛЬ УР%d", cpuLevel);
  } else if (g->category() == Cat::Versus) {
    snprintf(stat, sizeof stat, "С %d : %d З", store.wins(2), store.wins(1));
  } else if (g->recordUnit()) {
    int b = store.best(g->id());
    if (b > 0) snprintf(stat, sizeof stat, "РЕКОРД %d%s", b, g->recordUnit());
  }
  Ui::Card card;
  card.name = g->name();
  card.icon = g->icon();
  card.cat = catLabel(g->category());
  card.index = manager.indexInCategory();
  card.count = manager.countInCategory();
  card.hint = g->hint();
  card.stat = stat;
  Ui::card(c.dpy, card, slideDx, c.now);
}

// ============================================================
//  Экран "как играть"
// ============================================================
static const uint8_t HELP_LINES_PER_PAGE = 4;

static void updateHelp(const Inputs& in, Ctx& c) {
  Game* g = manager.now();
  previewLeds(c, g);

  RuleText rt = g->rules();
  uint8_t pageCount = rt.count ? (uint8_t)((rt.count + HELP_LINES_PER_PAGE - 1) / HELP_LINES_PER_PAGE) : 1;
  if (helpPage >= pageCount) helpPage = pageCount - 1;

  if (btnP1.repeat(in.p1.pressed) && pageCount > 1) {
    helpPage = (uint8_t)((helpPage + 1) % pageCount);
    out.sfx(Sfx::Click);
  }
  if (btnP2.repeat(in.p2.pressed) && pageCount > 1) {
    helpPage = (uint8_t)(helpPage == 0 ? pageCount - 1 : helpPage - 1);
    out.sfx(Sfx::Click);
  }

  const char* const* pageLines = nullptr;
  uint8_t linesOnPage = 0;
  if (rt.count > 0) {
    uint8_t start = helpPage * HELP_LINES_PER_PAGE;
    linesOnPage = (uint8_t)((rt.count - start < HELP_LINES_PER_PAGE) ? (rt.count - start) : HELP_LINES_PER_PAGE);
    pageLines = rt.lines + start;
  }
  char right[8];
  snprintf(right, sizeof right, "%d/%d", helpPage + 1, pageCount);
  Ui::rulesFrame(c.dpy, g->name(), right, pageLines, linesOnPage,
                 pageCount > 1 ? "МЕНЮ=ИГРАТЬ  ЛИСТАЙ" : "МЕНЮ = ИГРАТЬ");
}

// ============================================================
//  «Кто играет?»
// ============================================================
static void updateSeats(const Inputs& in, Ctx& c) {
  Game* g = manager.now();
  const BtnState* b[2] = { &in.p1, &in.p2 };
  uint32_t now = millis();
  bool deaf = seatAgain && now - seatFrom < 900;             // палец ещё долбит по инерции матча
  for (int p = 0; p < 2; p++) {
    if (!b[p]->pressed || deaf) continue;
    if (seatReady[p]) seatAt = now - SEATS_WAIT_MS;          // нажал ещё раз — второго не ждём
    else {
      if (!seatReady[1 - p]) seatAt = now;
      seatReady[p] = true;
      out.sfx(Sfx::Select);
      out.buzz(30);
    }
  }
  bool one = seatReady[0] != seatReady[1];
  int human = seatReady[0] ? 0 : 1;
  if (seatReady[0] && seatReady[1]) { rival.off(); enterPlay(); return; }
  if (one && now - seatAt >= SEATS_WAIT_MS) { rival.against(*g, human); enterPlay(); return; }

  // лента: рукав севшего горит, пустой дышит, а потом его занимает консоль
  LedStrip& L = c.leds;
  L.clear();
  float wait = one ? (float)(now - seatAt) / SEATS_WAIT_MS : 0;
  for (int p = 0; p < 2; p++) {
    const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
    Color col = p == 0 ? COL_P1 : COL_P2;
    for (int i = 0; i < arm.len; i++) {
      Color cc = colScale(col, seatReady[p] ? 200 : (uint8_t)(6 + sin8((uint8_t)(c.now / 6 - i * 20)) / 6));
      if (one && !seatReady[p] && i < wait * arm.len) cc = rgb(150, 150, 170);
      L.set(arm, i, cc);
    }
  }
  L.addAA(RING, (float)(c.now % 1800) / 1800.0f * RING.len, colScale(g->theme(), 160));
  L.fill(CORE, colScale(g->theme(), (uint8_t)(20 + sin8((uint8_t)(c.now / 8)) / 5)));

  Ui::Seats s;
  s.title = seatAgain ? (rival.won() ? "ПОБЕДА!" : "ЕЩЕ РАЗ?") : g->name();
  s.ready[0] = seatReady[0];
  s.ready[1] = seatReady[1];
  int saved = Rival::levelOf(g->id());
  s.cpuLevel = saved ? saved : 2;
  s.wait = one ? min(100, (int)(wait * 100)) : -1;
  s.again = seatAgain;
  s.coop = g->coop();
  Ui::seats(c.dpy, s, c.now);
}

// ============================================================
//  Витрина, гашение, сон
// ============================================================
static void goToSleep() {
  LOG_I("APP", "sleep");
  leds.setFullCanvas(true);
  leds.clear();
  leds.show();
  out.silence();
  out.musicStop();
  dpy.setPower(false);
  delay(20);
  // GPIO0..5 у ESP32-C3 умеют будить из глубокого сна; кнопки замыкают на GND
  esp_deep_sleep_enable_gpio_wakeup((1ULL << PIN_BTN_P1) | (1ULL << PIN_BTN_P2) | (1ULL << PIN_BTN_MENU),
                                    ESP_GPIO_WAKEUP_GPIO_LOW);
  esp_deep_sleep_start();
}

static void updateAttract(Ctx& c) {
  uint32_t idle = millis() - lastInput;
  LedStrip& L = c.leds;
  if (IDLE_SLEEP_MS && idle > IDLE_SLEEP_MS) { goToSleep(); return; }

  // 12 секунд заставок, потом полминуты консоль играет сама с собой
  static const uint32_t LOGO_MS = 12000, SHOW_MS = 30000;
  uint32_t turn = (idle - IDLE_ATTRACT_MS) % (LOGO_MS + SHOW_MS);
  if (idle <= IDLE_DIM_MS && turn >= LOGO_MS) {
    if (!demo) {
      static Game* shown = nullptr;                          // два раза подряд одну не показываем
      do demo = manager.at((int)random(manager.count())); while (!forTwo(demo) || demo == shown);
      shown = demo;
      rival.show(*demo);
      fx.reset();
      out.silence();
      out.setVolume(0);
      out.setVibro(false);
      leds.resetWall();
      leds.setFullCanvas(demo->fullCanvas());
      dpy.setBanner("НАЖМИ КНОПКУ");
      demo->reset();
    }
    Inputs in;
    rival.hands(in, *demo, c);
    demo->update(in, c);
    return;
  }
  if (demo) stopDemo();

  if (idle > IDLE_DIM_MS) {
    // экран погас, по кольцу раз в пару секунд проходит искра
    c.dpy.setPower(false);
    L.fade(200);
    L.addAA(RING, (float)((c.now / 160) % 24), rgb(28, 10, 0));
    return;
  }

  // ---- лента: четыре "обоев" по 8 секунд ----
  uint32_t scene = (c.now / 8000) % 4;
  switch (scene) {
    case 0:                                              // радуга по всему полотну
      for (int i = 0; i < 8; i++) {
        L.set(ARM_P2, i, colHsv((uint8_t)(c.now / 18 - i * 8), 255, 150));
        L.set(ARM_P1, i, colHsv((uint8_t)(c.now / 18 - 130 + i * 8), 255, 150));
      }
      for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) L.setXY(MATRIX_COL0 + x, y, colHsv((uint8_t)(c.now / 18 - 66 - x * 8 - y * 5), 255, 150));
      break;
    case 1: {                                            // сердцебиение
      uint32_t t = c.now % 1100;
      uint8_t b = t < 120 ? (uint8_t)(t * 2) : (t < 260 ? (uint8_t)(240 - (t - 120)) : (t < 380 ? (uint8_t)(100 + (t - 260)) : (uint8_t)(t < 1000 ? 220 - (t - 380) * 220 / 620 : 0)));
      L.clear();
      L.fill(CORE, colScale(rgb(255, 0, 40), b));
      L.fill(RING, colScale(rgb(255, 0, 40), b / 4));
      break;
    }
    case 2:                                              // костёр
      for (int p = 0; p < LED_PHYSICAL_COUNT; p++)
        if (random(100) < 35) L.setP(p, colLerp(L.getP(p), colHsv((uint8_t)random(4, 26), 255, (uint8_t)random(20, 190)), 120));
      break;
    default: {                                           // две кометы гоняются по кольцу
      L.fade(222);
      L.addAA(RING, (float)(c.now % 1200) / 100.0f, COL_P1);
      L.addAA(RING, (float)(c.now % 1200) / 100.0f + 6.0f, COL_P2);
      int i = (int)((c.now / 90) % 16);
      L.add(ARM_P1, i, colScale(COL_P1, 90));
      L.add(ARM_P2, i, colScale(COL_P2, 90));
      break;
    }
  }

  // ---- экран: логотип, вечный счёт, рекорды игр по очереди ----
  if (!c.dpy.ready()) return;
  Adafruit_SSD1306& g = c.dpy.gfx();
  c.dpy.clear();
  uint32_t page = (c.now / 4000) % 4;
  if (page == 0) {
    c.dpy.textCentered(26, "АРКАДА", 3);
    c.dpy.textCentered(54, "НАЖМИ КНОПКУ", 1);
  } else if (page == 2) {
    char s[48];
    c.dpy.textCentered(3, "ВЕЧНЫЙ СЧЕТ", 1);
    snprintf(s, sizeof s, "%d:%d", store.wins(2), store.wins(1));
    c.dpy.textCentered(22, s, 3);
    c.dpy.textCentered(54, "СИНИЙ : ЗЕЛЕНЫЙ", 1);
  } else {
    // игра с рекордом, каждый раз другая
    int n = manager.count(), idx = (int)((c.now / 8000 * 7 + page) % n);
    for (int k = 0; k < n; k++, idx = (idx + 1) % n)
      if (store.best(manager.at(idx)->id()) > 0) break;
    if (manager.at(idx)->category() == Cat::System) idx = 0;
    Game* gm = manager.at(idx);
    int b = store.best(gm->id());
    c.dpy.text(0, 1, gm->name(), 2);
    if (gm->icon()) Gfx::sprite16(g, gm->icon(), 4, 22, 2);
    char s[48];
    if (b > 0) {
      snprintf(s, sizeof s, "%d", b);
      c.dpy.text(48, 24, "РЕКОРД", 1);
      c.dpy.text(48, 36, s, 2);
    } else {
      Cat k = gm->category();
      c.dpy.text(48, 26, k == Cat::Versus ? "ДРУГ ИЛИ" : k == Cat::Coop ? "ВМЕСТЕ" : "РЕКОРДА", 1);
      c.dpy.text(48, 36, k == Cat::Versus ? "КОНСОЛЬ" : k == Cat::Coop ? "ВЕСЕЛЕЕ" : "ЕЩЕ НЕТ", 1);
    }
    c.dpy.textCentered(56, "НАЖМИ КНОПКУ", 1);
  }
  c.dpy.flush();
}

// ============================================================
//  loop
// ============================================================
void loop() {
  // Кнопки и звук обслуживаем на максимальной частоте: так не теряются
  // короткие нажатия и не рвутся мелодии.
#if BTN_STRESS_TEST
  delay(BTN_STRESS_MS);   // имитация тормозящего цикла: фронты всё равно ловит ISR
#endif
  pollButton(btnP1, latchP1);
  pollButton(btnP2, latchP2);
  pollButton(btnMenu, latchMenu);
  out.update();
  dpy.pump();          // кадр OLED уходит по I2C кусками, между опросами кнопок

  uint32_t real = millis();
  if (real - lastFrame < FRAME_MS) return;

  uint32_t dtMs = real - lastFrame;
  if (dtMs > 60) dtMs = 60;            // после блокирующих пауз не «телепортируемся»
  lastFrame = real;

  Inputs in;
  fillBtn(in.p1, btnP1, latchP1);
  fillBtn(in.p2, btnP2, latchP2);
  fillBtn(in.menu, btnMenu, latchMenu);

  bool touched = in.p1.pressed || in.p2.pressed || in.menu.pressed;
  if (touched) lastInput = real;

  Ctx c{ gameMillis(), dtMs, dtMs / 1000.0f, leds, dpy, out, fx };
  uint32_t workFrom = micros();

  // ---- маленькая кнопка: короткое нажатие по отпусканию,
  //      длинное — сразу по достижении порога ----
  bool menuShort = false, menuLong = false;
  if (btnMenu.longPress()) { menuLong = true; menuLongUsed = true; }
  if (in.menu.released)    { menuShort = !menuLongUsed; menuLongUsed = false; }

  switch (state) {
    case AppState::Menu:
      if (menuShort) {
        out.sfx(Sfx::Select);
        if (store.seen(manager.now()->id()) || manager.now()->rules().count == 0) startGame();
        else enterHelp();
        break;
      }
      if (menuLong) { out.sfx(Sfx::Select); enterHelp(); break; }
      if (real - lastInput > IDLE_ATTRACT_MS) { state = AppState::Attract; out.musicStop(); break; }
      updateMenu(in, c);
      break;

    case AppState::Help:
      if (menuShort) { out.sfx(Sfx::Select); startGame(); break; }
      if (menuLong)  { out.sfx(Sfx::Back); enterMenu(); break; }
      updateHelp(in, c);
      break;

    case AppState::Seats:
      if (menuShort || menuLong) { out.sfx(Sfx::Back); enterMenu(); break; }
      if (real - lastInput > (seatAgain ? IDLE_PLAY_MS : IDLE_ATTRACT_MS)) { enterMenu(); break; }
      updateSeats(in, c);
      break;

    case AppState::Play: {
      Game* g = manager.now();
      if (menuShort || menuLong) {
        if (g->pausable()) enterPause();
        else { out.sfx(Sfx::Back); enterMenu(); }
        break;
      }
      if (rival.on()) rival.hands(in, *g, c);
      g->update(in, c);
      if (g->wantsExit() || real - lastInput > IDLE_PLAY_MS) enterMenu();
      else if (rival.matchDone(c.now)) enterSeats(rival.human());      // матч с консолью кончился — реванш?
      break;
    }

    case AppState::Pause:
      if (resumeAt) {                       // короткая пауза, чтобы вернуть пальцы на место
        if (real >= resumeAt) { resumeAt = 0; swallowButtons(); gamePause(false); state = AppState::Play; }
        break;
      }
      if (in.p1.pressed) { out.sfx(Sfx::Select); resumeAt = real + 450; break; }
      if (in.p2.pressed) { out.sfx(Sfx::Select); enterPlay(); break; }
      if (menuShort)     { out.sfx(Sfx::Back); enterMenu(); break; }
      if (real - lastInput > IDLE_PAUSE_MS) { enterMenu(); break; }
      Ui::pause(dpy, manager.now()->name());
      break;

    case AppState::Attract:
      if (touched) { enterMenu(); swallowButtons(); menuLongUsed = btnMenu.held(); break; }
      updateAttract(c);
      break;
  }

  // Эффекты рисуются поверх кадра игры — так искры и вспышки
  // не мешают игровой логике и работают одинаково во всех играх.
  if (state == AppState::Pause) {
    leds.show();
  } else {
    fx.update(c.dt);
    fx.draw(leds);
    leds.show();
  }

  // Сердцебиение в лог: видно, что живы, где находимся, сколько ест лента и
  // укладывается ли кадр в FRAME_MS (у C3 нет аппаратной плавающей точки).
  static uint32_t lastBeat = 0, worstUs = 0, sumUs = 0, frames = 0;
  uint32_t spent = micros() - workFrom;
  worstUs = max(worstUs, spent);
  sumUs += spent;
  frames++;
  if (real - lastBeat >= 10000) {
    lastBeat = real;
    LOG_I("HB", "up=%lus state=%d game=%s heap=%u led=%umA frame avg=%lu max=%lu us, %lu fps",
          (unsigned long)(real / 1000), (int)state, manager.now()->id(),
          (unsigned)ESP.getFreeHeap(), leds.lastMa(),
          (unsigned long)(sumUs / frames), (unsigned long)worstUs, (unsigned long)(frames / 10));
    worstUs = sumUs = frames = 0;
  }
}
