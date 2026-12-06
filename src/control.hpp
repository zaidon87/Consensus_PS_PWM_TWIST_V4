/*
 * Control step (HRTIM critical task, every 400 us): measurements, round
 * assembly, mmc::Controller (lib/mmc_core, the code exercised by the host
 * tests), PS-PWM update and SM1 frame hand-off.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

#include "mmc/node.hpp"

namespace mmc::control {

struct Status {
    StepOutput out{};          /* result of the last control step           */
    unsigned incomplete_rounds = 0;
    unsigned sequence_gaps = 0;
    unsigned stale_periods = 0;
    unsigned overruns = 0;
    uint32_t step_cycles = 0;      /* DWT cycles of the last control step    */
    uint32_t step_max_cycles = 0;
    /* Mean of this board's own measurements over the last complete
     * fundamental period (20 ms). i_arm > 0: current charging the capacitor.
     * Diagnostic only; not used by the control law. */
    float vc_mean_v = 0.0f;
    float i_arm_mean_a = 0.0f;
    bool mean_valid = false;
};

void step();
void request(Command command);
Status status();
void reset_timing();

} // namespace mmc::control
