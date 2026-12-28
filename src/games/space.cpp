#include "games.h"
#include "gfx.h"
#include <math.h>

// ============================================================
//  КОСМОС — захватчики с характером (1 игрок)
// ============================================================
//  СИНЯЯ и ЗЕЛЁНАЯ ведут корабль, пушка стреляет сама, обе вместе —
//  бомба. Волны идут по кругу: строй, петля, пикировщики, метеоры, босс.
//  Из подбитых сыплются усиления, через жёлтую полосу летает тарелка.
//
//  Матрица — та же битва, вид с орбиты: по светодиоду на кусок неба.

namespace {

const int   SKY = Gfx::TOP;
const float SHIP_Y = 58.0f;
const int   MAX_FOES = 16, MAX_SHOTS = 14, MAX_BOMBS = 5;
const uint32_t AIM_MS = 650;               // босс сперва замахивается: иначе от веера не уйти

// 11x8, по два кадра
const uint16_t SPR_FOE[3][2][8] = {
  { { 0x2080, 0x1100, 0x3F80, 0x6EC0, 0xFFE0, 0xBFA0, 0xA0A0, 0x1B00 },
    { 0x2080, 0x9120, 0xBFA0, 0xEEE0, 0xFFE0, 0x7FC0, 0x2080, 0x4040 } },
  { { 0x0E00, 0x7FC0, 0xFFE0, 0xE4E0, 0xFFE0, 0x1B00, 0x3580, 0xC060 },
    { 0x0E00, 0x7FC0, 0xFFE0, 0xE4E0, 0xFFE0, 0x3180, 0x6EC0, 0x3180 } },
  { { 0x0400, 0x0E00, 0x1F00, 0x3580, 0x3F80, 0x0A00, 0x1500, 0x2A80 },
    { 0x0400, 0x0E00, 0x1F00, 0x3580, 0x3F80, 0x1100, 0x2080, 0x1100 } },
};
const uint16_t SPR_SHIP[6] = { 0x0400, 0x0E00, 0x0E00, 0x7FC0, 0xFFE0, 0xD160 };   // 11x6

const uint16_t SPR_BOSS[2][16] = {
  { 0x07E0, 0x1FF8, 0x3FFC, 0x7FFE, 0x63C6, 0xC993, 0xDDBB, 0xC183,
    0xFFFF, 0xF00F, 0x6FF6, 0x6AA6, 0x3554, 0x1818, 0x300C, 0x6006 },
  { 0x07E0, 0x1FF8, 0x3FFC, 0x7FFE, 0x63C6, 0xC183, 0xDDBB, 0xC993,
    0xFFFF, 0xE007, 0x6AA6, 0x5FFA, 0x6006, 0xC003, 0x6006, 0x0000 },
};

const Note T_SPACE[] = {
  {110, 170}, {0, 80}, {98, 170}, {0, 80}, {87, 170}, {0, 80}, {82, 170}, {0, 80},
  {110, 170}, {0, 80}, {98, 170}, {0, 80}, {87, 170}, {0, 80}, {104, 170}, {0, 80},
};
const MusicTrack MUSIC = makeTrack(T_SPACE);
const SfxOverride BANK_ITEMS[] = {
  SFX_SLIDE(Shoot, 1900, 900, 45),
  SFX_SLIDE(Hit, 500, 260, 50),
  SFX_SLIDE(Explode, 420, 70, 170),
};
const SfxBank BANK = makeBank(BANK_ITEMS);

enum Mode : uint8_t { FORM, LOOP, DIVE, ROCK, BOSS };

class SpaceGame : public Game {
public:
  const char* name() const override { return "КОСМОС"; }
  const char* id() const override { return "space"; }
  const uint16_t* icon() const override { return ICON_SPACE; }
  const char* hint() const override { return "ДЕРЖИ=ЛЕТИ ОБЕ=БОМБА ОГОНЬ САМ"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(90, 60, 255); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  bool  musicLoops() const override { return true; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ = ВЛЕВО",
      "ЗЕЛЕНАЯ = ВПРАВО",
      "ОБЕ СРАЗУ = БОМБА",
      "ПУШКА СТРЕЛЯЕТ САМА",
      "ЛОВИ УСИЛЕНИЯ:",
      "3-ТРОЙНОЙ Щ-ЩИТ",
      "Б-БОМБА",
      "СБЕЙ ТАРЕЛКУ СВЕРХУ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    x = 64;
    vx = 0;
    lives = 3;
    bombs = 2;
    wave = 0;
    shield = false;
    tripleUntil = safeUntil = fireAt = bombFlash = 0;
    for (auto& f : foes) f.on = false;
    for (auto& s : shots) s.on = false;
    for (auto& p : perks) p.on = false;
    ufoX = -40;
    ufoOn = false;
    ufoAt = gameMillis() + 9000;
    for (int i = 0; i < 18; i++) { starX[i] = (uint8_t)random(128); starY[i] = (float)random(48); }
    startWave(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ВОЛНА %d", wave);
      if (run.result(in, c, "КОСМОС", line, theme())) { reset(); playMusic(c); }
      return;
    }
    pilot(in, c);
    moveFoes(c);
    moveShots(c);
    movePerks(c);
    moveUfo(c);
    if (run.over) return;
    if (c.now >= nextWaveAt && nextWaveAt) { nextWaveAt = 0; startWave(c.now); }
    if (!nextWaveAt && left() == 0) {
      nextWaveAt = c.now + 900;
      run.score += wave * 10;
      c.out.sfx(Sfx::LevelUp);
    }
    render(c);
    oled(c);
  }

private:
  struct Foe {
    float x, y, t, hx;             // hx — место в строю
    int16_t hp;
    uint8_t type;
    Mode mode;
    bool on;
    uint32_t hitUntil;
  };
  struct Shot { float x, y, vx, vy; bool on, foe; };
  struct Perk { float x, y; uint8_t kind; bool on; };        // 0 тройной, 1 щит, 2 бомба
  struct Boom { int16_t x, y; uint32_t at; };

  SoloRun  run;
  Foe      foes[MAX_FOES];
  Shot     shots[MAX_SHOTS];
  Perk     perks[3];
  Boom     booms[6] = {};
  uint8_t  starX[18];
  float    starY[18];
  float    x = 64, vx = 0, formX = 0, formV = 14, formY = 0, ufoX = 0, ufoV = 30;
  int      lives = 3, bombs = 2, wave = 0, total = 1, volley = 0;
  bool     shield = false, bothWas = false, ufoOn = false, aimWas = false;
  uint32_t tripleUntil = 0, safeUntil = 0, fireAt = 0, bombFlash = 0, foeFire = 0, diveAt = 0;
  uint32_t nextWaveAt = 0, waveAt = 0, ufoAt = 0;

  int left() const { int n = 0; for (auto& f : foes) if (f.on) n++; return n; }
  int bossHp() const { return 28 + (wave - 1) / 5 * 22; }
  const Foe* boss() const { for (auto& f : foes) if (f.on && f.mode == BOSS) return &f; return nullptr; }
  bool aiming(uint32_t now) const { return boss() && foeFire - now < AIM_MS; }
  // Веер босса: место на корабль между пулями остаётся всегда.
  int   fan() const { return wave > 5 && (volley & 1) ? 2 : 1; }
  float fanSpeed() const { return min(38.0f, 24.0f + (wave - 1) / 5 * 5.0f); }

  void add(Mode m, uint8_t type, float hx, float y, float t, int hp) {
    for (auto& f : foes) {
      if (f.on) continue;
      f = Foe();
      f.on = true;
      f.mode = m;
      f.type = type;
      f.hx = f.x = hx;
      f.y = y;
      f.t = t;
      f.hp = (int16_t)hp;
      return;
    }
  }

  void startWave(uint32_t now) {
    wave++;
    waveAt = now;
    nextWaveAt = 0;
    formX = 0;
    formY = 0;
    formV = 13.0f + wave * 1.3f;
    foeFire = now + 1800;
    diveAt = now + 2600;
    int lap = (wave - 1) / 5;
    switch ((wave - 1) % 5) {
      case 0:                                               // строй
        for (int r = 0; r < 2; r++) for (int i = 0; i < 7; i++) add(FORM, (uint8_t)(r ? 0 : 1), 19.0f + i * 15, SKY + 6.0f + r * 11, 0, 1 + lap);
        break;
      case 1:                                               // петля
        for (int i = 0; i < 9 + lap * 2; i++) add(LOOP, 2, 64, SKY - 10.0f, -0.36f * i, 1 + lap);
        break;
      case 2:                                               // строй пикировщиков
        for (int i = 0; i < 8 + min(lap, 1) * 4; i++) add(FORM, 2, 15.0f + (i % 8) * 14, SKY + 6.0f + (i / 8) * 11, 0, 1 + lap);
        diveAt = now + 1200;
        break;
      case 3:                                               // метеоры
        for (int i = 0; i < 9 + min(lap, 3) * 2; i++)
          add(ROCK, (uint8_t)random(3), (float)random(8, 120), (float)(SKY - 8 - i * (25 - min(lap, 3) * 3)), 0, 1 + min(lap, 2));
        break;
      default:                                              // босс
        add(BOSS, 0, 64, SKY - 20.0f, 0, bossHp());
        foeFire = now + 2600;
        shield = true;                                       // перед боссом — щит в подарок
        break;
    }
    total = left();
  }

  void pilot(const Inputs& in, Ctx& c) {
    bool r = in.p1.held, l = in.p2.held;
    if (r && l && !bothWas) dropBomb(c);
    bothWas = r && l;
    float want = r == l ? 0.0f : r ? 88.0f : -88.0f;
    vx += (want - vx) * min(1.0f, c.dt * 11.0f);
    x += vx * c.dt;
    if (x < 6) { x = 6; vx = 0; }
    if (x > 121) { x = 121; vx = 0; }
    if (c.now < fireAt || nextWaveAt) return;
    bool triple = c.now < tripleUntil;
    fireAt = c.now + (triple ? 230 : 260);
    shoot(x, SHIP_Y - 4, 0, -95, false);
    if (triple) { shoot(x - 3, SHIP_Y - 3, -22, -92, false); shoot(x + 3, SHIP_Y - 3, 22, -92, false); }
    c.out.sfx(Sfx::Shoot);
  }

  void shoot(float sx, float sy, float svx, float svy, bool foe) {
    for (auto& s : shots) {
      if (s.on) continue;
      s = { sx, sy, svx, svy, true, foe };
      return;
    }
  }

  void dropBomb(Ctx& c) {
    if (bombs <= 0) { c.out.tone(140, 60); return; }
    bombs--;
    bombFlash = c.now + 420;
    c.out.slide(900, 60, 500);
    c.out.buzz(260);
    c.fx.flash(rgb(255, 255, 255), 300);
    for (auto& s : shots) if (s.foe) s.on = false;
    for (auto& f : foes) if (f.on && f.y > SKY - 6) damage(f, 6, c);
  }

  void damage(Foe& f, int d, Ctx& c) {
    f.hp = (int16_t)(f.hp - d);
    f.hitUntil = c.now + 70;
    if (f.hp > 0) { c.out.sfx(Sfx::Hit); return; }
    f.on = false;
    boom(f.x, f.y, c.now);
    static const int PTS[] = { 10, 15, 20, 5, 200 };
    run.score += PTS[f.mode == FORM ? (f.type == 1 ? 1 : 0) : f.mode] + (f.mode == DIVE ? 10 : 0);
    c.out.sfx(Sfx::Explode);
    c.out.buzz(f.mode == BOSS ? 400 : 25);
    if (f.mode == BOSS) {
      for (int i = 0; i < 5; i++) boom(f.x + random(-16, 17), f.y + random(-10, 11), c.now + i * 90);
      c.fx.flash(rgb(255, 120, 0), 500);
      dropPerk(f.x, f.y, 2);
      return;
    }
    if (random(100) < 13) { int r = (int)random(100); dropPerk(f.x, f.y, r < 50 ? 0 : r < 82 ? 1 : 2); }
  }

  void boom(float bx, float by, uint32_t at) {
    int k = 0;
    for (int i = 1; i < 6; i++) if (booms[i].at < booms[k].at) k = i;
    booms[k] = { (int16_t)bx, (int16_t)by, at };
  }

  void dropPerk(float px, float py, uint8_t kind) {
    for (auto& p : perks) if (!p.on) { p = { px, py, kind, true }; return; }
  }

  // ---------------- враги ----------------
  void moveFoes(Ctx& c) {
    int n = left();
    if (n == 0) return;
    float quick = 1.0f + 1.4f * (1.0f - (float)n / total);  // чем меньше их, тем они злее
    c.out.musicTempo(0.8f + quick * 0.45f);

    // строй качается от края до края и сползает
    float lo = 999, hi = -999;
    for (auto& f : foes) if (f.on && f.mode == FORM) { lo = min(lo, f.hx + formX); hi = max(hi, f.hx + formX); }
    if (lo < 900) {
      formX += formV * quick * c.dt;
      if ((hi > 120 && formV > 0) || (lo < 7 && formV < 0)) { formV = -formV; formY += 2.6f; }
    }

    for (auto& f : foes) {
      if (!f.on) continue;
      f.t += c.dt;
      switch (f.mode) {
        case FORM:
          f.x = f.hx + formX;
          break;
        case LOOP: {
          float t = f.t * (0.85f + wave * 0.02f);
          if (t < 0) { f.y = -20; break; }
          f.x = 64 + 54 * sinf(t * 1.45f);
          f.y = SKY + 17 + 12 * sinf(t * 2.3f) + min(8.0f, t * 0.5f);
          break;
        }
        case DIVE:
          f.x += (x > f.x ? 1 : -1) * 17.0f * c.dt + sinf(f.t * 7) * 26.0f * c.dt;
          f.y += (40.0f + wave * 1.5f) * c.dt;
          if (f.y > 68) { f.y = SKY - 6.0f; f.mode = FORM; f.hx = f.x - formX; }
          break;
        case ROCK:
          f.y += (17.0f + (f.type * 5) + wave * 1.2f) * c.dt;
          f.x += sinf(f.t + f.hx) * 6.0f * c.dt;
          if (f.y > 70) f.on = false;
          break;
        case BOSS:
          if (aiming(c.now)) f.t -= c.dt;                    // замахнулся — замер
          f.y += (SKY + 12 - f.y) * min(1.0f, c.dt * 1.4f);
          f.x = 64 + 42 * sinf(f.t * 0.8f);
          break;
      }
    }
    // строй сполз — двигаем домашние места разом
    if (formY > 0) {
      float s = min(formY, 14.0f * c.dt);
      formY -= s;
      for (auto& f : foes) if (f.on && f.mode == FORM) f.y += s;
    }

    // ---- стреляют и срываются в пике ----
    if (c.now >= foeFire) {
      foeFire = c.now + (uint32_t)max(320, 1250 - wave * 45);
      Foe* f = pick();
      if (f && f->mode == BOSS) {
        for (int i = -fan(); i <= fan(); i++) shoot(f->x + i * 8, f->y + 10, i * 19.0f, fanSpeed(), true);
        volley++;
        foeFire = c.now + (uint32_t)max(1100, 1900 - (wave - 1) / 5 * 200);
        c.out.slide(700, 200, 120);
      } else if (f && f->mode != ROCK) {
        shoot(f->x, f->y + 5, 0, 36.0f + wave, true);
      }
    }
    if (aiming(c.now) != aimWas) {
      aimWas = !aimWas;
      if (aimWas) c.out.slide(300, 900, 240);
    }
    if (c.now >= diveAt && (wave - 1) % 5 != 0) {
      diveAt = c.now + (uint32_t)max(700, 2100 - wave * 70);
      Foe* f = pick();
      if (f && f->mode == FORM) { f->mode = DIVE; f->t = 0; c.out.slide(1000, 300, 260); }
    }

    // ---- столкновения и прорыв ----
    for (auto& f : foes) {
      if (!f.on) continue;
      float rx = f.mode == BOSS ? 18 : 9, ry = f.mode == BOSS ? 14 : 7;
      if (fabsf(f.x - x) < rx && fabsf(f.y - SHIP_Y) < ry) {
        if (f.mode != BOSS) { f.on = false; boom(f.x, f.y, c.now); }
        hurt(c);
        if (run.over) return;
      } else if (f.mode == FORM && f.y > SHIP_Y - 6) {
        for (auto& o : foes) if (o.on && o.mode == FORM) o.y -= 22;     // отбили, но ценой жизни
        hurt(c);
        return;
      }
    }
  }

  Foe* pick() {
    int n = left();
    if (!n) return nullptr;
    int k = (int)random(n);
    for (auto& f : foes) if (f.on && k-- == 0) return f.y > SKY - 4 ? &f : nullptr;
    return nullptr;
  }

  void hurt(Ctx& c) {
    if (c.now < safeUntil) return;
    safeUntil = c.now + 2300;
    if (shield) {
      shield = false;
      c.out.slide(1200, 300, 200);
      c.fx.flash(rgb(0, 120, 255), 200);
      return;
    }
    lives--;
    tripleUntil = 0;
    boom(x, SHIP_Y, c.now);
    c.out.sfx(Sfx::Error);
    c.out.buzzPattern(2, 130, 60);
    c.fx.flash(rgb(200, 0, 0), 260);
    if (lives <= 0) run.finish(c);
  }

  // ---------------- снаряды, усиления, тарелка ----------------
  void moveShots(Ctx& c) {
    for (auto& s : shots) {
      if (!s.on) continue;
      s.x += s.vx * c.dt;
      s.y += s.vy * c.dt;
      if (s.y < 1 || s.y > 64 || s.x < 0 || s.x > 128) { s.on = false; continue; }
      if (s.foe) {
        if (fabsf(s.x - x) < 5 && fabsf(s.y - SHIP_Y) < 4) { s.on = false; hurt(c); if (run.over) return; }
        continue;
      }
      if (ufoOn && s.y < 13 && fabsf(s.x - ufoX) < 9) {
        s.on = false;
        ufoOn = false;
        ufoAt = c.now + (uint32_t)random(12000, 20000);
        run.score += 50;
        boom(ufoX, 7, c.now);
        c.out.slide(300, 1800, 350);
        dropPerk(ufoX, SKY + 2.0f, 0);
        continue;
      }
      for (auto& f : foes) {
        if (!f.on || f.y < SKY - 5) continue;
        float rx = f.mode == BOSS ? 17 : 6.5f, ry = f.mode == BOSS ? 13 : 5;
        if (fabsf(s.x - f.x) > rx || fabsf(s.y - f.y) > ry) continue;
        s.on = false;
        damage(f, 1, c);
        break;
      }
    }
  }

  void movePerks(Ctx& c) {
    for (auto& p : perks) {
      if (!p.on) continue;
      p.y += 19.0f * c.dt;
      if (p.y > 68) { p.on = false; continue; }
      if (fabsf(p.x - x) > 9 || fabsf(p.y - SHIP_Y) > 7) continue;
      p.on = false;
      run.score += 5;
      c.out.sfx(Sfx::Pickup);
      if (p.kind == 0) tripleUntil = c.now + 8000;
      if (p.kind == 1) shield = true;
      if (p.kind == 2 && bombs < MAX_BOMBS) bombs++;
    }
  }

  void moveUfo(Ctx& c) {
    if (!ufoOn) {
      if (c.now < ufoAt) return;
      ufoOn = true;
      ufoV = random(2) ? 34.0f : -34.0f;
      ufoX = ufoV > 0 ? -10.0f : 138.0f;
    }
    ufoX += ufoV * c.dt;
    if (ufoX < -12 || ufoX > 140) { ufoOn = false; ufoAt = c.now + (uint32_t)random(12000, 20000); }
  }

  // ---------------- лента ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    L.fillRect(MATRIX_COL0, 0, MATRIX_SIZE, MATRIX_SIZE, rgb(1, 1, 5));
    static const Color KIND[] = { rgb(150, 0, 90), rgb(120, 60, 0), rgb(90, 0, 160) };
    for (auto& f : foes) {
      if (!f.on || f.y < SKY - 6) continue;
      Color cc = f.mode == BOSS ? (aiming(c.now) && ((c.now / 60) & 1) ? rgb(255, 255, 255) : rgb(255, 40, 0)) : f.mode == ROCK ? rgb(60, 40, 20) : KIND[f.type];
      if (f.mode == BOSS) for (int d = -16; d <= 16; d += 16) Gfx::minimap(L, f.x + d, f.y - SKY, 128, Gfx::H, colScale(cc, 130));
      else Gfx::minimap(L, f.x, f.y - SKY, 128, Gfx::H, colScale(cc, 110));
    }
    for (auto& s : shots) if (s.on && s.foe) Gfx::minimap(L, s.x, s.y - SKY, 128, Gfx::H, rgb(60, 0, 0));
    for (auto& p : perks) if (p.on) Gfx::minimap(L, p.x, p.y - SKY, 128, Gfx::H, rgb(0, 90, 50));
    if (c.now >= safeUntil || ((c.now / 70) & 1)) Gfx::minimap(L, x, 47, 128, Gfx::H, shield ? rgb(0, 140, 255) : rgb(200, 200, 220));

    // рукава: зелёный — жизни (по два диода), синий — бомбы
    for (int i = 0; i < 8; i++) {
      L.set(ARM_P1, i, i < lives * 2 + (lives ? 1 : 0) ? rgb(0, 110, 40) : rgb(2, 4, 3));
      L.set(ARM_P2, i, i < bombs ? rgb(200, 90, 0) : rgb(5, 3, 0));
    }
    if (c.now < tripleUntil) {
      uint8_t b = (uint8_t)((tripleUntil - c.now) * 150 / 8000 + 20);
      for (int i = 0; i < 8; i++) L.add(ARM_P1, i, colScale(rgb(120, 0, 255), b));
    }
  }

  // ---------------- экран ----------------
  static void rows(Adafruit_SSD1306& g, const uint16_t* r, int n, int x, int y) {
    for (int j = 0; j < n; j++)
      for (int i = 0; i < 11; i++)
        if (r[j] & (0x8000 >> i)) g.drawPixel(x + i, y + j, SSD1306_WHITE);
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    c.dpy.clear();

    for (int i = 0; i < 18; i++) {
      starY[i] += (4.0f + (i % 3) * 7.0f) * 0.033f;
      if (starY[i] >= 48) { starY[i] -= 48; starX[i] = (uint8_t)random(128); }
      g.drawPixel(starX[i], SKY + (int)starY[i], SSD1306_WHITE);
    }
    int frame = (c.now / 260) & 1;
    for (auto& f : foes) {
      if (!f.on || f.y < SKY - 12) continue;
      if (c.now < f.hitUntil && ((c.now / 35) & 1)) continue;
      int fx = (int)f.x, fy = (int)f.y;
      if (f.mode == BOSS) {
        g.fillRect(fx - 17, fy - 16, 34, 32, SSD1306_BLACK);
        Gfx::sprite16(g, SPR_BOSS[frame], fx - 16, fy - 16, 2);
        if (aiming(c.now)) {                                 // заряд растёт у пасти
          int r = 2 + (int)((AIM_MS - (foeFire - c.now)) * 4 / AIM_MS);
          g.fillCircle(fx, fy + 13, r + 1, SSD1306_BLACK);
          g.fillCircle(fx, fy + 13, r, SSD1306_WHITE);
          if ((c.now / 60) & 1) for (int i = -fan(); i <= fan(); i++) g.drawFastVLine(fx + i * 8 + i * 4, fy + 18, 3, SSD1306_WHITE);
        }
      } else if (f.mode == ROCK) {
        int r = 4 + f.type;
        g.fillCircle(fx, fy, r, SSD1306_BLACK);
        for (int a = 0; a < 7; a++) {
          float t0 = a * 0.8976f + f.t, t1 = (a + 1) * 0.8976f + f.t;
          float r0 = r - (a & 1) * 1.6f, r1 = r - ((a + 1) % 7 & 1) * 1.6f;
          g.drawLine(fx + (int)(cosf(t0) * r0), fy + (int)(sinf(t0) * r0), fx + (int)(cosf(t1) * r1), fy + (int)(sinf(t1) * r1), SSD1306_WHITE);
        }
      } else {
        rows(g, SPR_FOE[f.type][frame], 8, fx - 5, fy - 4);
      }
    }
    for (auto& s : shots) {
      if (!s.on) continue;
      if (s.foe) { g.drawPixel((int)s.x, (int)s.y - 2, SSD1306_WHITE); g.fillRect((int)s.x - 1, (int)s.y - 1, 3, 2, SSD1306_WHITE); }
      else g.drawFastVLine((int)s.x, (int)s.y, 4, SSD1306_WHITE);
    }
    static const char* const PERK[] = { "3", "Щ", "Б" };
    for (auto& p : perks) {
      if (!p.on) continue;
      int px = (int)p.x, py = (int)p.y;
      g.fillRoundRect(px - 5, py - 5, 11, 11, 3, ((c.now / 150) & 1) ? SSD1306_WHITE : SSD1306_BLACK);
      g.drawRoundRect(px - 5, py - 5, 11, 11, 3, SSD1306_WHITE);
      g.setTextColor(((c.now / 150) & 1) ? SSD1306_BLACK : SSD1306_WHITE);
      c.dpy.text(px - 2, py - 3, PERK[p.kind], 1);
      g.setTextColor(SSD1306_WHITE);
    }
    if (c.now >= safeUntil || ((c.now / 70) & 1)) {
      rows(g, SPR_SHIP, 6, (int)x - 5, (int)SHIP_Y - 3);
      if ((c.now / 50) & 1) g.drawFastVLine((int)x, (int)SHIP_Y + 3, 3, SSD1306_WHITE);
      if (shield) g.drawCircle((int)x, (int)SHIP_Y, 8, SSD1306_WHITE);
    }
    for (auto& b : booms) {
      if (!b.at || c.now < b.at || c.now - b.at > 280) continue;
      int r = (int)(c.now - b.at) / 28;
      for (int a = 0; a < 8; a++) {
        float t = a * 0.7854f;
        g.drawPixel(b.x + (int)(cosf(t) * r), b.y + (int)(sinf(t) * r), SSD1306_WHITE);
        g.drawPixel(b.x + (int)(cosf(t + 0.4f) * r * 0.6f), b.y + (int)(sinf(t + 0.4f) * r * 0.6f), SSD1306_WHITE);
      }
    }
    if (c.now < bombFlash) {
      int r = (int)(420 - (bombFlash - c.now)) / 4;
      g.drawCircle((int)x, (int)SHIP_Y, r, SSD1306_WHITE);
      g.drawCircle((int)x, (int)SHIP_Y, r + 3, SSD1306_WHITE);
    }

    // ---- жёлтая полоса ----
    char t[48];
    g.fillRect(0, 0, 128, 15, SSD1306_BLACK);
    snprintf(t, sizeof t, "%d", run.score);
    c.dpy.text(0, 1, t, 2);
    snprintf(t, sizeof t, "ВОЛНА %d", wave);
    if (!ufoOn) c.dpy.text(OLED_WIDTH - Display::textWidth(t, 1), 0, t, 1);
    for (int i = 0; i < lives && !ufoOn; i++) rows(g, SPR_SHIP, 6, 92 + i * 12, 9);
    if (ufoOn) {
      int u = (int)ufoX;
      g.fillRect(u - 11, 0, 23, 14, SSD1306_BLACK);
      g.drawRoundRect(u - 4, 2, 9, 6, 3, SSD1306_WHITE);
      g.fillRoundRect(u - 8, 6, 17, 5, 2, SSD1306_WHITE);
      for (int i = 0; i < 3; i++) if (((c.now / 120) + i) % 3) g.drawPixel(u - 5 + i * 5, 8, SSD1306_BLACK);
    }
    // шкала босса
    for (auto& f : foes)
      if (f.on && f.mode == BOSS) Ui::bar(c.dpy, 34, 62 - 46, 60, 4, f.hp * 100 / bossHp());
    if (c.now - waveAt < 1200) {
      snprintf(t, sizeof t, "ВОЛНА %d", wave);
      c.dpy.textCentered(38, t, 1);
    }
    c.dpy.flush();
  }
};

SpaceGame s_game;
}  // namespace

Game* gameSpace() { return &s_game; }
