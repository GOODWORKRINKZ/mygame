#pragma once
#include <Adafruit_GFX.h>
#include <Wire.h>
#define SSD1306_BLACK 0
#define SSD1306_WHITE 1
#define SSD1306_INVERSE 2
#define SSD1306_SWITCHCAPVCC 0x02
#define SSD1306_COLUMNADDR 0x21
#define SSD1306_PAGEADDR 0x22
#define SSD1306_DISPLAYOFF 0xAE
#define SSD1306_DISPLAYON 0xAF
#define SSD1306_SETCONTRAST 0x81
class Adafruit_SSD1306 : public Adafruit_GFX {
public:
  Adafruit_SSD1306(uint8_t w, uint8_t h, TwoWire* t, int8_t rst) : Adafruit_GFX(w, h) { (void)t; (void)rst; }
  bool begin(uint8_t vcs, uint8_t addr, bool reset = true, bool periph = true) {
    (void)vcs; (void)addr; (void)reset; (void)periph; clearDisplay(); return true;
  }
  void display();
  void clearDisplay() { memset(_buf, 0, sizeof _buf); }
  void ssd1306_command(uint8_t) {}
  void dim(bool) {}
  uint8_t* getBuffer() { return _buf; }
  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    if (x < 0 || x >= width() || y < 0 || y >= height()) return;
    int16_t t;
    switch (getRotation()) {
      case 1: t = x; x = y; y = t; x = WIDTH - x - 1; break;
      case 2: x = WIDTH - x - 1; y = HEIGHT - y - 1; break;
      case 3: t = x; x = y; y = t; y = HEIGHT - y - 1; break;
    }
    uint8_t m = (uint8_t)(1 << (y & 7));
    uint8_t& b = _buf[x + (y / 8) * WIDTH];
    if (color == SSD1306_WHITE) b |= m;
    else if (color == SSD1306_BLACK) b &= (uint8_t)~m;
    else b ^= m;
  }
private:
  uint8_t _buf[1024];
};
