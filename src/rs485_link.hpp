/*
 * RS485 link on the unmodified OwnTech driver (USART3, DMA1 channels 6/7,
 * driver-enable on PB14).
 *
 * Added here, outside the driver:
 *   - frame checks (CRC, ids, sequence, duplicates, stale frames) through
 *     mmc::wire and mmc::FollowerBus;
 *   - frame resynchronisation: the driver receives through a circular DMA of
 *     exactly one frame, so one lost or extra byte would shift every later
 *     frame. The alignment is checked at each control tick, while the bus is
 *     idle, and the DMA channel is re-armed when it is off;
 *   - SM1 transmits after a guard time measured from the control tick;
 *   - a Follower does not answer when its control task is not alive, so a
 *     stale sample is never put on the bus;
 *   - reception-time instrumentation (DWT).
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

#include "mmc/protocol.hpp"

namespace mmc::link {

struct Counters {
    uint32_t rx_blocks = 0;      /* 16-byte blocks delivered by the DMA      */
    uint32_t rx_errors = 0;      /* blocks rejected for any reason           */
    uint32_t crc_errors = 0;
    uint32_t id_errors = 0;      /* module id not physical in this build     */
    uint32_t token_errors = 0;   /* duplicate, stale, wrong round            */
    uint32_t echoes = 0;         /* own transmission heard back              */
    uint32_t uart_errors = 0;    /* overrun / framing / noise flags          */
    uint32_t resyncs = 0;        /* DMA re-armed after a misalignment        */
    uint32_t overflows = 0;
    uint32_t tx_frames = 0;
    uint32_t replies_withheld = 0; /* poll not answered: control task dead   */
};

struct Timing {
    /* Control tick -> end of the first / last frame received in the last
     * completed period, in DWT cycles; 0 = nothing received. */
    uint32_t first_cycles = 0;
    uint32_t last_cycles = 0;
    uint32_t first_max_cycles = 0;
    uint32_t last_max_cycles = 0;
    uint32_t isr_max_cycles = 0; /* longest receive interrupt               */
    uint32_t tx_delay_max_cycles = 0; /* SM1: tick -> transmit start         */
};

void init();

/* Start of a control period: publish the timing of the last period, check
 * UART error flags and the DMA frame alignment. */
void on_tick(uint32_t dwt_now);

bool pop_frame(wire::Frame& frame);

/* SM1 only. */
bool pop_master_sent(wire::Frame& frame);
bool send_master_frame(const wire::Frame& frame);

Counters counters();
Timing timing();
void reset_timing();

/* Monotonic count of every event that invalidates the current round. */
uint32_t transport_fault_count();

} // namespace mmc::link
