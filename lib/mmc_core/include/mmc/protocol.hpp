/*
 * RS485 application protocol: one 16-byte CRC-protected frame per physical
 * module per control period, assembled into a round.
 *
 *   byte 0      magic 0xA7
 *   byte 1      module id (1 .. 10)
 *   byte 2      mode (Idle / Power / Discovery / DryRun)
 *   byte 3      flags: faults (bits 0-3, 5), power-ready capability (bit 4)
 *   byte 4-5    cycle sequence number (little endian)
 *   byte 6-7    reference: sine code (run modes) or discovery target id
 *   byte 8-10   capacitor voltage (12 bit) | arm current (12 bit)
 *   byte 11-12  duty applied in the previous cycle (65535 = none)
 *   byte 13     0
 *   byte 14-15  CRC-16/CCITT-FALSE over bytes 0..13
 *
 * A round also holds the measurements of the *virtual* modules of the
 * two-board diagnostic configuration. They are generated locally, never sent
 * on the bus, and kept in a separate mask so that they can never stand in
 * for a physical frame.
 *
 * Hardware free. SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "mmc/params.hpp"

namespace mmc::wire {

constexpr size_t size = 16;
constexpr uint8_t magic = 0xA7;
constexpr uint16_t no_duty = 65535;

/* Idle      : measurements exchanged, outputs stopped.
 * Power     : duties applied to the gates (only by boards built with the
 *             power stage and holding a valid calibration).
 * Discovery : the Master polls one physical module (ref = target id).
 * DryRun    : diagnostic run. Duties computed and exchanged, gates never
 *             driven. The only run mode available without the power stage. */
enum Mode : uint8_t { Idle = 0, Power = 1, Discovery = 2, DryRun = 3 };

enum Fault : uint8_t {
    Sensor = 0x01,    /* invalid or implausible measurement             */
    Overlimit = 0x02, /* over-voltage, over-current, running under-voltage */
    Watchdog = 0x04,  /* control overrun or control task silent         */
    LocalStop = 0x08, /* operator stop on this board                    */
    SyncLost = 0x20,  /* hardware synchronisation lost while running    */
};
constexpr uint8_t fault_mask = 0x2f;
/* Capability bit (not a fault): this board can drive its gates. */
constexpr uint8_t power_ready_flag = 0x10;
constexpr uint8_t reserved_flags = 0xc0;

struct Frame {
    uint8_t id = 0;
    uint8_t mode = Idle;
    uint8_t flags = 0;
    uint16_t cycle = 0;
    int16_t ref = 0;
    uint16_t v = 0;
    uint16_t i = 0;
    uint16_t duty_prev = no_duty;
};

constexpr uint16_t all_mask =
    static_cast<uint16_t>((1UL << mmc::param::total) - 1UL);

constexpr uint16_t bit(unsigned id)
{
    return static_cast<uint16_t>(1U << (id - 1U));
}

/* ---- CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF), table driven --------- */
struct CrcTable {
    uint16_t value[256];
};

constexpr CrcTable make_crc_table()
{
    CrcTable table{};
    for (unsigned n = 0; n < 256; ++n) {
        uint16_t c = static_cast<uint16_t>(n << 8);
        for (int k = 0; k < 8; ++k) {
            c = static_cast<uint16_t>((c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1);
        }
        table.value[n] = c;
    }
    return table;
}

inline constexpr CrcTable crc_table = make_crc_table();

constexpr uint16_t crc(const uint8_t* bytes, size_t count)
{
    uint16_t value = 0xffff;
    for (size_t n = 0; n < count; ++n) {
        value = static_cast<uint16_t>(
            (value << 8) ^ crc_table.value[(value >> 8) ^ bytes[n]]);
    }
    return value;
}

constexpr uint8_t crc_check_vector[9] = {'1', '2', '3', '4', '5',
                                         '6', '7', '8', '9'};
static_assert(crc(crc_check_vector, 9) == 0x29B1,
              "CRC-16/CCITT-FALSE check value mismatch");

inline void put16(uint8_t* p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

inline uint16_t get16(const uint8_t* p)
{
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                 (static_cast<uint16_t>(p[1]) << 8));
}

inline bool valid(const Frame& f)
{
    return f.id >= 1 && f.id <= mmc::param::total && f.mode <= DryRun &&
           (f.flags & reserved_flags) == 0 && f.v <= 4095 && f.i <= 4095 &&
           f.ref != -32768 &&
           (f.mode != Discovery ||
            (f.ref >= 2 && f.ref <= static_cast<int>(mmc::param::total)));
}

inline bool encode(const Frame& f, uint8_t* b)
{
    if (!valid(f)) {
        return false;
    }
    b[0] = magic;
    b[1] = f.id;
    b[2] = f.mode;
    b[3] = f.flags;
    put16(b + 4, f.cycle);
    put16(b + 6, static_cast<uint16_t>(f.ref));
    const uint32_t packed =
        static_cast<uint32_t>(f.v) | (static_cast<uint32_t>(f.i) << 12);
    b[8] = static_cast<uint8_t>(packed);
    b[9] = static_cast<uint8_t>(packed >> 8);
    b[10] = static_cast<uint8_t>(packed >> 16);
    put16(b + 11, f.duty_prev);
    b[13] = 0;
    put16(b + 14, crc(b, 14));
    return true;
}

inline bool crc_ok(const uint8_t* b)
{
    return get16(b + 14) == crc(b, 14);
}

inline bool decode(const uint8_t* b, Frame& f)
{
    if (b[0] != magic || b[13] != 0 || !crc_ok(b)) {
        return false;
    }
    f.id = b[1];
    f.mode = b[2];
    f.flags = b[3];
    f.cycle = get16(b + 4);
    const uint16_t raw = get16(b + 6);
    f.ref = static_cast<int16_t>(raw <= 32767 ? static_cast<int>(raw)
                                              : static_cast<int>(raw) - 65536);
    const uint32_t packed = static_cast<uint32_t>(b[8]) |
                            (static_cast<uint32_t>(b[9]) << 8) |
                            (static_cast<uint32_t>(b[10]) << 16);
    f.v = packed & 4095;
    f.i = static_cast<uint16_t>(packed >> 12);
    f.duty_prev = get16(b + 11);
    return valid(f);
}

/* True if sequence number `value` is ahead of `previous` (16-bit wrap). */
constexpr bool newer(uint16_t value, uint16_t previous)
{
    const uint16_t delta = static_cast<uint16_t>(value - previous);
    return delta != 0 && delta < 32768;
}

/* ---- Transport quantisation ---------------------------------------------- */
inline uint16_t quantize(float x, float range)
{
    if (!isfinite(x) || x <= 0.0f) {
        return 0;
    }
    if (x >= range) {
        return 4095;
    }
    return static_cast<uint16_t>(x * 4095.0f / range + 0.5f);
}

inline uint16_t voltage_code(float volts)
{
    return quantize(volts, mmc::param::voltage_range_v);
}

inline uint16_t current_code(float amps)
{
    return quantize(amps + mmc::param::current_range_a * 0.5f,
                    mmc::param::current_range_a);
}

inline float voltage(uint16_t code)
{
    return mmc::param::voltage_range_v * static_cast<float>(code) / 4095.0f;
}

inline float current(uint16_t code)
{
    return mmc::param::current_range_a * static_cast<float>(code) / 4095.0f -
           mmc::param::current_range_a * 0.5f;
}

inline int16_t sine_code(float s)
{
    if (s > 1.0f) {
        s = 1.0f;
    }
    if (s < -1.0f) {
        s = -1.0f;
    }
    return static_cast<int16_t>(roundf(s * 32767.0f));
}

inline float sine(int16_t code)
{
    return static_cast<float>(code) / 32767.0f;
}

inline uint16_t duty_code(float duty)
{
    return static_cast<uint16_t>(roundf(duty * 65534.0f));
}

/* ---- Virtual modules (two-board diagnostic configuration only) ----------- *
 * Deterministic capacitor voltage of a module that does not physically
 * exist: nominal 9.6 V with a +/-8 code (0.31 V) triangular variation of
 * period 250 cycles (100 ms), shifted by 25 cycles per module. Integer
 * arithmetic only, so every board and the host tests produce identical
 * values from the same cycle number. Virtual current: 0 A. */
constexpr uint16_t virtual_voltage_code(unsigned id, uint16_t cycle)
{
    const unsigned phase = (static_cast<unsigned>(cycle) + 25U * id) % 250U;
    const int tri = static_cast<int>(phase < 125U ? phase : 250U - phase);
    const int nominal = 246; /* 9.6 V * 4095 / 160 V, rounded */
    return static_cast<uint16_t>(nominal + (2 * tri - 125) * 8 / 125);
}

constexpr uint16_t virtual_current_code = 2048; /* 0 A */

/* ---- One bus round -------------------------------------------------------- */
struct Round {
    Frame frames[mmc::param::total]{};
    uint16_t physical_mask = all_mask; /* modules expected on the bus       */
    uint16_t mask = 0;                 /* frames received over RS485        */
    uint16_t virtual_mask = 0;         /* locally generated virtual modules */
    bool inconsistent = false;

    void reset(uint16_t expected_physical)
    {
        physical_mask = expected_physical;
        mask = 0;
        virtual_mask = 0;
        inconsistent = false;
    }

    /* Add a frame received over RS485 (or this board's own transmitted
     * frame). Rejects: invalid content, a module id that is not a physical
     * module of this configuration, a round not opened by the Master, a
     * cycle/mode/reference different from the Master frame, duplicates. */
    bool add(const Frame& f)
    {
        if (!valid(f) || !(physical_mask & bit(f.id))) {
            inconsistent = true;
            return false;
        }
        if (!mask && f.id != 1) {
            inconsistent = true;
            return false;
        }
        if (mask) {
            const Frame& first = frames[0];
            if (f.cycle != first.cycle || f.mode != first.mode ||
                f.ref != first.ref) {
                inconsistent = true;
                return false;
            }
        }
        if (mask & bit(f.id)) {
            inconsistent = true;
            return false;
        }
        frames[f.id - 1] = f;
        mask = static_cast<uint16_t>(mask | bit(f.id));
        return true;
    }

    bool has_master() const { return (mask & 1U) != 0; }

    /* Every physical module answered, consistently. Virtual modules do not
     * count. */
    bool complete() const { return mask == physical_mask && !inconsistent; }

    bool healthy() const
    {
        if (!complete()) {
            return false;
        }
        for (unsigned n = 0; n < mmc::param::total; ++n) {
            if ((mask >> n & 1U) && (frames[n].flags & fault_mask)) {
                return false;
            }
        }
        return true;
    }

    /* Generate the virtual modules. Only after a complete physical round. */
    void fill_virtual()
    {
        if (!complete()) {
            return;
        }
        for (unsigned id = 1; id <= mmc::param::total; ++id) {
            if (physical_mask & bit(id)) {
                continue;
            }
            Frame f{};
            f.id = static_cast<uint8_t>(id);
            f.mode = frames[0].mode;
            f.cycle = frames[0].cycle;
            f.ref = frames[0].ref;
            f.v = virtual_voltage_code(id, frames[0].cycle);
            f.i = virtual_current_code;
            frames[id - 1] = f;
            virtual_mask = static_cast<uint16_t>(virtual_mask | bit(id));
        }
    }

    /* A measurement (physical or virtual) exists for this zero-based index. */
    bool available(unsigned index) const
    {
        return (((mask | virtual_mask) >> index) & 1U) != 0;
    }

    bool is_virtual(unsigned index) const
    {
        return ((virtual_mask >> index) & 1U) != 0;
    }

    /* Every one of the ten modules is physical and reports that it can drive
     * its gates. Never true in a configuration with virtual modules. */
    bool all_power_ready() const
    {
        if (!complete() || physical_mask != all_mask) {
            return false;
        }
        for (const Frame& f : frames) {
            if (!(f.flags & power_ready_flag)) {
                return false;
            }
        }
        return true;
    }

    bool precharged() const
    {
        if (!healthy()) {
            return false;
        }
        for (unsigned n = 0; n < mmc::param::total; ++n) {
            if (!(mask >> n & 1U)) {
                continue;
            }
            const float v = voltage(frames[n].v);
            if (v < mmc::param::precharge_min_v ||
                v > mmc::param::precharge_max_v) {
                return false;
            }
        }
        return true;
    }
};

} // namespace mmc::wire
