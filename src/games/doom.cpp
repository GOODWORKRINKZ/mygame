#include "games.h"
#include "gfx.h"
#include "monsters.h"
#include "raycast.h"
#include <math.h>

// ============================================================
//  ДУМ — волны демонов от первого лица (1 игрок)
// ============================================================
//  Две кнопки: одна — поворот в свою сторону, обе — бежать вперёд.
//  Ружьё стреляет само, как только враг в центре экрана: играть можно
//  и нужно на поворотах, а не на долбёжке. Вплотную дробь бьёт вдвое.
//
//  Кольцо матрицы — радар: верх — то, что впереди, низ — за спиной.
//  Рукава вспыхивают вместе с выстрелом. На жёлтой полосе экрана —
//  лицо героя: смотрит туда, откуда его бьют, и мрачнеет от ран.
//
//  В прежней версии поворот шёл рывками по 45 градусов, все демоны были
//  одинаковыми, а стрельба и ходьба требовали трёх разных жестов.

namespace {

const int MW = 16;
const char* const MAPS[3][MW] = {
  {
    "################", "#..............#", "#..##......##..#", "#..##......##..#",
    "#......##......#", "#......##......#", "#..#........#..#", "#..#........#..#",
    "#..#........#..#", "#..#........#..#", "#......##......#", "#......##......#",
    "#..##......##..#", "#..##......##..#", "#..............#", "################",
  },
  {
    "################", "#......##......#", "#......##......#", "#..#........#..#",
    "#..#........#..#", "#.....#..#.....#", "#....#....#....#", "###..........###",
    "###..........###", "#....#....#....#", "#.....#..#.....#", "#..#........#..#",
    "#..#........#..#", "#......##......#", "#......##......#", "################",
  },
  {
    "################", "#..............#", "#.####....####.#", "#.#..........#.#",
    "#.#..........#.#", "#.#..##..##..#.#", "#....#....#....#", "#..............#",
    "#..............#", "#....#....#....#", "#.#..##..##..#.#", "#.#..........#.#",
    "#.#..........#.#", "#.####....####.#", "#..............#", "################",
  },
};
int s_map = 0;

uint8_t cellAt(int x, int y) {
  if (x < 0 || y < 0 || x >= MW || y >= MW) return 1;
  return MAPS[s_map][y][x] == '#' ? 1 : 0;
}

enum Kind : uint8_t { IMP, PIG, EYE, BOSS };
struct KindInfo {
  const uint16_t* a;
  const uint16_t* b;
  float size, lift, speed;
  int8_t hp;
  uint8_t bite;
  int points;
};
const KindInfo KINDS[] = {
  { SPR_IMP_A,  SPR_IMP_B,  0.80f, 0.00f, 0.95f, 2,  8,  10 },
  { SPR_PIG_A,  SPR_PIG_B,  0.84f, 0.00f, 1.55f, 3, 12,  20 },
  { SPR_EYE_A,  SPR_EYE_B,  0.72f, 0.18f, 0.75f, 2, 10,  25 },
  { SPR_BOSS_A, SPR_BOSS_B, 1.20f, 0.00f, 0.80f, 18, 22, 150 },
};

const uint32_t GUN[20] = {
  0x003C00, 0x005A00, 0x005A00, 0x007E00, 0x00DB00, 0x009900, 0x009900, 0x009900, 0x019980, 0x011880,
  0x011880, 0x03FFC0, 0x03FFC0, 0x020040, 0x03FFC0, 0x07FFE0, 0x06DB60, 0x05B6E0, 0x0EDB70, 0x0DB6F0,
};

const Note T_DOOM[] = {
  {82, 120}, {82, 120}, {165, 120}, {82, 120}, {82, 120}, {147, 120}, {82, 120}, {82, 120},
  {131, 120}, {82, 120}, {82, 120}, {117, 120}, {82, 120}, {82, 120}, {123, 120}, {131, 120},
  {82, 120}, {82, 120}, {165, 120}, {82, 120}, {82, 120}, {147, 120}, {82, 120}, {82, 120},
  {131, 120}, {82, 120}, {82, 120}, {117, 360},
};
const MusicTrack MUSIC = makeTrack(T_DOOM);

const Note S_HURT[] = { {90, 60}, {70, 80} };
const Note S_DIE[]  = { {320, 40}, {180, 60}, {90, 120} };
const Note S_BITE[] = { {200, 50}, {0, 30}, {150, 120} };
const Note S_WAVE[] = { {165, 120}, {196, 120}, {220, 200} };
const SfxOverride BANK_ITEMS[] = {
  SFX_SLIDE(Shoot, 700, 120, 110), SFX_MEL(Hit, S_HURT), SFX_MEL(Explode, S_DIE), SFX_MEL(Error, S_BITE), SFX_MEL(LevelUp, S_WAVE),
};
const SfxBank BANK = makeBank(BANK_ITEMS);

const float WALK = 2.5f;             // клеток в секунду
const uint32_t FIRE_MS = 360, RAGE_FIRE_MS = 150, RAGE_MS = 8000;

class DoomGame : public Game {
public:
  const char* name() const override { return "ДУМ"; }
  const char* id() const override { return "doom2"; }
  const uint16_t* icon() const override { return ICON_DOOM; }
  const char* hint() const override { return "ОДНА=ПОВОРОТ ОБЕ=ВПЕРЕД АВТООГОНЬ"; }
  uint8_t players() const override { return 1; }
  Color theme() const override { return rgb(230, 20, 0); }
  bool  fullCanvas() const override { return true; }
  const MusicTrack* music() const override { return &MUSIC; }
  const SfxBank* sounds() const override { return &BANK; }
  RuleText rules() const override {
    static const char* L[] = {
      "СИНЯЯ = НАЛЕВО",
      "ЗЕЛЕНАЯ = НАПРАВО",
      "ОБЕ = ВПЕРЕД",
      "РУЖЬЕ СТРЕЛЯЕТ САМО",
      "ДЕРЖИ ВРАГА В ЦЕНТРЕ",
      "КОЛЬЦО = РАДАР",
      "ВЕРХ КОЛЬЦА = ВПЕРЕДИ",
      "ЧЕРЕП = ЯРОСТЬ",
    };
    return { L, (uint8_t)(sizeof(L) / sizeof(L[0])) };
  }

  void reset() override {
    run.begin(id());
    s_map = 0;
    v.x = 8.0f;
    v.y = 8.0f;
    v.a = -1.5708f;
    hp = 100;
    wave = kills = combo = 0;
    comboUntil = rageUntil = hurtUntil = muzzleUntil = fireCd = flowAt = 0;
    soloMs = 0;
    walk = dist = 0;
    for (auto& f : foes) f.on = false;
    for (auto& b : balls) b.on = false;
    for (auto& i : items) i.on = false;
    say = "";
    sayUntil = 0;
    Ray::flow(cellAt, MW, MW, 8, 8, path);
    nextWave(gameMillis());
  }

  void update(const Inputs& in, Ctx& c) override {
    if (run.over) {
      char line[48];
      snprintf(line, sizeof line, "ВОЛНА %d  УБИТО %d", wave, kills);
      if (run.result(in, c, "ДУМ", line, theme())) { reset(); playMusic(c); }
      return;
    }
    steer(in, c);
    if (c.now >= flowAt) {
      flowAt = c.now + 220;
      Ray::flow(cellAt, MW, MW, (int)v.x, (int)v.y, path);
    }
    shootIfAimed(c);
    updateWave(c);
    for (auto& f : foes) if (f.on) think(f, c);
    updateBalls(c);
    updateItems(c);
    if (hp <= 0) {
      hp = 0;
      c.out.buzz(300);
      run.finish(c);
      return;
    }
    render(c);
    oled(c);
  }

private:
  struct Foe {
    float x, y;
    Kind kind;
    int8_t hp;
    bool on, dying, awake;
    uint32_t hitUntil, biteAt, shotAt, dieUntil;
  };
  struct Ball { float x, y, vx, vy; bool on; };
  struct Item { float x, y; uint8_t kind; bool on; uint32_t until; };     // 0 аптечка, 1 ярость

  SoloRun  run;
  Ray::View v;
  Foe      foes[9];
  Ball     balls[6];
  Item     items[5];
  uint8_t  path[MW * MW];
  float    z[OLED_WIDTH];
  int      hp = 100, wave = 0, kills = 0, toSpawn = 0, combo = 0, lookSide = 0;
  bool     bossDue = false;
  float    walk = 0, dist = 0, soloMs = 0;
  uint32_t spawnAt = 0, flowAt = 0, fireCd = 0, muzzleUntil = 0, hurtUntil = 0;
  uint32_t rageUntil = 0, comboUntil = 0, sayUntil = 0;
  const char* say = "";
  char     waveText[20];

  bool rage(uint32_t now) const { return now < rageUntil; }

  // ---------------- движение ----------------
  void steer(const Inputs& in, Ctx& c) {
    bool r = in.p1.held, l = in.p2.held;
    if (r != l) {
      // разгон поворота: касание — точная подводка, удержание — разворот
      soloMs += c.dt * 1000.0f;
      float rate = 1.0f + (soloMs < 380 ? soloMs : 380.0f) * 0.0068f;
      if (rate > 3.6f) rate = 3.6f;
      v.a = Ray::wrap(v.a + (r ? rate : -rate) * c.dt);
    } else {
      soloMs = 0;
    }
    float target = (r && l) ? WALK * (rage(c.now) ? 1.3f : 1.0f) : 0.0f;
    walk += (target - walk) * (c.dt * 9.0f > 1.0f ? 1.0f : c.dt * 9.0f);
    if (walk > 0.05f) {
      float ox = v.x, oy = v.y;
      Ray::slide(v.x, v.y, cosf(v.a) * walk * c.dt, sinf(v.a) * walk * c.dt, 0.24f, cellAt);
      dist += fabsf(v.x - ox) + fabsf(v.y - oy);
    }
  }

  // ---------------- стрельба ----------------
  Foe* aimed(float& bestDepth) {
    Foe* best = nullptr;
    bestDepth = 99;
    for (auto& f : foes) {
      if (!f.on || f.dying) continue;
      int sx;
      float depth;
      if (!Ray::project(v, f.x, f.y, sx, depth) || depth > bestDepth) continue;
      float half = Ray::WALL_H * KINDS[f.kind].size / depth * 0.42f + 3.0f;
      if (fabsf((float)(sx - OLED_WIDTH / 2)) > half) continue;
      if (!Ray::sees(v, f.x, f.y, cellAt)) continue;
      best = &f;
      bestDepth = depth;
    }
    return best;
  }

  void shootIfAimed(Ctx& c) {
    if (c.now < fireCd) return;
    float depth;
    Foe* f = aimed(depth);
    if (!f) return;
    fireCd = c.now + (rage(c.now) ? RAGE_FIRE_MS : FIRE_MS);
    muzzleUntil = c.now + 70;
    c.out.sfx(Sfx::Shoot);
    c.out.buzz(22);
    f->hp -= depth < 1.8f ? 2 : 1;
    f->hitUntil = c.now + 110;
    f->awake = true;
    // отдача отбрасывает мелочь
    if (f->kind != BOSS) Ray::slide(f->x, f->y, cosf(v.a) * 0.18f, sinf(v.a) * 0.18f, 0.2f, cellAt);
    if (f->hp > 0) return;
    f->dying = true;
    f->dieUntil = c.now + 320;
    kills++;
    combo = c.now < comboUntil ? combo + 1 : 1;
    comboUntil = c.now + 1800;
    run.score += KINDS[f->kind].points + (combo - 1) * 5;
    c.out.sfx(Sfx::Explode);
    if (combo == 2) announce("ДУБЛЬ!", c.now, 900);
    if (combo == 3) announce("ТРОЙНОЕ!", c.now, 900);
    if (combo >= 4) announce("УРАГАН!", c.now, 900);
    if (f->kind == BOSS) { drop(f->x, f->y, 1, c.now); announce("БАРОН ПОВЕРЖЕН", c.now, 1600); }
    else if (random(100) < (hp < 60 ? 24 : 10)) drop(f->x, f->y, 0, c.now);
    else if (random(100) < 7) drop(f->x, f->y, 1, c.now);
  }

  void announce(const char* t, uint32_t now, uint32_t ms) { say = t; sayUntil = now + ms; }

  // ---------------- волны ----------------
  void nextWave(uint32_t now) {
    wave++;
    toSpawn = 2 + wave * 2;
    if (toSpawn > 20) toSpawn = 20;
    bossDue = wave % 5 == 0;
    spawnAt = now + 1300;
    if (wave > 1) hp = min(100, hp + 12);
    snprintf(waveText, sizeof waveText, "ВОЛНА %d", wave);
    announce(waveText, now, 1500);
  }

  int alive() const {
    int n = 0;
    for (auto& f : foes) if (f.on && !f.dying) n++;
    return n;
  }

  void updateWave(Ctx& c) {
    if (toSpawn == 0) {
      if (alive() > 0) return;
      // новая арена каждые три волны: переставляем игрока в центр
      if (wave % 3 == 0) {
        s_map = (s_map + 1) % 3;
        v.x = v.y = 8.0f;
        for (auto& b : balls) b.on = false;
        for (auto& i : items) i.on = false;
        flowAt = 0;
      }
      run.score += wave * 10;
      c.out.sfx(Sfx::LevelUp);
      c.fx.flash(rgb(0, 140, 60), 250);
      nextWave(c.now);
      return;
    }
    int limit = 3 + wave / 2;
    if (limit > 8) limit = 8;
    if (c.now < spawnAt || alive() >= limit) return;
    spawnAt = c.now + (uint32_t)max(350, 1500 - wave * 90);
    for (int t = 0; t < 60; t++) {
      int x = (int)random(1, MW - 1), y = (int)random(1, MW - 1);
      uint8_t d = path[y * MW + x];
      if (d == Ray::FAR || d < 6) continue;
      if (t < 40 && Ray::sees(v, x + 0.5f, y + 0.5f, cellAt)) continue;
      for (auto& f : foes) {
        if (f.on) continue;
        int r = (int)random(100);
        f = Foe();
        f.on = true;
        f.x = x + 0.5f;
        f.y = y + 0.5f;
        f.kind = bossDue ? BOSS : (wave >= 3 && r < 24) ? EYE : (wave >= 2 && r < 52) ? PIG : IMP;
        f.hp = KINDS[f.kind].hp;
        if (f.kind == BOSS) { f.hp = (int8_t)(f.hp + wave); announce("БАРОН!", c.now, 1400); c.out.slide(60, 160, 600); c.out.buzz(400); }
        f.shotAt = c.now + (uint32_t)random(1200, 2400);
        bossDue = false;
        toSpawn--;
        return;
      }
      return;
    }
  }

  // ---------------- демоны ----------------
  void hurt(int dmg, float fx, float fy, Ctx& c) {
    hp -= dmg;
    hurtUntil = c.now + 260;
    float rel = Ray::wrap(atan2f(fy - v.y, fx - v.x) - v.a);
    lookSide = rel > 0.4f ? 1 : rel < -0.4f ? -1 : 0;
    c.out.sfx(Sfx::Error);
    c.out.buzzPattern(2, 80, 50);
    c.fx.flash(rgb(170, 0, 0), 180);
  }

  void think(Foe& f, Ctx& c) {
    if (f.dying) { if (c.now >= f.dieUntil) f.on = false; return; }
    const KindInfo& k = KINDS[f.kind];
    float dx = v.x - f.x, dy = v.y - f.y;
    float d = sqrtf(dx * dx + dy * dy);
    Ray::View eye;
    eye.x = f.x;
    eye.y = f.y;
    bool sees = Ray::sees(eye, v.x, v.y, cellAt);
    if (sees && !f.awake) {
      f.awake = true;
      c.out.slide(f.kind == PIG ? 180 : 110, f.kind == EYE ? 260 : 70, 140);
    }

    // ---- кусаются вплотную ----
    float reach = f.kind == BOSS ? 1.15f : 0.85f;
    if (d < reach) {
      if (c.now >= f.biteAt) { f.biteAt = c.now + 900; hurt(k.bite, f.x, f.y, c); }
      return;
    }
    // ---- глаз и барон стреляют ----
    if ((f.kind == EYE || f.kind == BOSS) && sees && c.now >= f.shotAt && d < 9) {
      f.shotAt = c.now + (uint32_t)random(1500, 2600);
      int n = f.kind == BOSS ? 1 : 0;
      for (int s = -n; s <= n; s++) fireball(f.x, f.y, atan2f(dy, dx) + s * 0.30f);
      c.out.slide(700, 200, 160);
    }
    if (f.kind == EYE && sees && d < 3.2f) return;           // держит дистанцию

    // ---- идут: видят — напрямую, нет — по карте расстояний ----
    float tx = v.x, ty = v.y;
    if (!sees || d > 5) {
      int fx = (int)f.x, fy = (int)f.y;
      uint8_t best = path[fy * MW + fx];
      const int ox[4] = { 1, -1, 0, 0 }, oy[4] = { 0, 0, 1, -1 };
      for (int i = 0; i < 4; i++) {
        int nx = fx + ox[i], ny = fy + oy[i];
        if (cellAt(nx, ny)) continue;
        uint8_t nd = path[ny * MW + nx];
        if (nd < best) { best = nd; tx = nx + 0.5f; ty = ny + 0.5f; }
      }
    }
    float mx = tx - f.x, my = ty - f.y;
    float m = sqrtf(mx * mx + my * my);
    if (m < 0.01f) return;
    float step = (k.speed + wave * 0.03f) * c.dt * (c.now < f.hitUntil ? 0.2f : 1.0f);
    Ray::slide(f.x, f.y, mx / m * step, my / m * step, 0.2f, cellAt);
    // не слипаемся в одну кучу
    for (auto& o : foes) {
      if (!o.on || o.dying || &o == &f) continue;
      float ax = f.x - o.x, ay = f.y - o.y;
      float a = fabsf(ax) + fabsf(ay);
      if (a > 0.7f || a < 0.001f) continue;
      Ray::slide(f.x, f.y, ax / a * 0.6f * c.dt, ay / a * 0.6f * c.dt, 0.2f, cellAt);
    }
  }

  void fireball(float x, float y, float a) {
    for (auto& b : balls) {
      if (b.on) continue;
      b.on = true;
      b.x = x;
      b.y = y;
      b.vx = cosf(a) * 3.0f;
      b.vy = sinf(a) * 3.0f;
      return;
    }
  }

  void updateBalls(Ctx& c) {
    for (auto& b : balls) {
      if (!b.on) continue;
      b.x += b.vx * c.dt;
      b.y += b.vy * c.dt;
      if (cellAt((int)b.x, (int)b.y)) { b.on = false; continue; }
      float dx = b.x - v.x, dy = b.y - v.y;
      if (dx * dx + dy * dy < 0.16f) { b.on = false; hurt(10, b.x - b.vx, b.y - b.vy, c); }
    }
  }

  void drop(float x, float y, uint8_t kind, uint32_t now) {
    for (auto& i : items) {
      if (i.on) continue;
      i.on = true;
      i.x = x;
      i.y = y;
      i.kind = kind;
      i.until = now + 14000;
      return;
    }
  }

  void updateItems(Ctx& c) {
    for (auto& i : items) {
      if (!i.on) continue;
      if (c.now >= i.until) { i.on = false; continue; }
      float dx = i.x - v.x, dy = i.y - v.y;
      if (dx * dx + dy * dy > 0.42f) continue;
      i.on = false;
      c.out.sfx(Sfx::Pickup);
      if (i.kind == 0) { hp = min(100, hp + 25); announce("+25", c.now, 700); c.fx.flash(rgb(0, 160, 60), 200); }
      else { rageUntil = c.now + RAGE_MS; announce("ЯРОСТЬ!", c.now, 1100); c.fx.flash(rgb(255, 60, 0), 300); }
    }
  }

  // ---------------- лента: радар ----------------
  void render(Ctx& c) {
    LedStrip& L = c.leds;
    L.clear();
    for (int i = 0; i < RING.len; i++) L.set(RING, i, rgb(4, 2, 3));
    L.set(RING, Gfx::ringAt(-1.8f), rgb(16, 16, 20));       // верх кольца — куда смотрю
    L.set(RING, Gfx::ringAt(-1.3f), rgb(16, 16, 20));
    for (auto& i : items) {
      if (!i.on) continue;
      float rel = atan2f(i.y - v.y, i.x - v.x) - v.a;
      L.add(RING, Gfx::ringAt(rel - 1.5708f), i.kind ? rgb(120, 0, 160) : rgb(0, 90, 40));
    }
    for (auto& f : foes) {
      if (!f.on || f.dying) continue;
      float dx = f.x - v.x, dy = f.y - v.y;
      float d = sqrtf(dx * dx + dy * dy);
      float k = 1.0f - (d - 1.0f) / 9.0f;
      k = k < 0.12f ? 0.12f : k > 1 ? 1 : k;
      uint8_t b = (uint8_t)(30 + 225 * k * k);
      if (d < 1.6f && ((c.now / 80) & 1)) b = 30;
      L.add(RING, Gfx::ringAt(atan2f(dy, dx) - v.a - 1.5708f), colScale(f.kind == BOSS ? rgb(255, 60, 0) : rgb(255, 0, 0), b));
    }
    Color life = colLerp(rgb(255, 0, 0), rgb(0, 220, 60), (uint8_t)(hp * 255 / 100));
    L.fill(CORE, colScale(life, (uint8_t)(c.now < hurtUntil ? 255 : 70)));
    // рукава: синий — сколько врагов осталось, зелёный — здоровье; выстрел
    // заливает оба оранжевым
    int left = toSpawn + alive();
    for (int i = 0; i < 8; i++) {
      L.set(ARM_P1, i, i < (hp * 8 + 99) / 100 ? colScale(life, 90) : rgb(4, 2, 2));
      L.set(ARM_P2, i, i < left ? rgb(110, 0, 0) : rgb(4, 2, 2));
    }
    if (rage(c.now)) {
      uint8_t b = (uint8_t)(60 + sin8((uint8_t)(c.now / 2)) / 2);
      for (int i = 0; i < 8; i++) { L.add(ARM_P1, i, colScale(rgb(160, 0, 160), b)); L.add(ARM_P2, i, colScale(rgb(160, 0, 160), b)); }
    }
    if (c.now < muzzleUntil) {
      for (int i = 0; i < 8; i++) {
        Color fl = colScale(rgb(255, 150, 30), (uint8_t)(60 + i * 26));
        L.add(ARM_P1, i, fl);
        L.add(ARM_P2, i, fl);
      }
      L.fill(CORE, rgb(255, 220, 140));
    }
  }

  // ---------------- экран ----------------
  void face(Adafruit_SSD1306& g, uint32_t now) const {
    const int x = 56;
    bool hit = now < hurtUntil;
    int look = hit ? lookSide * 2 : (now / 1400) % 5 == 1 ? -1 : (now / 1400) % 5 == 3 ? 1 : 0;
    g.fillRoundRect(x, 0, 16, 16, 4, SSD1306_WHITE);
    // брови сдвигаются от злости
    bool angry = rage(now) || now < muzzleUntil + 200;
    for (int s = 0; s < 2; s++) {
      int ex = x + (s ? 9 : 4) + look;
      if (hit) { g.drawLine(ex, 5, ex + 2, 7, SSD1306_BLACK); g.drawLine(ex, 7, ex + 2, 5, SSD1306_BLACK); }
      else     { g.fillRect(ex, 5, 3, hp < 30 ? 1 : 3, SSD1306_BLACK); if (!angry) g.drawPixel(ex + 1, 6, SSD1306_WHITE); }
      if (angry) g.drawLine(s ? ex + 3 : ex - 1, 2, s ? ex : ex + 2, 4, SSD1306_BLACK);
    }
    if (hit)          g.fillRect(x + 6 + look / 2, 10, 4, 4, SSD1306_BLACK);
    else if (hp > 66) { g.drawFastHLine(x + 4, 11, 8, SSD1306_BLACK); g.drawPixel(x + 3, 10, SSD1306_BLACK); g.drawPixel(x + 12, 10, SSD1306_BLACK); }
    else if (hp > 33) g.drawFastHLine(x + 4, 12, 8, SSD1306_BLACK);
    else              { g.drawFastHLine(x + 5, 11, 6, SSD1306_BLACK); g.drawPixel(x + 4, 12, SSD1306_BLACK); g.drawPixel(x + 11, 12, SSD1306_BLACK); }
    if (hp <= 50) { g.drawFastVLine(x + 13, 6, 6, SSD1306_BLACK); g.drawFastVLine(x + 2, 8, 3, SSD1306_BLACK); }
    if (hp <= 25) { g.drawFastVLine(x + 11, 1, 3, SSD1306_BLACK); g.drawFastVLine(x + 5, 13, 2, SSD1306_BLACK); }
  }

  void gun(Adafruit_SSD1306& g, uint32_t now) const {
    int kick = now < muzzleUntil ? 4 : now < muzzleUntil + 80 ? 2 : 0;
    int gx = 52 + (int)(sinf(dist * 3.0f) * walk * 1.2f);
    int gy = 46 + kick + (int)(fabsf(cosf(dist * 3.0f)) * walk * 0.8f);
    if (now < muzzleUntil) {
      int cx = gx + 12, cy = gy - 2;
      g.fillCircle(cx, cy, 6, SSD1306_BLACK);
      g.fillCircle(cx, cy, 4, SSD1306_WHITE);
      for (int a = 0; a < 8; a++) {
        float t = a * 0.7854f + 0.4f;
        g.drawLine(cx, cy, cx + (int)(cosf(t) * 9), cy + (int)(sinf(t) * 7), SSD1306_WHITE);
      }
    }
    for (int r = 0; r < 20; r++) {
      if (gy + r > 63) break;
      uint32_t bits = GUN[r];
      int a = 0, b = 23;
      while (!(bits & (0x800000UL >> a))) a++;
      while (!(bits & (0x800000UL >> b))) b--;
      g.drawFastHLine(gx + a - 1, gy + r, b - a + 3, SSD1306_BLACK);
      for (int i = a; i <= b; i++) if (bits & (0x800000UL >> i)) g.drawPixel(gx + i, gy + r, SSD1306_WHITE);
    }
  }

  void oled(Ctx& c) {
    if (!c.dpy.ready()) return;
    Adafruit_SSD1306& g = c.dpy.gfx();
    uint8_t* buf = g.getBuffer();
    c.dpy.clear();
    int bob = (int)lroundf(sinf(dist * 6.0f) * walk * 0.5f);
    Ray::scene(buf, v, cellAt, z, bob);

    // звёзды над стенами: по ним видно, что повернулся
    for (int i = 0; i < 18; i++) {
      float rel = Ray::wrap(i * 0.3491f + (i & 1) * 0.11f - v.a);
      if (fabsf(rel) > 0.62f) continue;
      int x = 64 + (int)(rel * 103.0f), y = Ray::Y0 + 1 + (i * 7) % 13;
      if (x < 0 || x > 127 || Ray::HORIZON + bob - (int)(Ray::WALL_H * 0.5f / z[x]) <= y) continue;
      Gfx::pixel(buf, x, y);
    }

    // ---- дальние первыми ----
    struct Item2 { float d; int8_t what, idx; };
    Item2 order[20];
    int n = 0;
    auto put = [&](float x, float y, int what, int idx) {
      float dx = x - v.x, dy = y - v.y;
      float d = dx * dx + dy * dy;
      int k = n++;
      while (k > 0 && order[k - 1].d < d) { order[k] = order[k - 1]; k--; }
      order[k] = { d, (int8_t)what, (int8_t)idx };
    };
    for (int i = 0; i < 9; i++) if (foes[i].on) put(foes[i].x, foes[i].y, 0, i);
    for (int i = 0; i < 6; i++) if (balls[i].on) put(balls[i].x, balls[i].y, 1, i);
    for (int i = 0; i < 5; i++) if (items[i].on) put(items[i].x, items[i].y, 2, i);
    for (int k = 0; k < n; k++) {
      int i = order[k].idx;
      if (order[k].what == 0) drawFoe(g, buf, foes[i], i, bob, c.now);
      else if (order[k].what == 1) drawBall(g, balls[i], bob, c.now);
      else if (items[i].until - c.now > 3000 || ((c.now / 120) & 1))
        Ray::sprite(buf, v, z, items[i].x, items[i].y, items[i].kind ? SPR_SKULL : SPR_MEDKIT, 0.42f, 0.03f, bob);
    }

    float depth;
    if (aimed(depth)) {                                      // захват цели
      const int hx = 64, hy = Ray::HORIZON;
      g.drawFastHLine(hx - 7, hy, 4, SSD1306_WHITE);
      g.drawFastHLine(hx + 4, hy, 4, SSD1306_WHITE);
      g.drawFastVLine(hx, hy - 7, 4, SSD1306_WHITE);
    }
    gun(g, c.now);
    if (c.now < hurtUntil) {
      g.drawRect(0, 16, 128, 48, SSD1306_WHITE);
      if (lookSide >= 0) g.fillRect(122, 16, 6, 48, SSD1306_WHITE);
      if (lookSide <= 0) g.fillRect(0, 16, 6, 48, SSD1306_WHITE);
    }
    if (c.now < sayUntil) {
      int w = Display::textWidth(say, 1) + 8;
      g.fillRect(64 - w / 2, 19, w, 11, SSD1306_WHITE);
      g.setTextColor(SSD1306_BLACK);
      c.dpy.textCentered(21, say, 1);
      g.setTextColor(SSD1306_WHITE);
    }

    // ---- жёлтая полоса ----
    char t[48];
    snprintf(t, sizeof t, "%d", hp);
    c.dpy.text(0, 0, t, 2);
    face(g, c.now);
    snprintf(t, sizeof t, "%d", run.score);
    c.dpy.text(OLED_WIDTH - Display::textWidth(t, 1), 0, t, 1);
    snprintf(t, sizeof t, "ВОЛНА %d", wave);
    c.dpy.text(OLED_WIDTH - Display::textWidth(t, 1), 8, t, 1);
    c.dpy.flush();
  }

  void drawFoe(Adafruit_SSD1306& g, uint8_t* buf, const Foe& f, int i, int bob, uint32_t now) {
    const KindInfo& k = KINDS[f.kind];
    if (f.dying) {
      int sx;
      float depth;
      if (!Ray::project(v, f.x, f.y, sx, depth)) return;
      int col = sx < 0 ? 0 : sx > 127 ? 127 : sx;
      if (z[col] < depth) return;
      float t = 1.0f - (float)(f.dieUntil - now) / 320.0f;
      int r = (int)(Ray::WALL_H * k.size / depth * (0.15f + 0.45f * t));
      int cy = Ray::HORIZON + bob + (int)(Ray::WALL_H * (0.5f - k.size * 0.5f - k.lift) / depth);
      for (int a = 0; a < 14; a++) {                        // разлетается ошмётками
        float an = a * 0.4488f + i;
        int q = 1 + (int)((1.0f - t) * 3.0f);
        int x = sx + (int)(cosf(an) * r), y = cy + (int)(sinf(an) * r * 0.9f + t * t * 14.0f);
        if (y > 16) g.fillRect(x, y, q, q, SSD1306_WHITE);
      }
      return;
    }
    float lift = k.lift;
    if (f.kind == EYE) lift += 0.05f * sinf(now * 0.005f + i);
    bool step = ((now / (f.kind == PIG ? 130 : 210) + i) & 1) != 0;
    if (now < f.hitUntil && ((now / 40) & 1)) return;        // мигает от попадания
    Ray::sprite(buf, v, z, f.x, f.y, step ? k.a : k.b, k.size, lift, bob);
  }

  void drawBall(Adafruit_SSD1306& g, const Ball& b, int bob, uint32_t now) {
    int sx;
    float depth;
    if (!Ray::project(v, b.x, b.y, sx, depth)) return;
    if (sx < 0 || sx > 127 || z[sx] < depth) return;
    int r = (int)(8.0f / depth) + 1;
    int y = Ray::HORIZON + bob + (int)(4.0f / depth);
    g.fillCircle(sx, y, r + 1, SSD1306_BLACK);
    g.fillCircle(sx, y, r, SSD1306_WHITE);
    if (r > 2 && ((now / 60) & 1)) g.fillCircle(sx, y, r / 2, SSD1306_BLACK);
  }
};

DoomGame s_game;
}  // namespace

Game* gameDoom() { return &s_game; }
