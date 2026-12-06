/*
 * Build-time configuration of one firmware image (selected in platformio.ini).
 *
 *   MMC_MODULE_ID            1 = SM1 (bus and SYNC Master), 2..10 = Follower
 *   MMC_DEPLOYMENT           see below
 *   MMC_POWER_STAGE_ENABLE   1 requests the power stage (ten-board deployment
 *                            only, and only with a valid board calibration)
 *   MMC_DIAG_ARM_CURRENT_MA  diagnostic deployments only: amplitude of a
 *                            virtual arm current, 0 = use the measured current
 *   MMC_UID_CHECK            1 (default): the image runs only on its board
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <stdint.h>

#include "boards.hpp"
#include "mmc/node.hpp"

/* Two physical boards (SM1, SM2) + eight virtual modules (SM3..SM10). */
#define MMC_DEPLOY_TWO_BOARD_DIAGNOSTIC 0
/* Two physical boards, no virtual module: RS485 + SYNC test, never starts. */
#define MMC_DEPLOY_TWO_NODE_COMM_TEST 1
/* Ten physical boards. */
#define MMC_DEPLOY_FULL 2

#ifndef MMC_MODULE_ID
#error "MMC_MODULE_ID is not defined: build through a PlatformIO environment"
#endif
#ifndef MMC_DEPLOYMENT
#error "MMC_DEPLOYMENT is not defined: build through a PlatformIO environment"
#endif
#ifndef MMC_POWER_STAGE_ENABLE
#define MMC_POWER_STAGE_ENABLE 0
#endif
#ifndef MMC_DIAG_ARM_CURRENT_MA
#define MMC_DIAG_ARM_CURRENT_MA 0
#endif
/* SM1 SYNC output at start-up: 0 = OwnTech driver window only, 1 = extended
 * (see src/hrtim_diag.hpp). Switchable at run time with the console key w. */
#ifndef MMC_SYNC_MODE_DEFAULT
#define MMC_SYNC_MODE_DEFAULT 1
#endif
#ifndef MMC_UID_CHECK
#define MMC_UID_CHECK 1
#endif

#if MMC_DEPLOYMENT != MMC_DEPLOY_FULL && MMC_POWER_STAGE_ENABLE != 0
#error "The power stage can only be requested in the ten-board deployment"
#endif
#if MMC_DEPLOYMENT == MMC_DEPLOY_FULL && MMC_DIAG_ARM_CURRENT_MA != 0
#error "The virtual arm current is a diagnostic option only"
#endif

namespace mmc::app {

constexpr unsigned id = MMC_MODULE_ID;
static_assert(valid_id(id), "MMC_MODULE_ID must be 1..10");

constexpr unsigned deployment = MMC_DEPLOYMENT;
constexpr bool full_deployment = deployment == MMC_DEPLOY_FULL;
constexpr uint16_t physical_mask = full_deployment ? wire::all_mask : 0x003;
static_assert((physical_mask & wire::bit(id)) != 0,
              "This module id is not a physical board in this deployment");

constexpr boards::Board board = boards::registry[id - 1U];
constexpr bool calibration_valid = boards::calibration_valid(board.calibration);
constexpr bool uid_check_enabled = MMC_UID_CHECK != 0 && board.uid_word0 != 0;
#if MMC_UID_CHECK != 0
static_assert(board.uid_word0 != 0,
              "No board is registered for this module id (include/boards.hpp)");
#endif

constexpr bool power_stage_requested = MMC_POWER_STAGE_ENABLE != 0;
/* Unlocked only by: ten-board deployment AND build flag AND a calibration
 * measured on this board. When false, the image contains no gate-start code. */
constexpr bool power_stage_enabled =
    full_deployment && power_stage_requested && calibration_valid;

constexpr Config make_config()
{
    Config c{};
    c.id = id;
    c.physical_mask = physical_mask;
    c.virtual_modules = deployment == MMC_DEPLOY_TWO_BOARD_DIAGNOSTIC;
    c.allow_start = deployment != MMC_DEPLOY_TWO_NODE_COMM_TEST;
    c.power_stage_enabled = power_stage_enabled;
    c.diag_arm_current_a = static_cast<float>(MMC_DIAG_ARM_CURRENT_MA) * 0.001f;
    return c;
}
constexpr Config config = make_config();
constexpr Node node = mmc::node(id);
constexpr bool is_master = id == 1;

/* ---- RS485 schedule (calculated; to be confirmed by measurement) --------- *
 *   t = 0         control tick on every board (HRTIM SYNC)
 *   t = tx_guard  SM1 frame, then one frame per physical Follower, each
 *                 started from the receive interrupt of the preceding frame. */
constexpr unsigned frame_bits = wire::size * 10U; /* 8N1 */
/* Driver-enable assertion + de-assertion: 2 x 31 sample times. */
constexpr unsigned de_sixteenths =
    2U * 31U * (param::rs485_oversampling_8 ? 2U : 1U);
constexpr uint32_t frame_time_ns = static_cast<uint32_t>(
    (static_cast<uint64_t>(frame_bits) * 16U + de_sixteenths) * 1000000000ULL /
    (16ULL * param::rs485_wire_baud));
constexpr unsigned tx_guard_us = 25;
/* Allowance per reply for interrupt entry, CRC and transmit start.
 * Engineering estimate, NOT a measurement. */
constexpr unsigned turnaround_budget_us = 10;
constexpr unsigned physical_count = full_deployment ? param::total : 2U;
constexpr uint32_t round_budget_us =
    tx_guard_us +
    static_cast<uint32_t>(
        (static_cast<uint64_t>(physical_count) * frame_time_ns +
         static_cast<uint64_t>(physical_count - 1U) * turnaround_budget_us *
             1000ULL +
         999ULL) /
        1000ULL);
constexpr uint32_t full_round_budget_us =
    tx_guard_us +
    static_cast<uint32_t>(
        (static_cast<uint64_t>(param::total) * frame_time_ns +
         static_cast<uint64_t>(param::total - 1U) * turnaround_budget_us *
             1000ULL +
         999ULL) /
        1000ULL);
static_assert(full_round_budget_us < param::control_period_us,
              "A ten-board round does not fit in the control period");

/* ---- Supervision ---------------------------------------------------------- */
/* The independent watchdog declares the control tick lost after this time. */
constexpr unsigned tick_timeout_us = 3000;
/* A Follower that accepted no SM1 frame for this many control periods (10 ms)
 * forgets the last sequence number, so that a restarted SM1 is accepted. */
constexpr uint32_t master_silence_ticks = 25;
/* A Follower does not answer a poll if its last control tick is older. */
constexpr unsigned reply_freshness_us = 2U * param::control_period_us;

constexpr unsigned frame_queue_capacity = 32;
constexpr unsigned tx_queue_capacity = 8;
static_assert(frame_queue_capacity > param::total, "One full round must fit");

} // namespace mmc::app
