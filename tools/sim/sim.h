#pragma once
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

// Нормальный разброс человеческой реакции.
inline float botGauss(float sigma) {
  float sum = 0;
  for (int i = 0; i < 6; i++) sum += random(-1000, 1001) / 1000.0f;
  return sum / 1.414f * sigma;
}
