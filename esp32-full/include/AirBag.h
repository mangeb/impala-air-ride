#ifndef AIRBAG_H
#define AIRBAG_H

#include <Arduino.h>
#include "config.h"
#include "SensorHealth.h"

// RideTech Big Red valve states
enum ValveState {
    VALVE_HOLD,     // Both solenoids OFF - bag holds pressure
    VALVE_INFLATE,  // Inflate solenoid ON - air from tank to bag
    VALVE_DEFLATE   // Deflate solenoid ON - air dumps to atmosphere
};

class AirBag {
  public:
    AirBag(uint8_t pressurePin, uint8_t inflatePin, uint8_t deflatePin, const char* name);

    void begin();
    void update();

    // Pressure reading (with smoothing)
    float readPressure();
    float readPressureSmoothed();  // Returns averaged reading
    float getPressure() const { return currentPressure; }

    // Valve control (RideTech Big Red - 2 solenoids per corner)
    void inflate();   // Open inflate solenoid (tank to bag)
    void deflate();   // Open deflate solenoid (bag to atmosphere)
    void hold();      // Close both solenoids (maintain pressure)

    void stopAndLock();  // Close both solenoids and make the current pressure the target
    void reseed();       // Refill the pressure buffer (after switching demo mode)

    // Hold-to-move control: stops by itself unless renewed
    void startManual(bool up);
    void renewManual();
    bool isManual() const { return manualActive; }

    // Shorted or disconnected pressure sensor
    bool isSensorFault() const { return health.faulted(); }

    // State checks
    ValveState getState() const { return state; }
    bool isInflating() const { return state == VALVE_INFLATE; }
    bool isDeflating() const { return state == VALVE_DEFLATE; }
    bool isHolding() const { return state == VALVE_HOLD; }
    bool isAtMinPressure() const { return currentPressure <= MIN_BAG_PSI; }
    bool isAtMaxPressure() const { return currentPressure >= MAX_BAG_PSI; }

    // Target pressure control
    // Automatic callers pass userRequest=false so they can't clear a solenoid timeout
    void setTargetPressure(float psi, bool userRequest = true);
    float getTargetPressure() const { return targetPressure; }

    // Solenoid timeout protection
    bool isSolenoidTimedOut() const { return solenoidTimedOut; }
    void resetSolenoidTimeout();
    unsigned long getSolenoidOnTime() const;

    const char* getName() const { return bagName; }

    // Calibration
    void setCalibration(const SensorCalibration& cal);
    const SensorCalibration& getCalibration() const { return calibration; }
    bool isCalibrated() const { return calibrated; }
    void resyncPressure();    // Re-read after a calibration change, without moving the bag
    float readRawPressure();  // Uncalibrated reading (for calibration UI)

  private:
    uint8_t pressureSensorPin;
    uint8_t inflateSolenoidPin;
    uint8_t deflateSolenoidPin;
    const char* bagName;

    float currentPressure;
    float targetPressure;
    ValveState state;

    // Solenoid timeout tracking
    unsigned long solenoidOnStartTime;
    bool solenoidTimedOut;
    unsigned long timeoutCooldownStart;

    // Hold-to-move state
    bool manualActive;
    unsigned long manualLastSeen;

    SensorHealth health;
    bool wasFaulted;

    void writeValves();

    // Pressure smoothing buffer
    float pressureBuffer[PRESSURE_SAMPLES];
    int bufferIndex;
    bool bufferFilled;

    // Calibration data
    SensorCalibration calibration;
    bool calibrated;

    float resistanceFromVoltage(float voltage);
    float resistanceToPsi(float resistance);
    float applyCalibration(float rawPsi);
    void checkSolenoidTimeout();
};

#endif // AIRBAG_H
