#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  РАЛЛИ — гонка на одного, вид из-за машины
// ============================================================
//  Газ жмётся сам. Синяя кнопка — руль влево, зелёная — вправо, обе
//  сразу — нитро. В повороте машину тащит наружу, и тем сильнее, чем
//  быстрее едешь; обочина держит за колёса. Времени мало, но за каждыми
//  воротами его добавляют, а пейзаж меняется: пустыня, лес, ночной
//  город, берег моря. Обгон даёт очки, обгон впритирку ещё и заряжает
//  нитро. Кончилось время — глохнем, но до ворот можно докатиться.
//
//  Рукава — штурман: замигал левый, значит скоро левый поворот, и чем
//  больше огней, тем он круче. Матрица — та же дорога сверху.
//
//  Дорога считается строками, как в старых автоматах: строке экрана r
//  под горизонтом отвечает расстояние CAM / r, а повороты копятся от
//  бампера к горизонту.

namespace {

const int   HORIZON = 31;                    // строка горизонта на ровном месте
const int   MAX_ROWS = 40;
const float CAM = 132.0f, FOCUS = 41.0f;     // даль видимости, м; пикселей в метре на расстоянии метра
const float ROAD = 6.0f, LANE = 4.0f;        // полуширина дороги и полоса, м
const float CAR_Z = 5.4f, TOUCH = 2.6f, CLOSE = 3.6f;       // где стоим мы; борт в борт; впритирку
const float STEER = 10.0f, DRIFT = 0.16f;    // м/с вбок; снос в повороте
const float V_TOP = 48.0f, V_STAGE = 1.6f, V_BOOST = 1.42f, V_GRASS = 17.0f;
const float STAGE_M = 1000.0f, TIME_START = 35.0f;
const uint32_t BOOST_MS = 1700, HURT_MS = 1100;
const int   MAX_CARS = 6, BENDS = 6;

const Note T_RALLY[] = {
  {220, 95}, {220, 95}, {330, 95}, {220, 95}, {392, 95}, {330, 95}, {294, 95}, {330, 95},
  {220, 95}, {220, 95}, {330, 95}, {220, 95}, {440, 95}, {392, 95}, {330, 95}, {294, 95},
  {175, 95}, {175, 95}, {262, 95}, {175, 95}, {349, 95}, {262, 95}, {330, 95}, {262, 95},
  {196, 95}, {196, 95}, {294, 95}, {196, 95}, {392, 95}, {294, 95}, {370, 95}, {392, 95},
};
const MusicTrack MUSIC = makeTrack(T_RALLY);
const Note S_CRASH[] = { {210, 50}, {140, 70}, {0, 20}, {110, 130} };
const Note S_GATE[]  = { {784, 70}, {1047, 70}, {1319, 70}, {1568, 160} };
const Note S_CLOSE[] = { {1319, 35}, {1760, 55} };
const SfxOverride BANK_ITEMS[] = { SFX_MEL(Error, S_CRASH), SFX_MEL(Win, S_GATE), SFX_MEL(Bounce, S_CLOSE) };
const SfxBank BANK = makeBank(BANK_ITEMS);

enum Place : uint8_t { DESERT, FOREST, CITY, COAST, PLACES };
const char* const PLACE_NAME[PLACES] = { "ПУСТЫНЯ", "ЛЕС", "НОЧНОЙ ГОРОД", "БЕРЕГ МОРЯ" };

class RallyGame : public Game {
public:
  const char* name() const override { return "РАЛЛИ"; }
  const char* id() const override { return "rally"; }
  const uint16_t* icon() const override { return ICON_RALLY; }
  const char* hint() const override { return "РУЛИ ДВУМЯ, ОБЕ СРАЗУ - НИТРО"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 90, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ - ВЛЕВО",
      "ЗЕЛЕНАЯ - ВПРАВО",
      "ОБЕ СРАЗУ - НИТРО",
      "ГАЗ ЖМЕТСЯ САМ",
      "ЗАМИГАЛ РУКАВ -",
      "ТАМ СКОРО ПОВОРОТ",
      "ОБГОН ВПРИТИРКУ",
      "ЗАРЯЖАЕТ НИТРО",
      "УСПЕЙ К ВОРОТАМ:",
      "ТАМ ДАДУТ ВРЕМЯ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    dist = x = slide = turned = 0;
    v = 0;
    left = TIME_START;
    charge = 1;
    stage = passed = 0;
    bonus = 0;
    gateAt = STAGE_M;
    dry = false;
    for (auto& t : traffic) t.on = false;
    nextCar = 210;
    float at = 130;
    for (auto& b : bend) { b = newBend(at); at = b.from + b.len; }
    startAt = gameMillis() + 1500;
    boostUntil = hurtUntil = sayUntil = 0;
    say[0] = 0;
    lastTick = 0;
    trace();
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ЭТАП %d, ОБГОНОВ %d", stage + 1, passed);
      if (run.result(in, c, name(), line, theme())) { reset(); playMusic(c); }
      return;
    }
    if (c.now >= startAt) drive(in, c);
    trace();
    render(c);
    oled(c);
  }

private:
  struct Bend    { float from, len, k; };                    // k — кривизна, 1/м; плюс — вправо
  struct Traffic { float d, x, v, to; uint8_t kind; bool on; };

  SoloRun  run;
  Bend     bend[BENDS];
  Traffic  traffic[MAX_CARS];
  float    dist = 0, x = 0, slide = 0, v = 0, turned = 0;    // x — от середины дороги, м
  float    left = 0, charge = 0, gateAt = 0, nextCar = 0;
  int      stage = 0, passed = 0, bonus = 0;
  bool     dry = false;                                      // время вышло, катимся
  uint32_t startAt = 0, boostUntil = 0, hurtUntil = 0, sayUntil = 0;
  int      lastTick = 0;
  char     say[24];
  // дорога этого кадра: по строке экрана — сдвиг середины в метрах и в пикселях
  float    off[MAX_ROWS + 1], mid[MAX_ROWS + 1];
  int      hy = HORIZON;

  Place place() const { return (Place)(stage % PLACES); }

  // ---------------- трасса ----------------
  Bend newBend(float after) const {
    float sharp = min(0.0145f, 0.0095f + stage * 0.0009f);   // без нитро любой поворот можно удержать
    float k = sharp * random(45, 101) / 100.0f * (random(2) ? 1 : -1);
    return { after + random(20, 130), (float)random(80, 190), k };
  }
  float curve(float d) const {
    for (auto& b : bend) {
      float t = (d - b.from) / b.len;
      if (t <= 0 || t >= 1) continue;
      return b.k * (t < 0.25f ? t * 4 : t > 0.75f ? (1 - t) * 4 : 1);
    }
    return 0;
  }
  // Куда уходит дорога на каждой строке экрана.
  void trace() {
    hy = HORIZON + (int)lroundf((sinf(dist * 0.0105f) + sinf(dist * 0.0043f + 1)) * 2.2f);
    float angle = 0, side = 0, z = 0;
    off[0] = mid[0] = 0;
    for (int r = MAX_ROWS; r >= 1; r--) {
      float far = CAM / r, dz = far - z;
      angle += curve(dist + far) * dz;
      side += angle * dz;
      z = far;
      off[r] = side;
      mid[r] = 64 + (side - x) * FOCUS / far;
    }
  }
  // Точка дороги (z впереди, side от середины) -> строка и столбец экрана.
  bool project(float z, float side, float& sx, float& sy, float& scale) const {
    float r = CAM / z;
    if (r < 1 || r > MAX_ROWS - 1) return false;
    int i = (int)r;
    scale = FOCUS / z;
    sx = mid[i] + (mid[i + 1] - mid[i]) * (r - i) + side * scale;
    sy = hy + r;
    return true;
  }

  // ---------------- езда ----------------
  void tell(const char* text, uint32_t now, uint32_t ms) { snprintf(say, sizeof say, "%s", text); sayUntil = now + ms; }

  void drive(const Inputs& in, Ctx& c) {
    const bool both = in.p1.held && in.p2.held;
    if (both && charge >= 1 && !dry && c.now >= boostUntil) {
      charge = 0;
      boostUntil = c.now + BOOST_MS;
      c.out.slide(400, 2200, 260);
      c.out.buzz(120);
      tell("НИТРО!", c.now, 700);
    }
    const bool boost = c.now < boostUntil;
    const float top = V_TOP + min(stage, 8) * V_STAGE;
    const bool grass = fabsf(x) > ROAD - 0.6f;

    float want = dry ? 0 : boost ? top * V_BOOST : top;
    float pull = dry ? 0.55f : boost ? 2.2f : 0.50f;
    if (grass && want > V_GRASS) { want = V_GRASS; pull = 2.4f; }
    v += (want - v) * min(1.0f, pull * c.dt);

    float steer = both ? 0 : (in.p1.held ? 1.0f : 0.0f) - (in.p2.held ? 1.0f : 0.0f);
    slide += (steer * STEER * min(1.0f, v / 22) - slide) * min(1.0f, 9 * c.dt);
    float k = curve(dist + CAR_Z);
    x += (slide - k * v * v * DRIFT) * c.dt;
    x = constrain(x, -ROAD - 1.8f, ROAD + 1.8f);
    turned += k * v * c.dt;
    dist += v * c.dt;
    if (grass && v > 5 && c.now % 110 < 18) { c.out.tone((uint16_t)random(60, 110), 16); c.out.buzz(14); }
    c.out.musicTempo(0.75f + v / top * 0.35f);

    if (bend[0].from + bend[0].len < dist - 5) {
      for (int i = 1; i < BENDS; i++) bend[i - 1] = bend[i];
      bend[BENDS - 1] = newBend(bend[BENDS - 2].from + bend[BENDS - 2].len);
    }
    moveTraffic(c);

    if (dist + CAR_Z >= gateAt) {                            // ворота: новый край и ещё время
      stage++;
      gateAt += STAGE_M;
      dry = false;
      int more = max(14, 24 - stage);                        // этап едут секунд двадцать: запас тает
      left += more;
      char text[24];
      snprintf(text, sizeof text, "+%d СЕКУНД", more);
      tell(text, c.now, 1600);
      c.out.sfx(Sfx::Win);
      c.fx.flash(rgb(0, 160, 60), 350);
    }
    if (!dry) left -= c.dt;
    if (left <= 0 && !dry) { left = 0; dry = true; c.out.musicStop(); c.out.slide(500, 80, 600); tell("БАК ПУСТ!", c.now, 1500); }
    int tick = (int)ceilf(left);
    if (!dry && left < 6 && tick != lastTick) { c.out.tone(1200, 40); }
    lastTick = tick;
    run.score = (int)dist + bonus;
    if (dry && v < 2.5f) run.finish(c);
  }

  void moveTraffic(Ctx& c) {
    if (dist + CAM - 4 > nextCar) {
      for (auto& t : traffic) {
        if (t.on) continue;
        int lane = (int)random(-1, 2);
        t = { dist + CAM - 4, lane * LANE, (float)random(19, 28), lane * LANE, (uint8_t)(random(100) < 28), true };
        if (stage > 0 && random(100) < min(45, stage * 12)) t.to = (lane ? 0 : random(2) ? 1 : -1) * LANE;     // перестроится
        break;
      }
      float dense = max(0.45f, 1.5f - stage * 0.15f);        // первые этапы почти пустые
      nextCar = dist + CAM - 4 + random(85, 165) * dense;
    }
    for (auto& t : traffic) {
      if (!t.on) continue;
      t.d += t.v * c.dt;
      float z = t.d - dist;
      if (z < 60 && t.to != t.x) t.x += constrain(t.to - t.x, -2.2f * c.dt, 2.2f * c.dt);
      float ahead = z - CAR_Z, side = fabsf(t.x - x);
      if (fabsf(ahead) < 2.6f && side < TOUCH && c.now >= hurtUntil) {
        v = min(v, t.v * 0.35f);
        t.v += 14;                                           // получил в бампер и уехал
        hurtUntil = c.now + HURT_MS;
        boostUntil = 0;
        c.out.sfx(Sfx::Error);
        c.out.buzz(220);
        c.fx.flash(rgb(200, 30, 0), 300);
        tell("БАМС!", c.now, 700);
      } else if (ahead < -2.6f) {
        t.on = false;
        if (c.now < hurtUntil || v < t.v) continue;
        passed++;
        bonus += 50;
        charge = min(1.0f, charge + 0.12f);
        if (side < CLOSE) {
          bonus += 100;
          charge = min(1.0f, charge + 0.38f);
          c.out.sfx(Sfx::Bounce);
          c.out.buzz(25);
          tell("ВПРИТИРКУ!", c.now, 650);
        } else {
          c.out.tone(700, 18);
        }
      }
    }
  }

  // ---------------- лента ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    const bool boost = c.now < boostUntil;
    // матрица — дорога сверху: внизу мы, вверху метров девяносто вперёд
    static const float FAR[4] = { 90, 45, 22, 8 };
    float lane[4];
    for (int gy = 0; gy < 4; gy++) {
      int r = min(MAX_ROWS, (int)(CAM / FAR[gy]));
      lane[gy] = 1.5f + constrain(off[r] * 0.11f, -1.6f, 1.6f);
      for (int gx = 0; gx < 4; gx++) {
        bool on = fabsf(gx - lane[gy]) < 1.4f;
        bool dash = ((int)((dist + FAR[gy]) / 9) & 1) != 0;
        L.setXY(MATRIX_COL0 + gx, gy, on ? (dash ? rgb(62, 62, 80) : rgb(22, 22, 30)) : rgb(0, 24, 4));
      }
    }
    for (auto& t : traffic) {
      float z = t.d - dist;
      if (!t.on || z < 3 || z > 100) continue;
      int gy = z < 14 ? 3 : z < 32 ? 2 : z < 64 ? 1 : 0;
      L.addAAXY(MATRIX_COL0 + constrain(lane[gy] + t.x / LANE, 0.0f, 3.0f), gy, rgb(220, 24, 0));
    }
    bool blink = c.now < hurtUntil && ((c.now / 70) & 1);
    L.addAAXY(MATRIX_COL0 + constrain(lane[3] + x / LANE, 0.0f, 3.0f), 3, blink ? rgb(255, 0, 0) : rgb(0, 200, 255));

    // рукава — штурман: самый крутой поворот впереди
    float k = 0;
    for (float z = 12; z < 95; z += 16) {
      float here = curve(dist + z);
      if (fabsf(here) > fabsf(k)) k = here;
    }
    float hard = min(1.0f, fabsf(k) / 0.015f);
    int lit = fabsf(k) < 0.0015f ? 0 : 2 + (int)(hard * 6.5f);
    for (int p = 0; p < 2; p++) {
      const Path& arm = p == 0 ? ARM_P1 : ARM_P2;
      bool turn = lit && (p == 0) == (k > 0);
      for (int i = 0; i < arm.len; i++) {
        Color cc = colScale(p == 0 ? COL_P1 : COL_P2, 7);
        if (boost)                       cc = colScale(rgb(120, 220, 255), sin8((uint8_t)(c.now / 2 + i * 34)));
        else if (turn && i >= 8 - lit)   cc = colScale(colLerp(rgb(255, 190, 0), rgb(255, 20, 0), (uint8_t)(hard * 255)),
                                                       sin8((uint8_t)(c.now * 2 / 3 + i * 36)));
        else if (charge >= 1 && i < 2)   cc = colScale(rgb(0, 200, 255), (uint8_t)(50 + sin8((uint8_t)(c.now / 5)) / 3));
        L.set(arm, i, cc);
      }
      if ((left < 6 && !dry && left - floorf(left) > 0.75f) || (dry && ((c.now / 160) & 1))) L.fill(arm, rgb(190, 0, 0));
    }
    if (c.now < startAt) L.fill(CORE, colScale(rgb(255, 255, 255), (uint8_t)((startAt - c.now) % 500 / 3)));
  }

  // ---------------- экран ----------------
  static uint32_t chaos(int n) { uint32_t h = (uint32_t)n * 2654435761u; return h ^ (h >> 15); }

  void sky(Adafruit_SSD1306& g, uint8_t* buf, uint32_t now) const {
    const Place where = place();
    const int shift = (int)(turned * 46);                    // даль поворачивается вместе с дорогой
    if (where == CITY) {
      for (int i = 0; i < 14; i++) if (((now / 400 + i) % 7) != 0) g.drawPixel((i * 37 + 5) % 128, 17 + (i * 23) % 9, SSD1306_WHITE);
    } else {
      int sun = ((96 - shift / 3) % 160 + 160) % 160 - 16;
      int sink = where == COAST ? hy - 2 : 22;
      g.fillCircle(sun, sink, 5, SSD1306_WHITE);
      if (where == COAST) for (int y = sink - 3; y < hy; y += 2) g.drawFastHLine(sun - 6, y, 13, SSD1306_BLACK);
    }
    for (int sx = 0; sx < OLED_WIDTH; sx++) {
      int wx = sx + shift + 4096, cell, h = 0;
      switch (where) {
        case DESERT:                                         // столовые горы
          cell = (int)(chaos(wx / 22) % 7);
          h = cell > 2 ? cell + 2 - max(0, 3 - min(wx % 22, 21 - wx % 22)) : 1;
          if (h > 1) Gfx::vspan(buf, sx, hy - h, hy, 5);
          Gfx::pixel(buf, sx, hy - h);
          break;
        case FOREST: {                                       // снежные вершины
          int a = wx % 34, b = (wx + 13) % 21;
          h = max((17 - abs(a - 17)) * 11 / 17, (10 - abs(b - 10)) * 6 / 10);
          Gfx::vspan(buf, sx, hy - h + 4, hy, 4);
          Gfx::pixel(buf, sx, hy - h);
          break;
        }
        case CITY: {                                         // башни с окнами
          uint32_t tower = chaos(wx / 9);
          h = 3 + (int)(tower % 9);
          if (wx % 9 == 0 || wx % 9 == 8) g.drawFastVLine(sx, hy - h, h, SSD1306_WHITE);
          else {
            Gfx::pixel(buf, sx, hy - h);
            if (wx % 9 % 2 == 0) for (int y = hy - h + 2; y < hy - 1; y += 2) if (chaos((wx << 5) + y - hy) & 1) Gfx::pixel(buf, sx, y);
          }
          break;
        }
        default:                                             // море и облака
          if (chaos(wx / 13) % 3 == 0) Gfx::pixel(buf, sx, 19 + (int)(chaos(wx / 13) >> 8) % 5);
          break;
      }
    }
    g.drawFastHLine(0, hy, OLED_WIDTH, SSD1306_WHITE);
  }

  void ground(uint8_t* buf, Adafruit_SSD1306& g, uint32_t now) const {
    const Place where = place();
    for (int r = 1; r <= MAX_ROWS && hy + r < OLED_HEIGHT; r++) {
      int y = hy + r;
      float z = CAM / r, half = ROAD * FOCUS / z;
      bool band = ((int)((dist + z) / 5) & 1) != 0;
      int xl = (int)lroundf(mid[r] - half), xr = (int)lroundf(mid[r] + half), curb = 1 + r / 9;
      int level = r < 3 ? 2 : band ? (where == FOREST ? 5 : 3) : (where == CITY ? 0 : 1);
      Gfx::hspan(buf, y, xr + curb, OLED_WIDTH - 1, level);
      if (where == COAST) {                                  // слева вода: блики бегут сами
        if (r & 1) for (int sx = (int)((now / 90 + r * 29) % 23) - 23; sx < xl - curb; sx += 23) Gfx::hspan(buf, y, sx, min(xl - curb, sx + 3 + r / 4), 16);
      } else Gfx::hspan(buf, y, 0, xl - curb, level);
      Gfx::hspan(buf, y, xl - curb, xl, band || r < 4 ? 16 : 4);                 // бордюр полосами
      Gfx::hspan(buf, y, xr, xr + curb, band || r < 4 ? 16 : 4);
      if (r > 3 && ((int)((dist + z) / 4) & 1)) {            // разметка полос
        int dash = r / 14, third = (int)(half / 3);
        g.drawFastHLine((int)mid[r] - third - dash / 2, y, dash + 1, SSD1306_WHITE);
        g.drawFastHLine((int)mid[r] + third - dash / 2, y, dash + 1, SSD1306_WHITE);
      }
    }
  }

  // Что растёт у дороги: s — пикселей в метре.
  void scenery(Adafruit_SSD1306& g, int sx, int sy, float s, uint32_t seed, int side) const {
    int w = max(1, (int)(s * 0.9f));
    switch (place()) {
      case DESERT: {                                         // кактус
        int h = (int)(s * (4 + seed % 3));
        g.fillRect(sx - w / 2, sy - h, w, h, SSD1306_WHITE);
        if (h < 7) break;
        int a = max(2, (int)(s * 1.3f)), t = max(1, w * 2 / 3);
        g.fillRect(sx - w / 2 - a, sy - h * 6 / 10, a, t, SSD1306_WHITE);
        g.fillRect(sx - w / 2 - a, sy - h * 8 / 10, t, h * 2 / 10 + 1, SSD1306_WHITE);
        g.fillRect(sx + w - w / 2, sy - h * 4 / 10, a, t, SSD1306_WHITE);
        g.fillRect(sx + w - w / 2 + a - t, sy - h * 7 / 10, t, h * 3 / 10 + 1, SSD1306_WHITE);
        break;
      }
      case FOREST: {                                         // ёлка в три яруса
        int h = (int)(s * (6 + seed % 3)), half = max(1, (int)(s * 2.0f));
        g.fillRect(sx - w / 2, sy - h / 5, w, h / 5 + 1, SSD1306_WHITE);
        if (h < 9) { g.fillTriangle(sx, sy - h, sx - half, sy - h / 6, sx + half, sy - h / 6, SSD1306_WHITE); break; }
        for (int k = 0; k < 3; k++) {
          int base = sy - h / 6 - k * h / 4, wide = half * (4 - k) / 4;
          g.fillTriangle(sx, base - h * 4 / 10, sx - wide, base, sx + wide, base, SSD1306_WHITE);
          g.drawFastHLine(sx - wide, base + 1, wide * 2 + 1, SSD1306_BLACK);
        }
        break;
      }
      case CITY: {                                           // фонарь над дорогой
        int h = (int)(s * 7), arm = (int)(s * 2.2f) * -side;
        g.fillRect(sx, sy - h, max(1, w / 2), h, SSD1306_WHITE);
        g.drawLine(sx, sy - h, sx + arm, sy - h, SSD1306_WHITE);
        g.fillCircle(sx + arm, sy - h + 1, (int)(s * 0.5f), SSD1306_WHITE);
        break;
      }
      default: {                                             // пальма
        int h = (int)(s * (6 + seed % 2)), lean = (int)(s * 1.2f) * -side, leaf = (int)(s * 2.4f);
        for (int t = 0; t < max(1, w * 2 / 3); t++) g.drawLine(sx + t, sy, sx + lean + t, sy - h, SSD1306_WHITE);
        int tx = sx + lean, ty = sy - h;
        for (int d = -1; d <= 1; d += 2) {
          g.drawLine(tx, ty, tx + d * leaf, ty + leaf / 2, SSD1306_WHITE);
          g.drawLine(tx, ty, tx + d * leaf, ty - leaf / 4, SSD1306_WHITE);
          g.drawLine(tx, ty - 1, tx + d * leaf * 2 / 3, ty - leaf / 2, SSD1306_WHITE);
        }
        break;
      }
    }
  }

  // Машина сзади: s — пикселей в метре, kind 1 — фургон.
  static void rear(Adafruit_SSD1306& g, int sx, int sy, float s, int kind, bool blinkLeft, bool blinkRight) {
    int w = max(2, (int)(s * 3.2f)), h = max(2, (int)(s * (kind ? 3.6f : 2.1f)));
    int l = sx - w / 2, t = sy - h;
    g.fillRect(l - 1, t - 1, w + 2, h + 2, SSD1306_BLACK);
    if (w < 7) { g.fillRect(l, t, w, h, SSD1306_WHITE); return; }
    int wheel = max(1, h / 6);
    if (kind) {                                              // двери кузова
      g.fillRect(l, t, w, h - wheel, SSD1306_WHITE);
      g.drawFastVLine(sx, t + 1, h - wheel * 2 - 1, SSD1306_BLACK);
      g.drawRect(l + 1, t + 1, w - 2, h - wheel * 2 - 1, SSD1306_BLACK);
    } else {
      int roof = h * 4 / 10;
      g.fillRect(l + w / 6, t, w - w / 3, roof + 1, SSD1306_WHITE);
      g.fillRect(l + w / 6 + 1, t + 1, w - w / 3 - 2, roof - 1, SSD1306_BLACK);
      g.fillRect(l, t + roof, w, h - roof - wheel, SSD1306_WHITE);
      if (h > 9) g.fillRect(sx - w / 6, t + roof + 2, w / 3, max(1, h / 8), SSD1306_BLACK);
    }
    int lamp = max(1, w / 7);
    if (w > 9) {
      if (!blinkLeft)  g.fillRect(l + 1, sy - wheel * 2 - lamp, lamp, lamp, SSD1306_BLACK);
      if (!blinkRight) g.fillRect(l + w - 1 - lamp, sy - wheel * 2 - lamp, lamp, lamp, SSD1306_BLACK);
    }
    g.fillRect(l + 1, sy - wheel, w / 4, wheel, SSD1306_WHITE);
    g.fillRect(l + w - 1 - w / 4, sy - wheel, w / 4, wheel, SSD1306_WHITE);
  }

  void gate(Adafruit_SSD1306& g, uint8_t* buf) const {
    float lx, rx, sy, s;
    float z = gateAt - dist;
    if (!project(z, -ROAD - 1, lx, sy, s) || !project(z, ROAD + 1, rx, sy, s)) return;
    int h = (int)(s * 7), post = max(1, (int)(s * 0.5f)), band = max(2, (int)(s * 1.8f));
    g.fillRect((int)lx - post, (int)sy - h, post, h, SSD1306_WHITE);
    g.fillRect((int)rx, (int)sy - h, post, h, SSD1306_WHITE);
    int cell = max(1, band / 3);
    for (int sx = max(0, (int)lx); sx < min(OLED_WIDTH, (int)rx); sx++)
      for (int k = 0; k < band; k++) {
        int py = (int)sy - h + k;
        if (py < Gfx::TOP) continue;
        if (((sx - (int)lx) / cell + k / cell) & 1) Gfx::pixel(buf, sx, py);
        else g.drawPixel(sx, py, SSD1306_BLACK);
      }
  }

  void hero(Adafruit_SSD1306& g, uint32_t now) const {
    if (now < hurtUntil && ((now / 70) & 1)) return;
    int lean = slide < -3 ? -1 : slide > 3 ? 1 : 0;
    int shake = fabsf(x) > ROAD - 0.6f && v > 5 ? (int)random(-1, 2) : 0;
    int cx = 64 + lean * 2, by = 62 + shake;
    g.fillRect(cx - 13, by - 13, 27, 14, SSD1306_BLACK);
    g.fillRect(cx - 12, by - 3, 6, 4, SSD1306_WHITE);        // колёса
    g.fillRect(cx + 7, by - 3, 6, 4, SSD1306_WHITE);
    g.fillRect(cx - 12, by - 8, 25, 5, SSD1306_WHITE);       // кузов
    int top = cx + lean * 2;                                 // крыша кренится
    Gfx::quad(g, top - 6, by - 13, top + 6, by - 13, cx + 9, by - 8, cx - 9, by - 8, SSD1306_WHITE);
    Gfx::quad(g, top - 4, by - 12, top + 4, by - 12, cx + 6, by - 9, cx - 6, by - 9, SSD1306_BLACK);
    g.drawFastHLine(cx - 14, by - 14 + 5, 3, SSD1306_WHITE); // антикрыло
    g.drawFastHLine(cx + 12, by - 14 + 5, 3, SSD1306_WHITE);
    g.fillRect(cx - 10, by - 7, 4, 2, SSD1306_BLACK);        // фонари и номер
    g.fillRect(cx + 7, by - 7, 4, 2, SSD1306_BLACK);
    g.fillRect(cx - 3, by - 6, 7, 2, SSD1306_BLACK);
    if (now < boostUntil)
      for (int d = -1; d <= 1; d += 2) {
        int fx = cx + d * 4, len = 2 + (int)((now / 30 + d) % 3);
        g.fillTriangle(fx - 2, by - 2, fx + 2, by - 2, fx, by - 2 + len, SSD1306_WHITE);
      }
  }

  void hud(Ctx& c) const {
    Adafruit_SSD1306& g = c.dpy.gfx();
    char s[24];
    int kmh = (int)(v * 3.6f);
    snprintf(s, sizeof s, "%d КМ/Ч", kmh);
    c.dpy.text(0, 0, s, 1);
    if (charge >= 1) {
      if ((c.now / 250) & 1) c.dpy.text(0, 8, "НИТРО", 1);
    } else {
      g.drawRect(0, 9, 34, 5, SSD1306_WHITE);
      g.fillRect(1, 10, (int)(32 * charge), 3, SSD1306_WHITE);
    }
    snprintf(s, sizeof s, "%d", (int)ceilf(left));
    if (left > 6 || dry || ((c.now / 120) & 1)) c.dpy.textCenteredIn(48, 80, 0, s, 2);
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 0, s, 1);
    snprintf(s, sizeof s, "ЭТАП %d", stage + 1);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 8, s, 1);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    uint8_t* buf = g.getBuffer();
    c.dpy.clear();
    sky(g, buf, c.now);
    ground(buf, g, c.now);

    // придорожье и машины — от дальних к ближним
    const float EVERY = 15.0f;
    const bool blink = (c.now / 160) & 1;
    bool drawn[MAX_CARS] = {};
    bool gateDrawn = false;
    for (int i = (int)((dist + CAM) / EVERY); i * EVERY > dist - EVERY; i--) {
      float z = i * EVERY - dist, sx, sy, s;
      for (;;) {                                             // машины, что дальше этого дерева
        int far = -1;
        for (int k = 0; k < MAX_CARS; k++)
          if (traffic[k].on && !drawn[k] && traffic[k].d - dist > z && (far < 0 || traffic[k].d > traffic[far].d)) far = k;
        if (far < 0) break;
        drawn[far] = true;
        const Traffic& t = traffic[far];
        if (!project(t.d - dist, t.x, sx, sy, s)) continue;
        rear(g, (int)lroundf(sx), (int)sy, s, t.kind, t.to < t.x && blink, t.to > t.x && blink);
      }
      if (!gateDrawn && gateAt - dist > z) { gateDrawn = true; gate(g, buf); }
      uint32_t seed = chaos(i);
      int side = place() == COAST ? 1 : (seed & 1) ? 1 : -1;                     // у моря слева вода
      if (z > 3 && project(z, side * (ROAD + 2.4f + (seed >> 3) % 3), sx, sy, s)) scenery(g, (int)lroundf(sx), (int)sy, s, seed >> 5, side);
    }
    hero(g, c.now);

    for (int yy = 0; yy < 2; yy++) memset(buf + yy * OLED_WIDTH, 0, OLED_WIDTH);   // жёлтая полоса — только табло
    if (c.now >= startAt) hud(c);
    const char* text = c.now < sayUntil ? say : "";
    if (c.now < startAt) text = PLACE_NAME[0];
    else if (!text[0] && stage && dist - (gateAt - STAGE_M) < 110) text = PLACE_NAME[place()];
    if (text[0]) {
      int w = Display::textWidth(text, 1) + 6;
      g.fillRect(64 - w / 2, 17, w, 10, SSD1306_BLACK);
      c.dpy.textCentered(18, text, 1);
    }
    if (c.now < startAt) drawCountdown(c, startAt - c.now);
    c.dpy.flush();
  }
};

RallyGame s_game;
}  // namespace

Game* gameRally() { return &s_game; }
