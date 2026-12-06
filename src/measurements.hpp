/*
 * Local measurements of one submodule on TWIST V1.4.2:
 *   capacitor voltage = V_HIGH
 *   arm current       = -I2_LOW   (current sensor of LEG2, the leg in use)
 * The sign of the current is the convention of the CVB_dencentralized
 * infrastructure; it has NOT been verified on these boards.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

namespace mmc::measurements {

void init();

/* Take the latest ADC values, check them and publish one coherent sample. */
void acquire();

/* One coherent sample: bits 0..11 voltage code, 12..23 current code,
 * 24..31 fault flags (wire::Sensor, wire::Overlimit). */
uint32_t packed();
unsigned flags();
bool fresh();

} // namespace mmc::measurements
