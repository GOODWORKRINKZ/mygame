// Виртуальное железо консоли: время, кнопки, лента, OLED, бузер, вибро, NVS.
#include "sim_hw.h"
#include <Adafruit_NeoPixel.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <map>
#include <string>

SimHw hw;
HWSerial Serial;
EspClass ESP;
TwoWire Wire;

// ---- время: микросекунды с "включения" ----
uint32_t millis() { return (uint32_t)(hw.us / 1000ULL); }
#ifdef __riscv
// под эмулятором RV32 (tools/sim/rv32) время работы кода — настоящие такты 160 МГц
uint32_t micros() {
  uint32_t lo, hi, again;
  do asm volatile("csrr %0, cycleh\n csrr %1, cycle\n csrr %2, cycleh" : "=r"(hi), "=r"(lo), "=r"(again)); while (hi != again);
  return (uint32_t)(hw.us + (((uint64_t)hi << 32) | lo) / 160);
}
#else
uint32_t micros() { return (uint32_t)hw.us; }
#endif
void delay(uint32_t ms) { hw.advance((uint64_t)ms * 1000ULL); }
void delayMicroseconds(uint32_t us) { hw.advance(us); }
void yield() {}

// ---- случайность: воспроизводимая по зерну ----
static uint64_t s_rng = 0x9E3779B97F4A7C15ULL;
static uint32_t rnd32() {
  s_rng ^= s_rng << 13;
  s_rng ^= s_rng >> 7;
  s_rng ^= s_rng << 17;
  return (uint32_t)(s_rng >> 16);
}
void simSeed(uint64_t s) { s_rng = 0x9E3779B97F4A7C15ULL ^ (s * 0xBF58476D1CE4E5B9ULL + 1); for (int i = 0; i < 8; i++) rnd32(); }
void randomSeed(unsigned long) {}
long random(long hi) { return hi <= 0 ? 0 : (long)(rnd32() % (uint32_t)hi); }
long random(long lo, long hi) { return hi <= lo ? lo : lo + random(hi - lo); }
uint32_t esp_random() { return rnd32(); }

// ---- ноги ----
struct Isr { void (*fn)(void*) = nullptr; void* arg = nullptr; };
static Isr s_isr[32];
void pinMode(int, int) {}
void digitalWrite(int pin, int v) { if (pin == hw.pinVibro) hw.vibro = v != 0; }
int digitalRead(int pin) { return hw.level[pin & 31]; }
void attachInterruptArg(int pin, void (*fn)(void*), void* arg, int) { s_isr[pin & 31] = { fn, arg }; }
void SimHw::setPin(int pin, bool low) {
  int v = low ? 0 : 1;
  if (level[pin] == v) return;
  level[pin] = v;
  if (s_isr[pin].fn) s_isr[pin].fn(s_isr[pin].arg);
}
SimHw::SimHw() { for (int& v : level) v = 1; }
void SimHw::advance(uint64_t d) {
  uint64_t end = us + d;
  while (us < end) {
    uint64_t stepTo = end;
    if (onTick && nextTick > us && nextTick < stepTo) stepTo = nextTick;
    us = stepTo;
    if (onTick && us >= nextTick) onTick();
  }
}

// ---- бузер ----
double ledcSetup(int, double f, int) { return f; }
void ledcAttachPin(int, int) {}
bool ledcAttach(int, uint32_t, uint8_t) { return true; }
double ledcWriteTone(int, double f) { hw.toneHz = (uint16_t)f; hw.duty = f > 0 ? 128 : 0; return f; }
void ledcWrite(int, uint32_t d) { hw.duty = (uint8_t)(d > 255 ? 255 : d); }

// ---- лента ----
void Adafruit_NeoPixel::setPixelColor(uint16_t i, uint8_t r, uint8_t g, uint8_t b) {
  if (i >= _n) return;
  uint16_t k = (uint16_t)_b + 1;
  _px[i][0] = (uint8_t)((r * k) >> 8);
  _px[i][1] = (uint8_t)((g * k) >> 8);
  _px[i][2] = (uint8_t)((b * k) >> 8);
}
void Adafruit_NeoPixel::show() {
  memcpy(hw.led, _px, sizeof hw.led);
  hw.advance(_n * 30 + 300);
  float ma = 0;
  for (auto& p : hw.led) ma += 1.0f + (p[0] + p[1] + p[2]) * 20.0f / 255.0f;
  if (ma > hw.maxMa) hw.maxMa = ma;
  hw.ledFrames++;
}

// ---- I2C + SSD1306 ----
uint8_t TwoWire::endTransmission(bool) {
  hw.advance((uint64_t)((_n + 1) * 9) * 1000000ULL / _hz + 20);
  hw.i2cBytes += _n;
  if (_n < 1) return 0;
  if (_buf[0] == 0x00) {                       // команды
    for (size_t i = 1; i < _n;) {
      uint8_t c = _buf[i];
      if (c == 0x21 && i + 2 < _n) { hw.colLo = _buf[i + 1] & 127; hw.colHi = _buf[i + 2] & 127; hw.col = hw.colLo; i += 3; }
      else if (c == 0x22 && i + 2 < _n) { hw.pageLo = _buf[i + 1] & 7; hw.pageHi = _buf[i + 2] & 7; hw.page = hw.pageLo; i += 3; }
      else if (c == 0x81 && i + 1 < _n) { hw.contrast = _buf[i + 1]; i += 2; }
      else if (c == 0xAE) { hw.oledOn = false; i++; }
      else if (c == 0xAF) { hw.oledOn = true; i++; }
      else i++;
    }
  } else if (_buf[0] == 0x40) {                // данные, горизонтальная адресация
    for (size_t i = 1; i < _n; i++) {
      hw.oled[hw.page * 128 + hw.col] = _buf[i];
      if (hw.col >= hw.colHi) {
        hw.col = hw.colLo;
        hw.page = hw.page >= hw.pageHi ? hw.pageLo : hw.page + 1;
      } else hw.col++;
    }
  }
  _n = 0;
  return 0;
}
void Adafruit_SSD1306::display() {
  memcpy(hw.oled, _buf, 1024);
  hw.advance(25000);
}

// ---- NVS ----
static std::map<std::string, int32_t> s_nvs;
int32_t Preferences::getInt(const char* k, int32_t d) { auto i = s_nvs.find(k); return i == s_nvs.end() ? d : i->second; }
size_t Preferences::putInt(const char* k, int32_t v) {
  if (strlen(k) > 15) { fprintf(stderr, "NVS: ключ длиннее 15 символов: %s\n", k); hw.errors++; }
  s_nvs[k] = v;
  return 4;
}
bool Preferences::isKey(const char* k) { return s_nvs.count(k) != 0; }
bool Preferences::remove(const char* k) { return s_nvs.erase(k) != 0; }
bool Preferences::clear() { s_nvs.clear(); return true; }

// ---- прочее ----
size_t HWSerial::write(uint8_t c) { if (hw.logSerial) fputc(c, stderr); return 1; }
int HWSerial::printf(const char* fmt, ...) {
  char b[512];
  va_list a;
  va_start(a, fmt);
  int n = vsnprintf(b, sizeof b, fmt, a);
  va_end(a);
  if (hw.logSerial) fputs(b, stderr);
  return n;
}
void EspClass::restart() { exit(0); }
int esp_deep_sleep_enable_gpio_wakeup(uint64_t, esp_deepsleep_gpio_wake_up_mode_t) { return 0; }
void esp_deep_sleep_start() { hw.slept = true; }
