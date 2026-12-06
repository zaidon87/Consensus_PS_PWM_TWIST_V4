/*
 * Execution-time instrumentation with the Cortex-M4 DWT cycle counter
 * (one count per CPU clock cycle, 32 bit, wraps after about 25 s at 170 MHz).
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

extern "C" uint32_t SystemCoreClock;

namespace mmc::timing {

inline volatile uint32_t& reg(uint32_t address)
{
    return *reinterpret_cast<volatile uint32_t*>(address);
}

inline void init()
{
    reg(0xE000EDFCUL) |= 1UL << 24; /* CoreDebug->DEMCR: TRCENA   */
    reg(0xE0001004UL) = 0;          /* DWT->CYCCNT                */
    reg(0xE0001000UL) |= 1UL;       /* DWT->CTRL: CYCCNTENA       */
}

inline uint32_t now()
{
    return reg(0xE0001004UL);
}

/* The counter is usable only if it advances (it does not on a core without
 * DWT or when the debug block is locked). */
inline bool running()
{
    const uint32_t a = now();
    for (volatile unsigned n = 0; n < 16; n = n + 1) {
    }
    return now() != a;
}

inline uint32_t cycles_per_us()
{
    return SystemCoreClock / 1000000UL;
}

/* Cycles -> tenths of a microsecond (valid for intervals below about 2.5 s). */
inline uint32_t to_tenth_us(uint32_t cycles)
{
    const uint32_t per_us = cycles_per_us();
    return per_us == 0 ? 0 : (cycles * 10U) / per_us;
}

inline uint32_t from_us(uint32_t us)
{
    return us * cycles_per_us();
}

} // namespace mmc::timing
