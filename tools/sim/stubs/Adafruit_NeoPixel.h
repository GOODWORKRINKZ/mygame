#pragma once
#include "Arduino.h"
#define NEO_GRB 0x52
#define NEO_KHZ800 0x0000
class Adafruit_NeoPixel {
public:
  Adafruit_NeoPixel(uint16_t n, int16_t pin, int type) : _n(n) { (void)pin; (void)type; }
  void begin() {}
  void setBrightness(uint8_t b) { _b = b; }
  void clear() { memset(_px, 0, sizeof _px); }
  void setPixelColor(uint16_t i, uint8_t r, uint8_t g, uint8_t b);
  void show();
private:
  uint16_t _n;
  uint8_t  _b = 255;
  uint8_t  _px[64][3];
};
