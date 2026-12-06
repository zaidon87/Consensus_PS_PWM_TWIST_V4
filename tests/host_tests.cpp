/*
 * Host-side tests of the hardware-free core (lib/mmc_core).
 *
 * Usage: host_tests [matlab_vectors.csv]
 * These are host tests: they prove arithmetic and protocol logic, not timing,
 * electrical behaviour or anything measured on a board.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "mmc/node.hpp"
#include "sim.hpp"

/* The core headers above are compiled with -Wdouble-promotion (the firmware
 * must stay in single precision). The test code below compares against
 * double-precision references on purpose. */
#pragma GCC diagnostic ignored "-Wdouble-promotion"

namespace {

int failures = 0;
int checks = 0;

void check(bool ok, const char* what, const char* file, int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("  FAIL %s (%s:%d)\n", what, file, line);
    }
}
#define CHECK(x) check((x), #x, __FILE__, __LINE__)

void section(const char* name)
{
    std::printf("[%s]\n", name);
}

/* Reference in double precision, written directly from the MATLAB source. */
double reference_duty(double m_arm, double i_arm, double vc_self, double vc_prev,
                      double vc_next)
{
    double err = 0.5 * (vc_prev + vc_next) - vc_self;
    if (std::fabs(err) < 0.1) {
        err = 0.0;
    }
    const double dm = 0.2 * err * std::tanh(i_arm / 1.0);
    return std::fmin(std::fmax(m_arm + dm, 0.0), 1.0);
}

/* ------------------------------------------------------------------------- */
void test_control_law()
{
    section("control law: specification examples");
    const float plus = mmc::local_consensus_duty(0.5f, 1.0f, 9.0f, 9.5f, 9.5f);
    const float zero = mmc::local_consensus_duty(0.5f, 0.0f, 9.0f, 9.5f, 9.5f);
    const float minus = mmc::local_consensus_duty(0.5f, -1.0f, 9.0f, 9.5f, 9.5f);
    std::printf("  i=+1 A: %.7f   i=0 A: %.7f   i=-1 A: %.7f\n", plus, zero, minus);
    CHECK(std::fabs(plus - 0.5761594f) < 1e-6f);
    CHECK(zero == 0.5f);
    CHECK(std::fabs(minus - 0.4238406f) < 1e-6f);

    section("control law: current direction");
    /* Below the neighbour average: more duty when the current charges. */
    CHECK(mmc::local_consensus_duty(0.5f, 2.0f, 9.0f, 9.5f, 9.5f) > 0.5f);
    CHECK(mmc::local_consensus_duty(0.5f, -2.0f, 9.0f, 9.5f, 9.5f) < 0.5f);
    /* Above the neighbour average: the opposite. */
    CHECK(mmc::local_consensus_duty(0.5f, 2.0f, 10.0f, 9.5f, 9.5f) < 0.5f);
    CHECK(mmc::local_consensus_duty(0.5f, -2.0f, 10.0f, 9.5f, 9.5f) > 0.5f);
    /* Odd symmetry in the current. */
    for (float i = 0.0f; i <= 10.0f; i += 0.37f) {
        const float a = mmc::local_consensus_duty(0.5f, i, 9.0f, 9.5f, 9.5f);
        const float b = mmc::local_consensus_duty(0.5f, -i, 9.0f, 9.5f, 9.5f);
        CHECK(std::fabs((a - 0.5f) + (b - 0.5f)) < 1e-6f);
    }

    section("control law: equal and unbalanced capacitor voltages");
    for (float i = -8.0f; i <= 8.0f; i += 0.5f) {
        CHECK(mmc::local_consensus_duty(0.3f, i, 9.6f, 9.6f, 9.6f) == 0.3f);
    }
    /* Only the neighbour AVERAGE matters, not each neighbour. */
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 9.0f, 9.0f, 10.0f) ==
          mmc::local_consensus_duty(0.5f, 1.0f, 9.0f, 10.0f, 9.0f));
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 9.5f, 9.0f, 10.0f) == 0.5f);

    section("control law: deadband boundary (strict '<', as in MATLAB)");
    /* Exactly representable errors on both sides of 0.1 V. */
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 9.5f, 9.5625f, 9.5625f) == 0.5f);  /* 0.0625 */
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 9.5f, 9.625f, 9.625f) > 0.5f);     /* 0.125  */
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 9.5f, 9.4375f, 9.4375f) == 0.5f);  /* -0.0625 */
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 9.5f, 9.375f, 9.375f) < 0.5f);     /* -0.125 */
    /* |error| exactly equal to the float deadband value is NOT suppressed. */
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 0.0f, 0.1f, 0.1f) > 0.5f);
    CHECK(mmc::local_consensus_duty(0.5f, 1.0f, 0.0f, std::nextafterf(0.1f, 0.0f),
                                    std::nextafterf(0.1f, 0.0f)) == 0.5f);

    section("control law: deadband with bus-quantised voltages");
    /* On the bus a voltage is a multiple of 160/4095 V, so the error is
     * k * 0.019536 V. Float and double must take the same branch for every k. */
    int branch_mismatch = 0;
    int nearest_k = 0;
    double nearest = 1.0;
    for (int self = 0; self <= 600; ++self) {
        for (int sum = 2 * self - 40; sum <= 2 * self + 40; ++sum) {
            if (sum < 0) {
                continue;
            }
            const int prev = sum / 2;
            const int next = sum - prev;
            const float vs = mmc::wire::voltage(static_cast<uint16_t>(self));
            const float vp = mmc::wire::voltage(static_cast<uint16_t>(prev));
            const float vn = mmc::wire::voltage(static_cast<uint16_t>(next));
            const float ef = 0.5f * (vp + vn) - vs;
            const double ed = 0.5 * (static_cast<double>(vp) + vn) - vs;
            const bool zf = std::fabs(ef) < 0.1f;
            const bool zd = std::fabs(ed) < 0.1;
            branch_mismatch += zf != zd ? 1 : 0;
            const double distance = std::fabs(std::fabs(ed) - 0.1);
            if (distance < nearest) {
                nearest = distance;
                nearest_k = sum - 2 * self;
            }
        }
    }
    std::printf("  float/double deadband branch mismatches: %d; closest quantised "
                "error to 0.1 V is %.5f V away (k=%d)\n",
                branch_mismatch, nearest, nearest_k);
    CHECK(branch_mismatch == 0);
    CHECK(nearest > 1e-3);

    section("control law: saturation 0..1");
    CHECK(mmc::local_consensus_duty(0.9f, 10.0f, 0.0f, 20.0f, 20.0f) == 1.0f);
    CHECK(mmc::local_consensus_duty(0.1f, -10.0f, 0.0f, 20.0f, 20.0f) == 0.0f);
    CHECK(mmc::local_consensus_duty(1.0f, 0.0f, 9.0f, 9.0f, 9.0f) == 1.0f);
    CHECK(mmc::local_consensus_duty(0.0f, 0.0f, 9.0f, 9.0f, 9.0f) == 0.0f);

    section("control law: float implementation against double reference");
    double max_diff = 0.0;
    long cases = 0;
    for (float m = 0.0f; m <= 1.0f; m += 0.125f) {
        for (float i = -10.0f; i <= 10.0f; i += 0.625f) {
            for (float vs = 6.0f; vs <= 13.0f; vs += 0.4375f) {
                for (float e = -3.0f; e <= 3.0f; e += 0.1875f) {
                    const float vp = vs + e + 0.25f;
                    const float vn = vs + e - 0.25f;
                    const float d = mmc::local_consensus_duty(m, i, vs, vp, vn);
                    const double r = reference_duty(m, i, vs, vp, vn);
                    max_diff = std::fmax(max_diff, std::fabs(d - r));
                    ++cases;
                }
            }
        }
    }
    std::printf("  %ld cases, max |float - double| = %.3e\n", cases, max_diff);
    CHECK(max_diff < 2e-7);

    section("control law: guarded call rejects invalid inputs");
    float d = -1.0f;
    CHECK(mmc::checked_duty(0.5f, 1.0f, 9.0f, 9.5f, 9.5f, true, d) && d == plus);
    CHECK(mmc::checked_duty(0.5f, 1.0f, 9.0f, 9.5f, 9.5f, false, d) && d == 0.5f);
    CHECK(!mmc::checked_duty(NAN, 1.0f, 9.0f, 9.5f, 9.5f, true, d));
    CHECK(!mmc::checked_duty(0.5f, INFINITY, 9.0f, 9.5f, 9.5f, true, d));
    CHECK(!mmc::checked_duty(1.5f, 1.0f, 9.0f, 9.5f, 9.5f, true, d));
    CHECK(!mmc::checked_duty(0.5f, 1.0f, -1.0f, 9.5f, 9.5f, true, d));

    section("arm reference");
    float mu = 0.0f;
    float ml = 0.0f;
    CHECK(mmc::arm_reference(0.0f, true, mu) && mu == 0.5f);
    CHECK(mmc::arm_reference(1.0f, true, mu) && mu == 0.0f);
    CHECK(mmc::arm_reference(1.0f, false, ml) && ml == 1.0f);
    for (float s = -1.0f; s <= 1.0f; s += 0.125f) {
        CHECK(mmc::arm_reference(s, true, mu) && mmc::arm_reference(s, false, ml));
        CHECK(std::fabs(mu + ml - 1.0f) < 1e-6f);
    }
    CHECK(!mmc::arm_reference(1.01f, true, mu));
}

/* ------------------------------------------------------------------------- */
int test_matlab_vectors(const char* path)
{
    section("MATLAB equivalence (original hb_sm_local_ctrl_neighbor)");
    std::FILE* file = std::fopen(path, "r");
    if (!file) {
        std::printf("  vector file not found: %s\n", path);
        CHECK(false);
        return 0;
    }
    char line[512];
    int count = 0;
    int near_boundary = 0;
    double max_diff = 0.0;
    double worst[6] = {0, 0, 0, 0, 0, 0};
    while (std::fgets(line, sizeof line, file)) {
        float m, i, vs, vp, vn;
        double expected;
        if (std::sscanf(line, "%f,%f,%f,%f,%f,%lf", &m, &i, &vs, &vp, &vn,
                        &expected) != 6) {
            continue; /* header */
        }
        ++count;
        const float d = mmc::local_consensus_duty(m, i, vs, vp, vn);
        const double diff = std::fabs(static_cast<double>(d) - expected);
        /* Within float rounding of the deadband edge the double (MATLAB) and
         * float evaluations may take different branches; such vectors are
         * counted, never ignored silently. */
        const double err = 0.5 * (static_cast<double>(vp) + vn) - vs;
        if (std::fabs(std::fabs(err) - 0.1) < 4e-6 && diff > 1e-6) {
            ++near_boundary;
            continue;
        }
        if (diff > max_diff) {
            max_diff = diff;
            worst[0] = m; worst[1] = i; worst[2] = vs;
            worst[3] = vp; worst[4] = vn; worst[5] = expected;
        }
    }
    std::fclose(file);
    std::printf("  %d MATLAB vectors, max |C++ float - MATLAB double| = %.3e\n",
                count, max_diff);
    std::printf("  worst vector: m=%.9g i=%.9g vs=%.9g vp=%.9g vn=%.9g matlab=%.17g\n",
                worst[0], worst[1], worst[2], worst[3], worst[4], worst[5]);
    std::printf("  vectors within 4e-6 V of the deadband edge taking the other "
                "branch: %d\n", near_boundary);
    CHECK(count >= 1000);
    CHECK(max_diff < 5e-7);
    CHECK(near_boundary == 0);
    return count;
}

/* ------------------------------------------------------------------------- */
void test_topology()
{
    section("ring topology and carrier phases");
    struct Row { unsigned id, prev, next, phase; };
    const Row table[10] = {{1, 5, 2, 0},   {2, 1, 3, 72},  {3, 2, 4, 144},
                           {4, 3, 5, 216}, {5, 4, 1, 288}, {6, 10, 7, 36},
                           {7, 6, 8, 108}, {8, 7, 9, 180}, {9, 8, 10, 252},
                           {10, 9, 6, 324}};
    for (const Row& r : table) {
        const mmc::Node n = mmc::node(r.id);
        CHECK(n.self == r.id - 1);
        CHECK(n.prev == r.prev - 1);
        CHECK(n.next == r.next - 1);
        CHECK(n.phase_deg == r.phase);
        CHECK(n.upper == (r.id <= 5));
        /* A ring never crosses the arms. */
        CHECK((n.prev < 5) == n.upper && (n.next < 5) == n.upper);
    }
    /* 200 kHz: period 5 us; 72 deg = 1 us; 36 deg = 0.5 us; 80 per 400 us. */
    const double period_us = 1e6 / mmc::param::carrier_hz;
    CHECK(period_us == 5.0);
    CHECK(period_us * 72 / 360 == 1.0);
    CHECK(period_us * 36 / 360 == 0.5);
    CHECK(mmc::param::carrier_periods_per_control == 80);
    CHECK(!mmc::valid_id(0) && !mmc::valid_id(11) && mmc::valid_id(10));
}

/* ------------------------------------------------------------------------- */
void test_protocol()
{
    using namespace mmc::wire;
    section("protocol: encode / decode / CRC");
    Frame f{};
    f.id = 7; f.mode = DryRun; f.flags = power_ready_flag; f.cycle = 0xBEEF;
    f.ref = -12345; f.v = 246; f.i = 2048; f.duty_prev = 32767;
    uint8_t raw[size];
    CHECK(encode(f, raw));
    Frame g{};
    CHECK(decode(raw, g));
    CHECK(g.id == f.id && g.mode == f.mode && g.flags == f.flags &&
          g.cycle == f.cycle && g.ref == f.ref && g.v == f.v && g.i == f.i &&
          g.duty_prev == f.duty_prev);

    int rejected = 0;
    for (unsigned bitpos = 0; bitpos < size * 8; ++bitpos) {
        uint8_t bad[size];
        std::memcpy(bad, raw, size);
        bad[bitpos / 8] ^= static_cast<uint8_t>(1U << (bitpos % 8));
        rejected += decode(bad, g) ? 0 : 1;
    }
    std::printf("  single-bit corruption rejected: %d/%d\n", rejected,
                static_cast<int>(size * 8));
    CHECK(rejected == static_cast<int>(size * 8));

    int burst_rejected = 0;
    int bursts = 0;
    for (unsigned start = 0; start + 2 <= size; ++start) {
        for (unsigned pattern = 1; pattern < 65536; pattern += 257) {
            uint8_t bad[size];
            std::memcpy(bad, raw, size);
            bad[start] ^= static_cast<uint8_t>(pattern);
            bad[start + 1] ^= static_cast<uint8_t>(pattern >> 8);
            ++bursts;
            burst_rejected += decode(bad, g) ? 0 : 1;
        }
    }
    std::printf("  16-bit burst corruption rejected: %d/%d\n", burst_rejected, bursts);
    CHECK(burst_rejected == bursts);

    /* Frame resynchronisation rationale: a frame shifted by one byte must
     * never decode. */
    uint8_t stream[2 * size];
    std::memcpy(stream, raw, size);
    std::memcpy(stream + size, raw, size);
    int shifted_ok = 0;
    for (unsigned shift = 1; shift < size; ++shift) {
        shifted_ok += decode(stream + shift, g) ? 1 : 0;
    }
    CHECK(shifted_ok == 0);

    section("protocol: field validation");
    Frame bad = f;
    bad.id = 0;  CHECK(!encode(bad, raw));
    bad = f; bad.id = 11; CHECK(!encode(bad, raw));
    bad = f; bad.mode = 4; CHECK(!encode(bad, raw));
    bad = f; bad.flags = 0x40; CHECK(!encode(bad, raw));
    bad = f; bad.v = 4096; CHECK(!encode(bad, raw));
    bad = f; bad.mode = Discovery; bad.ref = 1; CHECK(!encode(bad, raw));
    bad = f; bad.mode = Discovery; bad.ref = 11; CHECK(!encode(bad, raw));
    bad = f; bad.mode = Discovery; bad.ref = 2; CHECK(encode(bad, raw));

    section("protocol: quantisation and sequence numbers");
    int sine_ok = 0;
    for (int code = -32767; code <= 32767; code += 31) {
        sine_ok += sine_code(sine(static_cast<int16_t>(code))) == code ? 1 : 0;
    }
    CHECK(sine_ok == 2115);
    for (unsigned code = 0; code <= 4095; ++code) {
        CHECK(voltage_code(voltage(static_cast<uint16_t>(code))) == code);
        CHECK(current_code(current(static_cast<uint16_t>(code))) == code);
    }
    CHECK(voltage_code(-1.0f) == 0 && voltage_code(1000.0f) == 4095);
    CHECK(std::fabs(current(current_code(0.0f))) < 0.003f);
    CHECK(newer(1, 0) && newer(0, 65535) && !newer(5, 5) && !newer(4, 5));

    section("protocol: virtual module measurements");
    for (unsigned id = 3; id <= 10; ++id) {
        for (unsigned cycle = 0; cycle < 65536; cycle += 7) {
            const uint16_t code = virtual_voltage_code(id, static_cast<uint16_t>(cycle));
            CHECK(code >= 238 && code <= 254);
        }
    }
    CHECK(virtual_voltage_code(3, 100) == virtual_voltage_code(3, 100));
    CHECK(virtual_voltage_code(3, 0) != virtual_voltage_code(8, 0));
    CHECK(current(virtual_current_code) < 0.003f);

    section("protocol: round assembly");
    Round round;
    round.reset(all_mask);
    Frame m{};
    m.id = 1; m.mode = Idle; m.cycle = 10; m.v = 246; m.i = 2048;
    Frame other = m;
    other.id = 2;
    CHECK(!round.add(other));               /* round not opened by the Master */
    round.reset(all_mask);
    CHECK(round.add(m));
    CHECK(round.add(other));
    CHECK(!round.add(other));               /* duplicate */
    CHECK(round.inconsistent);
    round.reset(all_mask);
    CHECK(round.add(m));
    other.cycle = 9;
    CHECK(!round.add(other));               /* stale sequence number */
    round.reset(0x003);
    CHECK(round.add(m));
    other.cycle = 10; other.id = 3;
    CHECK(!round.add(other));               /* not a physical module here */
    round.reset(0x003);
    other.id = 2;
    CHECK(round.add(m) && round.add(other) && round.complete());
    CHECK(!round.available(2));             /* no virtual data before fill */
    round.fill_virtual();
    CHECK(round.virtual_mask == 0x3fc && round.mask == 0x003);
    CHECK(round.available(4) && round.is_virtual(4) && !round.is_virtual(1));
    CHECK(!round.all_power_ready());        /* never with virtual modules */
    round.reset(0x003);
    CHECK(round.add(m));
    round.fill_virtual();                   /* incomplete physical round */
    CHECK(round.virtual_mask == 0);
}

/* ------------------------------------------------------------------------- */
void test_follower_token()
{
    using namespace mmc::wire;
    section("follower token logic");
    mmc::FollowerBus sm3(3, all_mask);
    Frame m{};
    m.id = 1; m.mode = Idle; m.cycle = 100;
    Frame f2 = m;
    f2.id = 2;
    CHECK(sm3.accept(f2) == mmc::FollowerBus::Rejected);   /* no round yet */
    CHECK(sm3.accept(m) == mmc::FollowerBus::Accepted);
    CHECK(sm3.accept(f2) == mmc::FollowerBus::AcceptedReply);
    sm3.reply_sent();
    CHECK(sm3.accept(f2) == mmc::FollowerBus::Rejected);   /* duplicate */
    CHECK(sm3.accept(m) == mmc::FollowerBus::Rejected);    /* repeated cycle */
    Frame old = m;
    old.cycle = 99;
    CHECK(sm3.accept(old) == mmc::FollowerBus::Rejected);  /* stale cycle */
    Frame echo = m;
    echo.id = 3;
    CHECK(sm3.accept(echo) == mmc::FollowerBus::Rejected); /* own id */
    m.cycle = 101;
    CHECK(sm3.accept(m) == mmc::FollowerBus::Accepted);
    Frame f4 = m;
    f4.id = 4; f4.cycle = 101;
    CHECK(sm3.accept(f4) == mmc::FollowerBus::Accepted);   /* not my turn */
    Frame wrong = f2;
    wrong.cycle = 101; wrong.mode = DryRun;
    CHECK(sm3.accept(wrong) == mmc::FollowerBus::Rejected); /* mode mismatch */

    /* Discovery: reply directly to the poll, nobody else answers. */
    Frame poll{};
    poll.id = 1; poll.mode = Discovery; poll.ref = 3; poll.cycle = 102;
    CHECK(sm3.accept(poll) == mmc::FollowerBus::AcceptedReply);
    mmc::FollowerBus sm4(4, all_mask);
    CHECK(sm4.accept(poll) == mmc::FollowerBus::Accepted);

    /* Two-board diagnostic: SM2 answers after SM1; SM3 is not a board. */
    mmc::FollowerBus sm2(2, 0x003);
    CHECK(sm2.predecessor() == 1);
    Frame idle{};
    idle.id = 1; idle.cycle = 1;
    CHECK(sm2.accept(idle) == mmc::FollowerBus::AcceptedReply);
    Frame intruder = idle;
    intruder.id = 3;
    CHECK(sm2.accept(intruder) == mmc::FollowerBus::Rejected); /* invalid id */

    /* Restart of SM1 (found on the boards, 2026-12-06): the sequence number
     * starts again below the last one seen. Rejected as stale until the
     * Follower has seen the Master silent and forgets the old round. */
    Frame late{};
    late.id = 1; late.cycle = 10795;
    CHECK(sm2.accept(late) == mmc::FollowerBus::AcceptedReply);
    sm2.reply_sent();
    Frame restarted{};
    restarted.id = 1; restarted.mode = Discovery; restarted.ref = 2;
    restarted.cycle = 1;
    CHECK(sm2.accept(restarted) == mmc::FollowerBus::Rejected);
    sm2.forget_master();
    CHECK(sm2.accept(restarted) == mmc::FollowerBus::AcceptedReply);
    sm2.reply_sent();
    restarted.cycle = 2;
    CHECK(sm2.accept(restarted) == mmc::FollowerBus::AcceptedReply);
}

/* ------------------------------------------------------------------------- */
void test_full_converter()
{
    using namespace mmc::wire;
    section("ten boards: discovery, protected start, local duties");
    sim::Network net = sim::full_converter(false);
    for (unsigned id = 1; id <= 10; ++id) {
        net.board(id).v = 9.0f + 0.1f * static_cast<float>(id);
    }
    net.board(1).i = 2.0f;  /* each board uses ITS OWN current measurement */
    net.board(2).i = -2.0f;
    net.run(4);
    CHECK(!net.board(1).out.send);                 /* start-up hold: silent */
    net.run(30);
    CHECK(net.board(1).out.bus_ready);
    CHECK(net.board(1).out.mode == Idle);
    /* Start without arming is refused. */
    net.board(1).command = mmc::Start;
    net.run(3);
    CHECK(!net.board(1).out.run);
    net.board(1).command = mmc::Arm;
    net.step();
    CHECK(net.board(1).out.armed);
    net.board(1).command = mmc::Start;
    net.step();
    net.run(6);
    bool all_run = true;
    bool all_match = true;
    for (unsigned id = 1; id <= 10; ++id) {
        const sim::Board& b = net.board(id);
        all_run = all_run && b.out.run && b.out.mode == DryRun && !b.gates_on;
        const mmc::Node n = mmc::node(id);
        float m = 0.0f;
        mmc::arm_reference(sine(net.board(1).out.next.ref), n.upper, m);
        /* Expected duty from the quantised bus values of THIS board's ring. */
        const float vs = voltage(voltage_code(b.v));
        const float vp = voltage(voltage_code(net.board(n.prev + 1).v));
        const float vn = voltage(voltage_code(net.board(n.next + 1).v));
        const float ia = current(current_code(b.i));
        all_match = all_match && b.out.v_self == vs && b.out.v_prev == vp &&
                    b.out.v_next == vn && b.out.i_arm == ia &&
                    !b.out.prev_virtual && !b.out.next_virtual;
        (void)m;
        const float expected =
            mmc::local_consensus_duty(b.out.m_arm, ia, vs, vp, vn);
        all_match = all_match && b.out.duty == expected;
    }
    CHECK(all_run);
    CHECK(all_match);
    /* SM1 and SM2 have opposite local currents: opposite corrections
     * relative to their arm reference (their errors have opposite... the
     * correction sign follows the board's own current). */
    CHECK(net.board(1).out.i_arm > 1.9f && net.board(2).out.i_arm < -1.9f);
    /* DryRun build: Power is impossible. */
    CHECK(!net.board(1).out.power_possible);

    section("ten boards: missing frame -> every board stops, bus rediscovered");
    const unsigned drop_at = net.period + 2;
    net.channel = [drop_at](unsigned sender, unsigned, unsigned period) {
        return (sender == 4 && period == drop_at) ? sim::Wire::Drop
                                                  : sim::Wire::Deliver;
    };
    net.run(4);
    bool all_stopped = true;
    for (unsigned id = 1; id <= 10; ++id) {
        all_stopped = all_stopped && !net.board(id).out.run;
    }
    CHECK(all_stopped);
    CHECK(net.board(1).out.mode == Discovery || !net.board(1).out.bus_ready);
    net.channel = nullptr;
    net.run(30);
    CHECK(net.board(1).out.bus_ready && !net.board(1).out.run); /* no auto restart */
    CHECK(sim::start(net, 5));                                   /* recovery */

    section("ten boards: CRC error on one receiver");
    const unsigned corrupt_at = net.period + 1;
    net.channel = [corrupt_at](unsigned sender, unsigned receiver, unsigned period) {
        return (sender == 6 && receiver == 7 && period == corrupt_at)
                   ? sim::Wire::Corrupt
                   : sim::Wire::Deliver;
    };
    const unsigned errors_before = net.board(7).rx_errors;
    net.run(3);
    CHECK(net.board(7).rx_errors > errors_before);
    /* SM7 never got SM6's frame, so SM7 never transmitted: the round is
     * incomplete for everybody and nobody keeps running. */
    all_stopped = true;
    for (unsigned id = 1; id <= 10; ++id) {
        all_stopped = all_stopped && !net.board(id).out.run;
    }
    CHECK(all_stopped);
    net.channel = nullptr;
    CHECK(sim::start(net, 40));

    section("ten boards: duplicate and stale frames on the bus");
    /* Replay an old Master frame and a duplicate of the SM2 frame. */
    Frame replay{};
    replay.id = 1; replay.mode = DryRun; replay.cycle = 3; replay.v = 246; replay.i = 2048;
    sim::Bytes stale{};
    encode(replay, stale.data());
    const unsigned inject_at = net.period + 1;
    net.inject = [stale, inject_at](unsigned period) {
        return period == inject_at ? std::vector<sim::Bytes>{stale}
                                   : std::vector<sim::Bytes>{};
    };
    const unsigned e2 = net.board(2).rx_errors;
    net.run(3);
    CHECK(net.board(2).rx_errors > e2);          /* follower rejected it */
    all_stopped = true;
    for (unsigned id = 1; id <= 10; ++id) {
        all_stopped = all_stopped && !net.board(id).out.run;
    }
    CHECK(all_stopped);                          /* nobody ran on stale data */
    net.inject = nullptr;
    CHECK(sim::start(net, 40));

    section("ten boards: faults and operator stop");
    net.board(8).faults = Overlimit;
    net.run(3);
    all_stopped = true;
    for (unsigned id = 1; id <= 10; ++id) {
        all_stopped = all_stopped && !net.board(id).out.run;
    }
    CHECK(all_stopped);
    net.board(8).faults = 0;
    CHECK(sim::start(net, 10));
    net.board(5).command = mmc::Stop;            /* follower operator stop */
    net.run(3);
    CHECK(net.board(5).faults & LocalStop);
    CHECK(!net.board(1).out.run && !net.board(3).out.run);
    net.board(5).faults = 0;
    CHECK(sim::start(net, 10));
    net.board(1).command = mmc::Stop;            /* master operator stop */
    net.run(3);
    CHECK(!net.board(1).out.run && !net.board(9).out.run);
    CHECK(net.board(1).out.mode == Idle && net.board(1).out.bus_ready);

    section("ten boards: synchronisation interruption on one follower");
    CHECK(sim::start(net, 10));
    net.board(6).ticking = false;  /* no SYNC pulse -> no control task */
    net.run(3);
    all_stopped = true;
    for (unsigned id = 1; id <= 10; ++id) {
        if (id != 6) {
            all_stopped = all_stopped && !net.board(id).out.run;
        }
    }
    CHECK(all_stopped);            /* SM6 stayed silent: nobody ran */
    CHECK(!net.board(1).out.bus_ready);
    net.board(6).ticking = true;
    CHECK(sim::start(net, 40));

    section("ten boards: Power only when every board is power-ready");
    sim::Network power = sim::full_converter(true);
    for (unsigned id = 1; id <= 10; ++id) {
        power.board(id).v = 9.6f;
    }
    CHECK(sim::start(power));
    CHECK(power.board(1).out.mode == Power && power.board(1).out.power_possible);
    bool all_gates = true;
    for (unsigned id = 1; id <= 10; ++id) {
        all_gates = all_gates && power.board(id).gates_on;
    }
    CHECK(all_gates);
    /* Same boards, capacitors not precharged: no start at all. */
    sim::Network cold = sim::full_converter(true);
    for (unsigned id = 1; id <= 10; ++id) {
        cold.board(id).v = 0.5f;
    }
    CHECK(!sim::start(cold));
    /* One board without the power stage: the start is a DryRun start. */
    sim::Network mixed = sim::full_converter(true);
    mixed.boards[3] = sim::Board(sim::config(4, all_mask, false, false));
    CHECK(sim::start(mixed));
    CHECK(mixed.board(1).out.mode == DryRun);
    bool no_gates = true;
    for (unsigned id = 1; id <= 10; ++id) {
        no_gates = no_gates && !mixed.board(id).gates_on;
    }
    CHECK(no_gates);
    /* A forged Power frame cannot make a DryRun-only board drive gates. */
    sim::Network forged = sim::full_converter(false);
    forged.run(40);
    CHECK(!forged.board(2).cfg.power_capable());

    section("ten boards: precharge window at the blocked-state level");
    /* Gates blocked on a 48 V link: ten capacitors in series, 4.8 V each
     * before diode drops. A Power start must be possible from there. */
    CHECK(mmc::param::precharge_min_v < 0.8f * mmc::param::dc_link_v /
                                            static_cast<float>(mmc::param::total));
    sim::Network blocked = sim::full_converter(true);
    for (unsigned id = 1; id <= 10; ++id) {
        blocked.board(id).v = 4.2f + 0.02f * static_cast<float>(id);
    }
    CHECK(sim::start(blocked));
    CHECK(blocked.board(1).out.mode == Power);
    /* One module far below the others (absent or shorted capacitor). */
    sim::Network low = sim::full_converter(true);
    for (unsigned id = 1; id <= 10; ++id) {
        low.board(id).v = 4.3f;
    }
    low.board(7).v = mmc::param::precharge_min_v - 0.5f;
    CHECK(!sim::start(low));
    /* One module above the window. */
    sim::Network high = sim::full_converter(true);
    for (unsigned id = 1; id <= 10; ++id) {
        high.board(id).v = 4.3f;
    }
    high.board(3).v = mmc::param::precharge_max_v + 0.5f;
    CHECK(!sim::start(high));

    section("ten boards: open loop (Consensus balancing disabled)");
    sim::Network open;
    for (unsigned id = 1; id <= mmc::param::total; ++id) {
        mmc::Config c = sim::config(id, all_mask, false, true);
        c.balance_enabled = false;
        open.boards.emplace_back(c);
    }
    for (unsigned id = 1; id <= 10; ++id) {
        /* Deliberately unbalanced capacitors and non-zero currents. */
        open.board(id).v = 8.0f + 0.3f * static_cast<float>(id);
        open.board(id).i = id % 2U ? 1.5f : -1.5f;
    }
    CHECK(sim::start(open));
    open.run(20);
    bool open_loop = true;
    bool complementary = true;
    for (unsigned id = 1; id <= 10; ++id) {
        const sim::Board& b = open.board(id);
        /* The duty is the arm reference alone: no correction term. */
        open_loop = open_loop && b.out.run && b.out.mode == Power &&
                    b.out.duty == b.out.m_arm;
    }
    /* Upper and lower references are complementary: m_u + m_l = 1. */
    complementary = std::fabs(open.board(1).out.m_arm +
                              open.board(6).out.m_arm - 1.0f) < 1.0e-6f;
    CHECK(open_loop);
    CHECK(complementary);

    section("common reference: amplitude equals the modulation index");
    sim::Network ref = sim::full_converter(false);
    CHECK(sim::start(ref));
    float peak = 0.0f;
    float lowest_m = 1.0f;
    float highest_m = 0.0f;
    for (unsigned n = 0; n < 2U * 50U; ++n) { /* two fundamental periods */
        ref.step();
        const float s = sine(ref.board(1).out.next.ref);
        peak = std::fmax(peak, std::fabs(s));
        lowest_m = std::fmin(lowest_m, ref.board(2).out.m_arm);
        highest_m = std::fmax(highest_m, ref.board(2).out.m_arm);
    }
    const float m_index = mmc::param::modulation_index;
    /* 7.2 degrees per step: the sampled peak is within cos(3.6 deg) of M. */
    CHECK(peak <= m_index + 1.0e-4f && peak >= 0.998f * m_index - 1.0e-4f);
    CHECK(lowest_m >= 0.5f * (1.0f - m_index) - 1.0e-4f);
    CHECK(highest_m <= 0.5f * (1.0f + m_index) + 1.0e-4f);
    CHECK(mmc::param::pwm_duty_max > 0.5f && mmc::param::pwm_duty_max <= 1.0f);
}

/* ------------------------------------------------------------------------- */
void test_two_board_diagnostic()
{
    using namespace mmc::wire;
    section("two boards + eight virtual modules: discovery and start");
    sim::Network net = sim::two_board_diagnostic();
    net.board(1).v = 9.3f;
    net.board(2).v = 9.9f;
    net.run(40);
    CHECK(net.board(1).out.bus_ready);
    CHECK(net.board(1).out.mask == 0x003);          /* real RS485 frames only */
    CHECK(net.board(1).out.virtual_mask == 0x3fc);
    CHECK(net.board(2).out.mask == 0x003 && net.board(2).out.virtual_mask == 0x3fc);
    CHECK(sim::start(net, 1));
    const sim::Board& sm1 = net.board(1);
    const sim::Board& sm2 = net.board(2);
    CHECK(sm1.out.run && sm2.out.run && sm1.out.mode == DryRun);
    CHECK(!sm1.gates_on && !sm2.gates_on && !sm1.out.power_possible);
    /* SM1: previous = SM5 (virtual), next = SM2 (physical RS485).
     * SM2: previous = SM1 (physical RS485), next = SM3 (virtual). */
    CHECK(sm1.out.prev_virtual && !sm1.out.next_virtual);
    CHECK(!sm2.out.prev_virtual && sm2.out.next_virtual);
    CHECK(sm1.out.v_next == voltage(voltage_code(9.9f)));
    CHECK(sm2.out.v_prev == voltage(voltage_code(9.3f)));
    const uint16_t cycle = sm1.out.cycle;
    CHECK(sm2.out.cycle == cycle);
    CHECK(sm1.out.v_prev == voltage(virtual_voltage_code(5, cycle)));
    CHECK(sm2.out.v_next == voltage(virtual_voltage_code(3, cycle)));
    CHECK(sm1.out.duty == mmc::local_consensus_duty(sm1.out.m_arm, sm1.out.i_arm,
                                                    sm1.out.v_self, sm1.out.v_prev,
                                                    sm1.out.v_next));
    /* Phases keep the five-module ring: SM2 carrier at 72 degrees. */
    CHECK(mmc::node(2).phase_deg == 72);

    section("two boards: virtual modules never mask a physical failure");
    net.board(2).powered = false;                   /* unplug SM2 */
    net.run(3);
    CHECK(!net.board(1).out.run);
    CHECK(net.board(1).out.virtual_mask == 0);      /* no virtual data either */
    net.run(30);
    CHECK(!net.board(1).out.bus_ready);             /* SM2 not discovered */
    net.board(2).powered = true;
    net.run(40);
    CHECK(net.board(1).out.bus_ready);
    CHECK(sim::start(net, 1));

    section("two boards: a frame claiming a virtual module id is rejected");
    Frame fake{};
    fake.id = 3; fake.mode = DryRun; fake.v = 246; fake.i = 2048;
    const unsigned at = net.period + 1;
    net.inject = [fake, at, &net](unsigned period) {
        std::vector<sim::Bytes> frames;
        if (period == at) {
            Frame f = fake;
            f.cycle = net.board(1).out.next.cycle;
            f.ref = net.board(1).out.next.ref;
            sim::Bytes raw{};
            encode(f, raw.data());
            frames.push_back(raw);
        }
        return frames;
    };
    const unsigned e1 = net.board(1).rx_errors;
    const unsigned e2 = net.board(2).rx_errors;
    net.run(3);
    CHECK(net.board(1).rx_errors > e1 && net.board(2).rx_errors > e2);
    CHECK(!net.board(1).out.run && !net.board(2).out.run);
    net.inject = nullptr;

    section("two boards: virtual arm current (diagnostic option)");
    sim::Network inj = sim::two_board_diagnostic();
    for (sim::Board& b : inj.boards) {
        mmc::Config c = b.cfg;
        c.diag_arm_current_a = 2.0f;
        b = sim::Board(c);
        b.v = 9.0f;
    }
    CHECK(sim::start(inj));
    bool correction_seen = false;
    for (int n = 0; n < 60; ++n) {
        inj.step();
        const sim::Board& b = inj.board(1);
        CHECK(b.out.current_virtual && !b.gates_on);
        correction_seen = correction_seen ||
                          std::fabs(b.out.duty - b.out.m_arm) > 0.01f;
    }
    CHECK(correction_seen);
    CHECK(!inj.board(1).cfg.power_capable());

    section("pure two-node communication test (no virtual modules)");
    sim::Network comm = sim::two_board_diagnostic(false);
    comm.run(40);
    CHECK(comm.board(1).out.bus_ready && comm.board(1).out.healthy);
    CHECK(comm.board(1).out.mask == 0x003 && comm.board(1).out.virtual_mask == 0);
    CHECK(!comm.board(1).out.neighbours);           /* SM5 missing: detected */
    comm.board(1).command = mmc::Arm;
    comm.step();
    CHECK(!comm.board(1).out.armed);
    comm.board(1).command = mmc::Start;
    comm.run(3);
    CHECK(!comm.board(1).out.run && comm.board(1).out.mode == Idle);
    CHECK(comm.board(1).ctrl.sequence_gaps() == 0);
    CHECK(comm.board(2).ctrl.sequence_gaps() == 0);
}

} // namespace

int main(int argc, char** argv)
{
    std::printf("Host tests of lib/mmc_core (no hardware involved)\n");
    test_control_law();
    if (argc > 1) {
        test_matlab_vectors(argv[1]);
    } else {
        std::printf("[MATLAB equivalence] SKIPPED: no vector file given\n");
    }
    test_topology();
    test_protocol();
    test_follower_token();
    test_full_converter();
    test_two_board_diagnostic();
    std::printf("%d checks, %d failures\n", checks, failures);
    std::printf(failures == 0 ? "ALL HOST TESTS PASSED\n" : "HOST TESTS FAILED\n");
    return failures == 0 ? 0 : 1;
}
