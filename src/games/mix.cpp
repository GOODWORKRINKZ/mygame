#include "games.h"
#include "gfx.h"
#include <math.h>
#include <stdlib.h>

// ============================================================
//  МИКС — двенадцать микроигр подряд (2 игрока)
// ============================================================
//  Каждая длится несколько секунд и объясняется парой слов, которые
//  каждый игрок читает на своей половине экрана. Порядок случайный, но
//  без повторов, пока не сыграны все. С каждым раундом всё быстрее.
//  Матч до пяти побед.
//
//  Сюда переехали механики игр, которым не хватало глубины на целый
//  матч: реакция, стоп в зоне, жадность, прыжки, счёт, ритм.

namespace {

enum Micro : uint8_t {
  MASH, REACT, COLOR, STOP, TIMER, COUNT, CHICKEN, JUMP, SUM, TRUTH, TEMPO, MAJOR, MICRO_N
};

struct Info { const char* title; const char* a; const char* b; const char* c; };
const Info INFO[MICRO_N] = {
  { "ЖМИ ЧАЩЕ!",   "ЗАПОЛНИ", "СВОЙ",    "РУКАВ" },
  { "ЖДИ БЕЛЫЙ",   "ЖМИ НА",  "БЕЛЫЙ",   "ЦЕНТР" },
  { "СВОЙ ЦВЕТ",   "ЖМИ НА",  "ЦВЕТ",    "КНОПКИ" },
  { "СТОП!",       "ЗАМРИ У", "СВОЕГО",  "РУКАВА" },
  { "СЕКУНДЫ",     "ЖМИ,",    "КОГДА",   "ПОРА" },
  { "СЧИТАЙ!",     "СКОЛЬКО", "ВСПЫШЕК", "НАЖМИ" },
  { "КТО ДОЛЬШЕ",  "ДЕРЖИ,",  "ПОКА НЕ", "БАХНЕТ" },
  { "ПРЫГАЙ!",     "ИСКРА У", "КНОПКИ",  "- ЖМИ" },
  { "РОВНО 5",     "ВМЕСТЕ",  "5 ТОЧЕК", "- ЖМИ" },
  { "ВЕРНО?",      "ПРИМЕР",  "ВЕРНЫЙ",  "- ЖМИ" },
  { "ДЕРЖИ РИТМ",  "4 УДАРА", "И 4 ТЫ", "В ТАКТ" },
  { "НАС БОЛЬШЕ", "ТЕБЯ",    "БОЛЬШЕ",  "- ЖМИ" },
};

const Note T_MIX[] = {
  {523, 80}, {659, 80}, {784, 80}, {1047, 120}, {0, 40}, {784, 80}, {1047, 200},
};
const MusicTrack MUSIC = makeTrack(T_MIX);

class MixGame : public Game {
public:
  const char* name() const override { return "МИКС"; }
  const char* id() const override { return "mix"; }
  const uint16_t* icon() const override { return ICON_MIX; }
  const char* hint() const override { return "12 МИНИ-ИГР ПОДРЯД, ДО 5 ПОБЕД"; }
  Color theme() const override { return rgb(255, 0, 160); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "МИНИ-ИГРЫ ПО 5 СЕКУНД",
      "ЧТО ДЕЛАТЬ - ЧИТАЙ",
      "НА СВОЕЙ ПОЛОВИНЕ",
      "КАЖДЫЙ РАУНД БЫСТРЕЕ",
      "МАТЧ ДО 5 ПОБЕД",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    m.target = 5;
    m.reset();
    bag = 0;
    last = 0xFF;
    next(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (!m.playing()) {
      if (m.tick(c.now)) next(c.now);
      else {
        drawCelebration(c, m.winner, m.over());
        scoreboard(c);
        return;
      }
    }
    b[0] = &in.p1;
    b[1] = &in.p2;

    if (c.now < goAt) {                          // читаем, что делать
      if (!announced) { announced = true; c.out.melody(T_MIX, 4); }
      intro(c);
      return;
    }
    if (!started) { started = true; begin(c); }

    int res = play(c);                           // -1 идёт, 0 ничья, 1/2 победитель
    if (res < 0) { paint(c); screen(c); return; }
    if (res == 0) {
      c.out.sfx(Sfx::Back);
      c.fx.flash(rgb(60, 60, 60), 250);
      why = "НИЧЬЯ";
      next(c.now + 700);
      return;
    }
    m.winRound(res, c.now, c);
  }

  // Консоль умеет все двенадцать. me.err — насколько она сейчас не в форме:
  // минус — торопится, плюс — опаздывает; у слабой размах втрое шире.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.seen != goAt) {                                   // новая микроигра
      me = CpuMind();
      me.seen = goAt;
      me.err = random(-100, 101) / 100.0f * rival.scale(1.7f, 0.5f);
    }
    const float slip = me.err;
    int el = (int)(c.now - goAt);
    if (!m.playing()) return false;
    if (cur == CHICKEN) return el > -500 && el < 3900 + (int)(slip * 1200);
    if (!started || me.busy(c.now)) return me.down;
    int since = 0;                                           // сколько горит то, на что надо среагировать
    bool hit = false;
    uint32_t rest = 120;
    switch (cur) {
      case MASH:  hit = true; rest = (uint32_t)(1000 / rival.scale(3.8f, 8.6f)) - 50 + (uint32_t)random(30); break;
      case REACT: hit = c.now >= signalAt && (int)(c.now - signalAt) > rival.scale(400, 215) + slip * 50; break;
      case COLOR:
        since = (int)(760 / k) - (int)(nextAt - c.now);
        hit = value == p && since > rival.scale(420, 240) + slip * 60;
        break;
      case STOP: {
        float a = RING.ahead(p == 0 ? RING_GATE_P1 : RING_GATE_P2, pos[p]);
        hit = !done[p] && el > 900 && (p == 0 ? RING.len - a : a) < 0.8f + slip * 0.8f;
        break;
      }
      case TIMER: hit = !done[p] && el > target + (int)(slip * 420); break;
      case COUNT: hit = phase && !done[p] && n[p] < target + (slip > 0.9f) - (slip < -0.9f); rest = 150 + (uint32_t)random(90); break;
      case JUMP:
        if (me.planAt != (uint32_t)step + 1) {               // каждый прыжок — новая ошибка, чем быстрее, тем больше
          me.planAt = (uint32_t)step + 1;
          me.err = random(-100, 101) / 100.0f * rival.scale(1.0f, 0.4f) * (1.0f + step * 0.12f);
        }
        hit = !done[p] && 8.0f - pos[0] < 1.4f + me.err && pos[0] < 8.4f;
        break;
      case SUM:
        since = (int)(1150 / k) - (int)(nextAt - c.now);
        hit = n[0] + n[1] == 5 && since > rival.scale(640, 340) + slip * 110;
        break;
      case TRUTH:
        since = (int)(2100 / k) - (int)(nextAt - c.now);
        hit = value && since > rival.scale(1350, 750) + slip * 250;
        break;
      case TEMPO: hit = step >= 4 && n[p] < 4 && (int)(c.now - signalAt) >= (4 + n[p]) * target + (int)(slip * 45); break;
      case MAJOR: hit = value == p && el > max(500, 1200 + (int)(slip * 1400)); break;
      default: break;
    }
    if (hit) me.press(c.now, 50, rest);
    return me.down;
  }

private:
  Match    m;
  Micro    cur = MASH;
  uint16_t bag = 0;                              // какие уже сыграны
  uint8_t  last = 0xFF;
  uint32_t goAt = 0, t0 = 0;
  bool     announced = false, started = false;
  float    k = 1.0f;                             // множитель скорости
  const char* why = "";
  const BtnState* b[2] = {nullptr, nullptr};

  // общее состояние микроигры
  float    pos[2];
  int      n[2];
  bool     done[2], fail[2];
  uint32_t at[2];
  uint32_t nextAt = 0, signalAt = 0, endAt = 0;
  int      phase = 0, value = 0, target = 0, step = 0;
  uint8_t  cells[16];
  char     text[12];

  // ---- выбор следующей ----
  void next(uint32_t now) {
    if (bag == (1u << MICRO_N) - 1) bag = 0;
    int pick;
    do pick = (int)random(MICRO_N); while ((bag & (1u << pick)) || pick == last);
    bag |= (uint16_t)(1u << pick);
    last = (uint8_t)pick;
    cur = (Micro)pick;
    k = 1.0f + 0.06f * (m.score[0] + m.score[1]);
    if (k > 1.6f) k = 1.6f;
    goAt = now + 1900;
    announced = started = false;
  }

  bool hit(int p) const { return b[p]->pressed; }
  static Color col(int p) { return p == 0 ? COL_P1 : COL_P2; }
  static const Path& arm(int p) { return p == 0 ? ARM_P1 : ARM_P2; }

  // кто нажал раньше из нажавших в этом кадре: 0/1 или -1
  int firstPress() const {
    if (hit(0) && hit(1)) {
      uint32_t a = b[0]->pressedAt, z = b[1]->pressedAt;
      return a == z ? (int)(a & 1) : a < z ? 0 : 1;          // совпало до миллисекунды — жребий
    }
    return hit(0) ? 0 : hit(1) ? 1 : -1;
  }
  int win(int p, const char* w)  { why = w; return p + 1; }
  int lose(int p, const char* w) { why = w; return 2 - p; }

  void begin(Ctx& c) {
    t0 = c.now;
    for (int p = 0; p < 2; p++) { pos[p] = 0; n[p] = 0; done[p] = fail[p] = false; at[p] = 0; }
    phase = value = step = 0;
    nextAt = c.now;
    text[0] = 0;
    switch (cur) {
      case REACT:   signalAt = c.now + (uint32_t)random(1100, 3600); nextAt = c.now + 500; break;
      case STOP:    pos[0] = RING_GATE_P2; pos[1] = RING_GATE_P1; endAt = c.now + 5200; break;
      case TIMER:   target = (int)random(4, 8) * 1000; break;
      case COUNT:   target = (int)random(3, 8); nextAt = c.now + 350; break;
      case CHICKEN: signalAt = c.now + 1400 + (uint32_t)random(1500, 6200); break;
      case JUMP:    nextAt = c.now; break;
      case TEMPO:   target = (int)(random(430, 680) / k); nextAt = c.now + 200; break;
      case MAJOR: {
        value = random(2) ? 1 : 0;                           // чей цвет в большинстве
        int major = (int)random(9, 12);
        for (int i = 0; i < 16; i++) cells[i] = (uint8_t)(i < major ? value : 1 - value);
        for (int i = 15; i > 0; i--) { int j = (int)random(i + 1); uint8_t t = cells[i]; cells[i] = cells[j]; cells[j] = t; }
        endAt = c.now + 3500;
        break;
      }
      default: break;
    }
  }

  // ============================================================
  //  Правила
  // ============================================================
  int play(Ctx& c) {
    uint32_t el = c.now - t0;
    switch (cur) {
      case MASH: {
        const int GOAL = 14;
        for (int p = 0; p < 2; p++) if (hit(p)) { n[p]++; c.out.tone((uint16_t)(400 + n[p] * 45 + p * 30), 15); }
        for (int p = 0; p < 2; p++) pos[p] = (float)n[p] / GOAL * 8.0f;
        if (n[0] >= GOAL || n[1] >= GOAL) {
          if (n[0] >= GOAL && n[1] >= GOAL) return win(firstPress() < 0 ? 0 : firstPress(), "БЫСТРЕЕ");
          return win(n[0] >= GOAL ? 0 : 1, "БЫСТРЕЕ");
        }
        return -1;
      }
      case REACT: {
        int f = firstPress();
        if (c.now < signalAt) {
          if (f >= 0) return lose(f, "ФАЛЬСТАРТ");
          if (c.now >= nextAt) { nextAt = c.now + 420; value = (int)random(5); }   // обманки
        } else {
          if (!phase) { phase = 1; c.out.tone(2200, 60); }
          if (f >= 0) return win(f, "РЕАКЦИЯ");
          if (c.now - signalAt > 2500) return 0;
        }
        return -1;
      }
      case COLOR: {
        if (c.now >= nextAt) {
          int was = value;
          do value = (int)random(5); while (value == was);
          if (++step > 5 && random(3) == 0) value = (int)random(2);
          nextAt = c.now + (uint32_t)(760 / k);
          c.out.tone(700, 12);
        }
        int f = firstPress();
        if (f >= 0) return value == f ? win(f, "СВОЙ ЦВЕТ") : lose(f, "ЧУЖОЙ ЦВЕТ");
        return el > 14000 ? 0 : -1;
      }
      case STOP: {
        for (int p = 0; p < 2; p++) {
          if (done[p]) continue;
          pos[p] = RING.wrap(pos[p] + (p == 0 ? 1 : -1) * 8.5f * k * c.dt);
          if (hit(p) && el > 250) { done[p] = true; c.out.tone(p ? 700 : 900, 60); c.out.buzz(25); }
        }
        if ((done[0] && done[1]) || c.now >= endAt) {
          if (!phase) { phase = 1; nextAt = c.now + 900; }
          if (c.now < nextAt) return -1;
          float d[2];
          for (int p = 0; p < 2; p++) {
            float a = RING.ahead(p == 0 ? RING_GATE_P1 : RING_GATE_P2, pos[p]);
            d[p] = done[p] ? (a > 6 ? 12 - a : a) : 99.0f;
          }
          if (fabsf(d[0] - d[1]) < 0.12f) return 0;
          return win(d[0] < d[1] ? 0 : 1, "БЛИЖЕ");
        }
        return -1;
      }
      case TIMER: {
        for (int p = 0; p < 2; p++)
          if (hit(p) && !done[p] && el > 700) { done[p] = true; at[p] = b[p]->pressedAt - t0; c.out.tone(880, 30); }
        if ((done[0] && done[1]) || el > (uint32_t)target + 2500) {
          if (!phase) { phase = 1; nextAt = c.now + 1700; c.out.sfx(Sfx::Beep); }
          if (c.now < nextAt) return -1;
          int e0 = done[0] ? abs((int)at[0] - target) : 99999, e1 = done[1] ? abs((int)at[1] - target) : 99999;
          if (e0 == e1) return 0;
          return win(e0 < e1 ? 0 : 1, "ТОЧНЕЕ");
        }
        return -1;
      }
      case COUNT: {
        if (phase == 0) {                                   // показываем вспышки
          if (c.now >= nextAt) {
            if (step >= target) { phase = 1; nextAt = c.now + 6000; c.out.sfx(Sfx::Beep); break; }
            step++;
            signalAt = c.now + 110;
            nextAt = c.now + (uint32_t)(random(230, 460) / k);
            c.out.tone(1400, 25);
          }
          return -1;
        }
        for (int p = 0; p < 2; p++) {
          if (done[p]) continue;
          if (hit(p)) { n[p]++; at[p] = c.now; c.out.tone((uint16_t)(500 + n[p] * 60), 20); }
          if (n[p] && c.now - at[p] > 850) { done[p] = true; fail[p] = n[p] != target; c.out.tone(fail[p] ? 200 : 1500, 80); }
        }
        bool ok0 = done[0] && !fail[0], ok1 = done[1] && !fail[1];
        if (ok0 && ok1) return at[0] == at[1] ? 0 : win(at[0] < at[1] ? 0 : 1, "ВЕРНЫЙ СЧЕТ");
        if (ok0 || ok1) return win(ok0 ? 0 : 1, "ВЕРНЫЙ СЧЕТ");
        if ((done[0] && done[1]) || c.now >= nextAt) return 0;
        return -1;
      }
      case CHICKEN: {
        if (el < 1400) return -1;                           // успей взяться за кнопку
        if (!phase) {
          phase = 1;
          if (!b[0]->held && !b[1]->held) return 0;
          if (!b[0]->held) return lose(0, "НЕ ДЕРЖАЛ");
          if (!b[1]->held) return lose(1, "НЕ ДЕРЖАЛ");
        }
        for (int p = 0; p < 2; p++) if (!done[p] && !b[p]->held) { done[p] = true; at[p] = c.now; c.out.tone(1200, 60); }
        if (done[0] && done[1]) return at[0] == at[1] ? 0 : win(at[0] > at[1] ? 0 : 1, "СМЕЛЕЕ");
        if (c.now >= nextAt) {                              // тиканье без подсказки, когда рванёт
          nextAt = c.now + (uint32_t)random(70, 240);
          c.out.tone((uint16_t)random(200, 420), 14);
          c.out.buzz(10);
        }
        if (c.now >= signalAt) {
          c.out.sfx(Sfx::Explode);
          c.out.buzz(220);
          c.fx.flash(rgb(255, 80, 0), 450);
          if (!done[0] && !done[1]) return 0;
          return win(done[0] ? 0 : 1, "БАХ!");
        }
        return -1;
      }
      case JUMP: {
        float v = (7.5f + step * 2.0f) * k;                 // клеток в секунду
        for (int p = 0; p < 2; p++) {
          float d = 8.0f - pos[0];                          // сколько искре до кнопки
          if (hit(p) && !done[p]) {
            if (d < 2.3f && d > -0.6f) { done[p] = true; c.out.tone(p ? 900 : 1100, 25); }
            else { fail[p] = true; c.out.sfx(Sfx::Error); }
          }
        }
        pos[0] += v * c.dt;
        if (pos[0] > 8.6f) {
          for (int p = 0; p < 2; p++) if (!done[p]) fail[p] = true;
        }
        if (fail[0] || fail[1]) {
          if (fail[0] && fail[1]) return 0;
          return win(fail[0] ? 1 : 0, "УСТОЯЛ");
        }
        if (pos[0] > 8.6f) { pos[0] = -1.5f - (float)random(0, 40) / 10.0f; done[0] = done[1] = false; step++; }
        return -1;
      }
      case SUM: {
        if (c.now >= nextAt) {
          int a0 = n[0], a1 = n[1];
          do {
            n[0] = (int)random(1, 5);
            n[1] = (int)random(1, 5);
          } while ((n[0] == a0 && n[1] == a1) || (step < 1 && n[0] + n[1] == 5));
          if (++step > 4 && random(2)) n[1] = 5 - n[0];
          nextAt = c.now + (uint32_t)(1150 / k);
          c.out.tone(600, 12);
        }
        int f = firstPress();
        if (f >= 0) return n[0] + n[1] == 5 ? win(f, "РОВНО 5") : lose(f, "НЕ 5");
        return el > 16000 ? 0 : -1;
      }
      case TRUTH: {
        if (c.now >= nextAt) {
          int x = (int)random(1, 10), y = (int)random(1, 10);
          bool plus = random(2) || x <= y;
          int ans = plus ? x + y : x - y;
          value = random(100) < 38 && step > 0;             // верный пример?
          if (!value) ans += random(2) ? 1 : (ans > 1 ? -1 : 2);
          snprintf(text, sizeof text, "%d%c%d=%d", x, plus ? '+' : '-', y, ans);
          step++;
          nextAt = c.now + (uint32_t)(2100 / k);
          c.out.tone(600, 12);
        }
        int f = firstPress();
        if (f >= 0) return value ? win(f, "ВЕРНО!") : lose(f, "НЕВЕРНО");
        return el > 20000 ? 0 : -1;
      }
      case TEMPO: {
        // первые четыре удара задаёт консоль, следующие четыре — игроки молча
        if (step < 4 && c.now >= nextAt) {
          if (step == 0) signalAt = c.now;
          step++;
          nextAt = signalAt + (uint32_t)(step * target);
          c.out.tone(1300, 35);
          c.out.buzz(20);
          at[0] = c.now;
        }
        if (step >= 4) {
          for (int p = 0; p < 2; p++) {
            if (!hit(p) || n[p] >= 4) continue;
            float want = (float)signalAt + (4 + n[p]) * (float)target;
            float e = fabsf((float)b[p]->pressedAt - want);
            pos[p] += e > target * 0.5f ? target * 0.5f : e;
            n[p]++;
            c.out.tone(p ? 520 : 660, 25);
          }
          if (c.now > signalAt + (uint32_t)(8.2f * target)) {
            for (int p = 0; p < 2; p++) pos[p] += (4 - n[p]) * target * 0.6f;
            if (fabsf(pos[0] - pos[1]) < 8) return 0;
            return win(pos[0] < pos[1] ? 0 : 1, "РОВНЕЕ");
          }
        }
        return -1;
      }
      case MAJOR: {
        int f = firstPress();
        if (f >= 0 && el > 150) return f == value ? win(f, "НАС БОЛЬШЕ") : lose(f, "НЕТ, МЕНЬШЕ");
        return c.now >= endAt ? 0 : -1;
      }
      default: return 0;
    }
    return -1;
  }

  // ============================================================
  //  Лента
  // ============================================================
  void fillArm(int p, float lit, Color on, Color off) {
    leds->fill(arm(p), off);
    for (int i = 0; i < 8; i++) {
      float f = lit - i;
      if (f >= 1) leds->set(arm(p), i, on);
      else if (f > 0) leds->set(arm(p), i, colLerp(off, on, (uint8_t)(f * 255)));
    }
  }
  static Color palette(int v) {
    switch (v) {
      case 0: return COL_P1;
      case 1: return COL_P2;
      case 2: return rgb(255, 0, 0);
      case 3: return rgb(255, 170, 0);
      default: return rgb(200, 0, 255);
    }
  }
  LedStrip* leds = nullptr;

  void paint(Ctx& c) {
    leds = &c.leds;
    LedStrip& L = c.leds;
    L.clear();
    for (int p = 0; p < 2; p++) L.fill(arm(p), colScale(col(p), 9));
    switch (cur) {
      case MASH:
        for (int p = 0; p < 2; p++) fillArm(p, pos[p], col(p), colScale(col(p), 12));
        break;
      case REACT:
        if (c.now >= signalAt) { L.fill(CORE, rgb(255, 255, 255)); L.fill(RING, rgb(120, 120, 120)); }
        else L.fill(CORE, colScale(palette(2 + value % 3), 70));
        break;
      case COLOR:
        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) L.setXY(MATRIX_COL0 + x, y, palette(value));
        break;
      case STOP:
        for (int p = 0; p < 2; p++) {
          L.set(arm(p), 7, col(p));
          L.addAA(RING, pos[p], done[p] ? colLerp(col(p), rgb(255, 255, 255), ((c.now / 80) & 1) ? 160 : 0) : col(p));
        }
        break;
      case TIMER: {
        uint32_t el = c.now - t0;
        uint8_t beat = el < 1500 && el % 1000 < 90 ? 200 : 20;
        L.fill(CORE, colScale(rgb(255, 255, 255), beat));
        for (int p = 0; p < 2; p++) if (done[p]) L.fill(arm(p), colScale(col(p), 140));
        break;
      }
      case COUNT:
        if (phase == 0 && c.now < signalAt) L.fill(CORE, rgb(255, 255, 255));
        if (phase) for (int p = 0; p < 2; p++) fillArm(p, (float)n[p], done[p] ? (fail[p] ? rgb(255, 0, 0) : rgb(255, 255, 255)) : col(p), colScale(col(p), 12));
        break;
      case CHICKEN: {
        float f = (float)(c.now - t0) / 7600.0f * 8.0f + (float)random(-6, 7) / 10.0f;
        for (int p = 0; p < 2; p++) {
          if (done[p]) L.fill(arm(p), colScale(col(p), 60));
          else fillArm(p, b[p]->held ? f : 0, colLerp(rgb(255, 170, 0), rgb(255, 0, 0), (uint8_t)(f > 8 ? 255 : f < 0 ? 0 : f * 31)), colScale(col(p), 12));
        }
        L.fill(CORE, colScale(rgb(255, 60, 0), (uint8_t)random(60, 255)));
        break;
      }
      case JUMP:
        for (int p = 0; p < 2; p++) {
          L.set(arm(p), 0, colScale(col(p), 120));
          L.set(arm(p), 1, colScale(col(p), 60));
          L.addAA(arm(p), 7.0f - pos[0], done[p] ? rgb(60, 60, 60) : rgb(255, 120, 0));
        }
        L.fill(CORE, colScale(rgb(255, 120, 0), pos[0] < 0 ? 200 : 40));
        break;
      case SUM:
      case TRUTH: {
        uint8_t left = (uint8_t)(nextAt > c.now ? (nextAt - c.now) * 200 / 2200 : 0);
        L.fill(CORE, colScale(rgb(255, 255, 255), left));
        break;
      }
      case TEMPO:
        if (step <= 4 && c.now - at[0] < 110) L.fill(CORE, rgb(255, 255, 255));
        for (int p = 0; p < 2; p++) for (int i = 0; i < n[p]; i++) L.set(arm(p), i * 2, col(p));
        break;
      case MAJOR:
        for (int i = 0; i < 16; i++) L.setXY(MATRIX_COL0 + i % 4, i / 4, col(cells[i]));
        break;
      default: break;
    }
  }

  // ============================================================
  //  Экран: у каждого своя повёрнутая половина
  // ============================================================
  // Строки половины игрока p, по центру, сверху вниз с его точки зрения.
  void half(Display& d, int p, int y, const char* s, uint8_t size) {
    int rot = p == 1 ? 1 : 3;
    d.gfx().setRotation(rot);
    int x0 = rot == 1 ? 18 : 0;
    d.textCenteredIn(x0, x0 + 45, 65 + y, s, size);
    d.gfx().setRotation(0);
  }
  void frame(Ctx& c, const char* title) {
    c.dpy.clear();
    c.dpy.textCentered(1, title, 2);
    c.dpy.gfx().drawFastVLine(63, 18, 46, SSD1306_WHITE);
  }

  void intro(Ctx& c) {
    LedStrip& L = c.leds;
    L.fade(200);
    int s = (int)((goAt - c.now) / 240);
    for (int p = 0; p < 2; p++) L.set(arm(p), 7 - (s & 7), col(p));
    L.fill(CORE, colScale(theme(), (uint8_t)(30 + sin8((uint8_t)(c.now / 3)) / 3)));
    if (!c.dpy.ready()) return;
    const Info& i = INFO[cur];
    frame(c, i.title);
    for (int p = 0; p < 2; p++) {
      half(c.dpy, p, 8, i.a, 1);
      half(c.dpy, p, 19, i.b, 1);
      half(c.dpy, p, 30, i.c, 1);
      char sc[8];
      snprintf(sc, sizeof sc, "%d", m.score[p]);
      half(c.dpy, p, 44, sc, 2);
    }
    c.dpy.flush();
  }

  void screen(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    frame(c, INFO[cur].title);
    char s[48];
    uint32_t el = c.now - t0;
    for (int p = 0; p < 2; p++) {
      switch (cur) {
        case MASH:
          snprintf(s, sizeof s, "%d", n[p]);
          half(c.dpy, p, 18, s, 3);
          break;
        case TIMER:
          if (phase) snprintf(s, sizeof s, done[p] ? "%d.%02d" : "--", (int)(at[p] / 1000), (int)(at[p] % 1000 / 10));
          else if (el < 1500) snprintf(s, sizeof s, "%d.%d", (int)(el / 1000), (int)(el % 1000 / 100));
          else snprintf(s, sizeof s, done[p] ? "ОК" : "?");
          half(c.dpy, p, 14, s, phase && done[p] ? 1 : 2);
          snprintf(s, sizeof s, "НАДО %d", target / 1000);
          half(c.dpy, p, 42, s, 1);
          break;
        case COUNT:
          if (!phase) half(c.dpy, p, 20, "...", 2);
          else { snprintf(s, sizeof s, "%d", n[p]); half(c.dpy, p, 16, s, 3); }
          break;
        case SUM: {
          // точки как на кубике: видны одинаково с любой стороны
          int cx = p == 1 ? 32 : 95, cy = 41;
          static const int8_t DX[5][5] = { {0}, {-9, 9}, {-9, 0, 9}, {-9, 9, -9, 9}, {0} };
          static const int8_t DY[5][5] = { {0}, {-9, 9}, {-9, 0, 9}, {-9, -9, 9, 9}, {0} };
          int q = n[p] - 1;
          if (q >= 0) for (int i = 0; i <= q; i++) g.fillCircle(cx + DX[q][i], cy + DY[q][i], 4, SSD1306_WHITE);
          g.drawRoundRect(cx - 18, cy - 18, 37, 37, 6, SSD1306_WHITE);
          break;
        }
        case TRUTH:
          half(c.dpy, p, 22, text, Display::textWidth(text, 2) <= 46 ? 2 : 1);
          break;
        case TEMPO:
          snprintf(s, sizeof s, "%d", step < 4 ? step : n[p]);
          half(c.dpy, p, 14, s, 3);
          half(c.dpy, p, 42, step < 4 ? "СЛУШАЙ" : "ТВОЙ ХОД", 1);
          break;
        case CHICKEN:
          half(c.dpy, p, 14, el < 1400 ? "ЖМИ И" : done[p] ? "ОТПУСК" : "ДЕРЖИ", 1);
          half(c.dpy, p, 28, el < 1400 ? "ДЕРЖИ" : done[p] ? "" : "!!!", el < 1400 ? 1 : 2);
          break;
        case REACT:
          if (c.now >= signalAt) { half(c.dpy, p, 18, "ЖМИ", 2); break; }
          // fall through
        default:
          half(c.dpy, p, 14, INFO[cur].a, 1);
          half(c.dpy, p, 25, INFO[cur].b, 1);
          half(c.dpy, p, 36, INFO[cur].c, 1);
          break;
      }
    }
    c.dpy.flush();
  }

  void scoreboard(Ctx& c) {
    char b1[6], b2[6];
    snprintf(b1, sizeof b1, "%d", m.score[0]);
    snprintf(b2, sizeof b2, "%d", m.score[1]);
    Panel l, r;
    l.name = "СИНИЙ";   l.big = b2; l.sub = m.winner == 2 ? "ОЧКО!" : ""; l.dots = -1; l.active = m.winner == 2;
    r.name = "ЗЕЛЕНЫЙ"; r.big = b1; r.sub = m.winner == 1 ? "ОЧКО!" : ""; r.dots = -1; r.active = m.winner == 1;
    l.bar = m.score[1] * 20;
    r.bar = m.score[0] * 20;
    drawMatchOled(c, name(), m, l, r, m.over() ? (m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН") : why);
  }
};

MixGame s_game;
}  // namespace

Game* gameMix() { return &s_game; }
