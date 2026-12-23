#ifndef LEAK_MONITOR_H
#define LEAK_MONITOR_H

#include <stdint.h>
#include "config.h"

// Leak detection logic. No hardware, clock or EEPROM access in here, so it can
// be tested on a PC (see test/run.sh).
//
// Each sensor gets its own baseline, taken once its pressure has settled. A
// deliberate pressure change drops the baseline; a real leak seen up to that
// moment is kept ("held") until the user resets the monitor. Automatic top-ups
// by target tracking do not hide a leak: the air added is counted as lost.

enum LeakLevel { LEAK_OK = 0, LEAK_WARN = 1, LEAK_ALERT = 2 };

// What is stored in EEPROM per sensor. epoch 0 = no baseline.
struct LeakBaseline {
    uint32_t epoch;
    float psi;
};

struct LeakReport {
    bool valid;         // Has a baseline or a held leak
    float baselinePsi;
    uint32_t elapsed;   // Seconds since the baseline
    float rate;         // PSI/hr lost (0 until there is enough data)
    LeakLevel level;
};

class LeakMonitor {
  public:
    LeakMonitor();

    // Forget everything (used when switching between demo and real readings).
    // fast = short settle times, for demo mode.
    void clear(bool fast);

    // Restore a stored baseline after clear()
    void loadBaseline(int sensor, const LeakBaseline& stored);
    const LeakBaseline& getBaseline(int sensor) const { return sensors[sensor].base; }

    // Drop baselines and held leaks. Settled sensors get a new baseline at once.
    void reset();
    void resetSensor(int sensor);

    // Feed one reading. epoch = 0 while the clock is not set.
    // Bags: active = valve open. Tank: active = pump running or air being used.
    void update(int sensor, float psi, float targetPsi, bool active,
                uint32_t nowMs, uint32_t epoch);

    LeakReport report(int sensor, float psi, uint32_t epoch) const;

    // True once after any baseline changed, meaning it needs storing
    bool takeDirty();

    static LeakLevel classify(float drop, uint32_t elapsedSec);

  private:
    struct Sensor {
        LeakBaseline base;
        LeakReport held;        // Leak seen before the last pressure change

        // Baseline that ended before the clock was set (e.g. the pumps started
        // at power-on). Judged once the time is known.
        bool pending;
        LeakBaseline pendingBase;
        float pendingPsi;
        uint32_t pendingMs;

        bool seen;              // Has had a first reading
        bool moving;            // Deliberate pressure change under way
        float target;
        uint32_t settledSinceMs;

        bool topUp;             // Automatic top-up under way
        float topUpStartPsi;
        uint32_t topUpStartMs;
        uint32_t lastActiveMs;
    };

    Sensor sensors[LEAK_NUM_SENSORS];
    bool dirty;
    bool fastMode;

    void endBaseline(Sensor& s, float psi, uint32_t nowMs, uint32_t epoch);
    static LeakReport evaluate(const LeakBaseline& base, float psi, uint32_t epoch);
};

#endif // LEAK_MONITOR_H
