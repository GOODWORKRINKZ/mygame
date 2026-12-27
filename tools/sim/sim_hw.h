#pragma once
#include "Arduino.h"

struct SimHw {
  SimHw();
  uint64_t us = 0;
  int      level[32];
  uint8_t  led[32][3] = {};
  uint8_t  oled[1024] = {};
  bool     oledOn = true;
  uint8_t  contrast = 0xCF;
  int      colLo = 0, colHi = 127, col = 0, pageLo = 0, pageHi = 7, page = 0;
  uint16_t toneHz = 0;
  uint8_t  duty = 0;
  bool     vibro = false;
  bool     slept = false;
  bool     logSerial = false;
  int      pinVibro = 6;
  // статистика
  float    maxMa = 0;
  uint32_t ledFrames = 0;
  uint64_t i2cBytes = 0;
  int      errors = 0;

  void setPin(int pin, bool low);
  void advance(uint64_t us);
  // колбэк симулятора: кадры записи и нажатия по расписанию, в т.ч. внутри delay()
  void (*onTick)() = nullptr;
  uint64_t nextTick = 0;
};
extern SimHw hw;
void simSeed(uint64_t s);
