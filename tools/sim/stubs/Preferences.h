#pragma once
#include "Arduino.h"
class Preferences {
public:
  bool begin(const char*, bool) { return true; }
  int32_t getInt(const char* k, int32_t d = 0);
  size_t putInt(const char* k, int32_t v);
  uint32_t getUInt(const char* k, uint32_t d = 0) { return (uint32_t)getInt(k, (int32_t)d); }
  size_t putUInt(const char* k, uint32_t v) { return putInt(k, (int32_t)v); }
  bool isKey(const char* k);
  bool remove(const char* k);
  bool clear();
};
