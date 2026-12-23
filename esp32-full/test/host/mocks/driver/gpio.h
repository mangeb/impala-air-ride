#pragma once
#include <Arduino.h>
typedef int gpio_num_t;
inline int gpio_set_level(gpio_num_t p, uint32_t v) { pinLevel[p] = v; return 0; }
