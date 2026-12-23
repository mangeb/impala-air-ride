/*
 * Air Ride Suspension Controller - ESP32 ADVANCED Version
 * 1964 Chevrolet Impala
 *
 * Enhanced features:
 * - Hold buttons for continuous inflate/deflate
 * - Target PSI display
 * - Saveable presets (EEPROM)
 * - Level mode (auto-match left/right)
 * - Watchdog timer
 * - Solenoid timeout protection
 * - Pressure smoothing
 * - OTA firmware updates
 * - Pump runtime tracking
 * - Tank lockout with hysteresis
 *
 * ESP32 with built-in WiFi - no shield required!
 */

#include <WiFi.h>
#include <WebServer.h>  // ESP32 built-in WebServer library
#include <EEPROM.h>
#include <ArduinoOTA.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include "config.h"
#include "AirBag.h"
#include "Compressor.h"
#include "AirRideWebServer.h"
#include "Outputs.h"

// ============================================
// GLOBAL OBJECTS
// ============================================

// RideTech Big Red: 2 solenoids per corner (inflate + deflate)
AirBag bags[NUM_BAGS] = {
    AirBag(FRONT_LEFT_PRESSURE_PIN,  FRONT_LEFT_INFLATE_PIN,  FRONT_LEFT_DEFLATE_PIN,  "FL"),
    AirBag(FRONT_RIGHT_PRESSURE_PIN, FRONT_RIGHT_INFLATE_PIN, FRONT_RIGHT_DEFLATE_PIN, "FR"),
    AirBag(REAR_LEFT_PRESSURE_PIN,   REAR_LEFT_INFLATE_PIN,   REAR_LEFT_DEFLATE_PIN,   "RL"),
    AirBag(REAR_RIGHT_PRESSURE_PIN,  REAR_RIGHT_INFLATE_PIN,  REAR_RIGHT_DEFLATE_PIN,  "RR")
};

Compressor compressor(PUMP_1_PIN, PUMP_2_PIN);

float tankPressure = 0.0;

// Runtime demo mode state (toggled via /demo endpoint)
bool demoMode = true;           // Start in demo mode; real outputs stay off until it is disabled
float simTankPressure = DEMO_TANK_PSI;

// Simulated leak state (toggled via /simleak endpoint)
int simLeakTarget = -1;         // -1=none, 0-3=bag index, 4=tank
float simLeakRate = SIM_LEAK_RATE_PSI_TICK;

AirRideWebServer webServer(bags, &compressor, &tankPressure);

unsigned long lastPressureRead = 0;

// ============================================
// FUNCTION PROTOTYPES
// ============================================

float readTankPressure();
float readTankPressureSmoothed();
void updateTargetTracking();
void printStatus();
void printHelp();
void processSerialCommand();
void stopAllBags();
void setupOTA();
void setupWatchdog();
void setupStallCutoff();
void reseedTank();

// Tank pressure smoothing
float tankPressureBuffer[PRESSURE_SAMPLES];
int tankBufferIndex = 0;
bool tankBufferFilled = false;

SensorHealth tankHealth;

// Tank sensor calibration (sensor index 0)
SensorCalibration tankCalibration = { 0.0, 1.0, REFERENCE_RESISTOR };
bool tankCalibrated = false;

// ============================================
// OUTPUT SAFETY
// ============================================

// Turn everything off and keep it off until something new is requested
void stopAllOutputs() {
    webServer.setLevelMode(LEVEL_OFF);
    for (int i = 0; i < NUM_BAGS; i++) {
        bags[i].stopAndLock();
    }
    compressor.stopNow();
}

void setDemoMode(bool enabled) {
    if (enabled == demoMode) return;

    stopAllOutputs();
    // Don't carry a forced-on pump mode or old fault across the switch
    if (compressor.getMode() != PUMP_OFF) compressor.setMode(PUMP_AUTO);
    if (enabled) {
        // Entering demo mode: initialize sim state from current readings
        simTankPressure = tankPressure > 0 ? tankPressure : DEMO_TANK_PSI;
    } else {
        simLeakTarget = -1;
    }
    demoMode = enabled;

    // Replace every reading and target, so simulated pressures
    // never become targets for the real bags
    reseedTank();
    for (int i = 0; i < NUM_BAGS; i++) {
        bags[i].reseed();
    }

    Serial.print("[DEMO] Simulation mode ");
    Serial.println(enabled ? "ENABLED" : "DISABLED");
}

// Runs outside the main loop. A blocked loop (stuck network write, hang) can't
// close valves itself, so cut the pins here. The loop re-asserts them on return.
volatile unsigned long lastLoopTime = 0;
const uint8_t OUTPUT_PINS[] = {
    FRONT_LEFT_INFLATE_PIN, FRONT_LEFT_DEFLATE_PIN, FRONT_RIGHT_INFLATE_PIN, FRONT_RIGHT_DEFLATE_PIN,
    REAR_LEFT_INFLATE_PIN, REAR_LEFT_DEFLATE_PIN, REAR_RIGHT_INFLATE_PIN, REAR_RIGHT_DEFLATE_PIN,
    PUMP_1_PIN, PUMP_2_PIN
};

void stallCutoff(void*) {
    unsigned long last = lastLoopTime;
    if (millis() - last > LOOP_STALL_CUTOFF_MS) {
        for (uint8_t pin : OUTPUT_PINS) digitalWrite(pin, RELAY_OFF);
    }
}

void setupStallCutoff() {
    lastLoopTime = millis();
    esp_timer_create_args_t args = {};
    args.callback = stallCutoff;
    args.name = "stall";
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, 100000));  // 100ms
}

// ============================================
// SETUP
// ============================================

void setup() {
    // Outputs off before anything else
    for (uint8_t pin : OUTPUT_PINS) initOutput(pin);

    Serial.begin(SERIAL_BAUD_RATE);
    delay(1000); // Give serial time to connect

    Serial.println("====================================");
    Serial.println("Air Ride Controller v3.0 (ESP32 ADV)");
    Serial.println("1964 Chevrolet Impala");
    Serial.println("====================================");

    // Initialize EEPROM
    EEPROM.begin(EEPROM_SIZE);
    Serial.println("EEPROM initialized");

    // Load sensor calibration before the first reading. Bags take their
    // startup target from it, so an uncalibrated reading would move them.
    webServer.loadCalibrationFromEEPROM();

    // Initialize all air bags
    for (int i = 0; i < NUM_BAGS; i++) {
        bags[i].begin();
    }
    Serial.println("Air bags initialized");

    // Initialize compressor
    compressor.begin();
    Serial.println("Compressor initialized");

    // Initialize WiFi web server
    webServer.begin();

    // Setup OTA updates
    setupOTA();

    // Setup watchdog timer
    setupWatchdog();

    // Initial tank reading
    reseedTank();

    // Check for maintenance warnings
    if (compressor.isMaintenanceDue()) {
        Serial.println("************************************");
        if (compressor.isPump1Overdue()) {
            Serial.println("WARNING: Pump 1 maintenance OVERDUE!");
        } else if (compressor.isPump1MaintenanceDue()) {
            Serial.println("NOTICE: Pump 1 maintenance due");
        }
        if (compressor.isPump2Overdue()) {
            Serial.println("WARNING: Pump 2 maintenance OVERDUE!");
        } else if (compressor.isPump2MaintenanceDue()) {
            Serial.println("NOTICE: Pump 2 maintenance due");
        }
        Serial.println("Use MR1 or MR2 to reset after service");
        Serial.println("************************************");
    }

    Serial.println("====================================");
    Serial.print("Demo/Simulation Mode: ");
    Serial.println(demoMode ? "ENABLED" : "DISABLED");
    Serial.println("System Ready");
    printHelp();
    setupStallCutoff();
}

// ============================================
// MAIN LOOP
// ============================================

void loop() {
    unsigned long currentTime = millis();
    lastLoopTime = currentTime;

    // Reset watchdog
    esp_task_wdt_reset();

    // Handle OTA updates
    ArduinoOTA.handle();

    // Handle WiFi clients
    webServer.update();

    // Read pressures at defined interval
    if (currentTime - lastPressureRead >= PRESSURE_READ_INTERVAL) {
        lastPressureRead = currentTime;

        // Update tank pressure (smoothed)
        tankPressureBuffer[tankBufferIndex] = readTankPressure();
        tankBufferIndex = (tankBufferIndex + 1) % PRESSURE_SAMPLES;
        tankPressure = readTankPressureSmoothed();

        // Update compressor (handles pump logic automatically)
        // Only run pump logic if pumps are enabled via override toggle
        if (!webServer.isPumpEnabled()) {
            compressor.setMode(PUMP_OFF);
        }
        compressor.update(tankPressure, tankHealth.faulted());

        // Update all bags (reads pressure, enforces safety limits, checks timeouts)
        for (int i = 0; i < NUM_BAGS; i++) {
            bags[i].update();
        }

        // Auto-adjust bags toward target pressure (for presets)
        updateTargetTracking();
    }

    // Process any serial commands
    if (Serial.available()) {
        processSerialCommand();
    }
}

// ============================================
// HELPER FUNCTIONS
// ============================================

void setupOTA() {
    ArduinoOTA.setHostname(OTA_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);

    ArduinoOTA.onStart([]() {
        // Stop everything now: the main loop doesn't run during an update
        stopAllOutputs();
        compressor.setMode(PUMP_OFF);
        Serial.println("OTA Update starting...");
    });

    ArduinoOTA.onEnd([]() {
        Serial.println("\nOTA Update complete!");
    });

    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        Serial.printf("OTA Progress: %u%%\r", (progress / (total / 100)));
    });

    ArduinoOTA.onError([](ota_error_t error) {
        Serial.printf("OTA Error[%u]: ", error);
        if (error == OTA_AUTH_ERROR) Serial.println("Auth Failed");
        else if (error == OTA_BEGIN_ERROR) Serial.println("Begin Failed");
        else if (error == OTA_CONNECT_ERROR) Serial.println("Connect Failed");
        else if (error == OTA_RECEIVE_ERROR) Serial.println("Receive Failed");
        else if (error == OTA_END_ERROR) Serial.println("End Failed");
    });

    ArduinoOTA.begin();
    Serial.println("OTA updates enabled");
}

void setupWatchdog() {
    // Initialize watchdog with timeout
    esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
    esp_task_wdt_add(NULL);
    Serial.print("Watchdog enabled (");
    Serial.print(WATCHDOG_TIMEOUT_S);
    Serial.println("s timeout)");
}

float readTankPressure() {
    if (demoMode) {
        // Simulate tank physics (ported from frontend simulation)

        // Natural tank decay (slow leak)
        simTankPressure -= SIM_TANK_DECAY_RATE;

        // Pump fill - when compressor is running, tank fills up
        if (compressor.isRunning()) {
            float efficiency = max(0.3f, 1.0f - (simTankPressure / 200.0f));
            float pumpCount = (compressor.isPump1Running() && compressor.isPump2Running()) ? 2.0f : 1.0f;
            float fillRate = SIM_PUMP_FILL_RATE * efficiency * pumpCount;
            simTankPressure += fillRate;
        }

        // Tank drain from active bag inflation
        for (int i = 0; i < NUM_BAGS; i++) {
            if (bags[i].isInflating()) {
                float deltaP = max(0.0f, simTankPressure - bags[i].getPressure());
                float drainRate = SIM_BAG_TANK_DRAIN * sqrt(deltaP);
                simTankPressure -= drainRate;
            }
        }

        // Apply simulated leak on tank
        if (simLeakTarget == 4) {
            simTankPressure -= simLeakRate;
        }

        // Clamp to valid range
        if (simTankPressure < 0) simTankPressure = 0;
        if (simTankPressure > SENSOR_MAX_PSI) simTankPressure = SENSOR_MAX_PSI;

        return simTankPressure;
    }

    // Uses the chip's factory ADC calibration (raw counts are not linear to 3.3V)
    float voltage = analogReadMilliVolts(TANK_PRESSURE_PIN) / 1000.0f;

    // Unusable sample: keep the last good pressure
    if (!tankHealth.accept(voltage)) {
        return tankPressure;
    }

    // Convert voltage to resistance (VDO resistance-based sensor)
    // Uses per-sensor calibrated reference resistor value
    float resistance;
    if (voltage >= ADC_REFERENCE_VOLTAGE - 0.01) {
        resistance = SENSOR_MAX_OHMS;
    } else if (voltage <= 0.01) {
        resistance = SENSOR_MIN_OHMS;
    } else {
        resistance = tankCalibration.refResistor * voltage / (ADC_REFERENCE_VOLTAGE - voltage);
    }

    // Clamp and convert resistance to PSI
    if (resistance < SENSOR_MIN_OHMS) resistance = SENSOR_MIN_OHMS;
    if (resistance > SENSOR_MAX_OHMS) resistance = SENSOR_MAX_OHMS;

    float rawPsi = ((resistance - SENSOR_MIN_OHMS) / (SENSOR_MAX_OHMS - SENSOR_MIN_OHMS)) * SENSOR_MAX_PSI;

    // Apply calibration: correctedPsi = (rawPsi * gain) + offset
    return (rawPsi * tankCalibration.gain) + tankCalibration.offset;
}

void reseedTank() {
    tankHealth.reset();
    if (!demoMode) {
        // Start from the first usable reading, not a leftover value
        tankPressure = 0.0;
        for (int i = 0; i < SENSOR_FAULT_SAMPLES; i++) {
            tankPressure = readTankPressure();
            if (tankHealth.lastGood()) break;
        }
    }
    for (int i = 0; i < PRESSURE_SAMPLES; i++) {
        tankPressureBuffer[i] = readTankPressure();
        delay(PRESSURE_SAMPLE_DELAY);
    }
    tankBufferIndex = 0;
    tankBufferFilled = true;
    tankPressure = readTankPressureSmoothed();
}

float readTankPressureSmoothed() {
    float sum = 0.0;
    int count = tankBufferFilled ? PRESSURE_SAMPLES : tankBufferIndex;

    if (count == 0) {
        return readTankPressure();
    }

    for (int i = 0; i < count; i++) {
        sum += tankPressureBuffer[i];
    }
    return sum / count;
}

void updateTargetTracking() {
    // Auto-adjust bags toward their target pressure
    // This enables preset functionality
    const float tolerance = 2.0;

    for (int i = 0; i < NUM_BAGS; i++) {
        float current = bags[i].getPressure();
        float target = bags[i].getTargetPressure();

        // Skip if solenoid is timed out, a button is held, or the sensor failed
        if (bags[i].isSolenoidTimedOut() || bags[i].isManual() || bags[i].isSensorFault()) {
            continue;
        }

        // Only auto-adjust if we have a meaningful target set
        if (target > 0 || bags[i].isInflating() || bags[i].isDeflating()) {
            if (current < target - tolerance) {
                if (!bags[i].isInflating() && !webServer.isTankLockout()) {
                    bags[i].inflate();
                }
            } else if (current > target + tolerance) {
                if (!bags[i].isDeflating()) {
                    bags[i].deflate();
                }
            } else {
                // At target - hold
                if (!bags[i].isHolding()) {
                    bags[i].hold();
                }
            }
        }
    }
}

void printStatus() {
    Serial.println("========== STATUS ==========");

    // Tank and compressor status
    Serial.print("Tank: ");
    Serial.print(tankPressure, 1);
    Serial.print(" PSI");
    if (tankHealth.faulted()) {
        Serial.print(" [SENSOR FAULT]");
    }
    if (compressor.isRunFault()) {
        Serial.print(" [PUMP RUN LIMIT]");
    }
    if (webServer.isTankLockout()) {
        Serial.print(" [LOCKOUT]");
    }
    Serial.print(" | Pumps: ");
    Serial.print(compressor.getModeString());
    Serial.print(" [");
    Serial.print(compressor.isPump1Running() ? "P1:ON" : "P1:off");
    Serial.print(" ");
    Serial.print(compressor.isPump2Running() ? "P2:ON" : "P2:off");
    Serial.print("] Target: ");
    Serial.print(compressor.getTargetPressure(), 0);
    Serial.println(" PSI");

    // Pump runtime
    Serial.print("Pump Runtime: P1=");
    Serial.print(compressor.getPump1RuntimeHours(), 1);
    Serial.print("h");
    if (compressor.isPump1Overdue()) {
        Serial.print(" [OVERDUE!]");
    } else if (compressor.isPump1MaintenanceDue()) {
        Serial.print(" [MAINT DUE]");
    }
    Serial.print(" P2=");
    Serial.print(compressor.getPump2RuntimeHours(), 1);
    Serial.print("h");
    if (compressor.isPump2Overdue()) {
        Serial.println(" [OVERDUE!]");
    } else if (compressor.isPump2MaintenanceDue()) {
        Serial.println(" [MAINT DUE]");
    } else {
        Serial.println();
    }

    // WiFi status
    Serial.print("WiFi: ");
    if (webServer.isConnected()) {
        Serial.print("AP Active - IP: ");
        Serial.println(webServer.getIP());
    } else {
        Serial.println("Not Ready");
    }

    // Level mode
    Serial.print("Level Mode: ");
    switch (webServer.getLevelMode()) {
        case LEVEL_OFF:   Serial.println("OFF"); break;
        case LEVEL_FRONT: Serial.println("FRONT"); break;
        case LEVEL_REAR:  Serial.println("REAR"); break;
        case LEVEL_ALL:   Serial.println("ALL"); break;
    }

    Serial.println("----------------------------");

    // Bag status
    for (int i = 0; i < NUM_BAGS; i++) {
        Serial.print(bags[i].getName());
        Serial.print(": ");
        Serial.print(bags[i].getPressure(), 1);
        Serial.print("/");
        Serial.print(bags[i].getTargetPressure(), 0);
        Serial.print(" PSI");

        if (bags[i].isSensorFault()) {
            Serial.print(" [SENSOR FAULT]");
        } else if (bags[i].isSolenoidTimedOut()) {
            Serial.print(" [TIMEOUT]");
        } else if (bags[i].isInflating()) {
            Serial.print(" [INFLATE]");
        } else if (bags[i].isDeflating()) {
            Serial.print(" [DEFLATE]");
        } else {
            Serial.print(" [hold]");
        }
        Serial.println();
    }
    Serial.println("============================");
}

void printHelp() {
    Serial.println("--- Commands ---");
    Serial.println("Bags:    I0-I3=inflate, D0-D3=deflate, H0-H3=hold, S=stop all");
    Serial.println("         T0###=set bag target (e.g. T080=FL to 80 PSI)");
    Serial.println("         (0=FL, 1=FR, 2=RL, 3=RR)");
    Serial.println("Presets: R0=Lay, R1=Cruise, R2=Max");
    Serial.println("Pumps:   PA=auto, PO=off, PB=both, P1=pump1, P2=pump2");
    Serial.println("         PE=enable/disable toggle, PT###=set target PSI");
    Serial.println("Level:   L0=off, L1=front, L2=rear, L3=all");
    Serial.println("Maint:   MR1=reset pump1, MR2=reset pump2 (after service)");
    Serial.println("Status:  ?=help, P=print status");
    Serial.print("WiFi: Connect to '");
    Serial.print(WIFI_SSID);
    Serial.print("' password '");
    Serial.print(WIFI_PASS);
    Serial.println("'");
    Serial.print("OTA: ");
    Serial.print(OTA_HOSTNAME);
    Serial.println(".local");
    Serial.println("----------------");
}

// Wait for next serial byte with timeout (non-blocking)
// Returns -1 if timeout, otherwise the byte read
int waitSerialByte(unsigned long timeoutMs = 100) {
    unsigned long start = millis();
    while (!Serial.available()) {
        if (millis() - start > timeoutMs) {
            return -1;
        }
        yield();  // Let other tasks run
    }
    return Serial.read();
}

void processSerialCommand() {
    char cmd = Serial.read();

    switch (cmd) {
        case 'I':
        case 'i': {
            int c = waitSerialByte();
            if (c < 0) break;
            int bagNum = c - '0';
            if (bagNum >= 0 && bagNum < NUM_BAGS) {
                if (!webServer.isTankLockout()) {
                    bags[bagNum].inflate();
                    Serial.print("Inflating ");
                    Serial.println(bags[bagNum].getName());
                } else {
                    Serial.println("Cannot inflate - tank pressure too low");
                }
            }
            break;
        }

        case 'D':
        case 'd': {
            int c = waitSerialByte();
            if (c < 0) break;
            int bagNum = c - '0';
            if (bagNum >= 0 && bagNum < NUM_BAGS) {
                bags[bagNum].deflate();
                Serial.print("Deflating ");
                Serial.println(bags[bagNum].getName());
            }
            break;
        }

        case 'H':
        case 'h': {
            int c = waitSerialByte();
            if (c < 0) break;
            int bagNum = c - '0';
            if (bagNum >= 0 && bagNum < NUM_BAGS) {
                bags[bagNum].stopAndLock();
                Serial.print("Holding ");
                Serial.println(bags[bagNum].getName());
            }
            break;
        }

        case 'S':
        case 's':
            stopAllBags();
            Serial.println("All bags stopped");
            break;

        case 'L':
        case 'l': {
            int c = waitSerialByte();
            if (c < 0) break;
            int mode = c - '0';
            if (mode >= 0 && mode <= 3) {
                webServer.setLevelMode((LevelMode)mode);
                Serial.print("Level mode: ");
                switch (mode) {
                    case 0: Serial.println("OFF"); break;
                    case 1: Serial.println("FRONT"); break;
                    case 2: Serial.println("REAR"); break;
                    case 3: Serial.println("ALL"); break;
                }
            }
            break;
        }

        case 'M':
        case 'm': {
            // Maintenance reset: MR1 or MR2
            int c = waitSerialByte();
            if (c < 0) break;
            char subCmd = (char)c;
            if (subCmd == 'R' || subCmd == 'r') {
                int c2 = waitSerialByte();
                if (c2 < 0) break;
                char pumpNum = (char)c2;
                if (pumpNum == '1') {
                    compressor.resetPump1Runtime();
                } else if (pumpNum == '2') {
                    compressor.resetPump2Runtime();
                } else {
                    Serial.println("Use MR1 or MR2 to reset pump maintenance");
                }
            }
            break;
        }

        case 'P':
        case 'p': {
            delay(10);
            if (Serial.available()) {
                char subCmd = Serial.read();
                switch (subCmd) {
                    case 'A':
                    case 'a':
                        compressor.setMode(PUMP_AUTO);
                        Serial.println("Pumps: AUTO mode");
                        break;
                    case 'O':
                    case 'o':
                        compressor.setMode(PUMP_OFF);
                        Serial.println("Pumps: OFF (manual override)");
                        break;
                    case 'B':
                    case 'b':
                        compressor.setMode(PUMP_BOTH_ON);
                        Serial.println("Pumps: BOTH ON (manual override)");
                        break;
                    case '1':
                        compressor.setMode(PUMP_1_ONLY);
                        Serial.println("Pumps: PUMP 1 only (manual override)");
                        break;
                    case '2':
                        compressor.setMode(PUMP_2_ONLY);
                        Serial.println("Pumps: PUMP 2 only (manual override)");
                        break;
                    case 'E':
                    case 'e': {
                        bool newState = !webServer.isPumpEnabled();
                        webServer.setPumpEnabled(newState);
                        if (!newState) {
                            compressor.setMode(PUMP_OFF);
                        } else {
                            compressor.setMode(PUMP_AUTO);
                        }
                        Serial.print("Pumps: ");
                        Serial.println(newState ? "ENABLED" : "DISABLED");
                        break;
                    }
                    case 'T':
                    case 't': {
                        int psi = 0;
                        while (Serial.available()) {
                            char c = Serial.peek();
                            if (c >= '0' && c <= '9') {
                                psi = psi * 10 + (Serial.read() - '0');
                            } else {
                                break;
                            }
                        }
                        if (psi > 0) {
                            compressor.setTargetPressure((float)psi);
                            Serial.print("Tank target set to ");
                            Serial.print(psi);
                            Serial.println(" PSI");
                        }
                        break;
                    }
                    default:
                        printStatus();
                        break;
                }
            } else {
                printStatus();
            }
            break;
        }

        case 'T':
        case 't': {
            // Set bag target: T<bag><psi> e.g. T080 = bag 0 target 80 PSI
            int c = waitSerialByte();
            if (c < 0) break;
            int bagNum = c - '0';
            if (bagNum >= 0 && bagNum < NUM_BAGS) {
                int psi = 0;
                delay(10); // Wait for digits
                while (Serial.available()) {
                    char c = Serial.peek();
                    if (c >= '0' && c <= '9') {
                        psi = psi * 10 + (Serial.read() - '0');
                    } else {
                        break;
                    }
                }
                if (psi >= (int)MIN_BAG_PSI && psi <= (int)MAX_BAG_PSI) {
                    bags[bagNum].setTargetPressure((float)psi);
                    // Start moving to target
                    float current = bags[bagNum].getPressure();
                    if (current < psi - 2.0) {
                        if (!webServer.isTankLockout()) {
                            bags[bagNum].inflate();
                        }
                    } else if (current > psi + 2.0) {
                        bags[bagNum].deflate();
                    } else {
                        bags[bagNum].hold();
                    }
                    Serial.print(bags[bagNum].getName());
                    Serial.print(" target set to ");
                    Serial.print(psi);
                    Serial.println(" PSI");
                } else {
                    Serial.print("Invalid PSI (0-");
                    Serial.print((int)MAX_BAG_PSI);
                    Serial.println(")");
                }
            } else {
                Serial.println("Invalid bag (0=FL, 1=FR, 2=RL, 3=RR)");
            }
            break;
        }

        case 'R':
        case 'r': {
            // Apply preset: R0=Lay, R1=Cruise, R2=Max
            int c = waitSerialByte();
            if (c < 0) break;
            int presetNum = c - '0';
            if (presetNum >= 0 && presetNum < NUM_PRESETS) {
                webServer.applyPreset(presetNum);
                Serial.print("Preset ");
                Serial.print(webServer.getPresetName(presetNum));
                Serial.println(" applied");
            } else {
                Serial.println("Invalid preset (0=Lay, 1=Cruise, 2=Max)");
            }
            break;
        }

        case '?':
            printHelp();
            break;

        case '\n':
        case '\r':
            break;

        default:
            break;
    }
}

void stopAllBags() {
    // Lock targets too, or target tracking reopens the valves
    webServer.setLevelMode(LEVEL_OFF);
    for (int i = 0; i < NUM_BAGS; i++) {
        bags[i].stopAndLock();
    }
}
