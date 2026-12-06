/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include "protection.hpp"

#include <zephyr/kernel.h>

#include "ShieldAPI.h"

#include "app_config.hpp"
#include "support/atomic.hpp"
#include "timing.hpp"

namespace mmc::protection {

namespace {

using support::atomic;
using support::memory_order_acquire;
using support::memory_order_relaxed;
using support::memory_order_release;

atomic<unsigned> latch{0};
atomic<unsigned> gate{0};
atomic<unsigned> ticks{0};
atomic<uint32_t> last_tick_dwt{0};
atomic<unsigned> was_running{0};
atomic<unsigned> present{0};
atomic<unsigned> losses{0};
atomic<unsigned> trips{0};

K_THREAD_STACK_DEFINE(watchdog_stack, 1024);
struct k_thread watchdog_thread;

constexpr unsigned poll_ms = 1;
constexpr unsigned missed_polls_limit = app::tick_timeout_us / 1000U;

/* Independent of HRTIM and of the SYNC input: paced by the kernel tick. */
void watchdog(void*, void*, void*)
{
    unsigned seen = ticks.load(memory_order_acquire);
    unsigned missed = 0;
    while (true) {
        k_sleep(K_MSEC(poll_ms));
        const unsigned count = ticks.load(memory_order_acquire);
        if (count != seen) {
            seen = count;
            missed = 0;
            present.store(1, memory_order_release);
            continue;
        }
        if (missed < missed_polls_limit) {
            ++missed;
            continue;
        }
        if (present.load(memory_order_acquire) == 0) {
            continue; /* already reported, or never started */
        }
        /* The control tick disappeared. No interrupt masking is used, so
         * the order matters: the latch is set first; once it is set the
         * control step can only stop the outputs, never start them. */
        present.store(0, memory_order_release);
        losses.fetch_add(1, memory_order_relaxed);
        const bool gates = gate.load(memory_order_acquire) != 0;
        const bool running = was_running.load(memory_order_acquire) != 0;
        if (gates || running) {
            /* Lost while operating: latched, needs an explicit clear. */
            latch.fetch_or(app::is_master ? wire::Watchdog
                                          : (wire::SyncLost |
                                             (gates ? wire::Watchdog : 0U)),
                           memory_order_release);
            trips.fetch_add(1, memory_order_relaxed);
            stop_outputs();
            was_running.store(0, memory_order_release);
        }
    }
}

} // namespace

void init()
{
    k_thread_create(&watchdog_thread, watchdog_stack,
                    K_THREAD_STACK_SIZEOF(watchdog_stack), watchdog, nullptr,
                    nullptr, nullptr, K_PRIO_COOP(2), 0, K_NO_WAIT);
}

void stop_outputs()
{
    shield.power.stop(ALL);
    gate.store(0, memory_order_release);
}

void trip(unsigned fault_bits)
{
    /* Latch first: with the latch set, the control step never starts the
     * outputs (pspwm::apply), whatever the interleaving. */
    latch.fetch_or(fault_bits & wire::fault_mask, memory_order_release);
    stop_outputs();
}

unsigned latched()
{
    return latch.load(memory_order_acquire);
}

bool clear_latched()
{
    const bool allowed = gate.load(memory_order_acquire) == 0 &&
                         was_running.load(memory_order_acquire) == 0;
    if (allowed) {
        latch.store(0, memory_order_release);
    }
    return allowed;
}

bool gate_on()
{
    return gate.load(memory_order_acquire) != 0;
}

void mark_gate_on()
{
    gate.store(1, memory_order_release);
}

void control_tick(uint32_t dwt_now, bool running)
{
    last_tick_dwt.store(dwt_now, memory_order_release);
    was_running.store(running ? 1U : 0U, memory_order_release);
    ticks.fetch_add(1, memory_order_release);
}

bool tick_present()
{
    return present.load(memory_order_acquire) != 0;
}

bool tick_fresh(uint32_t dwt_now)
{
    /* `present` bounds the age to a few milliseconds, so the 32-bit DWT
     * difference below cannot wrap. */
    return tick_present() &&
           static_cast<uint32_t>(dwt_now -
                                 last_tick_dwt.load(memory_order_acquire)) <
               timing::from_us(app::reply_freshness_us);
}

unsigned tick_losses()
{
    return losses.load(memory_order_relaxed);
}

unsigned watchdog_trips()
{
    return trips.load(memory_order_relaxed);
}

unsigned tick_count()
{
    return ticks.load(memory_order_relaxed);
}

} // namespace mmc::protection
