// Консоль на ПК: крутит настоящие setup()/loop() прошивки в виртуальном
// времени, жмёт кнопки ботом и пишет кадры.
//
//   sim list
//   sim run <id> [--sec N] [--skip N] [--bot smart|random|mash|none]
//                [--seed N] [--skill 0..1] [--human novice|average|good]
//                [--cpu 0..9] [--rec файл] [--keys файл] [--log]
//   sim menu     [--sec N] [--rec файл]
//
// --cpu N — играет один зелёный, за синего консоль уровня N (0 — уровень
// меняется сам, как на настоящей консоли). После матчей печатает, кто взял.
// В играх «вместе» консоль — напарник, и N ничего не меняет.
//
// Формат записи: заголовок "ARC1", дальше кадры по 1132 байта:
//   u32 время мс | 32x3 лента (после гаммы и ограничителя) | 1024 OLED |
//   u8 кнопки (1 зел, 2 син, 4 меню, 8 экран включён) | u8 вибро |
//   u16 частота бузера | u8 громкость | u8 запас | u16 мА
#include "sim.h"
#include "game.h"
#include "games.h"
#include <chrono>
#include <string>
#include <vector>

void setup();
void loop();
extern GameManager manager;
extern LedStrip leds;

Human human;
BotReg* BotReg::first = nullptr;
BotReg::BotReg(const char* gameId, BotFn f) : id(gameId), fn(f), next(first) { first = this; }

static std::vector<std::pair<int, float>> s_runs;            // счёт и секунды каждого забега
static uint32_t s_runFrom = 0;
static bool s_wasOver = false;
bool botRestart(BotIo& io, const SoloRun& run) {
  if (run.over && !s_wasOver) s_runs.push_back({ run.score, (io.ms - s_runFrom) / 1000.0f });
  if (!run.over && s_wasOver) s_runFrom = io.ms;
  s_wasOver = run.over;
  if (!run.over) return false;
  io.p2 = false;
  io.p1 = io.ms - run.overAt > 2500 && (io.ms / 300) % 4 == 0;
  return true;
}

namespace {

const uint64_t TICK_US = 5000;
const int      REC_EVERY = 4;               // 50 кадров/с

FILE*    s_rec = nullptr;
bool     s_recording = false;
int      s_tick = 0;
BotFn    s_bot = nullptr;
BotIo    s_io;
bool     s_menuKey = false;
int      s_cpu = -1;                        // уровень соперника-консоли, -1 — играют двое
bool     s_matchSeen = false;
struct Bout { bool won; int level; float at; };
std::vector<Bout> s_bouts;

const Human HUMANS[] = {
  { "novice",  320, 55,  9, 450 },
  { "average", 260, 40, 18, 350 },
  { "good",    210, 25, 45, 250 },
};

// Палец живого игрока: каждое движение чуть позже задуманного и вразнобой.
struct Finger {
  struct Move { uint32_t at; bool down; } q[8];
  int n = 0;
  uint32_t last = 0;
  bool want = false, down = false;
  void think(bool to, uint32_t now) {
    if (to == want) return;
    want = to;
    if (n == 8) return;
    float late = 25 + botGauss(human.slip);
    uint32_t at = now + (uint32_t)(late > 0 ? late : 0);
    if (at < last + 20) at = last + 20;
    q[n++] = { at, to };
    last = at;
  }
  bool act(uint32_t now) {
    while (n && q[0].at <= now) {
      down = q[0].down;
      for (int i = 1; i < n; i++) q[i - 1] = q[i];
      n--;
    }
    return down;
  }
};
Finger   s_finger[2];
uint32_t s_yawnAt = 0, s_yawnEnd = 0;

struct Key { uint32_t ms; char who; bool down; };
std::vector<Key> s_keys;                    // нажатия по расписанию
size_t   s_keyAt = 0;

// ---- боты без знания игры ----
void botRandom(BotIo& io) {
  static uint32_t until[2] = {0, 0};
  bool* b[2] = { &io.p1, &io.p2 };
  for (int i = 0; i < 2; i++) {
    if (io.ms < until[i]) continue;
    *b[i] = !*b[i];
    until[i] = io.ms + (uint32_t)(*b[i] ? random(100) < 70 ? random(25, 140) : random(150, 900) : random(40, 600));
  }
}
void botMash(BotIo& io) {
  io.p1 = (io.ms / 55) & 1;
  io.p2 = (io.ms / 62) & 1;
}
void botNone(BotIo& io) { io.p1 = io.p2 = false; }

void record() {
  uint8_t f[1132];
  uint32_t ms = millis();
  memcpy(f, &ms, 4);
  memcpy(f + 4, hw.led, 96);
  memcpy(f + 100, hw.oled, 1024);
  f[1124] = (uint8_t)((s_io.p1 ? 1 : 0) | (s_io.p2 ? 2 : 0) | (s_menuKey ? 4 : 0) | (hw.oledOn ? 8 : 0));
  f[1125] = hw.vibro;
  uint16_t hz = hw.duty ? hw.toneHz : 0;
  memcpy(f + 1126, &hz, 2);
  f[1128] = hw.duty;
  f[1129] = 0;
  uint16_t ma = leds.lastMa();
  memcpy(f + 1130, &ma, 2);
  fwrite(f, 1, sizeof f, s_rec);
}

// Матч с консолью кончился: записать и, если уровень задан, вернуть его.
void watchCpu() {
  bool done = rival.on() && rival.matchDone(gameMillis());
  if (done && !s_matchSeen) {
    s_bouts.push_back({ rival.won(), rival.level, millis() / 1000.0f });
    char key[16];
    snprintf(key, sizeof key, "c_%s", manager.now()->id());
    if (s_cpu > 0) store.put(key, s_cpu);
  }
  s_matchSeen = done;
}

void tick() {
  hw.nextTick += TICK_US;
  s_tick++;
  s_io.ms = gameMillis();
  if (s_cpu >= 0) watchCpu();
  while (s_keyAt < s_keys.size() && s_keys[s_keyAt].ms <= millis()) {
    const Key& k = s_keys[s_keyAt++];
    if (k.who == 'g') s_io.p1 = k.down;
    if (k.who == 'b') s_io.p2 = k.down;
    if (k.who == 'm') s_menuKey = k.down;
  }
  if (human.on() && s_bot) {
    if (s_io.ms >= s_yawnAt) {                  // зевнул: пальцы остались как были
      if (s_yawnAt) s_yawnEnd = s_io.ms + (uint32_t)human.yawn;
      s_yawnAt = s_io.ms + (uint32_t)(human.yawnEvery * random(400, 1600));
    }
    if (s_io.ms >= s_yawnEnd) s_bot(s_io);
    if (s_cpu >= 0) s_io.p2 = false;
    s_finger[0].think(s_io.p1, s_io.ms);
    s_finger[1].think(s_io.p2, s_io.ms);
    hw.setPin(PIN_BTN_P1, s_finger[0].act(s_io.ms));
    hw.setPin(PIN_BTN_P2, s_finger[1].act(s_io.ms));
  } else {
    if (s_bot) s_bot(s_io);
    if (s_bot && s_cpu >= 0) s_io.p2 = false;
    hw.setPin(PIN_BTN_P1, s_io.p1);
    hw.setPin(PIN_BTN_P2, s_io.p2);
  }
  hw.setPin(PIN_BTN_MENU, s_menuKey);
  if (s_recording && s_rec && s_tick % REC_EVERY == 0) record();
}

void spin(uint32_t ms) {
  uint64_t end = hw.us + (uint64_t)ms * 1000;
  while (hw.us < end && !hw.slept) {
    loop();
    hw.advance(200);
  }
}
void tapMenu(uint32_t holdMs = 60) {
  s_menuKey = true;
  spin(holdMs);
  s_menuKey = false;
  spin(80);
}

// «Кто играет?»: вдвоём жмут обе кнопки, один — свою дважды.
void takeSeats(bool alone) {
  for (int k = 0; k < (alone ? 2 : 1); k++) {
    s_io.p1 = true;
    s_io.p2 = !alone;
    spin(70);
    s_io.p1 = s_io.p2 = false;
    spin(70);
  }
}

const char* arg(int argc, char** argv, const char* name, const char* def) {
  for (int i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], name)) return argv[i + 1];
  return def;
}
bool flag(int argc, char** argv, const char* name) {
  for (int i = 2; i < argc; i++) if (!strcmp(argv[i], name)) return true;
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) { puts("sim list | run <id> | menu"); return 2; }
  std::string cmd = argv[1];
  if (cmd == "list") {
    for (int i = 0; i < manager.count(); i++)
      printf("%s\t%s\t%d\n", manager.at(i)->id(), manager.at(i)->name(), (int)manager.at(i)->category());
    return 0;
  }

  double sec = atof(arg(argc, argv, "--sec", "20")), skip = atof(arg(argc, argv, "--skip", "0"));
  hw.logSerial = flag(argc, argv, "--log");
  simSeed((uint64_t)atoll(arg(argc, argv, "--seed", "1")));
  s_io.skill = (float)atof(arg(argc, argv, "--skill", "1"));
  s_cpu = atoi(arg(argc, argv, "--cpu", "-1"));
  const char* who = arg(argc, argv, "--human", "");
  for (auto& h : HUMANS) if (!strcmp(h.name, who)) human = h;
  const char* recPath = arg(argc, argv, "--rec", nullptr);
  if (recPath) {
    s_rec = fopen(recPath, "wb");
    if (!s_rec) { fprintf(stderr, "не открыть %s\n", recPath); return 2; }
    fwrite("ARC1", 1, 4, s_rec);
  }
  if (const char* keys = arg(argc, argv, "--keys", nullptr)) {
    // строки вида "1200 g 1": время мс, кнопка g/b/m, нажата ли
    FILE* f = fopen(keys, "r");
    if (!f) { fprintf(stderr, "не открыть %s\n", keys); return 2; }
    unsigned ms;
    char who;
    int down;
    while (fscanf(f, "%u %c %d", &ms, &who, &down) == 3) s_keys.push_back({ ms, who, down != 0 });
    fclose(f);
  }

  hw.onTick = tick;
  hw.nextTick = TICK_US;
  s_recording = cmd == "menu";
  auto t0 = std::chrono::steady_clock::now();
  setup();

  if (cmd == "menu") {
    spin((uint32_t)(sec * 1000));
  } else if (cmd == "run") {
    if (argc < 3 || !manager.selectById(argv[2])) { fprintf(stderr, "нет такой игры\n"); return 2; }
    Game* g = manager.now();
    std::string bot = arg(argc, argv, "--bot", "smart");
    BotFn smart = nullptr;
    for (BotReg* r = BotReg::first; r; r = r->next) if (!strcmp(r->id, argv[2])) smart = r->fn;
    spin(200);
    if (s_cpu > 0) store.put((std::string("c_") + g->id()).c_str(), s_cpu);
    tapMenu();                                  // меню -> правила
    tapMenu();                                  // правила -> игра
    if (g->category() == Cat::Versus || g->coop()) takeSeats(s_cpu >= 0);
    if (bot == "random") s_bot = botRandom;
    else if (bot == "mash") s_bot = botMash;
    else if (bot == "none") s_bot = botNone;
    else s_bot = smart ? smart : botRandom;
    if (skip > 0) spin((uint32_t)(skip * 1000));
    s_recording = true;
    s_runFrom = gameMillis();
    spin((uint32_t)(sec * 1000));
    if (flag(argc, argv, "--pause")) {
      s_bot = nullptr;
      s_io.p1 = s_io.p2 = false;
      spin(40);
      tapMenu();
      spin(600);
      s_io.p1 = true; spin(60); s_io.p1 = false;  // продолжить
      spin(1500);
      tapMenu();
      spin(200);
      tapMenu();                                  // выход в меню
      spin(500);
    }
    printf("%s\tрекорд %d\tпобед З:С %d:%d\tмакс %.0f мА\tI2C %.1f КБ/с\tошибок %d\t%.2f с\n", g->id(),
           store.best(g->id()), store.wins(1), store.wins(2), hw.maxMa, hw.i2cBytes / 1024.0 / (hw.us / 1e6), hw.errors,
           std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    for (auto& r : s_runs) printf("забег\t%d очков\t%.0f с\n", r.first, r.second);
    for (auto& b : s_bouts) printf("матч\t%s\tуровень стал %d\t%.0f с\n", b.won ? "взял" : "отдал", b.level, b.at);
  }
  if (s_rec) fclose(s_rec);
  return hw.errors ? 1 : 0;
}
