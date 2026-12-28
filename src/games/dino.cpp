#include "games.h"
#include "gfx.h"
#include "sprites.h"
#include <math.h>

// ============================================================
//  ДИНО — бег по пустыне (1 игрок)
// ============================================================
//  На матрице — вид сверху: ты белая точка внизу, по четырём полосам
//  набегают камни и кактусы. На экране — вид из-за спины. СИНЯЯ и
//  ЗЕЛЁНАЯ перебегают на соседнюю полосу, обе вместе — прыжок: только
//  так можно миновать бревно, которое лежит поперёк всей дороги.
//  Яйца дают очки, но лежат там, куда бежать неудобно.
//
//  Каждый новый ряд проверяется: пройти всегда можно.

namespace {

const int   N = MATRIX_SIZE;
const int   LIVES = 3, MAX_OBS = 12;
const float FLOOR_Y = N - 1;
const float SPEED0 = 1.8f, SPEED_UP = 0.027f, SPEED_MAX = 4.3f;      // рядов в секунду
const int   HEAL_AT = 40;                                            // столько очков — и жизнь вернулась
const float GAP_MIN = 1.5f;
const uint32_t JUMP_MS = 620, CHORD_MS = 110;

enum Kind : uint8_t { ROCK, CACTUS, LOG, EGG };

const Note T_DINO[] = {
  {294, 150}, {294, 150}, {349, 150}, {440, 150}, {392, 150}, {349, 150}, {294, 300},
  {262, 150}, {262, 150}, {330, 150}, {392, 150}, {440, 150}, {392, 150}, {294, 300},
};
const MusicTrack MUSIC = makeTrack(T_DINO);
const Note S_STEP[] = { {300, 10} };
const Note S_HIT[]  = { {180, 60}, {0, 20}, {120, 120} };
const Note S_EGG[]  = { {1175, 40}, {1568, 60} };
const SfxOverride BANK_ITEMS[] = { SFX_MEL(Click, S_STEP), SFX_MEL(Error, S_HIT), SFX_MEL(Pickup, S_EGG) };
const SfxBank BANK = makeBank(BANK_ITEMS);

class DinoGame : public Game {
public:
  const char* name() const override { return "ДИНО"; }
  const char* id() const override { return "dino"; }
  const uint16_t* icon() const override { return ICON_DINO; }
  const char* hint() const override { return "ОБЕГАЙ КАМНИ ОБЕ - ПРЫЖОК"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(255, 140, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ = ВЛЕВО",
      "ЗЕЛЕНАЯ = ВПРАВО",
      "ОБЕ = ПРЫЖОК",
      "БРЕВНО - ПРЫГАЙ!",
      "ЯЙЦО = +3 ОЧКА",
      "МАТРИЦА = ВИД СВЕРХУ",
      "40 ОЧКОВ = ЖИЗНЬ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    for (auto& o : obs) o.on = false;
    lane = 1;
    laneX = 1;
    speed = SPEED0;
    spawnIn = 1.3f;
    dist = 0;
    lives = LIVES;
    healed = 0;
    rows = 0;
    lastLane = -1;
    hurtUntil = jumpAt = lastPress = eggAt = 0;
    lastDir = 0;
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ПРОБЕЖАЛ %d М", (int)dist);
      if (run.result(in, c, "ДИНО", line, theme())) { reset(); playMusic(c); }
      return;
    }
    steer(in, c);
    float d = lane - laneX, st = 9.0f * c.dt;
    laneX = fabsf(d) <= st ? (float)lane : laneX + (d > 0 ? st : -st);

    dist += speed * c.dt;
    c.out.musicTempo(speed / SPEED0);
    spawnIn -= speed * c.dt;
    if (spawnIn <= 0) {
      bool log = spawnRow();
      float gap = max(GAP_MIN, 2.1f - rows * 0.012f);
      spawnIn = gap * random(85, 120) / 100.0f + (log ? 0.7f : 0);
    }
    for (auto& o : obs) {
      if (!o.on) continue;
      o.y += speed * c.dt;
      if (!o.judged && o.y >= FLOOR_Y - 0.5f) { o.judged = true; meet(o, c); if (run.over) return; }
      if (o.y > FLOOR_Y + 1.0f) o.on = false;
    }
    render(c);
    oled(c);
  }

private:
  struct Obst { float y; uint8_t col; Kind kind; bool on, judged; };

  SoloRun  run;
  Obst     obs[MAX_OBS];
  int      healed = 0;
  int      lane = 1, lives = LIVES, rows = 0, lastLane = -1, lastDir = 0;
  float    laneX = 1, speed = SPEED0, spawnIn = 1, dist = 0;
  uint32_t hurtUntil = 0, jumpAt = 0, lastPress = 0, eggAt = 0;

  bool flying(uint32_t now) const { return jumpAt && now - jumpAt < JUMP_MS; }
  float height(uint32_t now) const {                         // 0..1
    if (!flying(now)) return 0;
    float t = (float)(now - jumpAt) / JUMP_MS;
    return 4 * t * (1 - t);
  }

  // Первое нажатие двигает сразу; догнала вторая кнопка — шаг отменяется и дино прыгает.
  void steer(const Inputs& in, Ctx& c) {
    if (!in.p1.pressed && !in.p2.pressed) return;
    bool together = in.p1.pressed && in.p2.pressed, other = in.p1.pressed ? in.p2.held : in.p1.held;
    if (together || (other && c.now - lastPress <= CHORD_MS)) {
      if (!together) lane = constrain(lane - lastDir, 0, N - 1);
      lastDir = 0;
      if (!flying(c.now)) { jumpAt = c.now; c.out.slide(400, 900, 90); }
      return;
    }
    int to = constrain(lane + (in.p1.pressed ? 1 : -1), 0, N - 1);
    lastDir = to - lane;
    lane = to;
    lastPress = c.now;
    c.out.sfx(Sfx::Click);
  }

  void meet(const Obst& o, Ctx& c) {
    bool here = o.kind == LOG || o.col == lane;
    if (o.kind == EGG) {
      if (!here) return;
      run.score += 3;
      eggAt = c.now;
      c.out.sfx(Sfx::Pickup);
      c.fx.flash(rgb(90, 80, 40), 120);
      return;
    }
    if (o.kind == LOG && o.col) return;                      // бревно судим один раз
    bool over = flying(c.now) && height(c.now) > 0.25f;
    if (here && !over && c.now >= hurtUntil) {
      lives--;
      hurtUntil = c.now + 1000;
      c.out.sfx(Sfx::Error);
      c.out.buzzPattern(2, 70, 60);
      c.fx.flash(rgb(160, 0, 0), 220);
      if (lives <= 0) run.finish(c);
      return;
    }
    run.score++;
    speed = min(SPEED_MAX, speed + SPEED_UP);
    if (run.score % 10 == 0) c.out.tone(1175, 40);
    if (run.score / HEAL_AT > healed) {
      healed = run.score / HEAL_AT;
      if (lives < LIVES) { lives++; c.out.sfx(Sfx::LevelUp); c.fx.flash(rgb(0, 90, 30), 200); }
    }
  }

  // Полосы, в которых дино может оказаться к новому ряду: между соседними
  // рядами он успевает сдвинуться не больше чем на одну.
  uint8_t reachable() const {
    struct Row { float y; uint8_t mask; };
    Row r[MAX_OBS];
    int n = 0;
    for (auto& o : obs) {
      if (!o.on || o.judged || o.kind == EGG || o.kind == LOG) continue;
      int k = -1;
      for (int i = 0; i < n; i++) if (fabsf(r[i].y - o.y) < 0.4f) k = i;
      if (k < 0) { r[n] = { o.y, 0 }; k = n++; }
      r[k].mask |= (uint8_t)(1 << o.col);
    }
    for (int i = 1; i < n; i++)
      for (int j = i; j > 0 && r[j].y > r[j - 1].y; j--) { Row t = r[j]; r[j] = r[j - 1]; r[j - 1] = t; }
    uint8_t reach = (uint8_t)(1 << lane);
    for (int i = 0; i < n; i++) {
      reach = (uint8_t)((reach | reach << 1 | reach >> 1) & 0x0F & ~r[i].mask);
      if (!reach) return 0x0F;
    }
    return (uint8_t)((reach | reach << 1 | reach >> 1) & 0x0F);
  }

  void put(int col, Kind k) {
    for (auto& o : obs) if (!o.on) { o = { -1.0f, (uint8_t)col, k, true, false }; return; }
  }

  bool spawnRow() {
    rows++;
    if (rows > 5 && random(100) < 13) {                      // бревно через всю дорогу
      for (int x = 0; x < N; x++) put(x, LOG);
      return true;
    }
    uint8_t reach = reachable(), blocked = 0;
    int n = rows > 7 && random(100) < 38 ? 2 : 1;
    for (int t = 0; t < 14; t++) {
      int a = (int)random(N), b = (a + (int)random(1, N)) % N;
      if (a == lastLane && random(2)) a = (a + 1) % N;
      uint8_t m = (uint8_t)(1 << a | (n == 2 ? 1 << b : 0));
      if (reach & ~m) { blocked = m; lastLane = a; break; }
      if (t > 7) n = 1;
    }
    for (int x = 0; x < N; x++) if (blocked >> x & 1) put(x, random(2) ? ROCK : CACTUS);
    if (blocked && random(100) < 22) {                       // яйцо — рядом с препятствием
      int x = (lastLane + (random(2) ? 1 : N - 1)) % N;
      if (!(blocked >> x & 1)) put(x, EGG);
    }
    return false;
  }

  // ---------------- лента ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int y = 0; y < N; y++)
      for (int x = 0; x < N; x++) L.setXY(MATRIX_COL0 + x, y, ((int)(dist * 2) + y * 3 + x * 7) % 11 == 0 ? rgb(26, 18, 4) : rgb(6, 5, 0));
    for (auto& o : obs) {
      if (!o.on) continue;
      static const Color C[] = { rgb(255, 80, 0), rgb(30, 255, 50), rgb(200, 0, 255), rgb(255, 230, 120) };
      L.addAAXY((float)MATRIX_COL0 + o.col, o.y, C[o.kind]);
    }
    Color me = flying(c.now) ? rgb(120, 180, 255) : rgb(255, 255, 255);
    if (c.now < hurtUntil) me = ((c.now / 70) & 1) ? rgb(255, 0, 0) : rgb(70, 0, 0);
    L.setXY(MATRIX_COL0 + lane, N - 1, me);
    float k = (speed - SPEED0) / (SPEED_MAX - SPEED0) * 8;
    for (int i = 0; i < 8; i++) {
      L.set(ARM_P1, i, i < lives ? rgb(170, 20, 20) : rgb(5, 1, 0));
      L.set(ARM_P2, i, i < k ? rgb(150, 90, 0) : rgb(5, 3, 0));
    }
    if (flying(c.now)) for (int i = 3; i < 8; i++) L.set(ARM_P1, i, colScale(rgb(120, 180, 255), (uint8_t)(height(c.now) * 90)));
  }

  // ---------------- экран: вид из-за спины ----------------
  static const int HORIZON = 27, GROUND = 63;
  static int sx(float l, float t) { return (int)(64 + (l - 1.5f) * (5.0f + 25.0f * t) + 0.5f); }
  static int sy(float t) { return (int)(HORIZON + t * t * (GROUND - HORIZON) + 0.5f); }

  static void thing(Adafruit_SSD1306& g, const Obst& o, float t) {
    int x = sx(o.col, t), y = sy(t);
    if (o.kind == LOG) {
      if (o.col) return;                                     // рисуем один раз на весь ряд
      int a = sx(-0.45f, t), b = sx(3.45f, t), h = 1 + (int)(t * 7);
      g.fillRect(a, y - h, b - a, h, SSD1306_WHITE);
      if (h > 3) { g.drawFastHLine(a + 3, y - h / 2, (b - a) / 2, SSD1306_BLACK); g.drawFastHLine(a + (b - a) / 2 + 6, y - h / 2 - 1, (b - a) / 3, SSD1306_BLACK); }
      return;
    }
    if (o.kind == EGG) {
      int r = 1 + (int)(t * 3);
      g.fillCircle(x, y - r, r, SSD1306_WHITE);
      if (r > 2) { g.fillCircle(x, y - r - 1, r - 1, SSD1306_WHITE); g.drawPixel(x - 1, y - r, SSD1306_BLACK); g.drawPixel(x + 1, y - r + 1, SSD1306_BLACK); }
      return;
    }
    bool rock = o.kind == ROCK;
    if (t < 0.3f) { if (rock) g.drawFastHLine(x - 1, y, 3, SSD1306_WHITE); else g.drawFastVLine(x, y - 2, 3, SSD1306_WHITE); }
    else if (t < 0.65f) {
      if (rock) g.drawBitmap(x - 4, y - 4, SPR_ROCK_S, 8, 4, SSD1306_WHITE);
      else      g.drawBitmap(x - 2, y - 8, SPR_CACTUS_S, 4, 8, SSD1306_WHITE);
    } else {
      if (rock) g.drawBitmap(x - 8, y - 8, SPR_ROCK_L, 16, 8, SSD1306_WHITE);
      else      g.drawBitmap(x - 4, y - 16, SPR_CACTUS_L, 8, 16, SSD1306_WHITE);
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    char s[48];
    snprintf(s, sizeof s, "%d", run.score);
    c.dpy.text(0, 0, s, 2);
    for (int i = 0; i < LIVES; i++) Gfx::heart(g, 98 + i * 10, 0, i < lives);
    snprintf(s, sizeof s, "Р%d", run.best);
    c.dpy.text(OLED_WIDTH - Display::textWidth(s, 1), 8, s, 1);

    // небо: солнце стоит, облака плывут, изредка — птеродактиль
    g.drawBitmap(104, 17, SPR_SUN, 8, 8, SSD1306_WHITE);
    int drift = (int)(dist * 2.0f);
    g.drawBitmap(((20 - drift) % 160 + 160) % 160 - 16, 17, SPR_CLOUD, 16, 6, SSD1306_WHITE);
    g.drawBitmap(((90 - drift) % 160 + 160) % 160 - 16, 19, SPR_CLOUD, 16, 6, SSD1306_WHITE);
    int cycle = (int)(dist * 6.0f) % 400;
    if (cycle < 150) g.drawBitmap(128 - cycle, 17, ((c.now / 160) & 1) ? SPR_PTERO_A : SPR_PTERO_B, 16, 8, SSD1306_WHITE);

    for (int x = 0; x < OLED_WIDTH; x += 2) {
      int h = ((x * 5 + drift) % 17) / 6;
      if (h) g.drawFastVLine(x, HORIZON - h, h, SSD1306_WHITE);
    }
    g.drawFastHLine(0, HORIZON, OLED_WIDTH, SSD1306_WHITE);
    g.drawLine(sx(-0.5f, 0), HORIZON, sx(-0.5f, 1), GROUND, SSD1306_WHITE);
    g.drawLine(sx(3.5f, 0), HORIZON, sx(3.5f, 1), GROUND, SSD1306_WHITE);
    for (int l = 1; l < N; l++)
      for (int k = 0; k < 8; k++) {
        float t = fmodf(k / 8.0f + dist * 0.25f, 1.0f);
        g.drawFastVLine(sx(l - 0.5f, t), sy(t), t > 0.5f ? 2 : 1, SSD1306_WHITE);
      }

    // дальние первыми; дино — перед ближним рядом, пока не миновал его
    for (int pass = 0; pass < 2; pass++)
      for (auto& o : obs) {
        if (!o.on) continue;
        float t = max(0.0f, (o.y + 1.0f) / N);
        if (t > 1.1f || (pass == 0) != (t < 0.65f)) continue;
        thing(g, o, min(1.0f, t));
      }
    if (c.now >= hurtUntil || !((c.now / 90) & 1)) {
      int up = (int)(height(c.now) * 15), x = sx(laneX, 1.0f);
      const uint8_t* frame = up > 2 || ((c.now / max(60, 150 - (int)(speed * 12))) & 1) ? SPR_DINO_A : SPR_DINO_B;
      if (up > 2) g.drawFastHLine(x - 5, GROUND, 11, SSD1306_WHITE);                     // тень
      for (int k = -1; k <= 1; k++) g.drawBitmap(x - 8 + k, GROUND - 15 - up - abs(k) + 1, frame, 16, 16, SSD1306_BLACK);
      g.drawBitmap(x - 8, GROUND - 15 - up, frame, 16, 16, SSD1306_WHITE);
      if (eggAt && c.now - eggAt < 500) c.dpy.text(x + 9, GROUND - 24 - (int)(c.now - eggAt) / 60, "+3", 1);
    }
    c.dpy.flush();
  }
};

DinoGame s_game;
}  // namespace

Game* gameDino() { return &s_game; }
