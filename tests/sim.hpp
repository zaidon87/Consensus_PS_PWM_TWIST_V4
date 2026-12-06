/*
 * Host-side bus simulation used by the tests. It runs the same Controller and
 * FollowerBus classes as the firmware, exchanges real encoded frames (CRC
 * included) and lets a test corrupt, drop, duplicate or replay them.
 *
 * This is a logic simulation: no timing, no electrical behaviour.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <array>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

#include "mmc/node.hpp"

namespace sim {

using mmc::wire::Frame;
using Bytes = std::array<uint8_t, mmc::wire::size>;

struct Board {
    explicit Board(const mmc::Config& c)
        : cfg(c), ctrl(c), bus(c.id, c.physical_mask)
    {
    }

    mmc::Config cfg;
    mmc::Controller ctrl;
    mmc::FollowerBus bus;

    /* Local measurement (what the ADC would deliver) */
    float v = 9.6f;
    float i = 0.0f;
    unsigned faults = 0;
    bool powered = true;  /* false: board absent / not running                */
    bool ticking = true;  /* false: control task not running (SYNC lost)      */
    mmc::Command command = mmc::None;

    std::vector<Frame> queue; /* frames collected for the next control step */
    unsigned rx_errors = 0;
    unsigned prev_errors = 0;
    uint16_t prev_duty = mmc::wire::no_duty;
    mmc::StepOutput out{};
    bool gates_on = false;

    Frame own(Frame f) const
    {
        f.id = static_cast<uint8_t>(cfg.id);
        f.v = mmc::wire::voltage_code(v);
        f.i = mmc::wire::current_code(i);
        f.flags = static_cast<uint8_t>(
            (faults & mmc::wire::fault_mask) |
            (cfg.power_capable() ? mmc::wire::power_ready_flag : 0U));
        f.duty_prev = prev_duty;
        return f;
    }
};

/* What happens to one transmission on its way to one receiver. */
enum class Wire { Deliver, Drop, Corrupt };

class Network {
public:
    std::vector<Board> boards;
    /* (sender id, receiver id, period) -> fate of that transmission */
    std::function<Wire(unsigned, unsigned, unsigned)> channel;
    /* Extra raw frames put on the bus right after the Master frame. */
    std::function<std::vector<Bytes>(unsigned)> inject;
    unsigned period = 0;

    Board& board(unsigned id)
    {
        for (Board& b : boards) {
            if (b.cfg.id == id) {
                return b;
            }
        }
        return boards.front();
    }

    /* One 400 us period: control step on every board, then the bus round. */
    void step()
    {
        Frame next{};
        bool send = false;
        for (Board& b : boards) {
            if (!b.powered || !b.ticking) {
                b.queue.clear();
                continue;
            }
            mmc::StepInput in{};
            in.frames = b.queue.data();
            in.frame_count = static_cast<unsigned>(b.queue.size());
            in.transport_clean = b.rx_errors == b.prev_errors;
            b.prev_errors = b.rx_errors;
            in.local_faults = b.faults;
            in.command = b.command;
            b.command = mmc::None;
            b.out = b.ctrl.step(in);
            b.queue.clear();
            if (b.out.trip_local_stop) {
                b.faults |= mmc::wire::LocalStop;
            }
            if (b.faults != 0) {
                b.out.run = false;
                b.out.drive_gates = false;
            }
            b.gates_on = b.out.drive_gates;
            b.prev_duty = b.out.run ? mmc::wire::duty_code(b.out.duty)
                                    : mmc::wire::no_duty;
            if (b.cfg.is_master() && b.out.send) {
                next = b.out.next;
                send = true;
            }
        }
        if (send) {
            Board& master = board(1);
            const Frame sent = master.own(next);
            master.queue.push_back(sent);
            transmit(sent, 1);
            if (inject) {
                for (const Bytes& raw : inject(period)) {
                    deliver_raw(raw, 0);
                }
            }
        }
        ++period;
    }

    void run(unsigned periods)
    {
        for (unsigned n = 0; n < periods; ++n) {
            step();
        }
    }

    /* Put a raw frame on the bus. The bus is half duplex: every receiver sees
     * one complete frame before the next transmission starts, so replies are
     * queued and delivered in transmission order. */
    void deliver_raw(const Bytes& raw, unsigned sender)
    {
        pending_.push_back({raw, sender});
        if (delivering_) {
            return;
        }
        delivering_ = true;
        for (std::size_t n = 0; n < pending_.size(); ++n) {
            const Bytes bytes = pending_[n].first;
            deliver_now(bytes, pending_[n].second);
        }
        pending_.clear();
        delivering_ = false;
    }

private:
    std::vector<std::pair<Bytes, unsigned>> pending_;
    bool delivering_ = false;

    void deliver_now(const Bytes& raw, unsigned sender)
    {
        for (Board& rx : boards) {
            if (!rx.powered || rx.cfg.id == sender) {
                continue;
            }
            Bytes bytes = raw;
            const Wire fate =
                channel ? channel(sender, rx.cfg.id, period) : Wire::Deliver;
            if (fate == Wire::Drop) {
                continue;
            }
            if (fate == Wire::Corrupt) {
                bytes[9] ^= 0x10;
            }
            receive(rx, bytes);
        }
    }

    void transmit(const Frame& f, unsigned sender)
    {
        Bytes raw{};
        if (!mmc::wire::encode(f, raw.data())) {
            return;
        }
        deliver_raw(raw, sender);
    }

    /* Mirrors the firmware receive interrupt. */
    void receive(Board& rx, const Bytes& bytes)
    {
        Frame f{};
        if (!mmc::wire::decode(bytes.data(), f)) {
            ++rx.rx_errors;
            return;
        }
        if (f.id == rx.cfg.id) {
            /* The simulated bus never echoes a board's own transmission, so a
             * frame carrying the receiver's id comes from somebody else. The
             * firmware makes the same decision by comparing with the bytes it
             * last transmitted. */
            ++rx.rx_errors;
            return;
        }
        if (rx.cfg.is_master()) {
            if (!rx.cfg.physical(f.id)) {
                ++rx.rx_errors; /* invalid module id */
                return;
            }
            rx.queue.push_back(f);
            return;
        }
        const mmc::FollowerBus::Result r = rx.bus.accept(f);
        if (r == mmc::FollowerBus::Rejected) {
            ++rx.rx_errors;
            return;
        }
        rx.queue.push_back(f);
        if (r == mmc::FollowerBus::AcceptedReply) {
            if (!rx.ticking) {
                return; /* control task dead: no reply with a stale sample */
            }
            const Frame reply = rx.own(rx.bus.master());
            rx.bus.reply_sent();
            rx.queue.push_back(reply);
            transmit(reply, rx.cfg.id);
        }
    }
};

inline mmc::Config config(unsigned id, uint16_t physical_mask, bool virtual_modules,
                          bool power_stage)
{
    mmc::Config c{};
    c.id = id;
    c.physical_mask = physical_mask;
    c.virtual_modules = virtual_modules;
    c.power_stage_enabled = power_stage;
    c.startup_ticks = 5;
    c.arming_ticks = 50;
    return c;
}

inline Network full_converter(bool power_stage)
{
    Network n;
    for (unsigned id = 1; id <= mmc::param::total; ++id) {
        n.boards.emplace_back(config(id, mmc::wire::all_mask, false, power_stage));
    }
    return n;
}

inline Network two_board_diagnostic(bool virtual_modules = true)
{
    Network n;
    for (unsigned id = 1; id <= 2; ++id) {
        mmc::Config c = config(id, 0x003, virtual_modules, false);
        c.allow_start = virtual_modules;
        n.boards.emplace_back(c);
    }
    return n;
}

/* Bring a network to a healthy Idle bus and start it. */
inline bool start(Network& n, unsigned settle = 40)
{
    n.run(settle);
    n.board(1).command = mmc::Arm;
    n.step();
    n.board(1).command = mmc::Start;
    n.step();
    n.run(4);
    return n.board(1).out.run;
}

} // namespace sim
