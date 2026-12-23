#include "LeakMonitor.h"
#include <math.h>
#include <string.h>

LeakMonitor::LeakMonitor() : dirty(false), fastMode(false) {
    clear(false);
}

void LeakMonitor::clear(bool fast) {
    memset(sensors, 0, sizeof(sensors));
    fastMode = fast;
    dirty = false;
}

void LeakMonitor::loadBaseline(int sensor, const LeakBaseline& stored) {
    if (stored.epoch < LEAK_MIN_EPOCH) return;
    if (!(stored.psi >= LEAK_MIN_SNAPSHOT_PSI && stored.psi <= 2 * SENSOR_MAX_PSI)) return; // Also rejects NaN
    sensors[sensor].base = stored;
}

void LeakMonitor::resetSensor(int sensor) {
    Sensor& s = sensors[sensor];
    if (s.base.epoch) dirty = true;
    s.base.epoch = 0;
    s.held.valid = false;
    s.pending = false;
}

void LeakMonitor::reset() {
    for (int i = 0; i < LEAK_NUM_SENSORS; i++) resetSensor(i);
}

bool LeakMonitor::takeDirty() {
    bool was = dirty;
    dirty = false;
    return was;
}

LeakLevel LeakMonitor::classify(float drop, uint32_t elapsedSec) {
    if (elapsedSec == 0) return LEAK_OK;
    float rate = drop * 3600.0f / elapsedSec;
    // Both the drop and the rate must be exceeded. Rate alone would turn a
    // fraction of a PSI of sensor noise into an alert soon after a baseline.
    if (drop >= LEAK_ALERT_DROP_PSI && rate >= LEAK_ALERT_RATE_PSI_HR) return LEAK_ALERT;
    if (drop >= LEAK_WARN_DROP_PSI && rate >= LEAK_WARN_RATE_PSI_HR &&
        elapsedSec >= LEAK_MIN_ELAPSED_SEC) return LEAK_WARN;
    return LEAK_OK;
}

LeakReport LeakMonitor::evaluate(const LeakBaseline& base, float psi, uint32_t epoch) {
    LeakReport r;
    r.valid = true;
    r.baselinePsi = base.psi;
    r.elapsed = epoch > base.epoch ? epoch - base.epoch : 0;
    float drop = base.psi - psi;
    r.level = classify(drop, r.elapsed);
    bool enoughData = r.elapsed >= LEAK_MIN_ELAPSED_SEC || r.level != LEAK_OK;
    r.rate = enoughData ? drop * 3600.0f / r.elapsed : 0.0f;
    return r;
}

LeakReport LeakMonitor::report(int sensor, float psi, uint32_t epoch) const {
    const Sensor& s = sensors[sensor];
    LeakReport none = { false, 0.0f, 0, 0.0f, LEAK_OK };
    if (epoch == 0) return none;

    LeakReport live = none;
    if (s.base.epoch) {
        // While a top-up is being measured, judge the pressure before it
        live = evaluate(s.base, s.topUp ? s.topUpStartPsi : psi, epoch);
    }
    if (s.held.valid && live.level != LEAK_ALERT) return s.held;
    return live;
}

// The pressure is about to change on purpose. Keep a leak found so far.
void LeakMonitor::endBaseline(Sensor& s, float psi, uint32_t nowMs, uint32_t epoch) {
    if (!s.base.epoch) return;
    if (epoch) {
        LeakReport r = evaluate(s.base, psi, epoch);
        if (r.level == LEAK_ALERT) s.held = r;
    } else {
        s.pending = true;
        s.pendingBase = s.base;
        s.pendingPsi = psi;
        s.pendingMs = nowMs;
    }
    s.base.epoch = 0;
    dirty = true;
}

void LeakMonitor::update(int sensor, float psi, float targetPsi, bool active,
                         uint32_t nowMs, uint32_t epoch) {
    Sensor& s = sensors[sensor];
    const bool isTank = (sensor == LEAK_SENSOR_TANK);
    const uint32_t settleMs = fastMode ? LEAK_SETTLE_DEMO_MS
                            : isTank   ? LEAK_SETTLE_TANK_MS
                                       : LEAK_SETTLE_BAG_MS;

    if (s.pending && epoch) {
        LeakReport r = evaluate(s.pendingBase, s.pendingPsi, epoch - (nowMs - s.pendingMs) / 1000);
        if (r.level == LEAK_ALERT) s.held = r;
        s.pending = false;
    }

    bool changed;
    if (!s.seen) {
        // After power-on the target is just the current pressure, so a new
        // target here does not mean the user changed anything.
        s.seen = true;
        s.settledSinceMs = nowMs;
        changed = active;
    } else {
        changed = fabsf(targetPsi - s.target) > 0.01f || (isTank && active);
    }
    s.target = targetPsi;

    if (changed) {
        endBaseline(s, s.topUp ? s.topUpStartPsi : psi, nowMs, epoch);
        s.topUp = false;
        s.moving = true;
        s.settledSinceMs = nowMs;
    }

    if (s.moving) {
        if (active) {
            s.settledSinceMs = nowMs;
            return;
        }
        if (nowMs - s.settledSinceMs < LEAK_TOPUP_END_MS) return;
        s.moving = false;
    }

    // Target unchanged but the valve opened: automatic top-up
    if (active) {
        if (!s.topUp) {
            s.topUp = true;
            s.topUpStartPsi = psi;
            s.topUpStartMs = nowMs;
        }
        s.lastActiveMs = nowMs;
    }
    if (s.topUp) {
        if (nowMs - s.topUpStartMs >= (fastMode ? LEAK_TOPUP_DEMO_MS : LEAK_TOPUP_MAX_MS)) {
            // Needs constant topping up: the bag cannot hold its pressure
            LeakReport r = { true, targetPsi, 0, 0.0f, LEAK_ALERT };
            if (s.base.epoch && epoch) {
                LeakReport live = evaluate(s.base, s.topUpStartPsi, epoch);
                r.elapsed = live.elapsed;
                r.rate = live.rate;
            }
            if (!s.held.valid) s.held = r;
        }
        if (active || nowMs - s.lastActiveMs < LEAK_TOPUP_END_MS) return;
        s.topUp = false;
        if (s.base.epoch) {
            s.base.psi += psi - s.topUpStartPsi; // Air added counts as air lost
            dirty = true;
        }
    }

    if (!epoch) return;

    if (s.base.epoch) {
        // Refresh a good baseline daily, so that a leak starting later is not
        // averaged over weeks. Also start over if the clock went backwards.
        bool stale = epoch - s.base.epoch >= LEAK_BASELINE_MAX_SEC &&
                     evaluate(s.base, psi, epoch).level == LEAK_OK;
        if (epoch < s.base.epoch || stale) {
            s.base.epoch = 0;
            dirty = true;
        }
    }
    if (!s.base.epoch && psi >= LEAK_MIN_SNAPSHOT_PSI && nowMs - s.settledSinceMs >= settleMs) {
        s.base.epoch = epoch;
        s.base.psi = psi;
        dirty = true;
    }
}
