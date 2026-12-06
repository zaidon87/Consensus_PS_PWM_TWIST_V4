/*
 * Physical boards: identity and sensor calibration, one record per module id.
 *
 * Only boards that were actually identified are listed. UIDs of Ayoub's and
 * Ana's boards and their calibration coefficients are deliberately NOT here:
 * a calibration belongs to one PCB and must be measured on that PCB.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

namespace mmc::boards {

/* Linear sensor conversion: value = gain * raw + offset. */
struct Calibration {
    /* true only when the coefficients were measured on THIS board. */
    bool established = false;
    float v_high_gain = 0.0f;   /* capacitor voltage, V_HIGH [V/LSB] */
    float v_high_offset = 0.0f; /*                           [V]     */
    float i2_low_gain = 0.0f;   /* arm current, I2_LOW       [A/LSB] */
    float i2_low_offset = 0.0f; /*                           [A]     */
};

struct Board {
    /* First word of the STM32G474 96-bit unique ID (address 0x1FFF7590).
     * 0 = no board assigned to this module id. */
    uint32_t uid_word0 = 0;
    Calibration calibration{};
};

constexpr bool calibration_valid(const Calibration& c)
{
    return c.established && c.v_high_gain > 0.0f && c.i2_low_gain != 0.0f &&
           c.v_high_gain == c.v_high_gain && c.i2_low_gain == c.i2_low_gain &&
           c.v_high_offset == c.v_high_offset &&
           c.i2_low_offset == c.i2_low_offset;
}

/* Index = module id - 1.
 *
 * SM1  USB serial 423250070032002C, UID 0032002C-42325007-20303853
 * SM2  USB serial 423250070032003B, UID 0032003B-42325007-20303853
 * (identified over USB enumeration and from the UID printed by earlier
 *  firmware; see HARDWARE_SETUP.md).
 *
 * Calibration of both boards: NOT ESTABLISHED. They run on the OwnTech
 * default conversion parameters and their power stage is locked. After a
 * board is calibrated, enter its coefficients, set established = true and
 * note date and method in HARDWARE_SETUP.md.
 *
 * SM3..SM10: no board assigned. Do not invent UIDs.
 *
 * Ten-board converter (MMC_10_BOARDS_CONSENSUS.md). The table is edited by
 *   python scripts/bench_register.py uid --module <k>
 *   python scripts/bench_register.py calibration --module <k> ...
 * which keep one line per module in exactly this layout:
 *   {uid_word0, {established, v_high_gain, v_high_offset,
 *                i2_low_gain, i2_low_offset}}
 * SM1..SM5 are the upper arm (connected to DC+), SM6..SM10 the lower arm.
 * I2_LOW must be calibrated as the current LEAVING the VLOW2 terminal
 * (OwnTech buck convention); the firmware uses arm current = -I2_LOW. */
constexpr Board registry[10] = {
    /* SM1  */ {0x0032002CUL, {}},
    /* SM2  */ {0x0032003BUL, {}},
    /* SM3  */ {0, {}},
    /* SM4  */ {0, {}},
    /* SM5  */ {0, {}},
    /* SM6  */ {0, {}},
    /* SM7  */ {0, {}},
    /* SM8  */ {0, {}},
    /* SM9  */ {0, {}},
    /* SM10 */ {0, {}},
};

} // namespace mmc::boards
