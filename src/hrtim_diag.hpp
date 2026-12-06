/*
 * HRTIM read-back and SYNC-pulse diagnostics.
 *
 * Nothing in this file enables a PWM output. It reads HRTIM and GPIO
 * registers and, on SM1 only, controls for how long the SYNC output pin (PB1)
 * is connected to the HRTIM synchronisation output.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

namespace mmc::hrtim_diag {

/* How SM1 emits the SYNC pulse (local patch in the vendored hrtim.c).
 *   Upstream: PB1 is connected to the HRTIM SYNC output for the duration of
 *             k_busy_wait(1) at the start of the HRTIM interrupt.
 *   Extended: PB1 stays connected until the next master-timer roll-over, so
 *             that exactly one pulse per control period reaches the pin. */
enum SyncMode : unsigned { Upstream = 0, Extended = 1 };

void init();

void set_sync_mode(SyncMode mode);
SyncMode sync_mode();

/* Console thread: register read-back. */
void print_registers();
} // namespace mmc::hrtim_diag
