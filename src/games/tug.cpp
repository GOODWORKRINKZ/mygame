#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  КАНАТ — перетягивание всей лентой (2 игрока)
// ============================================================
//  Два цвета делят между собой всю консоль. Каждое нажатие сдвигает
//  границу к сопернику, частые нажатия растят комбо. В матрице граница
//  идёт столбцами по четыре светодиода, поэтому видно каждый толчок.
//  Дожал границу до кнопки соперника — раунд твой. Каждые несколько
//  секунд вспыхивает "РЫВОК": нажатия в нём считаются втройне. Чем
//  дольше раунд, тем длиннее каждый шаг, так что ничьей не бывает.

namespace {

const float FIELD = 20.0f;                 // столбцов от кнопки до кнопки
const float STEP = 0.26f;                  // столбцов за нажатие
const uint32_t COMBO_MS = 280;
const int   COMBO_MAX = 6;
const uint32_t BOOST_LEN = 900;
const float TIRE_FROM = 5.0f, TIRE_RATE = 0.18f;      // с 5-й секунды шаг растёт на 18% в секунду

const Note T_TUG[] = {
  {262, 130}, {262, 130}, {196, 130}, {262, 130}, {311, 130}, {262, 130}, {196, 130}, {196, 130},
  {349, 130}, {349, 130}, {262, 130}, {349, 130}, {311, 130}, {294, 130}, {262, 260},
};
const MusicTrack MUSIC = makeTrack(T_TUG);

class TugGame : public Game {
public:
  const char* name() const override { return "КАНАТ"; }
  const char* id() const override { return "tug"; }
  const uint16_t* icon() const override { return ICON_TUG; }
  const char* hint() const override { return "ЖМИ КАК МОЖНО ЧАЩЕ"; }
  Color theme() const override { return rgb(255, 120, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  RuleText rules() const override {
    static const char* L[] = {
      "ЖМИ ЧАЩЕ СОПЕРНИКА",
      "ЧАСТО И РОВНО = КОМБО",
      "РЫВОК! - СИЛА X3",
      "ДОЖМИ ДО ЕГО КНОПКИ",
      "МАТЧ ДО 3 ПОБЕД",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override { m.reset(); newRound(gameMillis()); }

  void update(const Inputs& in, Ctx& c) override {
    if (!m.playing()) {
      if (m.tick(c.now)) newRound(c.now);
      else {
        drawCelebration(c, m.winner, m.over());
        oled(c);
        return;
      }
    }
    if (c.now < startAt) { render(c); oled(c); return; }

    if (!boostUntil && c.now >= boostAt) {
      boostUntil = c.now + BOOST_LEN;
      c.out.melody(BOOST, 3);
      c.out.buzz(60);
    }
    if (boostUntil && c.now >= boostUntil) { boostUntil = 0; boostAt = c.now + (uint32_t)random(2600, 5200); }

    const BtnState* btn[2] = { &in.p1, &in.p2 };
    for (int p = 0; p < 2; p++) {
      heat[p] *= 1.0f - 2.6f * c.dt;
      if (!btn[p]->pressed) continue;
      combo[p] = c.now - last[p] <= COMBO_MS ? (combo[p] < COMBO_MAX ? combo[p] + 1 : COMBO_MAX) : 1;
      last[p] = c.now;
      heat[p] = 1.0f;
      float k = 1.0f + (combo[p] - 1) * 0.18f;
      float sec = (c.now - startAt) / 1000.0f;
      if (sec > TIRE_FROM) k *= 1.0f + (sec - TIRE_FROM) * TIRE_RATE;
      if (boostUntil) k *= 3.0f;
      edge += (p == 0 ? -STEP : STEP) * k;       // зелёный справа толкает влево
      c.out.tone((uint16_t)((p == 0 ? 620 : 520) + combo[p] * 120), 16);
      c.fx.spark(0.0f, 26.0f, colLerp(p == 0 ? COL_P1 : COL_P2, rgb(255, 255, 255), 90), 0.25f, p == 0 ? &ARM_P1 : &ARM_P2);
    }
    if (edge < 0.4f)              { edge = 0;     c.out.buzz(150); m.winRound(1, c.now, c); }
    else if (edge > FIELD - 0.4f) { edge = FIELD; c.out.buzz(150); m.winRound(2, c.now, c); }
    render(c);
    oled(c);
  }

  // Консоль жмёт ровно, но сил у неё то больше, то меньше, и в каждом раунде
  // по-разному.
  bool cpu(int p, Ctx& c) override {
    CpuMind& me = mind[p];
    if (me.seen != startAt) { me.seen = startAt; me.planAt = startAt + 200; me.err = (float)random(628) / 100.0f; }
    me.busy(c.now);
    if (c.now < me.planAt || !m.playing()) return me.down;
    float rate = rival.scale(3.6f, 8.6f) * (1.0f + 0.25f * sinf(c.now * 0.0016f + me.err));     // нажатий в секунду
    uint32_t period = (uint32_t)(1000.0f / rate);
    me.press(c.now, period / 2, 0);
    me.planAt = max(me.planAt + period, c.now);
    return true;
  }

private:
  static const Note BOOST[3];
  Match    m;
  float    edge = FIELD / 2;                // граница: слева синее, справа зелёное
  int      combo[2] = {1, 1};
  float    heat[2] = {0, 0};
  uint32_t last[2] = {0, 0}, startAt = 0, boostAt = 0, boostUntil = 0;

  void newRound(uint32_t now) {
    edge = FIELD / 2;
    combo[0] = combo[1] = 1;
    heat[0] = heat[1] = 0;
    startAt = now + 1500;
    boostUntil = 0;
    boostAt = startAt + (uint32_t)random(2500, 4500);
  }

  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    bool boost = boostUntil != 0;
    for (int col = 0; col < LED_GRID_COLS; col++)
      for (int row = 0; row < LED_GRID_ROWS; row++) {
        // в матрице граница ступенчатая: четверть столбца на светодиод
        float at = edge + (col >= 8 && col < 12 ? (row - 1.5f) * 0.25f : 0.0f);
        bool blue = col + 0.5f < at;
        float d = fabsf(col + 0.5f - at);
        float b = 0.20f + 0.80f / (1.0f + d * 0.55f);
        b *= 0.70f + 0.30f * heat[blue ? 1 : 0];
        Color cc = colScale(blue ? COL_P2 : COL_P1, (uint8_t)(b * 255));
        if (d < 0.6f) cc = colLerp(cc, boost ? rgb(255, 180, 0) : rgb(255, 255, 255), 190);
        else if (boost && ((c.now / 70 + col) & 3) == 0) cc = colLerp(cc, rgb(255, 180, 0), 120);
        L.setXY(col, row, cc);
      }
    if (c.now < startAt) {
      uint8_t b = (uint8_t)((startAt - c.now) % 500 / 2);
      L.fill(CORE, colScale(rgb(255, 255, 255), b));
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();
    const char* mid = "ЖМИ!";
    if (m.over())             mid = m.winner == 1 ? "ЗЕЛЕНЫЙ ЧЕМПИОН" : "СИНИЙ ЧЕМПИОН";
    else if (m.winner)        mid = m.winner == 1 ? "ЗЕЛЕНЫЙ!" : "СИНИЙ!";
    else if (c.now < startAt) mid = "ВЗЯЛИ КАНАТ";
    else if (boostUntil)      mid = ((c.now / 90) & 1) ? "РЫВОК! X3" : "";
    if (m.over()) c.dpy.textCentered(4, mid, 1);
    else Gfx::arenaBar(c.dpy, m.score[1], m.score[0], m.target, mid);

    // земля с канавой посередине: туда и летит проигравший
    g.drawFastHLine(0, 61, 56, SSD1306_WHITE);
    g.drawFastHLine(72, 61, 56, SSD1306_WHITE);
    for (int x = 56; x < 72; x++) if (((x + c.now / 200) & 3) < 2) g.drawPixel(x, 63, SSD1306_WHITE);

    float shift = (edge - FIELD / 2) / FIELD * 34.0f;        // куда уехал флажок
    int fx = 64 + (int)shift;
    const int ROPE = 45;
    g.drawLine(19 + (int)shift, ROPE, 109 + (int)shift, ROPE, SSD1306_WHITE);
    g.drawLine(19 + (int)shift, ROPE + 1, 109 + (int)shift, ROPE + 1, SSD1306_WHITE);
    for (int x = 23; x < 107; x += 4) g.drawPixel(x + (int)shift, ROPE, SSD1306_BLACK);
    g.fillTriangle(fx - 4, ROPE + 2, fx + 4, ROPE + 2, fx, ROPE + 9, SSD1306_WHITE);

    for (int p = 0; p < 2; p++) {
      int face = p == 1 ? 1 : -1;
      int pull = (int)(heat[p] * 12), step = (int)(heat[p] * 8);
      Gfx::Pose pose = { (int16_t)(-18 - pull), 86, 80, (int16_t)(38 + step), (int16_t)(6 - step) };
      if (m.winner == p + 1)  pose = { 0, (int16_t)(122 + ((c.now / 140) & 1) * 18), -128, 12, -12 };
      else if (m.winner)      pose = { 80, 100, 80, -70, -88 };                               // лицом в канаву
      Gfx::man(g, (p == 1 ? 16.0f : 111.0f) + shift, 60, face, pose);
      if (combo[p] > 1 && !m.winner && c.now - last[p] < 400) {
        char s[8];
        snprintf(s, sizeof s, "X%d", combo[p]);
        c.dpy.text(p == 1 ? 2 : 114, 18, s, 1);
      }
      if (heat[p] > 0.5f)                                    // пыль из-под ног
        for (int k = 0; k < 3; k++) g.drawPixel((int)((p == 1 ? 8 : 119) + shift) - face * k * 2, 59 - (int)random(4), SSD1306_WHITE);
    }
    c.dpy.flush();
  }
};
const Note TugGame::BOOST[3] = { {1319, 60}, {1760, 60}, {2637, 120} };

TugGame s_game;
}  // namespace

Game* gameTug() { return &s_game; }
