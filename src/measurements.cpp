/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include "measurements.hpp"

#include <math.h>

#include "ShieldAPI.h"
#include "SpinAPI.h"

#include "app_config.hpp"
#include "protection.hpp"
#include "support/atomic.hpp"

namespace mmc::measurements {

namespace {

/* Until the first acquisition the sample is flagged as a sensor fault. */
support::atomic<uint32_t> sample{static_cast<uint32_t>(wire::Sensor) << 24};
support::atomic<unsigned> is_fresh{0};

} // namespace

void init()
{
    shield.sensors.enableDefaultTwistSensors();
    /* Coefficients measured on this very board, if any (include/boards.hpp).
     * Without them the OwnTech default conversion stays in effect and the
     * power stage of this board is locked. */
    if (app::calibration_valid) {
        const boards::Calibration& cal = app::board.calibration;
        shield.sensors.setConversionParametersLinear(V_HIGH, cal.v_high_gain,
                                                     cal.v_high_offset);
        shield.sensors.setConversionParametersLinear(I2_LOW, cal.i2_low_gain,
                                                     cal.i2_low_offset);
    }
}

void acquire()
{
    uint8_t voltage_status = 0;
    uint8_t current_status = 0;
    float voltage = shield.sensors.getLatestValue(V_HIGH, &voltage_status);
    float current = -shield.sensors.getLatestValue(I2_LOW, &current_status);

    const bool ok =
        voltage_status == DATA_IS_OK && current_status == DATA_IS_OK &&
        isfinite(voltage) && isfinite(current) && voltage != NO_VALUE &&
        current != -NO_VALUE &&
        voltage >= -param::negative_voltage_tolerance_v;

    unsigned fault = 0;
    if (!ok) {
        fault |= wire::Sensor;
    } else {
        bool over = voltage > param::capacitor_overvoltage_v ||
                    fabsf(current) > param::arm_overcurrent_a;
        if (protection::gate_on() &&
            voltage < param::running_undervoltage_v) {
            over = true;
        }
        if (over) {
            fault |= wire::Overlimit;
        }
    }

    if (!ok) {
        voltage = 0.0f;
        current = 0.0f;
    }
    if (voltage < 0.0f) {
        voltage = 0.0f;
    }

    const uint32_t value =
        wire::voltage_code(voltage) |
        (static_cast<uint32_t>(wire::current_code(current)) << 12) |
        (static_cast<uint32_t>(fault) << 24);
    sample.store(value, support::memory_order_release);
    is_fresh.store(ok ? 1U : 0U, support::memory_order_relaxed);
}

uint32_t packed()
{
    return sample.load(support::memory_order_acquire);
}

unsigned flags()
{
    return (packed() >> 24) & 0xffU;
}

bool fresh()
{
    return is_fresh.load(support::memory_order_relaxed) != 0;
}

} // namespace mmc::measurements
