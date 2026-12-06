/*
 * Phase-shifted carrier PWM (PS-PWM) on the TWIST LEG2 half-bridge (HRTIM
 * timer C, "PWMC").
 *
 * HRTIM timer A (LEG1, "PWMA") is the phase-shift reference of the OwnTech
 * driver and cannot be shifted; the SYNC pulse of SM1 is derived from it.
 * LEG2 is therefore the leg whose carrier can take the module phase
 * (0, 72, ... deg in the upper arm, 36, 108, ... deg in the lower arm).
 * The duty cycle is continuous (0..1): there is no binary insertion command.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

namespace mmc::pspwm {

/* Configure the power stage: outputs stopped, duty 0, carrier phase set. */
void init();

/* Apply the local duty for this control period.
 *   valid        false: stop the outputs, report "no duty"
 *   drive_gates  true only in a Power round on a power-capable board.
 * In an image whose power stage is locked there is no gate-start code. */
void apply(float duty, bool valid, bool drive_gates);

/* Duty of the previous period as a wire code (65535 = none). */
uint16_t previous_duty_code();

} // namespace mmc::pspwm
