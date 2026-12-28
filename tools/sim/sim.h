#pragma once
#include <cstring>
#include "sim_hw.h"

// ============================================================
//  Боты симулятора. Файл bots/<игра>.cpp подключает исходник игры
//  целиком (с открытыми private), видит её состояние и жмёт кнопки.
//  build.py сам подставляет его вместо исходника игры.
// ============================================================
struct BotIo {
  uint32_t ms = 0;          // игровое время, как у игры
  uint32_t dt = 5;          // шаг опроса, мс
  bool     p1 = false;      // зелёная
  bool     p2 = false;      // синяя
  float    skill = 1.0f;    // 0..1: чем меньше, тем чаще ошибается
};
typedef void (*BotFn)(BotIo&);

struct BotReg {
  const char* id;
  BotFn fn;
  BotReg* next;
  BotReg(const char* gameId, BotFn f);
  static BotReg* first;
};

// Экран итога одиночной игры: запоминает счёт и длительность забега (их
// печатает "sim run") и через пару секунд жмёт "ещё раз".
struct SoloRun;
bool botRestart(BotIo& io, const SoloRun& run);

// Палец бота: нажал, подержал, отпустил, передохнул.
struct BotTap {
  uint32_t upAt = 0, freeAt = 0;
  bool busy(const BotIo& io, bool& key) {
    if (key && io.ms >= upAt) key = false;
    return io.ms < freeAt;
  }
  void press(const BotIo& io, bool& key, uint32_t hold, uint32_t rest) {
    key = true;
    upAt = io.ms + hold;
    freeAt = upAt + rest;
  }
};

// Аккорд: обе кнопки, но, как у людей, не в одну и ту же миллисекунду.
struct BotChord {
  uint32_t at[2] = {0, 0}, upAt = 0, freeAt = 0;
  bool active = false;
  void press(const BotIo& io, uint32_t hold, uint32_t rest) {
    int first = (int)random(2);
    at[first] = io.ms;
    at[1 - first] = io.ms + (uint32_t)random(0, 45);
    upAt = io.ms + 45 + hold;
    freeAt = upAt + rest;
    active = true;
  }
  bool busy(BotIo& io) {
    if (!active) return false;
    io.p1 = io.ms >= at[0] && io.ms < upAt;
    io.p2 = io.ms >= at[1] && io.ms < upAt;
    if (io.ms >= freeAt) active = false;
    return true;
  }
};

// ============================================================
//  «Живой» игрок: sim run <игра> --human novice|average|good
// ============================================================
//  Обычный бот видит игру насквозь и не промахивается: по нему ясно, что
//  игра проходима. Живой видит экран с задержкой, дрожит пальцем и иногда
//  зевает: по нему ясно, что в неё можно играть.
struct Human {
  const char* name = "";
  float react = 0;           // мс от картинки до решения
  float slip = 0;            // разброс нажатия, мс
  float yawnEvery = 0;       // раз во сколько секунд отвлекается
  float yawn = 0;            // на сколько мс
  bool  on() const { return react > 0; }
  float clumsy() const { return on() ? (react - 190) / 130 : 0; }      // 1 новичок, 0,5 средний, 0,15 умелый
};
extern Human human;

// Глаза: игра такой, какой игрок видел её human.react мс назад. Снимок —
// копия объекта целиком: в играх нет указателей на свою память.
template <class G> class Eyes {
public:
  G& look(G& live, uint32_t now) {
    if (!human.on()) return live;
    if (_n == 0 || now < _at[_last]) _n = 0;                 // новая игра или часы пошли заново
    if (_n == 0 || now - _at[_last] >= STEP) {
      _last = _n ? (_last + 1) % N : 0;
      _n = _n < N ? _n + 1 : N;
      _at[_last] = now;
      memcpy(_buf[_last], (const void*)&live, sizeof(G));
    }
    int i = _last;
    for (int k = 1; k < _n; k++) {
      int j = (_last - k + N) % N;
      if (now - _at[i] >= (uint32_t)human.react) break;
      i = j;
    }
    return *reinterpret_cast<G*>(_buf[i]);
  }

private:
  static const int N = 64;
  static const uint32_t STEP = 10;
  alignas(16) uint8_t _buf[N][sizeof(G)];
  uint32_t _at[N] = {};
  int _n = 0, _last = 0;
};

// Нормальный разброс человеческой реакции.
inline float botGauss(float sigma) {
  float sum = 0;
  for (int i = 0; i < 6; i++) sum += random(-1000, 1001) / 1000.0f;
  return sum / 1.414f * sigma;
}
