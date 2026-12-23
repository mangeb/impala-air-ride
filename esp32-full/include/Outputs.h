#ifndef OUTPUTS_H
#define OUTPUTS_H

#include <Arduino.h>
#include <driver/gpio.h>
#include "config.h"

// All valve and pump pins go through these helpers, so demo mode can never
// energize real hardware.

// Latch the OFF level before enabling the driver. pinMode(OUTPUT) alone drives
// the pin LOW, which is ON for active-LOW relays.
inline void initOutput(uint8_t pin) {
    gpio_set_level((gpio_num_t)pin, RELAY_OFF);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, RELAY_OFF);
}

inline void driveOutput(uint8_t pin, bool on) {
    digitalWrite(pin, (on && !demoMode) ? RELAY_ON : RELAY_OFF);
}

#endif // OUTPUTS_H
