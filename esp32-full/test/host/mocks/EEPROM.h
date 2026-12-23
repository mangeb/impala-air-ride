#pragma once
#include <Arduino.h>
struct MockEEPROM {
    uint8_t mem[512] = {};
    void begin(int) {}
    uint8_t read(int a) { return mem[a]; }
    void write(int a, uint8_t v) { mem[a] = v; }
    template <class T> void get(int a, T& v) { memcpy((void*)&v, mem + a, sizeof v); }
    template <class T> void put(int a, const T& v) { memcpy(mem + a, &v, sizeof v); }
    void commit() {}
};
extern MockEEPROM EEPROM;
