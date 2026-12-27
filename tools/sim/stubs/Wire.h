#pragma once
// I2C с эмуляцией SSD1306: разбирает команды адресного окна и данные,
// поэтому проверяет не только картинку, но и сам протокол вывода.
#include "Arduino.h"

class TwoWire {
public:
  bool begin(int sda = -1, int scl = -1) { (void)sda; (void)scl; return true; }
  void setClock(uint32_t hz) { _hz = hz; }
  void setTimeOut(uint16_t) {}
  void beginTransmission(uint8_t) { _n = 0; }
  size_t write(uint8_t b) { if (_n < sizeof _buf) { _buf[_n++] = b; return 1; } return 0; }
  size_t write(const uint8_t* b, size_t n) { size_t r = 0; while (n--) r += write(*b++); return r; }
  uint8_t endTransmission(bool stop = true);
private:
  uint8_t  _buf[256];
  size_t   _n = 0;
  uint32_t _hz = 100000;
};
extern TwoWire Wire;
