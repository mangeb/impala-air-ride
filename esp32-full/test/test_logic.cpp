#include "../include/LeakMonitor.h"
#include "../include/Calibration.h"
#include <math.h>
#include <stdio.h>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)
#define NEAR(a, b) CHECK(fabs((a) - (b)) < 0.05)

static const int TANK = LEAK_SENSOR_TANK;

// Drives one sensor with a simulated clock, one step per second
struct Rig {
    LeakMonitor m;
    int id;
    uint32_t ms, epoch;
    bool synced;
    float target;
    Rig(int sensor) : id(sensor), ms(1000), epoch(1700000000UL), synced(true), target(80) {}
    void step(float psi, bool active) {
        m.update(id, psi, target, active, ms, synced ? epoch : 0);
        ms += 1000; epoch++;
    }
    void hold(float psi, int sec) { for (int i = 0; i < sec; i++) step(psi, false); }
    LeakReport rep(float psi) { return m.report(id, psi, synced ? epoch : 0); }
};

static void testNoFalseAlarms() {
    // The original bug: a 0.3 PSI dip one minute after the baseline
    Rig r(0);
    r.hold(80, 299);
    CHECK(!r.rep(80).valid);
    r.hold(80, 2);
    CHECK(r.rep(80).valid);
    r.hold(80, 60);
    CHECK(r.rep(79.7f).level == LEAK_OK);
    CHECK(r.rep(79.7f).rate == 0);
    r.hold(80, 3600);
    CHECK(r.rep(78.5f).level == LEAK_OK);

    // Dropping the car on purpose is not a leak
    r.target = 0;
    r.step(80, true);
    for (int p = 70; p >= 0; p -= 10) r.step(p, true);
    r.hold(0, 4000);
    CHECK(!r.rep(0).valid);

    // Tank pressure used for inflating is not a leak
    Rig t(TANK);
    t.hold(150, 1801);
    CHECK(t.rep(150).valid);
    for (int p = 150; p > 110; p--) t.step(p, true);
    t.hold(110, 60);
    CHECK(!t.rep(110).valid);
}

static void testRealLeaks() {
    // 0.5 PSI/hr for 12 hours
    Rig r(0);
    r.hold(80, 301);
    r.epoch += 12 * 3600;
    LeakReport rep = r.rep(74);
    CHECK(rep.level == LEAK_ALERT);
    NEAR(rep.rate, 0.5);
    CHECK(r.rep(77).level == LEAK_WARN);

    // A leak stays visible after raising the car, until reset
    r.target = 100;
    r.step(74, true);
    r.hold(100, 400);
    rep = r.rep(100);
    CHECK(rep.level == LEAK_ALERT);
    NEAR(rep.baselinePsi, 80);
    r.m.reset();
    CHECK(!r.rep(100).valid);
    r.step(100, false); // Already settled: new baseline straight away
    CHECK(r.rep(100).valid);
    CHECK(r.rep(100).level == LEAK_OK);
}

static void testTopUpsDoNotHideLeak() {
    // Loses 2 PSI every 10 minutes and is topped up each time
    Rig r(0);
    r.hold(80, 301);
    for (int n = 0; n < 3; n++) {
        for (int i = 0; i < 600; i++) r.step(80 - i / 300.0f, false);
        r.step(78, true);
        r.hold(80, 5);
    }
    CHECK(r.rep(80).level == LEAK_ALERT);

    // Leaks so fast that the valve keeps opening
    Rig f(0);
    f.hold(80, 301);
    for (int i = 0; i < 40; i++) f.step(78, i % 2 == 0);
    CHECK(f.rep(78).level == LEAK_ALERT);

    // One normal top-up is fine
    Rig o(0);
    o.hold(80, 301);
    o.step(77.9f, true);
    o.hold(79, 600);
    CHECK(o.rep(79).level == LEAK_OK);
}

static void testPowerOff() {
    // Baseline restored at power-on, clock not set, pumps start immediately
    Rig r(TANK);
    r.synced = false;
    LeakBaseline base = { r.epoch - 10 * 3600, 150 };
    r.m.loadBaseline(TANK, base);
    r.step(90, true);
    CHECK(r.m.takeDirty());
    CHECK(r.m.getBaseline(TANK).epoch == 0);
    for (int i = 0; i < 120; i++) r.step(90 + i / 3.0f, true);
    CHECK(!r.rep(130).valid);
    r.synced = true;
    r.step(130, true);
    LeakReport rep = r.rep(130);
    CHECK(rep.level == LEAK_ALERT);
    NEAR(rep.rate, 6.0);

    // Bag: no alert when it held its pressure
    Rig b(0);
    LeakBaseline ok = { b.epoch - 10 * 3600, 80 };
    b.m.loadBaseline(0, ok);
    b.target = 79;
    b.step(79, false);
    CHECK(b.rep(79).valid);
    CHECK(b.rep(79).level == LEAK_OK);

    // Garbage in EEPROM is ignored
    LeakBaseline bad = { 0xFFFFFFFFUL, NAN };
    b.m.clear(false);
    b.m.loadBaseline(0, bad);
    CHECK(b.m.getBaseline(0).epoch == 0);
}

static void testBaselineRefresh() {
    Rig r(0);
    r.hold(80, 301);
    r.m.takeDirty();
    uint32_t first = r.m.getBaseline(0).epoch;
    r.epoch += 25 * 3600;
    r.step(79.5f, false);
    CHECK(r.m.getBaseline(0).epoch > first);
    CHECK(r.m.takeDirty());
    // Clock set back
    r.epoch -= 5 * 3600;
    r.step(79.5f, false);
    CHECK(r.m.getBaseline(0).epoch <= r.epoch);
    // Low pressure is not monitored
    Rig low(1);
    low.hold(3, 1000);
    CHECK(!low.rep(3).valid);
}

static void testCalibration() {
    // Sensor that reads 3 at zero and 85 at a true 80 PSI
    SensorCalibration c = { 0, 1, 100 };
    calibrateZero(c, 3);
    CHECK(calibrateSpan(c, 85, 80));
    NEAR(3 * c.gain + c.offset, 0);
    NEAR(85 * c.gain + c.offset, 80);
    CHECK(!calibrateSpan(c, 5, 80));
}

int main() {
    testNoFalseAlarms();
    testRealLeaks();
    testTopUpsDoNotHideLeak();
    testPowerOff();
    testBaselineRefresh();
    testCalibration();
    printf(failures ? "%d check(s) failed\n" : "All tests passed\n", failures);
    return failures ? 1 : 0;
}
