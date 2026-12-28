#include "game.h"
#include "gfx.h"
#include <Preferences.h>

// ============================================================
//  Игровое время
// ============================================================
static uint32_t s_offset = 0;
static uint32_t s_pausedAt = 0;
static bool     s_paused = false;

uint32_t gameMillis() { return (s_paused ? s_pausedAt : millis()) - s_offset; }
uint32_t gameTime(uint32_t realMs) { return realMs - s_offset; }
bool gamePaused() { return s_paused; }

void gamePause(bool on) {
  if (on == s_paused) return;
  if (on) { s_pausedAt = millis(); s_paused = true; }
  else    { s_offset += millis() - s_pausedAt; s_paused = false; }
}

// ============================================================
//  Соперник-консоль
// ============================================================
Rival rival;

float gauss(float sigma) {
  float sum = 0;
  for (int i = 0; i < 6; i++) sum += random(-1000, 1001) / 1000.0f;
  return sum / 1.414f * sigma;
}

static void cpuKey(const char* id, char* out, size_t n) { snprintf(out, n, "c_%s", id); }

int Rival::levelOf(const char* gameId) {
  char k[16];
  cpuKey(gameId, k, sizeof k);
  return store.get(k, 0);
}

void Rival::sit(Game& g) {
  for (auto& m : g.mind) m = CpuMind();
  for (int p = 0; p < 2; p++) { _was[p] = false; _since[p] = _held[p] = 0; }
  _doneAt = 0;
}

void Rival::against(Game& g, int human) {
  _id = g.id();
  _side = 1 - human;
  demo = false;
  int saved = levelOf(_id);
  level = g.coop() ? 7 : saved ? constrain(saved, 1, LEVELS) : 2;      // напарник всегда толковый
  sit(g);
}

void Rival::show(Game& g) {
  _side = -1;
  demo = true;
  level = 6;
  sit(g);
}

void Rival::hands(Inputs& in, Game& g, Ctx& c) {
  for (int p = 0; p < 2; p++) {
    if (!plays(p)) continue;
    BtnState& b = p == 0 ? in.p1 : in.p2;
    b = BtnState();
    b.held = g.cpu(p, c);
    b.pressed = b.held && !_was[p];
    b.released = !b.held && _was[p];
    if (b.pressed) _since[p] = c.now;
    if (b.released) _held[p] = c.now - _since[p];
    b.pressedAt = _since[p];
    b.heldMs = b.held ? c.now - _since[p] : 0;
    b.lastHeldMs = _held[p];
    _was[p] = b.held;
  }
}

void Rival::matchOver(int winner, uint32_t now) {
  if (_side < 0) return;
  _won = winner - 1 != _side;
  level = constrain(level + (_won ? 1 : -1), 1, LEVELS);
  _doneAt = now;
  char k[16];
  cpuKey(_id, k, sizeof k);
  store.put(k, level);
  LOG_I("CPU", "%s: human %s, level %d", _id, _won ? "won" : "lost", level);
}

// ============================================================
//  Match
// ============================================================

void Match::reset() {
  score[0] = score[1] = 0;
  round = 1;
  winner = 0;
  phase = MatchPhase::Playing;
  until = 0;
}

void Match::winRound(int p, uint32_t now, Ctx& c) {
  if (p != 1 && p != 2) return;
  score[p - 1]++;
  winner = p;
  Color col = (p == 1) ? COL_P1 : COL_P2;

  if (score[p - 1] >= target) {
    phase = MatchPhase::MatchOver;
    until = now + 4500;
    if (rival.on()) rival.matchOver(p, now);                 // вечный счёт — только между людьми
    else if (!rival.demo) store.addWin(p);
    c.out.sfx(Sfx::Fanfare);
    c.fx.flash(col, 400);
  } else {
    phase = MatchPhase::RoundOver;
    until = now + 1500;
    c.out.sfx(Sfx::Win);
    c.fx.flash(col, 250);
  }
}

bool Match::tick(uint32_t now) {
  if (phase == MatchPhase::Playing) return false;
  if (now < until) return false;

  if (phase == MatchPhase::MatchOver) {
    reset();
  } else {
    round++;
    winner = 0;
    phase = MatchPhase::Playing;
  }
  return true;
}

// ============================================================
//  Общие экраны
// ============================================================

void drawCelebration(Ctx& c, int winner, bool matchOver) {
  Color col = (winner == 1) ? COL_P1 : COL_P2;
  LedStrip& L = c.leds;
  const Path& arm = (winner == 1) ? ARM_P1 : ARM_P2;
  int gate = (winner == 1) ? RING_GATE_P1 : RING_GATE_P2;

  if (matchOver) {
    // Салют: от кнопки победителя по рукаву бежит заряд, влетает в матрицу
    // и рассыпается на кольце и в сердцевине.
    L.fade(205);
    uint32_t t = c.now % 700;
    if (t < 300) {
      float p = (float)t / 300.0f * (arm.len - 1);
      L.addAA(arm, p, colLerp(col, rgb(255, 255, 255), 120));
    } else {
      uint8_t b = (uint8_t)(255 - (t - 300) * 255 / 400);
      int spread = (int)((t - 300) / 55);
      for (int k = -spread; k <= spread; k++)
        L.add(RING, gate + k, colScale(col, (uint8_t)(b / 3)));
      if (t < 420) for (int i = 0; i < CORE.len; i++) L.add(CORE, i, colScale(rgb(255, 255, 255), b / 2));
    }
    if (random(100) < 30)
      L.addP((int)random(LED_PHYSICAL_COUNT), colScale(colHsv((uint8_t)random(256), 160, 255), 150));
  } else {
    // Раунд: волна цвета победителя от его кнопки через матрицу.
    uint8_t phase = (uint8_t)((c.now / 3) & 0xFF);
    for (int i = 0; i < arm.len; i++)
      L.set(arm, i, colScale(col, (uint8_t)(30 + (uint16_t)sin8((uint8_t)(phase - i * 18)) * 200 / 255)));
    for (int i = 0; i < RING.len; i++) {
      int d = i - gate;
      if (d < 0) d = -d;
      if (d > RING.len / 2) d = RING.len - d;
      L.set(RING, i, colScale(col, (uint8_t)(20 + (uint16_t)sin8((uint8_t)(phase - (8 + d) * 18)) * 200 / 255)));
    }
    L.fill(CORE, colScale(col, (uint8_t)(20 + sin8((uint8_t)(phase - 200)) / 2)));
  }
}

void drawMatchOled(Ctx& c, const char* title, const Match& m,
                   const Panel& left, const Panel& right, const char* foot) {
  char rnd[10];
  snprintf(rnd, sizeof rnd, "Р%d", m.round);
  Ui::split(c.dpy, title, rnd, left, right, foot);
}

void drawCountdown(Ctx& c, uint32_t left) {
  int n = (int)(left / 500) + 1;
  if (n > 3) n = 3;
  Adafruit_SSD1306& g = c.dpy.gfx();
  char t[2] = { (char)('0' + n), 0 };
  g.fillRect(28, 0, 72, 16, SSD1306_BLACK);
  // круг сжимается к следующей цифре
  int r = 8 + (int)(left % 500) / 42;
  g.drawFastHLine(64 - r - 10, 7, 10, SSD1306_WHITE);
  g.drawFastHLine(64 + r, 7, 10, SSD1306_WHITE);
  c.dpy.textCentered(0, t, 2);
}

// ============================================================
//  Store — рекорды и настройки в NVS
// ============================================================

static Preferences g_prefs;
static bool g_prefsOk = false;

Store store;

void Store::begin() {
  g_prefsOk = g_prefs.begin("arcade", false);
  if (!g_prefsOk) LOG_W("NVS", "preferences open failed, records will not persist");
  else            LOG_I("NVS", "records storage ready");
  _set.light  = (uint8_t)constrain(get("set_light", LED_LEVEL_DEFAULT), 0, 4);
  _set.volume = (uint8_t)constrain(get("set_vol", 2), 0, 2);
  _set.vibro  = get("set_vibro", 1) != 0;
}

int Store::get(const char* key, int def) { return g_prefsOk ? g_prefs.getInt(key, def) : def; }

void Store::put(const char* key, int value) {
  if (!g_prefsOk || get(key, INT32_MIN) == value) return;     // бережём флеш
  g_prefs.putInt(key, value);
}

void Store::saveSettings() {
  put("set_light", _set.light);
  put("set_vol", _set.volume);
  put("set_vibro", _set.vibro ? 1 : 0);
}

int Store::best(const char* key) { return get(key, 0); }

bool Store::submit(const char* key, int value) {
  if (value <= best(key)) return false;
  put(key, value);
  LOG_I("NVS", "new record %s = %d", key, value);
  return true;
}

void Store::wipe() {
  if (g_prefsOk) g_prefs.clear();
  saveSettings();
  LOG_I("NVS", "records wiped");
}

static void seenKey(const char* id, char* out, size_t n) { snprintf(out, n, "s_%s", id); }

bool Store::seen(const char* id) {
  char k[16];
  seenKey(id, k, sizeof k);
  return get(k, 0) != 0;
}

void Store::markSeen(const char* id) {
  char k[16];
  seenKey(id, k, sizeof k);
  put(k, 1);
}

void Store::addWin(int player) {
  const char* k = player == 1 ? "w_green" : "w_blue";
  put(k, get(k) + 1);
}

// ============================================================
//  SoloRun — счёт одиночной игры и экран итога
// ============================================================

void SoloRun::begin(const char* storeKey) {
  key = storeKey;
  score = 0;
  best = store.best(key);
  over = record = false;
  overAt = 0;
}

void SoloRun::finish(Ctx& c) {
  if (over) return;
  over = true;
  overAt = c.now;
  record = !rival.demo && store.submit(key, score);
  if (record) best = score;
  c.out.musicStop();
  c.out.sfx(record ? Sfx::Fanfare : Sfx::GameOver);
  c.fx.flash(record ? rgb(255, 180, 0) : rgb(150, 0, 0), 350);
}

static const uint16_t SPR_CROWN[16] = {
  0x0000, 0x0180, 0x0180, 0x43C2, 0x63C6, 0x77EE, 0x7FFE, 0x7FFE,
  0x7FFE, 0x7FFE, 0x3FFC, 0x0000, 0x3FFC, 0x3FFC, 0x0000, 0x0000,
};

bool SoloRun::result(const Inputs& in, Ctx& c, const char* title, const char* line, Color theme) {
  uint32_t el = c.now - overAt;

  // ---- лента: рекорд — золотой салют, иначе затухающие угли ----
  LedStrip& L = c.leds;
  L.fade(record ? 205 : 225);
  if (record) {
    if (random(100) < 55) L.addP((int)random(LED_PHYSICAL_COUNT), colHsv((uint8_t)(24 + random(28)), 230, 255));
  } else if (random(100) < 22) {
    L.addP((int)random(LED_PHYSICAL_COUNT), colScale(theme, (uint8_t)random(60, 200)));
  }

  // ---- экран: счёт набегает, потом рекорд ----
  if (c.dpy.ready()) {
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    c.dpy.textCentered(1, title, 1);
    g.drawFastHLine(0, 11, OLED_WIDTH, SSD1306_WHITE);
    int shown = el >= 700 ? score : (int)((int64_t)score * el / 700);
    char big[48];
    snprintf(big, sizeof big, "%d", shown);
    uint8_t size = Display::textWidth(big, 3) <= 84 ? 3 : 2;
    int w = Display::textWidth(big, size);
    c.dpy.text(64 - w / 2, 18, big, size);
    if (record && el > 700) {
      if ((c.now / 220) & 1) Gfx::sprite16(g, SPR_CROWN, 64 - w / 2 - 20, 20, 1);
      if ((c.now / 220) & 1) Gfx::sprite16(g, SPR_CROWN, 64 + w / 2 + 2, 20, 1);
    }
    if (line && line[0]) c.dpy.textCentered(41, line, 1);
    char foot[48];
    if (el > 900 && ((c.now / 600) & 1)) snprintf(foot, sizeof foot, "КНОПКА = ЕЩЕ РАЗ");
    else if (record)                     snprintf(foot, sizeof foot, "НОВЫЙ РЕКОРД!");
    else                                 snprintf(foot, sizeof foot, "РЕКОРД %d", best);
    c.dpy.textCentered(55, foot, 1);
    c.dpy.flush();
  }
  return el > 900 && (in.p1.pressed || in.p2.pressed);
}
