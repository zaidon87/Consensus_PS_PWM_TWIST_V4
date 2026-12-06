/*
 * Fault latch, gate state and the independent control-tick watchdog.
 *
 * The control task of a Follower is started by the hardware SYNC pulse of
 * SM1. If the pulse disappears, the control task simply stops running, so a
 * check placed inside the control task can never see the loss. The watchdog
 * here runs in its own thread on the kernel tick (SysTick), which does not
 * depend on HRTIM or on the SYNC line.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

namespace mmc::protection {

void init();

/* Stop every power output and record the gates as off. */
void stop_outputs();

/* Latch fault bits (wire::Fault) and stop the outputs. */
void trip(unsigned fault_bits);
unsigned latched();
/* Clear the latch. Refused while gates are on or the module is running. */
bool clear_latched();

bool gate_on();
void mark_gate_on();

/* Called at every control tick with the DWT time stamp of the tick. */
void control_tick(uint32_t dwt_now, bool running);

/* True while control ticks arrive (decided by the watchdog thread). */
bool tick_present();
/* True if the last control tick is recent enough for its sample to be sent. */
bool tick_fresh(uint32_t dwt_now);

unsigned tick_losses();     /* tick present -> absent transitions         */
unsigned watchdog_trips();  /* losses that latched a fault                */
unsigned tick_count();

} // namespace mmc::protection
