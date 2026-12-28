#pragma once
// Заглушка Arduino для сборки прошивки на ПК (tools/sim).
// Время виртуальное: его двигает симулятор, а не часы компьютера.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t byte;
typedef bool boolean;

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define CHANGE 3
#define PROGMEM
#define IRAM_ATTR
#define RTC_DATA_ATTR
#define F(s) (s)
#define pgm_read_byte(p) (*(const unsigned char*)(p))
#define pgm_read_word(p) (*(const unsigned short*)(p))
#define pgm_read_dword(p) (*(const uint32_t*)(p))
#define digitalPinToInterrupt(p) (p)
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
#define radians(deg) ((deg) * 0.017453292519943295)
#define degrees(rad) ((rad) * 57.29577951308232)
// как в ядре ESP32: функции из std, а не макросы
using std::max;
using std::min;

uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
void delayMicroseconds(uint32_t us);
void yield();
long random(long hi);
long random(long lo, long hi);
void randomSeed(unsigned long s);
void pinMode(int pin, int mode);
void digitalWrite(int pin, int v);
int digitalRead(int pin);
void attachInterruptArg(int pin, void (*fn)(void*), void* arg, int mode);

// LEDC (бузер), API ядра 2.x и 3.x
double ledcSetup(int ch, double freq, int bits);
void ledcAttachPin(int pin, int ch);
double ledcWriteTone(int ch, double freq);
void ledcWrite(int ch, uint32_t duty);
bool ledcAttach(int pin, uint32_t freq, uint8_t bits);

class __FlashStringHelper;
class String {
public:
  String(const char* s = "") { strncpy(_b, s, sizeof _b - 1); }
  const char* c_str() const { return _b; }
  unsigned length() const { return (unsigned)strlen(_b); }
private:
  char _b[128] = {0};
};

class Print {
public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t* b, size_t n) {
    size_t r = 0;
    while (n--) r += write(*b++);
    return r;
  }
  size_t print(const char* s) { return write((const uint8_t*)s, strlen(s)); }
  size_t println(const char* s = "") { return print(s) + write('\n'); }
};

class HWSerial : public Print {
public:
  void begin(unsigned long) {}
  size_t write(uint8_t c) override;
  int printf(const char* fmt, ...);
  int available() { return 0; }
  int read() { return -1; }
  void flush() {}
  operator bool() const { return true; }
};
extern HWSerial Serial;

struct EspClass {
  uint32_t getCpuFreqMHz() { return 160; }
  uint32_t getFlashChipSize() { return 4 * 1024 * 1024; }
  uint32_t getFreeHeap() { return 250000; }
  void restart();
};
extern EspClass ESP;
