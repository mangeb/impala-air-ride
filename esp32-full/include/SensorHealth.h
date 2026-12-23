#ifndef SENSOR_HEALTH_H
#define SENSOR_HEALTH_H

#include "config.h"

// Detects a shorted or disconnected pressure sensor from its divider voltage.
// A single noisy sample is dropped; a run of bad samples is a fault.
class SensorHealth {
  public:
    // Returns true if this sample is usable
    bool accept(float voltage) {
        if (voltage < SENSOR_FAULT_LOW_V || voltage > SENSOR_FAULT_HIGH_V) {
            goodCount = 0;
            if (badCount < SENSOR_FAULT_SAMPLES) badCount++;
            if (badCount >= SENSOR_FAULT_SAMPLES) fault = true;
            return false;
        }
        badCount = 0;
        if (fault && ++goodCount >= SENSOR_RECOVER_SAMPLES) {
            fault = false;
            goodCount = 0;
        }
        return true;
    }

    // Was the latest sample usable?
    bool lastGood() const { return badCount == 0; }

    void reset() { badCount = goodCount = 0; fault = false; }

    // Demo mode doesn't use the real sensors
    bool faulted() const { return fault && !demoMode; }

  private:
    uint8_t badCount = 0;
    uint8_t goodCount = 0;
    bool fault = false;
};

extern SensorHealth tankHealth;  // Defined in main.ino

#endif // SENSOR_HEALTH_H
