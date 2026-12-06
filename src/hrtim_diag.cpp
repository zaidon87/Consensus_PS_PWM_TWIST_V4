/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include "hrtim_diag.hpp"

#include <soc.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "app_config.hpp"
#include "timing.hpp"

/* Defined in the vendored OwnTech HRTIM driver (local patch, hrtim.c). */
extern "C" volatile uint32_t hrtim_sync_out_until_rollover;

namespace mmc::hrtim_diag {

namespace {

constexpr unsigned timer_a = 0;
constexpr unsigned timer_c = 2;

uint32_t busy_wait_cycles = 0; /* measured duration of k_busy_wait(1) */

/* Master-timer period in picoseconds per count: the HRTIM runs from the
 * 170 MHz clock multiplied by 32 by its DLL, divided by 2^CKPSC. */
uint64_t count_fs()
{
    const uint32_t ckpsc = HRTIM1->sMasterRegs.MCR & 7U;
    const uint32_t base_mhz = SystemCoreClock / 1000000UL * 32U;
    return base_mhz == 0 ? 0 : (1000000000ULL << ckpsc) / base_mhz;
}

uint32_t count_ps()
{
    return static_cast<uint32_t>(count_fs() / 1000U);
}

} // namespace

void init()
{
    /* Duration of the upstream SYNC window, measured with the same call. */
    uint32_t best = 0xFFFFFFFFUL;
    for (unsigned n = 0; n < 8; ++n) {
        const uint32_t t0 = timing::now();
        k_busy_wait(1);
        const uint32_t d = timing::now() - t0;
        if (d < best) {
            best = d;
        }
    }
    busy_wait_cycles = best;
    hrtim_sync_out_until_rollover = MMC_SYNC_MODE_DEFAULT;
}

void set_sync_mode(SyncMode value)
{
    hrtim_sync_out_until_rollover = value;
}

SyncMode sync_mode()
{
    return hrtim_sync_out_until_rollover != 0 ? Extended : Upstream;
}
void print_registers()
{
    const HRTIM_Master_TypeDef& m = HRTIM1->sMasterRegs;
    const HRTIM_Timerx_TypeDef& a = HRTIM1->sTimerxRegs[timer_a];
    const HRTIM_Timerx_TypeDef& c = HRTIM1->sTimerxRegs[timer_c];
    const HRTIM_Common_TypeDef& k = HRTIM1->sCommonRegs;
    const uint32_t ps = count_ps();

    printk("SM%u HRTIM-REG MCR=%08x MPER=%u MREP=%u MCMP1=%u MCMP2=%u "
           "MDIER=%08x count_ps=%u\n",
           app::id, static_cast<unsigned>(m.MCR), static_cast<unsigned>(m.MPER),
           static_cast<unsigned>(m.MREP), static_cast<unsigned>(m.MCMP1R),
           static_cast<unsigned>(m.MCMP2R), static_cast<unsigned>(m.MDIER),
           static_cast<unsigned>(ps));
    printk("SM%u HRTIM-REG TIMA CR=%08x CR2=%08x PER=%u CMP1=%u RST=%08x "
           "DT=%08x OUT=%08x\n",
           app::id, static_cast<unsigned>(a.TIMxCR),
           static_cast<unsigned>(a.TIMxCR2), static_cast<unsigned>(a.PERxR),
           static_cast<unsigned>(a.CMP1xR), static_cast<unsigned>(a.RSTxR),
           static_cast<unsigned>(a.DTxR), static_cast<unsigned>(a.OUTxR));
    printk("SM%u HRTIM-REG TIMC CR=%08x CR2=%08x PER=%u CMP1=%u RST=%08x "
           "DT=%08x OUT=%08x\n",
           app::id, static_cast<unsigned>(c.TIMxCR),
           static_cast<unsigned>(c.TIMxCR2), static_cast<unsigned>(c.PERxR),
           static_cast<unsigned>(c.CMP1xR), static_cast<unsigned>(c.RSTxR),
           static_cast<unsigned>(c.DTxR), static_cast<unsigned>(c.OUTxR));
    /* OENR reads back the output-enable STATUS of the ten HRTIM outputs
     * (bit 0 TA1 ... bit 5 TC2). Zero: every output is disabled. */
    printk("SM%u HRTIM-REG OENR=%08x (0 = all PWM outputs disabled) "
           "ODSR=%08x CR1=%08x GPIOB_MODER=%08x\n",
           app::id, static_cast<unsigned>(k.OENR), static_cast<unsigned>(k.ODSR),
           static_cast<unsigned>(k.CR1), static_cast<unsigned>(GPIOB->MODER));

    /* Decoded figures (CALC from the registers above). */
    const uint32_t mper = m.MPER;
    const uint32_t period_ps = static_cast<uint32_t>((mper + 1U) * count_fs() / 1000U);
    const uint32_t carrier_hz =
        period_ps == 0 ? 0
                       : static_cast<uint32_t>(1000000000000ULL / period_ps);
    const uint32_t phase_mdeg =
        mper == 0 ? 0
                  : static_cast<uint32_t>(
                        (static_cast<uint64_t>(m.MCMP2R) * 360000ULL) /
                        (mper + 1U));
    const bool timc_on_cmp2 = (c.RSTxR & HRTIM_RSTR_MSTCMP2) != 0;
    const bool timc_on_per = (c.RSTxR & HRTIM_RSTR_MSTPER) != 0;
    const uint32_t dt_psc = (c.DTxR >> 10) & 7U;
    /* Dead-time step: tHRTIM / 8 * 2^DTPRSC, tHRTIM = 1 / 170 MHz. */
    const uint32_t dt_step_ps =
        (1000000UL / (SystemCoreClock / 1000000UL) / 8U) << dt_psc;
    printk("SM%u HRTIM-CALC master_period_ns=%u carrier_hz=%u control_period_us=%u "
           "TIMC reset on %s, carrier_phase_mdeg=%u up_down=%u "
           "deadtime_rising_ns=%u deadtime_falling_ns=%u\n",
           app::id, static_cast<unsigned>(period_ps / 1000U),
           static_cast<unsigned>(carrier_hz),
           static_cast<unsigned>((static_cast<uint64_t>(period_ps) *
                                  (m.MREP + 1U)) / 1000000ULL),
           timc_on_cmp2 ? "master CMP2" : timc_on_per ? "master period" : "none",
           static_cast<unsigned>(timc_on_cmp2 ? phase_mdeg : 0U),
           static_cast<unsigned>((c.TIMxCR2 & HRTIM_TIMCR2_UDM) != 0 ? 1U : 0U),
           static_cast<unsigned>(((c.DTxR & 0x1FFU) * dt_step_ps) / 1000U),
           static_cast<unsigned>((((c.DTxR >> 16) & 0x1FFU) * dt_step_ps) /
                                 1000U));

    if (app::is_master) {
        printk("SM%u SYNC-OUT window=%s (upstream window measured: %u ns; "
               "carrier period %u ns)\n",
               app::id,
               sync_mode() == Extended ? "until next roll-over (local patch)"
                                       : "upstream k_busy_wait(1)",
               static_cast<unsigned>(timing::to_tenth_us(busy_wait_cycles) * 100U),
               static_cast<unsigned>(period_ps / 1000U));
    } else {
        printk("SM%u SYNC-IN source=%s reset_master_on_sync=%u PB2_mode=%u "
               "(2 = alternate function)\n",
               app::id,
               (m.MCR & HRTIM_MCR_SYNC_IN) == HRTIM_MCR_SYNC_IN
                   ? "external pin" : "other",
               static_cast<unsigned>((m.MCR & HRTIM_MCR_SYNCRSTM) != 0 ? 1U : 0U),
               static_cast<unsigned>((GPIOB->MODER >> 4) & 3U));
    }
}

} // namespace mmc::hrtim_diag
