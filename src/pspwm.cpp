/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include "pspwm.hpp"

#include <math.h>

#include "ShieldAPI.h"
#include "SpinAPI.h"

#include "app_config.hpp"
#include "protection.hpp"
#include "support/atomic.hpp"

namespace mmc::pspwm {

namespace {

support::atomic<uint32_t> prev_duty{wire::no_duty};

} // namespace

void init()
{
    shield.power.initBuck(ALL);
    shield.power.stop(ALL);
    shield.power.disconnectCapacitor(LEG1);
    shield.power.disconnectCapacitor(LEG2);
    shield.power.setDutyCycleMin(ALL, 0.0f);
    /* Hardware limit of the PWM stage (params.hpp: bootstrap supply). */
    shield.power.setDutyCycleMax(ALL, param::pwm_duty_max);
    /* PWMA is the HRTIM phase reference: never shifted. */
    spin.pwm.setAdcDecimation(PWMA, param::adc_decimation);
    spin.pwm.setAdcDecimation(PWMC, param::adc_decimation);
    shield.power.setDeadTime(LEG2, param::deadtime_ns, param::deadtime_ns);
    shield.power.setPhaseShift(LEG2, static_cast<int16_t>(app::node.phase_deg));
    shield.power.setDutyCycle(LEG2, 0.0f);
}

void apply(float duty, bool valid, bool drive_gates)
{
    if (!valid || protection::latched() != 0) {
        if (protection::gate_on()) {
            protection::stop_outputs();
        }
        prev_duty.store(wire::no_duty, support::memory_order_relaxed);
        return;
    }

    if constexpr (app::power_stage_enabled) {
        if (drive_gates) {
            shield.power.setDutyCycle(LEG2, fminf(duty, param::pwm_duty_max));
            if (!protection::gate_on()) {
                shield.power.start(LEG2);
                protection::mark_gate_on();
            }
        } else if (protection::gate_on()) {
            protection::stop_outputs();
        }
    } else {
        /* Power stage locked: the duty is computed and exchanged, never sent
         * to a gate driver. No output-enable call exists in this image. */
        (void)drive_gates;
    }

    prev_duty.store(wire::duty_code(duty), support::memory_order_relaxed);
}

uint16_t previous_duty_code()
{
    return static_cast<uint16_t>(prev_duty.load(support::memory_order_acquire));
}

} // namespace mmc::pspwm
