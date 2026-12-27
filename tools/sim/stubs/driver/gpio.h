#pragma once
#include "../Arduino.h"
typedef int gpio_num_t;
static inline int gpio_get_level(gpio_num_t p) { return digitalRead(p); }
