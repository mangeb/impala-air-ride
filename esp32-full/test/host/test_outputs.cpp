// Runs the real firmware against a simulated board and checks the output pins.
#include <Arduino.h>
#include <WebServer.h>

unsigned long mockMillis = 0;
int pinLevel[64], pinIsOutput[64], adc[64];
bool sawOnGlitch = false;
MockSerial Serial;
WebServer* WebServer::instance = nullptr;

#include "../../src/main.ino"

MockWiFi WiFi;
MockEEPROM EEPROM;
MockOTA ArduinoOTA;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { failures++; printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static bool on(int pin) { return pinLevel[pin] == RELAY_ON; }
static bool anyOn() { for (uint8_t p : OUTPUT_PINS) if (on(p)) return true; return false; }
static void setPsi(int pin, float psi) {
    float r = 10 + psi / 150 * 170;
    adc[pin] = lround(3300 * r / (100 + r));
}
static void setAll(float bagsPsi, float tankPsi) {
    for (int p = FRONT_LEFT_PRESSURE_PIN; p <= REAR_RIGHT_PRESSURE_PIN; p++) setPsi(p, bagsPsi);
    setPsi(TANK_PRESSURE_PIN, tankPsi);
}
static void run(unsigned long ms) {
    for (unsigned long end = mockMillis + ms; mockMillis < end; mockMillis += 10) { loop(); stallCutoff(nullptr); }
}
static String get(const char* u) { return WebServer::instance->get(u); }
static void serial(const char* s) { while (*s) Serial.in.push_back(*s++); run(50); }

// Back to a quiet, real-sensor state
static void fresh(float bagsPsi = 60, float tankPsi = 130) {
    setAll(bagsPsi, tankPsi);
    setDemoMode(true);
    setDemoMode(false);
    if (!webServer.isPumpEnabled()) get("/po");
    compressor.setMode(PUMP_AUTO);
    run(3000);
    CHECK(!anyOn());
}

int main() {
    setAll(60, 130);
    setup();

    puts("boot: no relay pulse, demo mode on");
    CHECK(!sawOnGlitch);
    CHECK(demoMode);

    puts("demo mode: simulated movement never reaches the pins");
    get("/p?n=2");
    bool simulatedMove = false;
    for (int i = 0; i < 3000; i++) { run(10); simulatedMove |= bags[0].isInflating(); CHECK(!anyOn()); }
    CHECK(simulatedMove);
    serial("PB"); run(500);
    CHECK(!anyOn());

    puts("leaving demo: nothing moves, targets come from real sensors");
    setAll(20, 130);
    get("/demo");
    run(3000);
    CHECK(!anyOn());
    CHECK(fabs(bags[0].getTargetPressure() - 20) < 1);

    puts("held button: stays open while refreshed, closes when refresh stops");
    fresh();
    get("/b?n=0&d=1");
    CHECK(on(FRONT_LEFT_INFLATE_PIN));
    for (int i = 0; i < 20; i++) { run(300); get("/hb?m=1"); }
    CHECK(on(FRONT_LEFT_INFLATE_PIN));
    run(MANUAL_HOLD_TIMEOUT_MS + 200);
    CHECK(!anyOn());
    get("/hb?m=1"); run(500);
    CHECK(!anyOn());  // A late refresh must not reopen it

    puts("held button: release closes the valve and stays closed");
    fresh();
    get("/b?n=1&d=-1"); run(300);
    CHECK(on(FRONT_RIGHT_DEFLATE_PIN));
    get("/bh?n=1");
    CHECK(!anyOn());
    run(1000);
    CHECK(!anyOn());

    puts("held button: 30 second solenoid limit still applies");
    fresh();
    get("/b?n=0&d=1");
    for (int i = 0; i < 110; i++) { run(300); get("/hb?m=1"); }
    CHECK(!anyOn());

    puts("presets: move to target, then stop");
    fresh();
    get("/p?n=1"); run(300);
    CHECK(on(FRONT_LEFT_INFLATE_PIN) && on(REAR_LEFT_DEFLATE_PIN));
    setPsi(FRONT_LEFT_PRESSURE_PIN, 80); setPsi(FRONT_RIGHT_PRESSURE_PIN, 80);
    setPsi(REAR_LEFT_PRESSURE_PIN, 50); setPsi(REAR_RIGHT_PRESSURE_PIN, 50);
    run(1000);
    CHECK(!anyOn());

    puts("stop all: tracking does not reopen the valves");
    fresh();
    get("/p?n=2"); run(300);
    CHECK(anyOn());
    serial("S"); run(1000);
    CHECK(!anyOn());

    puts("tank sensor shorted or unplugged: pumps off, inflation blocked");
    for (int bad : {0, 3100}) {
        fresh();
        setPsi(TANK_PRESSURE_PIN, 90); run(1000);
        CHECK(on(PUMP_1_PIN) || on(PUMP_2_PIN));
        adc[TANK_PRESSURE_PIN] = bad;
        run(1500);
        CHECK(!on(PUMP_1_PIN) && !on(PUMP_2_PIN));
        CHECK(get("/s").find("\"sensorFaults\":[true,false") != std::string::npos);
        serial("PB"); run(500);
        CHECK(!on(PUMP_1_PIN) && !on(PUMP_2_PIN));
        get("/b?n=0&d=1"); run(100);
        CHECK(!on(FRONT_LEFT_INFLATE_PIN));
    }

    puts("bag sensor fault: preset skips that bag, held Drop still works");
    fresh();
    adc[FRONT_LEFT_PRESSURE_PIN] = 0;
    run(1000);
    get("/p?n=2"); run(200);
    CHECK(!on(FRONT_LEFT_INFLATE_PIN) && !on(FRONT_LEFT_DEFLATE_PIN));
    CHECK(on(FRONT_RIGHT_INFLATE_PIN));
    get("/b?n=0&d=1"); run(100);
    CHECK(!on(FRONT_LEFT_INFLATE_PIN));
    get("/b?n=0&d=-1"); run(100);
    CHECK(on(FRONT_LEFT_DEFLATE_PIN));
    run(MANUAL_HOLD_TIMEOUT_MS + 200);
    CHECK(!on(FRONT_LEFT_DEFLATE_PIN));

    puts("one noisy sample is ignored");
    fresh();
    adc[FRONT_LEFT_PRESSURE_PIN] = 0; run(100); setPsi(FRONT_LEFT_PRESSURE_PIN, 60);
    run(1000);
    CHECK(!bags[0].isSensorFault() && !anyOn());

    puts("pump run limit latches, then clears when pumps are toggled");
    fresh();
    setPsi(TANK_PRESSURE_PIN, 90); run(1000);
    CHECK(on(PUMP_1_PIN) || on(PUMP_2_PIN));
    run(PUMP_MAX_RUN_MS + 1000);
    CHECK(!on(PUMP_1_PIN) && !on(PUMP_2_PIN) && compressor.isRunFault());
    run(60000);
    CHECK(!on(PUMP_1_PIN) && !on(PUMP_2_PIN));
    get("/po"); run(300); get("/po"); run(300);
    CHECK(on(PUMP_1_PIN) || on(PUMP_2_PIN));

    puts("manual pump mode stops at tank maximum");
    fresh();
    serial("PB"); run(300);
    CHECK(on(PUMP_1_PIN) && on(PUMP_2_PIN));
    setPsi(TANK_PRESSURE_PIN, 151); run(1000);
    CHECK(!on(PUMP_1_PIN) && !on(PUMP_2_PIN));

    puts("pumps stop with a tank sender that reads 5% low");
    fresh();
    setPsi(TANK_PRESSURE_PIN, 90); run(1000);
    CHECK(on(PUMP_1_PIN) || on(PUMP_2_PIN));
    setPsi(TANK_PRESSURE_PIN, 150 * 0.95); run(1000);
    CHECK(!on(PUMP_1_PIN) && !on(PUMP_2_PIN));

    puts("same preset again retries after a solenoid timeout");
    fresh();
    get("/p?n=2"); run(SOLENOID_TIMEOUT_MS + 1000);
    CHECK(!anyOn() && bags[0].isSolenoidTimedOut());
    run(5000);
    CHECK(!anyOn());  // Never retries by itself
    get("/p?n=2"); run(300);
    CHECK(on(FRONT_LEFT_INFLATE_PIN) && on(REAR_RIGHT_INFLATE_PIN));
    run(SOLENOID_TIMEOUT_MS + 1000);
    CHECK(!anyOn());  // The retry has the same limit

    puts("level mode cannot clear a solenoid timeout");
    fresh();
    setPsi(FRONT_LEFT_PRESSURE_PIN, 40);
    get("/l?m=1");
    for (int i = 0; i < 400; i++) { run(100); setPsi(FRONT_RIGHT_PRESSURE_PIN, 60 + (i % 5)); }
    CHECK(!on(FRONT_LEFT_INFLATE_PIN));

    puts("stalled loop: outputs cut, then restored when it returns");
    fresh();
    get("/p?n=2"); run(200);
    CHECK(on(FRONT_LEFT_INFLATE_PIN));
    mockMillis += LOOP_STALL_CUTOFF_MS + 100;
    stallCutoff(nullptr);
    CHECK(!anyOn());
    run(300);
    CHECK(on(FRONT_LEFT_INFLATE_PIN));

    puts("leak monitor: a long held button is not a leak");
    get("/time?t=1790000000");
    for (bool demo : {true, false}) {
        fresh();
        if (demo) setDemoMode(true);
        run(6000);
        get("/b?n=0&d=1");
        for (int i = 0; i < 90; i++) { run(300); get("/hb?m=1"); }
        get("/bh?n=0"); run(3000);
        CHECK(get("/leak").find("\"status\":[2") == std::string::npos);
    }

    puts("leak monitor: a sensor fault is not a leak");
    fresh();
    run(LEAK_SETTLE_BAG_MS + 5000);
    CHECK(get("/leak").find("\"snapshot\":[60") != std::string::npos);
    adc[FRONT_LEFT_PRESSURE_PIN] = 0;
    setDemoMode(true); run(100); setDemoMode(false);  // Reads 0 PSI from here, as after a restart
    run(3000);
    CHECK(bags[0].isSensorFault());
    CHECK(get("/leak").find("\"status\":[2") == std::string::npos);

    puts("calibration: a resting bag does not move");
    fresh();
    get("/cal?s=1&o=8"); run(2000);
    CHECK(!anyOn() && fabs(bags[0].getPressure() - 68) < 1);
    get("/calreset?s=1");

    puts("wireless update: everything off immediately");
    fresh();
    setPsi(TANK_PRESSURE_PIN, 90); run(500);
    CHECK(on(PUMP_1_PIN) || on(PUMP_2_PIN));
    ArduinoOTA.start();
    CHECK(!anyOn());

    printf(failures ? "\n%d checks FAILED\n" : "\nAll checks passed\n", failures);
    return failures != 0;
}
