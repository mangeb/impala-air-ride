#ifndef CALIBRATION_H
#define CALIBRATION_H

#include "config.h"

// Two-point calibration: correctedPsi = (rawPsi * gain) + offset

// Make zeroRaw read as 0 PSI
inline void calibrateZero(SensorCalibration& cal, float zeroRaw) {
    cal.offset = -zeroRaw * cal.gain;
}

// Make spanRaw read as refPsi while keeping the zero point where it is.
// Returns false if spanRaw is too close to zero to give a usable gain.
inline bool calibrateSpan(SensorCalibration& cal, float spanRaw, float refPsi) {
    float zeroRaw = -cal.offset / cal.gain;
    if (!(spanRaw - zeroRaw >= CAL_MIN_SPAN_PSI)) return false;
    cal.gain = refPsi / (spanRaw - zeroRaw);
    cal.offset = -zeroRaw * cal.gain;
    return true;
}

#endif // CALIBRATION_H
