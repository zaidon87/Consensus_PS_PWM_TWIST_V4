/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include "rs485_link.hpp"

#include <string.h>

#include <stm32_ll_dma.h>
#include <stm32_ll_usart.h>
#include <zephyr/kernel.h>

#include "CommunicationAPI.h"

#include "app_config.hpp"
#include "measurements.hpp"
#include "protection.hpp"
#include "pspwm.hpp"
#include "support/atomic.hpp"
#include "support/spsc_queue.hpp"
#include "timing.hpp"

/* Interrupt context (unmodified OwnTech drivers):
 *   - RS485 receive: zero-latency interrupt. It preempts the control
 *     interrupt, irq_lock() does not mask it, and it must not call the kernel.
 *   - HRTIM control task: regular interrupt of priority 0.
 * Shared data therefore goes through lock-free queues and atomics only, and
 * nothing below calls the kernel. The transmit guard (app::tx_guard_us) keeps
 * the bus silent while the control steps run, so that a frame never arrives
 * in the middle of a control step; whether the guard is long enough must be
 * confirmed with the DWT figures on the boards (console command t). */

namespace mmc::link {

namespace {

using support::atomic;
using support::memory_order_relaxed;
using support::SpscQueue;
using wire::Frame;

/* DMA buffers of the driver. tx_bytes has one writer per role: the control
 * interrupt on SM1, the receive interrupt on a Follower. */
uint8_t tx_bytes[wire::size]{};
uint8_t rx_bytes[wire::size]{};
/* Copy of the last transmitted frame, to recognise its electrical echo. */
uint8_t last_tx[wire::size]{};
atomic<unsigned> last_tx_valid{0};

/* receive interrupt -> control interrupt: lock-free, single producer and
 * single consumer. */
SpscQueue<Frame, app::frame_queue_capacity> frame_queue;

atomic<uint32_t> n_rx_blocks{0};
atomic<uint32_t> n_rx_errors{0};
atomic<uint32_t> n_crc_errors{0};
atomic<uint32_t> n_id_errors{0};
atomic<uint32_t> n_token_errors{0};
atomic<uint32_t> n_echoes{0};
atomic<uint32_t> n_uart_errors{0};
atomic<uint32_t> n_resyncs{0};
atomic<uint32_t> n_overflows{0};
atomic<uint32_t> n_tx_frames{0};
atomic<uint32_t> n_withheld{0};

/* Reception timing relative to the control tick. */
atomic<uint32_t> tick_dwt{0};
atomic<uint32_t> cur_first{0};
atomic<uint32_t> cur_last{0};
atomic<uint32_t> t_first{0};
atomic<uint32_t> t_last{0};
atomic<uint32_t> t_first_max{0};
atomic<uint32_t> t_last_max{0};
atomic<uint32_t> t_isr_max{0};
atomic<uint32_t> t_tx_delay_max{0};

inline void count(atomic<uint32_t>& counter)
{
    counter.fetch_add(1, memory_order_relaxed);
}

inline void keep_max(atomic<uint32_t>& slot, uint32_t value)
{
    if (value > slot.load(memory_order_relaxed)) {
        slot.store(value, memory_order_relaxed);
    }
}

/* This board's frame: identity, latest coherent sample, fault flags,
 * power-ready capability and the duty of the previous period. */
Frame own(Frame frame)
{
    const uint32_t values = measurements::packed();
    frame.id = static_cast<uint8_t>(app::id);
    frame.v = static_cast<uint16_t>(values & 4095U);
    frame.i = static_cast<uint16_t>((values >> 12) & 4095U);
    frame.flags = static_cast<uint8_t>(
        (((values >> 24) | protection::latched()) & wire::fault_mask) |
        (app::config.power_capable() ? wire::power_ready_flag : 0U));
    frame.duty_prev = pspwm::previous_duty_code();
    return frame;
}

void enqueue_frame(const Frame& frame)
{
    if (!frame_queue.push(frame)) {
        count(n_overflows);
    }
}

bool transmit(const Frame& frame)
{
    if (!wire::encode(frame, tx_bytes)) {
        count(n_rx_errors);
        return false;
    }
    memcpy(last_tx, tx_bytes, wire::size);
    last_tx_valid.store(1, memory_order_relaxed);
    communication.rs485.startTransmission();
    count(n_tx_frames);
    return true;
}

#if MMC_MODULE_ID == 1
/* ---- SM1 ------------------------------------------------------------------ */

Frame master_sent{};
bool master_sent_pending = false;

void accept(const Frame& frame)
{
    if (!app::config.physical(frame.id)) {
        count(n_rx_errors);
        count(n_id_errors);
        return;
    }
    enqueue_frame(frame);
}

#else
/* ---- Follower: token logic, run in the receive interrupt ------------------ */

FollowerBus bus(app::id, app::physical_mask);

/* Control ticks since the last accepted SM1 frame. Incremented by the control
 * interrupt, cleared here (receive interrupt). A lost update only delays or
 * advances the re-synchronisation by one period. */
atomic<uint32_t> master_quiet_ticks{0};
atomic<uint32_t> n_master_resyncs{0};

void accept(const Frame& frame)
{
    if (master_quiet_ticks.load(memory_order_relaxed) >=
        app::master_silence_ticks) {
        /* SM1 was silent (or rejected) for 10 ms: it restarted. Accept its
         * new sequence numbers. */
        bus.forget_master();
        master_quiet_ticks.store(0, memory_order_relaxed);
        count(n_master_resyncs);
    }
    const FollowerBus::Result result = bus.accept(frame);
    if (result != FollowerBus::Rejected && frame.id == 1) {
        master_quiet_ticks.store(0, memory_order_relaxed);
    }
    if (result == FollowerBus::Rejected) {
        count(n_rx_errors);
        if (!app::config.physical(frame.id)) {
            count(n_id_errors);
        } else {
            count(n_token_errors);
        }
        return;
    }
    enqueue_frame(frame);
    if (result != FollowerBus::AcceptedReply) {
        return;
    }
    /* Never answer with a sample the control task has not refreshed: if the
     * hardware SYNC stopped, the board falls silent and SM1 sees it. */
    if (!protection::tick_fresh(timing::now())) {
        count(n_withheld);
        return;
    }
    const Frame reply = own(bus.master());
    if (transmit(reply)) {
        bus.reply_sent();
        enqueue_frame(reply);
    }
}
#endif

/* DMA receive interrupt of the driver: one 16-byte block is complete. */
void receive_callback()
{
    const uint32_t entered = timing::now();
    const uint32_t since_tick =
        entered - tick_dwt.load(memory_order_relaxed);
    if (cur_first.load(memory_order_relaxed) == 0) {
        cur_first.store(since_tick | 1U, memory_order_relaxed);
    }
    cur_last.store(since_tick | 1U, memory_order_relaxed);
    count(n_rx_blocks);

    Frame frame{};
    if (last_tx_valid.load(memory_order_relaxed) != 0 &&
        memcmp(rx_bytes, last_tx, wire::size) == 0) {
        count(n_echoes); /* this board's own transmission */
    } else if (!wire::decode(rx_bytes, frame)) {
        count(n_rx_errors);
        if (!wire::crc_ok(rx_bytes)) {
            count(n_crc_errors);
        }
    } else if (frame.id == app::id) {
        /* Valid frame with this board's id that this board did not send. */
        count(n_rx_errors);
        count(n_id_errors);
    } else {
        accept(frame);
    }
    keep_max(t_isr_max, static_cast<uint32_t>(timing::now() - entered));
}

/* Re-arm the circular receive DMA on a frame boundary. Called only while the
 * bus is idle. */
void rearm_receiver()
{
    LL_DMA_DisableChannel(DMA1, LL_DMA_CHANNEL_7);
    LL_USART_RequestRxDataFlush(USART3);
    LL_USART_ClearFlag_ORE(USART3);
    LL_USART_ClearFlag_FE(USART3);
    LL_USART_ClearFlag_NE(USART3);
    LL_DMA_SetDataLength(DMA1, LL_DMA_CHANNEL_7, wire::size);
    LL_DMA_ClearFlag_GI7(DMA1);
    LL_DMA_EnableChannel(DMA1, LL_DMA_CHANNEL_7);
}

} // namespace

void init()
{
    communication.rs485.configureCustom(tx_bytes, rx_bytes, wire::size,
                                        receive_callback,
                                        param::rs485_divider_baud,
                                        param::rs485_oversampling_8);
}

void on_tick(uint32_t dwt_now)
{
    /* Timing of the period that just ended. */
    const uint32_t first = cur_first.load(memory_order_relaxed);
    const uint32_t last = cur_last.load(memory_order_relaxed);
    cur_first.store(0, memory_order_relaxed);
    cur_last.store(0, memory_order_relaxed);
    t_first.store(first, memory_order_relaxed);
    t_last.store(last, memory_order_relaxed);
    keep_max(t_first_max, first);
    keep_max(t_last_max, last);
    tick_dwt.store(dwt_now, memory_order_relaxed);
#if MMC_MODULE_ID != 1
    master_quiet_ticks.store(master_quiet_ticks.load(memory_order_relaxed) + 1U,
                             memory_order_relaxed);
#endif

    /* Line errors since the last tick. */
    if (LL_USART_IsActiveFlag_ORE(USART3) || LL_USART_IsActiveFlag_FE(USART3) ||
        LL_USART_IsActiveFlag_NE(USART3)) {
        count(n_uart_errors);
        LL_USART_ClearFlag_ORE(USART3);
        LL_USART_ClearFlag_FE(USART3);
        LL_USART_ClearFlag_NE(USART3);
    }

    /* Frame resynchronisation. At the tick the round of the previous period
     * is over and the next one has not started (tx_guard_us), so the receive
     * DMA must sit exactly on a frame boundary. If it does not, bytes were
     * lost or inserted: re-arm it, unless a reception is in progress. */
    if (LL_DMA_GetDataLength(DMA1, LL_DMA_CHANNEL_7) != wire::size &&
        !LL_USART_IsActiveFlag_BUSY(USART3)) {
        rearm_receiver();
        count(n_resyncs);
    }
}

bool pop_frame(Frame& frame)
{
    return frame_queue.pop(frame);
}

#if MMC_MODULE_ID == 1
bool pop_master_sent(Frame& frame)
{
    if (!master_sent_pending) {
        return false;
    }
    master_sent_pending = false;
    frame = master_sent;
    return true;
}

/* Called at the end of the SM1 control step (control interrupt). */
bool send_master_frame(const Frame& request)
{
    /* Leave tx_guard_us after the control tick, so that every board has
     * finished its own control step before the round starts. Timed with the
     * DWT counter: no kernel call, and only the remainder of the guard that
     * the control step has not already used is waited. */
    const uint32_t guard = timing::from_us(app::tx_guard_us);
    const uint32_t start = tick_dwt.load(memory_order_relaxed);
    while (static_cast<uint32_t>(timing::now() - start) < guard) {
    }
    const Frame frame = own(request);
    keep_max(t_tx_delay_max, static_cast<uint32_t>(timing::now() - start));
    if (!transmit(frame)) {
        return false;
    }
    master_sent = frame;
    master_sent_pending = true;
    return true;
}
#else
bool pop_master_sent(Frame&)
{
    return false;
}

bool send_master_frame(const Frame&)
{
    return false;
}
#endif

Counters counters()
{
    Counters c{};
    c.rx_blocks = n_rx_blocks.load(memory_order_relaxed);
    c.rx_errors = n_rx_errors.load(memory_order_relaxed);
    c.crc_errors = n_crc_errors.load(memory_order_relaxed);
    c.id_errors = n_id_errors.load(memory_order_relaxed);
    c.token_errors = n_token_errors.load(memory_order_relaxed);
    c.echoes = n_echoes.load(memory_order_relaxed);
    c.uart_errors = n_uart_errors.load(memory_order_relaxed);
    c.resyncs = n_resyncs.load(memory_order_relaxed);
    c.overflows = n_overflows.load(memory_order_relaxed);
    c.tx_frames = n_tx_frames.load(memory_order_relaxed);
    c.replies_withheld = n_withheld.load(memory_order_relaxed);
    return c;
}

Timing timing()
{
    Timing t{};
    t.first_cycles = t_first.load(memory_order_relaxed);
    t.last_cycles = t_last.load(memory_order_relaxed);
    t.first_max_cycles = t_first_max.load(memory_order_relaxed);
    t.last_max_cycles = t_last_max.load(memory_order_relaxed);
    t.isr_max_cycles = t_isr_max.load(memory_order_relaxed);
    t.tx_delay_max_cycles = t_tx_delay_max.load(memory_order_relaxed);
    return t;
}

void reset_timing()
{
    t_first_max.store(0, memory_order_relaxed);
    t_last_max.store(0, memory_order_relaxed);
    t_isr_max.store(0, memory_order_relaxed);
    t_tx_delay_max.store(0, memory_order_relaxed);
}

uint32_t transport_fault_count()
{
    return n_rx_errors.load(memory_order_relaxed) +
           n_overflows.load(memory_order_relaxed) +
           n_uart_errors.load(memory_order_relaxed) +
           n_resyncs.load(memory_order_relaxed);
}

} // namespace mmc::link
