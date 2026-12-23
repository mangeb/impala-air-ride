// Minimal Arduino stand-in so the real firmware sources run on a computer.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <sys/time.h>
#include <time.h>

#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define PROGMEM
using std::max;
using std::min;
using std::isinf;
using std::isnan;
template <class T, class A, class B> T constrain(T v, A lo, B hi) { return v < lo ? lo : (v > hi ? hi : v); }
#undef abs
#define abs(x) ((x) > 0 ? (x) : -(x))

// Simulated board state
extern unsigned long mockMillis;
extern int pinLevel[64];
extern int pinIsOutput[64];
extern bool sawOnGlitch;      // A pin became an output while its level was LOW (relay ON)
extern int adc[64];           // Sensor pin voltage in mV

inline unsigned long millis() { return mockMillis; }
// Clock follows the simulated time, and the real one is never touched
inline time_t mockTime(time_t*) { return 1790000000 + mockMillis / 1000; }
#define time(p) mockTime(p)
#define settimeofday(tv, tz) (void)(tv)
inline void delay(unsigned long ms) { mockMillis += ms; }
inline void yield() { mockMillis++; }
inline void pinMode(uint8_t p, int m) {
    if (m == OUTPUT && !pinIsOutput[p] && pinLevel[p] == LOW) sawOnGlitch = true;
    pinIsOutput[p] = (m == OUTPUT);
}
inline void digitalWrite(uint8_t p, int v) { pinLevel[p] = v; }
inline uint32_t analogReadMilliVolts(uint8_t p) { return adc[p]; }
inline long random(long lo, long hi) { return lo + rand() % (hi - lo); }

class String : public std::string {
  public:
    String(const char* s = "") : std::string(s) {}
    String(const std::string& s) : std::string(s) {}
    String(int v) : std::string(std::to_string(v)) {}
    String(long v) : std::string(std::to_string(v)) {}
    String(unsigned v) : std::string(std::to_string(v)) {}
    String(unsigned long v) : std::string(std::to_string(v)) {}
    String(double v, int d) { char b[40]; snprintf(b, sizeof b, "%.*f", d, v); assign(b); }
    long toInt() const { return atol(c_str()); }
    float toFloat() const { return atof(c_str()); }
};
inline String operator+(const char* a, const String& b) { return String(std::string(a) + std::string(b)); }
inline String operator+(const String& a, const char* b) { return String(std::string(a) + b); }

struct IPAddress {};
struct MockSerial {
    std::deque<char> in;
    void begin(long) {}
    int available() { return in.size(); }
    int read() { char c = in.front(); in.pop_front(); return c; }
    int peek() { return in.front(); }
    template <class... A> void print(A...) {}
    template <class... A> void println(A...) {}
    template <class... A> void printf(A...) {}
};
extern MockSerial Serial;
