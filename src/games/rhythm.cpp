#include "games.h"
#include "gfx.h"
#include <math.h>
#include <string.h>

// ============================================================
//  РИТМ — сыграй мелодию двумя кнопками (1 игрок)
// ============================================================
//  Огоньки вылетают из матрицы и бегут по рукавам к кнопкам. Мелодия
//  пошла вверх — нота зелёная, вниз — синяя, долгая — жми обе. Нота
//  звучит, только если ты её сыграл: промахи слышны сразу.
//
//  Песни записаны текстом: нота, октава, двоеточие, длина в
//  шестнадцатых; "-" — пауза. Дорожки программа раскладывает сама, так
//  что новая песня — это одна строка в таблице SONGS.
//  Все мелодии народные или старше ста лет.

namespace {

struct Song { const char* name; uint16_t bpm; const char* notes; };

const Song SONGS[] = {
  { "ЕЛОЧКА", 112,
    "C5:4 A5:4 A5:4 G5:4 A5:4 F5:4 C5:4 C5:4 C5:4 A5:4 A5:4 B5b:4 G5:4 C6:12 "
    "C5:4 D5:4 D5:4 B5b:4 B5b:4 A5:4 G5:4 F5:4 C5:4 A5:4 A5:4 G5:4 A5:4 F5:12" },
  { "БУБЕНЦЫ", 132,
    "E5:4 E5:4 E5:8 E5:4 E5:4 E5:8 E5:4 G5:4 C5:6 D5:2 E5:16 "
    "F5:4 F5:4 F5:6 F5:2 F5:4 E5:4 E5:4 E5:2 E5:2 E5:4 D5:4 D5:4 E5:4 D5:8 G5:8 "
    "E5:4 E5:4 E5:8 E5:4 E5:4 E5:8 E5:4 G5:4 C5:6 D5:2 E5:16 "
    "F5:4 F5:4 F5:4 F5:4 F5:4 E5:4 E5:4 E5:2 E5:2 G5:4 G5:4 F5:4 D5:4 C5:16" },
  { "К РАДОСТИ", 126,
    "E5:4 E5:4 F5:4 G5:4 G5:4 F5:4 E5:4 D5:4 C5:4 C5:4 D5:4 E5:4 E5:6 D5:2 D5:8 "
    "E5:4 E5:4 F5:4 G5:4 G5:4 F5:4 E5:4 D5:4 C5:4 C5:4 D5:4 E5:4 D5:6 C5:2 C5:8 "
    "D5:4 D5:4 E5:4 C5:4 D5:4 E5:2 F5:2 E5:4 C5:4 D5:4 E5:2 F5:2 E5:4 D5:4 C5:4 D5:4 G4:8 "
    "E5:4 E5:4 F5:4 G5:4 G5:4 F5:4 E5:4 D5:4 C5:4 C5:4 D5:4 E5:4 D5:6 C5:2 C5:8" },
  { "КОРОБЕЙНИКИ", 138,
    "E5:4 B4:2 C5:2 D5:4 C5:2 B4:2 A4:4 A4:2 C5:2 E5:4 D5:2 C5:2 B4:6 C5:2 D5:4 E5:4 C5:4 A4:4 A4:8 "
    "D5:6 F5:2 A5:4 G5:2 F5:2 E5:6 C5:2 E5:4 D5:2 C5:2 B4:4 B4:2 C5:2 D5:4 E5:4 C5:4 A4:4 A4:8 "
    "E5:8 C5:8 D5:8 B4:8 C5:8 A4:8 G4#:8 B4:8 E5:8 C5:8 D5:8 B4:8 C5:4 E5:4 A5:8 G5#:12" },
  { "ПЕЩЕРА", 120,
    "A4:2 B4:2 C5:2 D5:2 E5:2 C5:2 E5:4 D5#:2 B4:2 D5#:4 D5:2 B4b:2 D5:4 "
    "A4:2 B4:2 C5:2 D5:2 E5:2 C5:2 E5:2 A5:2 G5:2 E5:2 C5:2 E5:2 G5:8 "
    "A4:2 B4:2 C5:2 D5:2 E5:2 C5:2 E5:4 D5#:2 B4:2 D5#:4 D5:2 B4b:2 D5:4 "
    "A4:2 B4:2 C5:2 D5:2 E5:2 C5:2 E5:2 A5:2 G5:2 E5:2 C5:2 E5:2 A5:12" },
  { "КАНКАН", 144,
    "D5:8 E5:2 G5:2 F5#:2 E5:2 A5:4 A5:4 A5:2 B5:2 F5#:2 G5:2 E5:4 E5:4 E5:2 G5:2 F5#:2 E5:2 "
    "D5:2 D6:2 C6#:2 B5:2 A5:2 G5:2 F5#:2 E5:2 "
    "D5:8 E5:2 G5:2 F5#:2 E5:2 A5:4 A5:4 A5:2 B5:2 F5#:2 G5:2 E5:4 E5:4 E5:2 G5:2 F5#:2 E5:2 "
    "D5:2 A5:2 E5:2 F5#:2 D5:12" },
  { "ТУРЕЦКИЙ МАРШ", 112,
    "B4:1 A4:1 G4#:1 A4:1 C5:2 -:2 D5:1 C5:1 B4:1 C5:1 E5:2 -:2 F5:1 E5:1 D5#:1 E5:1 "
    "B5:1 A5:1 G5#:1 A5:1 B5:1 A5:1 G5#:1 A5:1 C6:4 A5:2 C6:2 "
    "B5:2 A5:2 G5:2 A5:2 B5:2 A5:2 G5:2 A5:2 B5:2 A5:2 G5:2 F5#:2 E5:8 "
    "B4:1 A4:1 G4#:1 A4:1 C5:2 -:2 D5:1 C5:1 B4:1 C5:1 E5:2 -:2 F5:1 E5:1 D5#:1 E5:1 "
    "B5:1 A5:1 G5#:1 A5:1 B5:1 A5:1 G5#:1 A5:1 C6:4 A5:2 C6:2 "
    "B5:2 A5:2 G5:2 A5:2 B5:2 A5:2 G5:2 A5:2 B5:2 A5:2 G5:2 F5#:2 E5:8" },
};
const int SONG_N = sizeof(SONGS) / sizeof(SONGS[0]);

const int MAX_N = 120;
const int PERFECT_MS = 60, GOOD_MS = 125, LATE_MS = 160;

enum Lane : uint8_t { GREEN, BLUE, BOTH, AUTO };          // GREEN = 0 = p1
enum Mark : uint8_t { WAIT, HIT, MISSED };

class RhythmGame : public Game {
public:
  const char* name() const override { return "РИТМ"; }
  const char* id() const override { return "rhythm2"; }
  const uint16_t* icon() const override { return ICON_RHYTHM; }
  const char* hint() const override { return "ОГОНЕК У КНОПКИ - ЖМИ!"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 0, 160); }
  bool  fullCanvas() const override { return true; }
  RuleText rules() const override {
    static const char* L[] = {
      "ОГОНЬКИ БЕГУТ ОТ",
      "ЦЕНТРА К КНОПКАМ",
      "ДОБЕЖАЛ - ЖМИ!",
      "БЕЛЫЙ = ОБЕ КНОПКИ",
      "ПОПАЛ - НОТА ЗВУЧИТ",
      "БЕЗ ОШИБОК -",
      "МНОЖИТЕЛЬ ДО X4",
      "7 ПЕСЕН ПО КРУГУ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    song = 0;
    energy = 100;
    combo = 0;
    load(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "%s", SONGS[song % SONG_N].name);
      if (run.result(in, c, "РИТМ", line, theme())) reset();
      return;
    }
    int32_t t = (int32_t)(c.now - t0);
    if (in.p1.pressed) press(GREEN, gameTime(in.p1.pressedAt), c);
    if (in.p2.pressed) press(BLUE, gameTime(in.p2.pressedAt), c);

    for (int i = first; i < count; i++) {
      Item& n = items[i];
      if ((int32_t)n.at - t > travel) break;
      if (n.lane == AUTO) {
        // проходные ноты играются сами, если мелодия не потеряна
        if (n.mark == WAIT && t >= (int32_t)n.at) { n.mark = HIT; if (singing) sound(n, c); }
      } else if (n.mark == WAIT && t > (int32_t)n.at + LATE_MS) {
        n.mark = MISSED;
        singing = false;
        missed++;
        combo = 0;
        energy -= 9 + min(song, 5);
        judge("МИМО", c.now);
        c.out.tone(85, 60);
        if (energy <= 0) { energy = 0; c.out.buzz(250); run.finish(c); return; }
      }
      if (i == first && n.mark != WAIT && t > (int32_t)n.at + 400) first++;
    }
    if (t > songEnd + 700 && !doneAt) finishSong(c);
    if (doneAt && c.now > doneAt + 2600) {
      song++;
      doneAt = 0;
      load(c.now);
    }
    for (float& e : eq) { e -= c.dt * 9.0f; if (e < 0) e = 0; }
    render(c, t);
    oled(c, t);
  }

private:
  struct Item { uint32_t at; uint16_t dur, freq; Lane lane; Mark mark; uint8_t half; };

  SoloRun  run;
  Item     items[MAX_N];
  int      count = 0, first = 0, song = 0, combo = 0, missed = 0, taps = 0, stars = 0;
  int      travel = 1300, energy = 100;
  int32_t  songEnd = 0;
  float    beatMs = 500, eq[4] = {0, 0, 0, 0};
  bool     singing = true;
  uint32_t t0 = 0, doneAt = 0, judgeAt = 0, hitAt[2] = {0, 0};
  const char* verdict = "";

  // ---------------- разбор песни ----------------
  static int semitone(char n) {
    static const int8_t S[] = { 9, 11, 0, 2, 4, 5, 7 };      // A..G
    return S[n - 'A'];
  }

  void load(uint32_t now) {
    const Song& s = SONGS[song % SONG_N];
    int lap = song / SONG_N;
    beatMs = 60000.0f / (s.bpm * (1.0f + lap * 0.14f));
    float unit = beatMs / 4.0f;
    travel = max(850, 1400 - song * 70);
    int gap = max(190, 330 - song * 28);                     // ближе — играет сама
    count = 0;
    first = 0;
    float t = 0;
    int lastTap = -10000, prevMidi = 0, streak = 0;
    Lane lane = GREEN;
    for (const char* p = s.notes; *p && count < MAX_N;) {
      while (*p == ' ') p++;
      if (!*p) break;
      int midi = -1;
      if (*p == '-') p++;
      else {
        midi = semitone(*p++);
        midi += (*p++ - '0' + 1) * 12;
        if (*p == '#') { midi++; p++; }
        if (*p == 'b') { midi--; p++; }
      }
      p++;                                                   // ':'
      int len = 0;
      while (*p >= '0' && *p <= '9') len = len * 10 + (*p++ - '0');
      if (midi >= 0) {
        Item& n = items[count++];
        n.at = (uint32_t)t;
        n.dur = (uint16_t)min(1200.0f, len * unit * 0.9f);
        n.freq = (uint16_t)(440.0f * powf(2.0f, (midi - 69) / 12.0f) + 0.5f);
        n.mark = WAIT;
        n.half = 0;
        if ((int)t - lastTap < gap) n.lane = AUTO;
        else {
          Lane was = lane;
          if (midi > prevMidi) lane = GREEN;
          else if (midi < prevMidi) lane = BLUE;
          streak = lane == was ? streak + 1 : 0;
          if (streak >= 4) { lane = lane == GREEN ? BLUE : GREEN; streak = 0; }
          n.lane = (len >= 8 && song > 0) ? BOTH : lane;
          lastTap = (int)t;
          prevMidi = midi;
        }
      }
      t += len * unit;
    }
    songEnd = (int32_t)t;
    taps = missed = 0;
    for (int i = 0; i < count; i++) if (items[i].lane != AUTO) taps++;
    singing = true;
    t0 = now + (uint32_t)travel + 1300;
    doneAt = 0;
    verdict = "";
  }

  // ---------------- игра ----------------
  void press(Lane who, uint32_t at, Ctx& c) {
    hitAt[who] = c.now;
    int32_t t = (int32_t)(at - t0);
    int best = -1, bestD = GOOD_MS + 40;
    for (int i = first; i < count; i++) {
      Item& n = items[i];
      int32_t d = t - (int32_t)n.at;
      if (d < -(GOOD_MS + 40)) break;
      if (n.mark != WAIT || n.lane == AUTO) continue;
      if (n.lane != who && n.lane != BOTH) continue;
      if (n.lane == BOTH && (n.half & (1 << who))) continue;
      int a = abs((int)d);
      if (a < bestD) { bestD = a; best = i; }
    }
    if (best < 0) { c.out.tone(700, 6); return; }            // вхолостую — не наказываем
    Item& n = items[best];
    if (n.lane == BOTH) {
      n.half |= (uint8_t)(1 << who);
      if (n.half != 3) return;                               // ждём вторую кнопку
    }
    n.mark = HIT;
    singing = true;
    combo++;
    int mult = 1 + min(3, combo / 10);
    run.score += (bestD <= PERFECT_MS ? 10 : 5) * mult;
    energy = min(100, energy + (bestD <= PERFECT_MS ? 4 : 2));
    judge(bestD <= PERFECT_MS ? "ИДЕАЛ" : "ХОРОШО", c.now);
    if (combo == 10 || combo == 20 || combo == 30) c.fx.flash(colHsv((uint8_t)(combo * 8), 255, 140), 220);
    sound(n, c);
    c.out.buzz(14);
  }

  void sound(const Item& n, Ctx& c) {
    c.out.tone(n.freq, n.dur);
    int col = (n.freq / 37) & 3;
    eq[col] = 4.2f;
    eq[(col + 1) & 3] = max(eq[(col + 1) & 3], 2.4f);
  }

  void judge(const char* t, uint32_t now) { verdict = t; judgeAt = now; }

  void finishSong(Ctx& c) {
    doneAt = c.now;
    int good = taps ? (taps - missed) * 100 / taps : 100;
    stars = good >= 97 ? 3 : good >= 85 ? 2 : good >= 60 ? 1 : 0;
    run.score += stars * 50;
    energy = min(100, energy + 30);
    c.out.sfx(stars == 3 ? Sfx::Fanfare : Sfx::LevelUp);
    c.fx.flash(rgb(200, 130, 0), 350);
  }

  // ---------------- лента ----------------
  void render(Ctx& c, int32_t t) {
    LedStrip& L = c.leds;
    L.clear();
    const Path* arms[2] = { &ARM_P1, &ARM_P2 };
    const Color cols[2] = { COL_P1, COL_P2 };
    for (int a = 0; a < 2; a++) {
      for (int i = 0; i < 8; i++) L.set(*arms[a], i, colScale(cols[a], 6));
      // мишень у самой кнопки
      uint32_t ago = c.now - hitAt[a];
      L.set(*arms[a], 0, ago < 120 ? rgb(255, 255, 255) : rgb(46, 46, 46));
    }
    for (int i = first; i < count; i++) {
      const Item& n = items[i];
      int32_t left = (int32_t)n.at - t;
      if (left > travel) break;
      if (n.lane == AUTO || n.mark != WAIT) continue;
      float pos = (float)left * 8.0f / travel;               // 0 — у кнопки
      if (pos < 0) pos = 0;
      for (int a = 0; a < 2; a++) {
        if (n.lane != BOTH && n.lane != a) continue;
        Color cc = n.lane == BOTH ? rgb(255, 255, 255) : cols[a];
        L.addAA(*arms[a], pos, cc);
        L.addAA(*arms[a], pos + 1.0f, colScale(cc, 50));
      }
    }
    // матрица — столбики громкости и пульс доли
    float beat = 1.0f - fmodf((float)(t + 100000), beatMs) / beatMs;
    for (int x = 0; x < 4; x++)
      for (int y = 0; y < 4; y++) {
        float k = eq[x] - (3 - y);
        k = k < 0 ? 0 : k > 1 ? 1 : k;
        Color cc = colHsv((uint8_t)(200 + (3 - y) * 22 + song * 40), 255, 255);
        L.setXY(MATRIX_COL0 + x, y, colScale(cc, (uint8_t)(6 + beat * 14 + k * 210)));
      }
    if (doneAt) Bg::confetti(L, c.now, rgb(255, 160, 0), rgb(255, 0, 140));
  }

  // ---------------- экран ----------------
  static void dancer(Adafruit_SSD1306& g, int x, int y, int pose, bool sad) {
    static const int8_t ARM[4][4] = { { -7, -4, 7, -4 }, { -6, 3, 7, -6 }, { -7, -6, 6, 3 }, { -5, -8, 5, -8 } };
    static const int8_t LEG[4][2] = { { -3, 3 }, { -5, 2 }, { -2, 5 }, { -5, 5 } };
    int hip = pose == 1 ? -1 : pose == 2 ? 1 : 0, dy = pose & 1;
    if (sad) { hip = 0; dy = 3; }
    g.fillCircle(x + hip, y - 17 + dy, 3, SSD1306_WHITE);
    g.drawLine(x + hip, y - 14 + dy, x - hip, y - 6 + dy, SSD1306_WHITE);
    g.drawLine(x + hip + 1, y - 14 + dy, x - hip + 1, y - 6 + dy, SSD1306_WHITE);
    const int8_t* a = ARM[pose];
    int ay = y - 12 + dy;
    g.drawLine(x + hip, ay, x + (sad ? -3 : a[0]), ay + (sad ? 6 : a[1]), SSD1306_WHITE);
    g.drawLine(x + hip, ay, x + (sad ? 3 : a[2]), ay + (sad ? 6 : a[3]), SSD1306_WHITE);
    g.drawLine(x - hip, y - 6 + dy, x + LEG[pose][0], y, SSD1306_WHITE);
    g.drawLine(x - hip, y - 6 + dy, x + LEG[pose][1], y, SSD1306_WHITE);
  }

  void oled(Ctx& c, int32_t t) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];

    // ---- жёлтая полоса ----
    c.dpy.text(0, 0, SONGS[song % SONG_N].name, 1);
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 0, s, 1);
    Ui::bar(c.dpy, 0, 9, 128, 6, energy);

    if (doneAt) {
      c.dpy.textCentered(20, "СЫГРАНО!", 2);
      for (int i = 0; i < 3; i++) {
        int x = 40 + i * 24, y = 48;
        bool on = i < stars && c.now > doneAt + 350 + i * 300;
        for (int k = 0; k < 5; k++) {                        // звезда из пяти лучей
          float a = k * 1.2566f - 1.5708f, b = a + 0.6283f, d = a - 0.6283f;
          int x0 = x + (int)lroundf(cosf(a) * 9), y0 = y + (int)lroundf(sinf(a) * 9);
          int x1 = x + (int)lroundf(cosf(b) * 4), y1 = y + (int)lroundf(sinf(b) * 4);
          int x2 = x + (int)lroundf(cosf(d) * 4), y2 = y + (int)lroundf(sinf(d) * 4);
          if (on) { g.fillTriangle(x0, y0, x1, y1, x2, y2, SSD1306_WHITE); g.fillTriangle(x, y, x1, y1, x2, y2, SSD1306_WHITE); }
          else { g.drawLine(x0, y0, x1, y1, SSD1306_WHITE); g.drawLine(x0, y0, x2, y2, SSD1306_WHITE); }
        }
      }
      c.dpy.flush();
      return;
    }

    // ---- танцоры: чем длиннее серия, тем их больше ----
    int beat = (int)((t + 100000) / (beatMs)) & 3;
    bool sad = verdict[0] && !singing;
    int n = 1 + min(2, combo / 10);
    dancer(g, 64, 42, beat, sad);
    if (n > 1) dancer(g, 44, 42, (beat + 2) & 3, sad);
    if (n > 2) dancer(g, 84, 42, (beat + 2) & 3, sad);

    // ---- дорожка: от центра к краям, как на ленте ----
    const int Y = 54;
    g.drawFastHLine(0, Y, OLED_WIDTH, SSD1306_WHITE);
    for (int a = 0; a < 2; a++) {
      int x = a ? 9 : 118;                                   // синяя слева
      bool hot = c.now - hitAt[a] < 110;
      g.fillCircle(x, Y, 8, SSD1306_BLACK);
      g.drawCircle(x, Y, 8, SSD1306_WHITE);
      if (hot) g.fillCircle(x, Y, 5, SSD1306_WHITE);
    }
    for (int i = count - 1; i >= first; i--) {
      const Item& m = items[i];
      int32_t left = (int32_t)m.at - t;
      if (left > travel || m.lane == AUTO || m.mark == HIT) continue;
      float k = 1.0f - (float)left / travel;
      if (k > 1.12f) continue;
      for (int a = 0; a < 2; a++) {
        if (m.lane != BOTH && m.lane != a) continue;
        int x = 64 + (int)((a ? -1 : 1) * k * 54.5f);
        g.fillCircle(x, Y, 6, SSD1306_BLACK);
        if (m.lane == BOTH) { g.drawCircle(x, Y, 5, SSD1306_WHITE); g.fillCircle(x, Y, 2, SSD1306_WHITE); }
        else g.fillCircle(x, Y, 4, SSD1306_WHITE);
      }
    }
    if (t < 0 && t > -(int32_t)(beatMs * 3)) {               // отсчёт в темпе песни
      snprintf(s, sizeof s, "%d", (int)(-t / beatMs) + 1);
      c.dpy.text(12, 24, s, 2);
      c.dpy.text(106, 24, s, 2);
    } else if (verdict[0] && c.now - judgeAt < 500) {
      c.dpy.text(0, 18, verdict, 1);
    }
    if (combo >= 5 && t >= 0) {
      snprintf(s, sizeof s, "X%d", 1 + min(3, combo / 10));
      c.dpy.text(OLED_WIDTH - Display::textWidth(s, 2), 18, s, 2);
      snprintf(s, sizeof s, "%d", combo);
      c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 36, s, 1);
    }
    c.dpy.flush();
  }
};

RhythmGame s_game;
}  // namespace

Game* gameRhythm() { return &s_game; }
