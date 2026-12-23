#include "Compressor.h"
#include "Outputs.h"
#include <EEPROM.h>

Compressor::Compressor(uint8_t p1Pin, uint8_t p2Pin)
    : pump1Pin(p1Pin),
      pump2Pin(p2Pin),
      currentMode(PUMP_AUTO),
      targetPressure(TANK_MAX_PSI),
      pump1On(false),
      pump2On(false),
      alternatePump(false),
      lastSwitchTime(0),
      filling(false),
      bothPumpsActive(false),
      wasRunning(false),
      runStart(0),
      runFault(false),
      pump1RuntimeMs(0),
      pump2RuntimeMs(0),
      lastRuntimeUpdate(0),
      lastEEPROMSave(0),
      lastSavedPump1Ms(0),
      lastSavedPump2Ms(0) {
}

void Compressor::begin() {
    // Ensure pumps are off at startup
    initOutput(pump1Pin);
    initOutput(pump2Pin);
    setPump1(false);
    setPump2(false);

    lastRuntimeUpdate = millis();

    // Load saved runtime from EEPROM
    loadRuntimeFromEEPROM();
}

void Compressor::stopNow() {
    filling = false;
    setPump1(false);
    setPump2(false);
}

void Compressor::update(float tankPressure, bool tankSensorFault) {
    // Update runtime counters
    updateRuntime();

    // Manual modes also stop at tank maximum, then return to automatic
    if (tankPressure >= TANK_MAX_PSI && currentMode != PUMP_AUTO && currentMode != PUMP_OFF) {
        Serial.println("[SAFETY] Tank at maximum - pumps back to AUTO");
        setMode(PUMP_AUTO);
    }

    // Never pump without a working tank sensor, or after a run-time fault
    if (tankSensorFault || runFault) {
        stopNow();
    } else switch (currentMode) {
        case PUMP_AUTO:
            runAutoMode(tankPressure);
            break;

        case PUMP_OFF:
            setPump1(false);
            setPump2(false);
            break;

        case PUMP_BOTH_ON:
            setPump1(true);
            setPump2(true);
            break;

        case PUMP_1_ONLY:
            setPump1(true);
            setPump2(false);
            break;

        case PUMP_2_ONLY:
            setPump1(false);
            setPump2(true);
            break;
    }

    // Limit continuous running: catches a stuck sensor, big leak or dead pump
    if (isRunning() && !wasRunning) {
        runStart = millis();
    } else if (isRunning() && millis() - runStart > PUMP_MAX_RUN_MS) {
        runFault = true;
        stopNow();
        Serial.println("[SAFETY] Pumps ran too long - turn pumps off and on to retry");
    }
    wasRunning = isRunning();

    // Periodically save runtime to EEPROM (every 5 minutes)
    if (millis() - lastEEPROMSave > 300000) {
        saveRuntimeToEEPROM();
        lastEEPROMSave = millis();
    }
}

void Compressor::runAutoMode(float tankPressure) {
    unsigned long currentTime = millis();

    // Hysteresis: start filling when below TANK_MIN_PSI, stop at targetPressure
    // This prevents rapid on/off cycling when pressure hovers near the target
    if (tankPressure >= targetPressure) {
        if (filling) {
            Serial.print("[PUMP] Tank full (");
            Serial.print(tankPressure, 1);
            Serial.println(" PSI) - pumps OFF");
            filling = false;
        }
        setPump1(false);
        setPump2(false);
        bothPumpsActive = false;
        return;
    }

    // Start a new fill cycle only when pressure drops below TANK_MIN_PSI
    if (!filling) {
        if (tankPressure < TANK_MIN_PSI) {
            filling = true;
            Serial.print("[PUMP] Tank below ");
            Serial.print(TANK_MIN_PSI, 0);
            Serial.print(" PSI (");
            Serial.print(tankPressure, 1);
            Serial.println(" PSI) - starting fill cycle");
        } else {
            // Between TANK_MIN_PSI and targetPressure, but not in a fill cycle
            // Don't start pumps — wait for pressure to drop below TANK_MIN_PSI
            setPump1(false);
            setPump2(false);
            return;
        }
    }

    // Hysteresis for dual/single pump threshold:
    // Turn both on when dropping below PUMP_BOTH_ON_THRESHOLD (70 PSI)
    // Switch to single when rising above PUMP_BOTH_OFF_THRESHOLD (75 PSI)
    if (tankPressure <= PUMP_BOTH_ON_THRESHOLD) {
        bothPumpsActive = true;
    } else if (tankPressure >= PUMP_BOTH_OFF_THRESHOLD) {
        bothPumpsActive = false;
    }

    // Active fill cycle: choose pump strategy based on pressure
    if (bothPumpsActive) {
        // Low pressure - run both pumps for maximum fill rate
        if (!pump1On || !pump2On) {
            Serial.print("[PUMP] Tank low (");
            Serial.print(tankPressure, 1);
            Serial.println(" PSI) - BOTH pumps ON");
        }
        setPump1(true);
        setPump2(true);
    } else {
        // Above threshold - alternate single pump to reduce wear
        if (currentTime - lastSwitchTime >= PUMP_SWITCH_INTERVAL) {
            alternatePump = !alternatePump;
            lastSwitchTime = currentTime;
            Serial.print("[PUMP] Alternating to P");
            Serial.print(alternatePump ? "2" : "1");
            Serial.print(" (tank=");
            Serial.print(tankPressure, 1);
            Serial.println(" PSI)");
        }

        if (alternatePump) {
            setPump1(false);
            setPump2(true);
        } else {
            setPump1(true);
            setPump2(false);
        }
    }
}

void Compressor::setMode(PumpMode mode) {
    if (mode != PUMP_OFF) runFault = false;
    if (mode != currentMode) {
        Serial.print("[PUMP] Mode changed to ");
        const char* names[] = {"AUTO", "OFF", "BOTH", "P1 ONLY", "P2 ONLY"};
        Serial.println(names[mode]);
        // Reset fill cycle when switching modes
        if (mode != PUMP_AUTO) {
            filling = false;
        }
    }
    currentMode = mode;
}

void Compressor::setTargetPressure(float psi) {
    if (psi > TANK_MAX_PSI) psi = TANK_MAX_PSI;
    if (psi < TANK_MIN_PSI) psi = TANK_MIN_PSI;
    targetPressure = psi;
}

void Compressor::setPump1(bool on) {
    if (on != pump1On) {
        Serial.print("[PUMP] P1 ");
        Serial.println(on ? "ON" : "OFF");
    }
    pump1On = on;
    driveOutput(pump1Pin, on);
}

void Compressor::setPump2(bool on) {
    if (on != pump2On) {
        Serial.print("[PUMP] P2 ");
        Serial.println(on ? "ON" : "OFF");
    }
    pump2On = on;
    driveOutput(pump2Pin, on);
}

const char* Compressor::getModeString() const {
    switch (currentMode) {
        case PUMP_AUTO:     return "AUTO";
        case PUMP_OFF:      return "OFF";
        case PUMP_BOTH_ON:  return "BOTH";
        case PUMP_1_ONLY:   return "P1";
        case PUMP_2_ONLY:   return "P2";
        default:            return "???";
    }
}

void Compressor::updateRuntime() {
    unsigned long currentTime = millis();
    unsigned long elapsed = currentTime - lastRuntimeUpdate;
    lastRuntimeUpdate = currentTime;

    if (demoMode) return;  // Simulated running isn't pump wear

    if (pump1On) {
        pump1RuntimeMs += elapsed;
    }
    if (pump2On) {
        pump2RuntimeMs += elapsed;
    }
}

void Compressor::loadRuntimeFromEEPROM() {
    // Check if EEPROM has valid data
    if (EEPROM.read(EEPROM_ADDR_MAGIC) == EEPROM_MAGIC) {
        float hours1, hours2;
        EEPROM.get(EEPROM_ADDR_PUMP1_HOURS, hours1);
        EEPROM.get(EEPROM_ADDR_PUMP2_HOURS, hours2);
        if (!isnan(hours1) && !isinf(hours1) && hours1 >= 0) {
            pump1RuntimeMs = (unsigned long)(hours1 * 3600000.0);
        }
        if (!isnan(hours2) && !isinf(hours2) && hours2 >= 0) {
            pump2RuntimeMs = (unsigned long)(hours2 * 3600000.0);
        }
        lastSavedPump1Ms = pump1RuntimeMs;
        lastSavedPump2Ms = pump2RuntimeMs;
    }
}

void Compressor::saveRuntimeToEEPROM() {
    // Only write if values actually changed since last save
    if (pump1RuntimeMs == lastSavedPump1Ms && pump2RuntimeMs == lastSavedPump2Ms) {
        return;
    }
    float hours1 = pump1RuntimeMs / 3600000.0;
    float hours2 = pump2RuntimeMs / 3600000.0;
    EEPROM.put(EEPROM_ADDR_PUMP1_HOURS, hours1);
    EEPROM.put(EEPROM_ADDR_PUMP2_HOURS, hours2);
    EEPROM.commit();
    lastSavedPump1Ms = pump1RuntimeMs;
    lastSavedPump2Ms = pump2RuntimeMs;
}

void Compressor::resetPump1Runtime() {
    pump1RuntimeMs = 0;
    saveRuntimeToEEPROM();
    Serial.println("Pump 1 runtime reset - maintenance complete");
}

void Compressor::resetPump2Runtime() {
    pump2RuntimeMs = 0;
    saveRuntimeToEEPROM();
    Serial.println("Pump 2 runtime reset - maintenance complete");
}
