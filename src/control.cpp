/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include "control.hpp"

#include <zephyr/kernel.h>

#include "app_config.hpp"
#include "measurements.hpp"
#include "protection.hpp"
#include "pspwm.hpp"
#include "rs485_link.hpp"
#include "support/atomic.hpp"
#include "timing.hpp"

namespace mmc::control {

namespace {

using support::atomic;
using support::memory_order_acq_rel;
using support::memory_order_release;
using wire::Frame;

atomic<unsigned> command{None};

/* Control-step state: single context (the HRTIM interrupt). */
Controller controller(app::config);
Frame frames[app::frame_queue_capacity]{};
Frame master_sent{};
bool master_sent_valid = false;
uint32_t prev_transport_faults = 0;
bool last_run = false;

/* Written by the control interrupt only. The console thread copies it with a
 * sequence lock (no interrupt masking). */
Status shared{};
atomic<unsigned> shared_seq{0};

/* Diagnostic mean over one fundamental period (50 control periods). */
constexpr unsigned mean_window = static_cast<unsigned>(
    1000000.0f /
    (param::fundamental_hz * static_cast<float>(param::control_period_us)));
static_assert(mean_window == 50, "20 ms = 50 control periods of 400 us");
float mean_v_sum = 0.0f;
float mean_i_sum = 0.0f;
unsigned mean_count = 0;
atomic<unsigned> reset_max{0};

void body(uint32_t started)
{
    protection::control_tick(started, last_run);
    link::on_tick(started);
    measurements::acquire();

    /* Diagnostic: 20 ms mean of the local sample, as it goes on the bus. */
    if (measurements::fresh()) {
        const uint32_t sample = measurements::packed();
        mean_v_sum += wire::voltage(static_cast<uint16_t>(sample & 4095U));
        mean_i_sum +=
            wire::current(static_cast<uint16_t>((sample >> 12) & 4095U));
        if (++mean_count >= mean_window) {
            shared.vc_mean_v = mean_v_sum / static_cast<float>(mean_window);
            shared.i_arm_mean_a = mean_i_sum / static_cast<float>(mean_window);
            shared.mean_valid = true;
            mean_v_sum = 0.0f;
            mean_i_sum = 0.0f;
            mean_count = 0;
        }
    } else {
        shared.mean_valid = false;
        mean_v_sum = 0.0f;
        mean_i_sum = 0.0f;
        mean_count = 0;
    }

    /* ---- Frames of the period that just ended, in bus order ------------- */
    unsigned count = 0;
    if (app::is_master) {
        Frame sent{};
        bool fresh = false;
        while (link::pop_master_sent(sent)) {
            master_sent = sent;
            master_sent_valid = true;
            fresh = true;
        }
        /* Only a frame transmitted in the last period opens a round. */
        if (fresh) {
            frames[count++] = master_sent;
        }
    }
    Frame received{};
    while (link::pop_frame(received)) {
        if (count < app::frame_queue_capacity) {
            frames[count++] = received;
        }
    }

    const uint32_t transport_faults = link::transport_fault_count();

    StepInput in{};
    in.frames = frames;
    in.frame_count = count;
    in.transport_clean = transport_faults == prev_transport_faults;
    in.local_faults = measurements::flags() | protection::latched();
    in.command = static_cast<Command>(command.exchange(None, memory_order_acq_rel));
    prev_transport_faults = transport_faults;

    const StepOutput out = controller.step(in);

    if (out.trip_local_stop) {
        protection::trip(wire::LocalStop);
    }
    pspwm::apply(out.duty, out.run, out.drive_gates);
    last_run = out.run && protection::latched() == 0;

    if (app::is_master && out.send) {
        link::send_master_frame(out.next);
    }

    shared.out = out;
    shared.incomplete_rounds = controller.incomplete_rounds();
    shared.sequence_gaps = controller.sequence_gaps();
    shared.stale_periods = controller.stale_periods();
}

} // namespace

void step()
{
    const uint32_t started = timing::now();
    shared_seq.fetch_add(1, memory_order_release); /* odd: being written */
    body(started);
    /* On SM1 this includes the transmit guard wait (see rs485_link.cpp). */
    const uint32_t cycles = timing::now() - started;

    if (reset_max.exchange(0, memory_order_acq_rel) != 0) {
        shared.step_max_cycles = 0;
    }
    shared.step_cycles = cycles;
    if (cycles > shared.step_max_cycles) {
        shared.step_max_cycles = cycles;
    }
    if (cycles >= timing::from_us(param::control_period_us)) {
        /* The control step missed its period: latch a fault and stop. */
        ++shared.overruns;
        protection::trip(wire::Watchdog);
        controller.abort_run();
        pspwm::apply(0.0f, false, false);
        last_run = false;
    }
    shared_seq.fetch_add(1, memory_order_release); /* even: stable */
}

void request(Command value)
{
    command.store(value, memory_order_release);
}

Status status()
{
    Status copy{};
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        const unsigned before = shared_seq.load(support::memory_order_acquire);
        copy = shared;
        if ((before & 1U) == 0 &&
            before == shared_seq.load(support::memory_order_acquire)) {
            break;
        }
    }
    return copy;
}

void reset_timing()
{
    reset_max.store(1, memory_order_release);
}

} // namespace mmc::control
