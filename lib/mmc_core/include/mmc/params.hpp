/*
 * Research parameters of the decentralised MMC (single source).
 *
 * Every value is taken from the original MATLAB/Simulink reference
 * (MATLAB_reference/: param_phase_circuit4_20260216.m, twist_parameters.m and
 * the function hb_sm_local_ctrl_neighbor inside the .slx), except where the
 * comment says "embedded". Differences between simulation and firmware are
 * listed in documentation/SIMULATION_VS_EMBEDDED.md.
 *
 * Hardware free: this file is compiled into the firmware and into the host
 * tests.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

/* 1: neighbour Consensus balancing active (nominal). 0: arm reference only.
 * Must be identical on every board. */
#ifndef MMC_BALANCE_ENABLED
#define MMC_BALANCE_ENABLED 1
#endif

/* RS485 speed. Must be identical on every board.
 *   MMC_RS485_10M625          10.625 Mbaud, 16x oversampling (default).
 *   MMC_RS485_21M25_SPEED_20M 21.25 Mbaud, 8x oversampling: exactly what the
 *                             OwnTech constant SPEED_20M programs. 6 % above
 *                             the 20 Mbps rating of the MAX33046E transceiver. */
#define MMC_RS485_10M625 1
#define MMC_RS485_21M25_SPEED_20M 2
#ifndef MMC_RS485_SPEED
#define MMC_RS485_SPEED MMC_RS485_10M625
#endif

/* Modulation index M of the common sine reference, in 1/1000.
 * 1000 = the model value (m = 1 in param_phase_circuit4_20260216.m).
 * Only SM1 generates the reference, but keep it identical on every board. */
#ifndef MMC_MODULATION_PERMILLE
#define MMC_MODULATION_PERMILLE 1000
#endif

/* Upper duty limit of the PWM stage, in 1/1000. Hardware limit only: the
 * control law still saturates at 0..1 as in the model. 950 follows the
 * CARROTS bench practice (bootstrap supply of the high-side driver, issue I3 /
 * proposition P3c of phase_openloop_CVB_test_tutorial.md). Not yet confirmed
 * at 200 kHz on the bench. */
#ifndef MMC_DUTY_MAX_PERMILLE
#define MMC_DUTY_MAX_PERMILLE 950
#endif

namespace mmc::param {

/* ---- Topology (N = 5 in param_phase_circuit4_20260216.m) ---------------- */
constexpr unsigned n_per_arm = 5;
constexpr unsigned total = 2U * n_per_arm; /* SM1..SM5 upper, SM6..SM10 lower */

/* ---- Timing -------------------------------------------------------------- */
constexpr unsigned control_period_us = 400;   /* embedded; model f_control = 10 kHz */
constexpr unsigned carrier_hz = 200000;       /* twist_freq_switching            */
constexpr float fundamental_hz = 50.0f;       /* f0                              */
constexpr unsigned deadtime_ns = 200;         /* twist_dead_time                 */
constexpr unsigned adc_sampling_hz = 20000;   /* twist_freq_data_sampling        */
constexpr unsigned adc_decimation = carrier_hz / adc_sampling_hz;
constexpr unsigned carrier_periods_per_control =
    control_period_us / (1000000U / carrier_hz); /* 80 */

/* ---- Reference: s(t) = M sin(2 pi f0 t); m = 1 and a = 1 in the model ---- */
constexpr float modulation_index =
    static_cast<float>(MMC_MODULATION_PERMILLE) / 1000.0f;
static_assert(MMC_MODULATION_PERMILLE >= 1 && MMC_MODULATION_PERMILLE <= 1000,
              "Modulation index must be within 0.001 .. 1");

/* ---- PWM stage (hardware limit, embedded) -------------------------------- */
constexpr float pwm_duty_max =
    static_cast<float>(MMC_DUTY_MAX_PERMILLE) / 1000.0f;
static_assert(MMC_DUTY_MAX_PERMILLE >= 500 && MMC_DUTY_MAX_PERMILLE <= 1000,
              "PWM duty limit must be within 0.5 .. 1");

/* ---- Consensus law (hb_sm_local_ctrl_neighbor) --------------------------- */
constexpr float consensus_gain = 0.2f;          /* k_v      [1/V] */
constexpr float voltage_deadband_v = 0.1f;      /* deadband [V]   */
constexpr float current_scale_a = 1.0f;         /* Iscale   [A]   */
constexpr bool balance_enabled = MMC_BALANCE_ENABLED != 0;

/* ---- Electrical design values (documentation of the model plant) --------- */
constexpr float dc_link_v = 48.0f;                          /* VDC   */
constexpr float capacitor_nominal_v = dc_link_v / n_per_arm; /* 9.6 V */
constexpr float arm_inductance_h = 20.0e-3f;                /* L_arm */
constexpr float load_resistance_ohm = 15.0f;                /* R     */
constexpr float dc_bus_capacitance_f = 4400.0e-6f;          /* C_bus */
constexpr float module_capacitance_f = 1868.4e-6f;          /* C_m   */

/* ---- Bus transport scaling (12-bit fields), embedded --------------------- */
constexpr float voltage_range_v = 160.0f;  /* 0 .. 160 V    -> 0 .. 4095 */
constexpr float current_range_a = 20.0f;   /* -10 .. +10 A  -> 0 .. 4095 */

/* ---- Protection thresholds, embedded and provisional --------------------- *
 * Bench limits for the 48 V / 5 = 9.6 V configuration. Confirm them for the
 * actual bench before any powered test. */
constexpr float capacitor_overvoltage_v = 15.0f;
constexpr float arm_overcurrent_a = 8.0f;
/* Precharge window checked by SM1 before a Power start. With every gate
 * blocked the ten capacitors charge in series through the body diodes:
 * 48 V / 10 = 4.8 V per module before diode drops (about 4.2 V expected),
 * i.e. half the nominal 9.6 V. The lower limit must therefore sit below
 * that level (it was 6.0 V up to V4, which no blocked-state precharge on a
 * 48 V link can reach). 2.5 V still rejects an absent or shorted module and
 * allows a first test on a reduced DC link (>= 36 V). */
constexpr float precharge_min_v = 2.5f;
constexpr float precharge_max_v = 12.5f;
constexpr float running_undervoltage_v = 2.0f;
constexpr float negative_voltage_tolerance_v = 0.5f;

/* ---- RS485 --------------------------------------------------------------- *
 * The OwnTech driver programs the baud divider for 16x oversampling; with 8x
 * oversampling the wire rate is twice the programmed value. */
#if MMC_RS485_SPEED == MMC_RS485_10M625
constexpr uint32_t rs485_divider_baud = 10625000UL;
constexpr bool rs485_oversampling_8 = false;
#elif MMC_RS485_SPEED == MMC_RS485_21M25_SPEED_20M
constexpr uint32_t rs485_divider_baud = 10625000UL;
constexpr bool rs485_oversampling_8 = true;
#else
#error "Unknown MMC_RS485_SPEED option"
#endif
constexpr uint32_t rs485_wire_baud =
    rs485_oversampling_8 ? 2UL * rs485_divider_baud : rs485_divider_baud;

static_assert(control_period_us % (1000000U / carrier_hz) == 0,
              "The control period must be an integer number of carrier periods");
static_assert(carrier_periods_per_control == 80, "400 us = 80 carrier periods");
static_assert(360U % n_per_arm == 0 && 180U % n_per_arm == 0,
              "Carrier phases must be whole degrees");

} // namespace mmc::param
