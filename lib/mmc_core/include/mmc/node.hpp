/*
 * Behaviour of one board, free of hardware access:
 *   FollowerBus  token logic executed for every received frame
 *   Controller   what the board does once per 400 us control period
 *
 * The firmware feeds these classes from the RS485 driver and the ADC; the
 * host tests feed them from a simulated bus. Same code in both cases.
 *
 * Hardware free. SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

#include "mmc/consensus.hpp"
#include "mmc/params.hpp"
#include "mmc/protocol.hpp"

namespace mmc {

/* ---- Configuration of one board ------------------------------------------ */
struct Config {
    unsigned id = 1;                          /* 1 = Master, 2..10 = Follower */
    uint16_t physical_mask = wire::all_mask;  /* boards present on the bus    */
    /* Two-board diagnostic: modules outside physical_mask are simulated. */
    bool virtual_modules = false;
    /* false: communication test only, a start is always refused. */
    bool allow_start = true;
    /* This board is built with the power stage and holds a valid calibration. */
    bool power_stage_enabled = false;
    bool balance_enabled = param::balance_enabled;
    /* Diagnostic only, 0 = off. Replaces the measured local arm current by
     * the virtual current  i = value * sine(reference), so that the Consensus
     * correction can be observed without a power circuit. */
    float diag_arm_current_a = 0.0f;
    unsigned startup_ticks = 1000000U / param::control_period_us; /* 1 s    */
    unsigned healthy_rounds_before_start = 3;
    unsigned arming_ticks = 10000000U / param::control_period_us; /* 10 s   */

    bool is_master() const { return id == 1; }
    bool physical(unsigned module_id) const
    {
        return valid_id(module_id) && (physical_mask & wire::bit(module_id));
    }
    /* A configuration that could ever drive gates: ten physical boards. */
    bool power_capable() const
    {
        return power_stage_enabled && !virtual_modules &&
               physical_mask == wire::all_mask && diag_arm_current_a == 0.0f;
    }
    unsigned physical_count() const
    {
        unsigned n = 0;
        for (unsigned k = 1; k <= param::total; ++k) {
            n += physical(k) ? 1U : 0U;
        }
        return n;
    }
};

/* ---- Follower token logic -------------------------------------------------- *
 * Sequential transmission (CVB_dencentralized infrastructure): a Follower
 * transmits right after the frame of the preceding physical module, or
 * directly after a Discovery poll addressed to it. */
class FollowerBus {
public:
    enum Result { Rejected, Accepted, AcceptedReply };

    FollowerBus(unsigned id, uint16_t physical_mask)
        : id_(id), physical_mask_(physical_mask)
    {
        for (unsigned k = id - 1U; k >= 1U; --k) {
            if (physical_mask & wire::bit(k)) {
                predecessor_ = k;
                break;
            }
        }
    }

    /* `f` is a decoded frame from another module. On AcceptedReply the caller
     * transmits its own frame built from master() and calls reply_sent(). */
    Result accept(const wire::Frame& f)
    {
        if (f.id == id_ || !wire::valid(f) ||
            !(physical_mask_ & wire::bit(f.id))) {
            return Rejected; /* echo, invalid frame or invalid module id */
        }
        if (f.id == 1) {
            /* The Master frame opens a round. Stale or repeated sequence
             * numbers are rejected. */
            if (started_ && !wire::newer(f.cycle, master_.cycle)) {
                return Rejected;
            }
            master_ = f;
            started_ = true;
            replied_ = false;
            seen_ = 1;
        } else {
            /* A Follower frame must belong to the round in progress and must
             * not be a duplicate. */
            if (!started_ || f.cycle != master_.cycle ||
                f.mode != master_.mode || f.ref != master_.ref ||
                (seen_ & wire::bit(f.id))) {
                return Rejected;
            }
            seen_ = static_cast<uint16_t>(seen_ | wire::bit(f.id));
        }
        const bool my_turn =
            !replied_ &&
            ((master_.mode == wire::Discovery && f.id == 1 &&
              master_.ref == static_cast<int>(id_)) ||
             (master_.mode != wire::Discovery && f.id == predecessor_));
        return my_turn ? AcceptedReply : Accepted;
    }

    /* No Master frame was accepted for a while (SM1 restarted: its sequence
     * number starts again from zero and would be rejected as stale for up to
     * half the 16-bit range, 13 s). Forget the round in progress so that the
     * next valid Master frame opens a new one. */
    void forget_master()
    {
        started_ = false;
        replied_ = false;
        seen_ = 0;
    }

    void reply_sent()
    {
        replied_ = true;
        seen_ = static_cast<uint16_t>(seen_ | wire::bit(id_));
    }

    const wire::Frame& master() const { return master_; }
    unsigned predecessor() const { return predecessor_; }

private:
    unsigned id_;
    uint16_t physical_mask_;
    unsigned predecessor_ = 1;
    wire::Frame master_{};
    bool started_ = false;
    bool replied_ = false;
    uint16_t seen_ = 0;
};

/* ---- Per-period controller -------------------------------------------------- */
enum Command : unsigned { None = 0, Stop = 1, Arm = 2, Start = 3 };

struct StepInput {
    /* Frames of the round that ended before this control tick, in bus order.
     * On the Master the first one is its own transmitted frame; on a
     * Follower its own reply is included. */
    const wire::Frame* frames = nullptr;
    unsigned frame_count = 0;
    /* No frame was rejected, lost or corrupted since the previous tick. */
    bool transport_clean = true;
    /* Local fault bits (wire::Fault): sensor flags and latched faults. */
    unsigned local_faults = 0;
    Command command = None;
};

struct StepOutput {
    bool run = false;         /* a duty was computed for this period        */
    bool drive_gates = false; /* ... and it may be applied to the gates     */
    float duty = 0.0f;
    bool trip_local_stop = false; /* Follower: operator stop                */
    bool send = false;            /* Master: open the next round with `next` */
    wire::Frame next{};

    /* Diagnostics */
    unsigned mode = wire::Idle;
    uint16_t cycle = 0;
    uint16_t mask = 0;         /* physical frames received over RS485       */
    uint16_t virtual_mask = 0; /* modules simulated locally                 */
    bool complete = false;
    bool healthy = false;
    bool neighbours = false;
    bool bus_ready = false;
    bool start_ready = false;
    bool armed = false;
    bool power_possible = false;
    /* Inputs of the control law and where each came from. */
    float m_arm = 0.0f;
    float v_self = 0.0f;
    float v_prev = 0.0f;
    float v_next = 0.0f;
    float i_arm = 0.0f;
    bool prev_virtual = false;
    bool next_virtual = false;
    bool current_virtual = false;
};

class Controller {
public:
    explicit Controller(const Config& config)
        : cfg_(config), node_(node(config.id))
    {
        restart_discovery();
    }

    const Config& config() const { return cfg_; }
    unsigned incomplete_rounds() const { return incomplete_; }
    unsigned sequence_gaps() const { return gaps_; }
    unsigned stale_periods() const { return stale_; }

    /* Called when the control step overran its period: drop any run request. */
    void abort_run()
    {
        run_requested_ = false;
        run_power_ = false;
        armed_ticks_ = 0;
    }

    StepOutput step(const StepInput& in)
    {
        StepOutput out{};

        /* ---- Assemble the round of this period --------------------------- */
        round_.reset(cfg_.physical_mask);
        for (unsigned n = 0; n < in.frame_count; ++n) {
            round_.add(in.frames[n]);
        }
        bool clean = in.transport_clean;

        /* The sequence number must advance by exactly one per period:
         * anything else is a lost or stale round. */
        if (round_.has_master()) {
            const uint16_t cycle = round_.frames[0].cycle;
            if (have_cycle_ && static_cast<uint16_t>(cycle - last_cycle_) != 1U) {
                clean = false;
                ++gaps_;
            }
            last_cycle_ = cycle;
            have_cycle_ = true;
        }

        const bool complete = round_.complete() && clean;
        if (complete && cfg_.virtual_modules) {
            round_.fill_virtual();
        }
        /* Missing-neighbour detection: own, previous and next measurement. */
        const bool neighbours = complete && round_.available(node_.self) &&
                                round_.available(node_.prev) &&
                                round_.available(node_.next);
        const bool healthy =
            complete && round_.healthy() && in.local_faults == 0;
        const unsigned mode =
            round_.has_master() ? static_cast<unsigned>(round_.frames[0].mode)
                                : static_cast<unsigned>(wire::Idle);
        const bool is_run = round_.has_master() &&
                            (mode == wire::Power || mode == wire::DryRun);
        const bool is_idle = round_.has_master() && mode == wire::Idle;
        const bool is_discovery =
            round_.has_master() && mode == wire::Discovery;

        if (complete) {
            stale_ = 0;
        } else {
            ++incomplete_;
            if (stale_ < UINT32_MAX) {
                ++stale_;
            }
        }

        out.mode = mode;
        out.cycle = last_cycle_;
        out.mask = round_.mask;
        out.virtual_mask = round_.virtual_mask;
        out.complete = complete;
        out.healthy = healthy;
        out.neighbours = neighbours;

        if (cfg_.is_master()) {
            if (!supervise(in, out, complete, healthy, neighbours, clean,
                           is_run, is_idle, is_discovery)) {
                return out; /* start-up hold: bus silent */
            }
        } else if (in.command == Stop) {
            out.trip_local_stop = true;
        }

        /* ---- Local duty: arm reference + neighbour Consensus -------------- *
         * Only the board's own measurements, its two ring neighbours and the
         * common reference are used. Nothing is computed for other modules. */
        bool run = is_run && healthy && neighbours &&
                   (!cfg_.is_master() || run_requested_);
        if (run) {
            const float sine = wire::sine(round_.frames[0].ref);
            out.v_self = wire::voltage(round_.frames[node_.self].v);
            out.v_prev = wire::voltage(round_.frames[node_.prev].v);
            out.v_next = wire::voltage(round_.frames[node_.next].v);
            out.prev_virtual = round_.is_virtual(node_.prev);
            out.next_virtual = round_.is_virtual(node_.next);
            out.current_virtual = cfg_.diag_arm_current_a != 0.0f;
            out.i_arm = out.current_virtual
                            ? cfg_.diag_arm_current_a * sine
                            : wire::current(round_.frames[node_.self].i);
            run = arm_reference(sine, node_.upper, out.m_arm) &&
                  checked_duty(out.m_arm, out.i_arm, out.v_self, out.v_prev,
                               out.v_next, cfg_.balance_enabled, out.duty);
        }
        out.run = run;
        /* Gates only in Power mode, on a power-capable board, never with
         * virtual modules or a virtual current. */
        out.drive_gates = run && mode == wire::Power && cfg_.power_capable();
        if (!run) {
            out.duty = 0.0f;
        }

        if (cfg_.is_master()) {
            open_next_round(out);
        }
        return out;
    }

private:
    unsigned first_target() const
    {
        for (unsigned k = 2; k <= param::total; ++k) {
            if (cfg_.physical(k)) {
                return k;
            }
        }
        return 0;
    }

    unsigned next_target(unsigned after) const
    {
        for (unsigned k = after + 1U; k <= param::total; ++k) {
            if (cfg_.physical(k)) {
                return k;
            }
        }
        return 0;
    }

    void restart_discovery()
    {
        bus_ready_ = false;
        run_requested_ = false;
        run_power_ = false;
        healthy_idle_ = 0;
        armed_ticks_ = 0;
        discovery_target_ = first_target();
        discovered_ = 1;
    }

    /* Master supervision. Returns false during the start-up hold. */
    bool supervise(const StepInput& in, StepOutput& out, bool complete,
                   bool healthy, bool neighbours, bool clean, bool is_run,
                   bool is_idle, bool is_discovery)
    {
        if (in.local_faults != 0) {
            run_requested_ = false;
            armed_ticks_ = 0;
        }
        if (in.command == Stop) {
            run_requested_ = false;
            healthy_idle_ = 0;
            armed_ticks_ = 0;
        }
        if (startup_ticks_ < cfg_.startup_ticks) {
            ++startup_ticks_;
            return false;
        }
        /* Discovery: only physical modules are polled and only a real RS485
         * answer marks a module as present. */
        if (is_discovery && ever_sent_) {
            const unsigned target = static_cast<unsigned>(round_.frames[0].ref);
            if (clean && !round_.inconsistent && cfg_.physical(target) &&
                (round_.mask & wire::bit(target))) {
                discovered_ = static_cast<uint16_t>(discovered_ |
                                                    wire::bit(target));
            }
            const unsigned following = next_target(target);
            if (following == 0) {
                bus_ready_ = discovered_ == cfg_.physical_mask;
                discovery_target_ = first_target();
                discovered_ = 1;
            } else {
                discovery_target_ = following;
            }
        }
        if (!is_discovery && ever_sent_ && !complete) {
            restart_discovery(); /* communication loss: stop and rediscover */
        }
        if (is_idle && healthy) {
            if (healthy_idle_ < cfg_.healthy_rounds_before_start) {
                ++healthy_idle_;
            }
        } else if (!is_run) {
            healthy_idle_ = 0;
        }
        if (is_run && !healthy) {
            run_requested_ = false;
            healthy_idle_ = 0;
        }

        /* Power (gates driven) needs ten physical, calibrated, power-stage
         * boards. In every other case a start is a DryRun start. */
        const bool power_possible =
            cfg_.power_capable() && round_.all_power_ready();
        if (out.mode == wire::Power && complete && !power_possible) {
            run_requested_ = false;
            healthy_idle_ = 0;
        }

        /* Protected start: Arm opens a window only while every condition
         * holds; Start is honoured only inside that window. */
        const bool start_ready =
            cfg_.allow_start && bus_ready_ &&
            healthy_idle_ >= cfg_.healthy_rounds_before_start && healthy &&
            is_idle && neighbours &&
            (!power_possible || round_.precharged());
        if (in.command == Arm && start_ready && !run_requested_) {
            armed_ticks_ = cfg_.arming_ticks;
        }
        if (armed_ticks_ != 0) {
            if (!start_ready) {
                armed_ticks_ = 0;
            } else if (in.command == Start) {
                run_requested_ = true;
                run_power_ = power_possible;
                armed_ticks_ = 0;
            } else {
                --armed_ticks_;
            }
        }
        if (!run_requested_) {
            run_power_ = false;
        }
        out.bus_ready = bus_ready_;
        out.start_ready = start_ready;
        out.armed = armed_ticks_ != 0;
        out.power_possible = power_possible;
        return true;
    }

    void open_next_round(StepOutput& out)
    {
        wire::Frame next{};
        next.id = 1;
        next.cycle = ++next_cycle_;
        if (!bus_ready_ && discovery_target_ != 0) {
            next.mode = wire::Discovery;
            next.ref = static_cast<int16_t>(discovery_target_);
            angle_ = 0.0f;
        } else if (run_requested_) {
            next.mode = run_power_ ? wire::Power : wire::DryRun;
            angle_ += two_pi * param::fundamental_hz *
                      static_cast<float>(param::control_period_us) * 1.0e-6f;
            if (angle_ >= two_pi) {
                angle_ -= two_pi;
            }
            next.ref =
                wire::sine_code(param::modulation_index * sinf(angle_));
        } else {
            next.mode = wire::Idle;
            angle_ = 0.0f;
        }
        out.send = true;
        out.next = next;
        ever_sent_ = true;
    }

    static constexpr float two_pi = 6.283185307179586f;

    Config cfg_;
    Node node_;
    wire::Round round_{};
    uint16_t last_cycle_ = 0;
    bool have_cycle_ = false;
    unsigned incomplete_ = 0;
    unsigned gaps_ = 0;
    unsigned stale_ = 0;

    /* Master supervision state */
    bool ever_sent_ = false;
    bool run_requested_ = false;
    bool run_power_ = false;
    bool bus_ready_ = false;
    unsigned startup_ticks_ = 0;
    unsigned discovery_target_ = 2;
    uint16_t discovered_ = 1;
    unsigned healthy_idle_ = 0;
    unsigned armed_ticks_ = 0;
    uint16_t next_cycle_ = 0;
    float angle_ = 0.0f;
};

} // namespace mmc
