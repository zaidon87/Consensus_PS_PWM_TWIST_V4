/*
 * Consensus_PS_PWM_TWIST_V4
 * Decentralised MMC: Ring Neighbour Consensus + PS-PWM on OwnTech SPIN +
 * TWIST V1.4.2. One image per board (MMC_MODULE_ID), see platformio.ini.
 *
 * The control law is our own translation of the original MATLAB function
 * hb_sm_local_ctrl_neighbor (lib/mmc_core). The hardware and communication
 * infrastructure (HRTIM SYNC, RS485 driver, token order) follows the OwnTech
 * CVB_dencentralized benchmark (Ayoub Farah Hassan et al., LAAS-CNRS).
 *
 * The firmware starts idle with every power output stopped.
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include <stdint.h>
#include <string.h>

#include <zephyr/console/console.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "CommunicationAPI.h"
#include "ShieldAPI.h"
#include "SpinAPI.h"
#include "TaskAPI.h"

#include "app_config.hpp"
#include "mmc/consensus.hpp"
#include "control.hpp"
#include "hrtim_diag.hpp"
#include "measurements.hpp"
#include "protection.hpp"
#include "pspwm.hpp"
#include "rs485_link.hpp"
#include "timing.hpp"

namespace {

using namespace mmc;

/* STM32G4 96-bit unique device ID. */
const volatile uint32_t* const device_uid =
    reinterpret_cast<const volatile uint32_t*>(0x1FFF7590UL);

bool identity_ok = false;
bool dwt_ok = false;

const char* deployment_name()
{
    switch (app::deployment) {
    case MMC_DEPLOY_TWO_BOARD_DIAGNOSTIC:
        return "two-board diagnostic (SM1, SM2 physical; SM3..SM10 VIRTUAL)";
    case MMC_DEPLOY_TWO_NODE_COMM_TEST:
        return "two-node communication test (no virtual module, no start)";
    default:
        return "ten-board deployment";
    }
}

const char* mode_name(unsigned mode)
{
    switch (mode) {
    case wire::Idle: return "Idle";
    case wire::Power: return "POWER";
    case wire::Discovery: return "Discovery";
    case wire::DryRun: return "DryRun";
    default: return "?";
    }
}

/* Where the value of module index `index` comes from on this board. */
const char* source(unsigned index, bool is_virtual)
{
    if (is_virtual) {
        return "VIRTUAL";
    }
    return index == app::node.self ? "PHYS-ADC" : "PHYS-RS485";
}

int milli(float value)
{
    return static_cast<int>(value * 1000.0f + (value >= 0.0f ? 0.5f : -0.5f));
}

void print_identity()
{
    printk("SM%u %s arm=%s carrier_phase_deg=%u ring: prev=SM%u next=SM%u\n",
           app::id, app::is_master ? "MASTER (bus + SYNC)" : "FOLLOWER",
           app::node.upper ? "upper" : "lower", app::node.phase_deg,
           app::node.prev + 1U, app::node.next + 1U);
    printk("SM%u UID=%08X-%08X-%08X expected_word0=%08X identity=%s\n", app::id,
           static_cast<unsigned>(device_uid[0]),
           static_cast<unsigned>(device_uid[1]),
           static_cast<unsigned>(device_uid[2]),
           static_cast<unsigned>(app::board.uid_word0),
           !app::uid_check_enabled ? "unchecked"
                                   : identity_ok ? "ok" : "MISMATCH");
    printk("SM%u deployment: %s\n", app::id, deployment_name());
    printk("SM%u Ts=%u us carrier=%u Hz deadtime=%u ns RS485=%u baud Kv=0.2 "
           "deadband=0.1 V Iscale=1 A balance=%u\n",
           app::id, param::control_period_us, param::carrier_hz,
           param::deadtime_ns, static_cast<unsigned>(param::rs485_wire_baud),
           param::balance_enabled ? 1U : 0U);
    printk("SM%u reference M_e3=%d; PWM duty limit_e3=%d; precharge window "
           "%d..%d mV\n",
           app::id, milli(param::modulation_index), milli(param::pwm_duty_max),
           milli(param::precharge_min_v), milli(param::precharge_max_v));
    printk("SM%u power stage: %s; calibration: %s; virtual arm current: %d mA\n",
           app::id,
           app::power_stage_enabled
               ? "UNLOCKED"
               : app::power_stage_requested
                     ? "LOCKED (no valid calibration for this board)"
                     : "disabled in this image (no gate-start code)",
           app::calibration_valid ? "board-specific"
                                  : "NOT established (OwnTech defaults)",
           milli(app::config.diag_arm_current_a));
    printk("SM%u calculated bus round: %u us for %u board(s), %u us for ten "
           "(period %u us); DWT timer %s\n",
           app::id, static_cast<unsigned>(app::round_budget_us),
           app::physical_count, static_cast<unsigned>(app::full_round_budget_us),
           param::control_period_us, dwt_ok ? "ok" : "NOT RUNNING");
}

void print_status()
{
    if (!identity_ok) {
        printk("SM%u halted: board UID does not match this image\n", app::id);
        return;
    }
    const control::Status s = control::status();
    const StepOutput& o = s.out;
    const link::Counters c = link::counters();
    const uint32_t sample = measurements::packed();

    printk("SM%u STATE mode=%s run=%u gate=%u fault=0x%02x tick=%s ticks=%u "
           "tick_losses=%u wdg_trips=%u\n",
           app::id, mode_name(o.mode), o.run ? 1U : 0U,
           protection::gate_on() ? 1U : 0U, protection::latched(),
           protection::tick_present() ? "present" : "ABSENT",
           protection::tick_count(), protection::tick_losses(),
           protection::watchdog_trips());
    if (app::is_master) {
        printk("SM%u MASTER bus_ready=%u start_ready=%u armed=%u "
               "power_possible=%u\n",
               app::id, o.bus_ready ? 1U : 0U, o.start_ready ? 1U : 0U,
               o.armed ? 1U : 0U, o.power_possible ? 1U : 0U);
    }
    printk("SM%u PHYS-ADC vc_mV=%d i_arm_mA=%d sensor_flags=0x%x fresh=%u "
           "calibration=%s\n",
           app::id, milli(wire::voltage(sample & 4095U)),
           milli(wire::current((sample >> 12) & 4095U)), measurements::flags(),
           measurements::fresh() ? 1U : 0U,
           app::calibration_valid ? "board" : "none");
    if (s.mean_valid) {
        printk("SM%u MEAN-20ms vc_mV=%d i_arm_mA=%d (i_arm > 0: current "
               "charging the capacitor)\n",
               app::id, milli(s.vc_mean_v), milli(s.i_arm_mean_a));
    } else {
        printk("SM%u MEAN-20ms not available (no valid sample)\n", app::id);
    }
    printk("SM%u PHYS-RS485 mask=0x%03x expected=0x%03x complete=%u healthy=%u "
           "neighbours=%u cycle=%u\n",
           app::id, o.mask, app::physical_mask, o.complete ? 1U : 0U,
           o.healthy ? 1U : 0U, o.neighbours ? 1U : 0U, o.cycle);
    printk("SM%u VIRTUAL mask=0x%03x%s\n", app::id, o.virtual_mask,
           app::config.virtual_modules ? "" : " (none in this deployment)");
    if (o.run) {
        printk("SM%u CALC m_arm_e3=%d duty_e3=%d | inputs: vc_self_mV=%d "
               "[PHYS-ADC] vc_prev_mV=%d [SM%u %s] vc_next_mV=%d [SM%u %s] "
               "i_arm_mA=%d [%s]\n",
               app::id, milli(o.m_arm), milli(o.duty), milli(o.v_self),
               milli(o.v_prev), app::node.prev + 1U,
               source(app::node.prev, o.prev_virtual), milli(o.v_next),
               app::node.next + 1U, source(app::node.next, o.next_virtual),
               milli(o.i_arm), o.current_virtual ? "VIRTUAL" : "PHYS-ADC");
    } else {
        printk("SM%u CALC no duty (not running)\n", app::id);
    }
    printk("SM%u COMM rx=%u tx=%u echo=%u rx_err=%u crc=%u id=%u token=%u "
           "uart=%u resync=%u overflow=%u withheld=%u incomplete=%u stale=%u "
           "seq_gaps=%u\n",
           app::id, static_cast<unsigned>(c.rx_blocks),
           static_cast<unsigned>(c.tx_frames), static_cast<unsigned>(c.echoes),
           static_cast<unsigned>(c.rx_errors),
           static_cast<unsigned>(c.crc_errors), static_cast<unsigned>(c.id_errors),
           static_cast<unsigned>(c.token_errors),
           static_cast<unsigned>(c.uart_errors), static_cast<unsigned>(c.resyncs),
           static_cast<unsigned>(c.overflows),
           static_cast<unsigned>(c.replies_withheld), s.incomplete_rounds,
           s.stale_periods, s.sequence_gaps);
}

/* Execution-time figures measured on THIS board with the DWT counter since
 * start-up or the last 'z'. Unit: 0.1 us. */
void print_timing()
{
    const control::Status s = control::status();
    const link::Timing t = link::timing();
    printk("SM%u TIME(0.1us) ctrl_step last=%u max=%u overruns=%u | rx_isr "
           "max=%u | tick->first_frame last=%u max=%u | tick->last_frame "
           "last=%u max=%u | master tx delay max=%u | period=%u\n",
           app::id, static_cast<unsigned>(timing::to_tenth_us(s.step_cycles)),
           static_cast<unsigned>(timing::to_tenth_us(s.step_max_cycles)),
           s.overruns, static_cast<unsigned>(timing::to_tenth_us(t.isr_max_cycles)),
           static_cast<unsigned>(timing::to_tenth_us(t.first_cycles)),
           static_cast<unsigned>(timing::to_tenth_us(t.first_max_cycles)),
           static_cast<unsigned>(timing::to_tenth_us(t.last_cycles)),
           static_cast<unsigned>(timing::to_tenth_us(t.last_max_cycles)),
           static_cast<unsigned>(timing::to_tenth_us(t.tx_delay_max_cycles)),
           param::control_period_us * 10U);
}

/* On-target check of the control law: the same function the control step
 * calls, evaluated on fixed inputs. Compared on the PC with the original
 * MATLAB function (MATLAB_reference/on_target_vectors.m). */
void print_selftest()
{
    struct Vector { float m_arm, i_arm, vc_self, vc_prev, vc_next; };
    static const Vector vectors[] = {
        {0.5f, 1.0f, 9.0f, 9.5f, 9.5f},
        {0.5f, 1.0f, 9.5f, 9.5f, 9.5f},
        {0.5f, -1.0f, 9.0f, 9.5f, 9.5f},
        {0.999f, -1.648f, 0.391f, 9.573f, 0.313f},
        {0.3f, 0.25f, 9.2f, 9.8f, 9.9f},
        {0.7f, -0.4f, 10.4f, 9.6f, 9.9f},
        {0.5f, 2.0f, 9.45f, 9.5f, 9.5f},
        {0.25f, 0.05f, 8.0f, 9.0f, 10.5f},
        {0.9f, 10.0f, 0.0f, 20.0f, 20.0f},
        {0.1f, -10.0f, 0.0f, 20.0f, 20.0f},
        {0.62f, 0.8f, 9.71f, 9.48f, 9.53f},
        {0.41f, -2.5f, 9.3f, 9.9f, 9.2f},
    };
    unsigned n = 0;
    for (const Vector& v : vectors) {
        const float d = local_consensus_duty(v.m_arm, v.i_arm, v.vc_self,
                                             v.vc_prev, v.vc_next);
        uint32_t bits = 0;
        memcpy(&bits, &d, sizeof bits);
        printk("SM%u SELFTEST %u duty_e9=%u bits=%08x\n", app::id, n++,
               static_cast<unsigned>(static_cast<double>(d) * 1e9 + 0.5),
               static_cast<unsigned>(bits));
    }
}

void print_help()
{
    printk("s=status  t=timing  r=HRTIM registers  v=control-law self-test  "
           "z=reset timing maxima  "
           "u=identity  i=stop  c=clear faults (idle only)  %sh=help\n",
           app::is_master
               ? "w=SYNC output mode  a=arm start window  p=start (after a)  "
               : "");
}

void console_worker(void*, void*, void*)
{
    while (true) {
        switch (console_getchar()) {
        case 's':
            print_status();
            break;
        case 't':
            print_timing();
            break;
        case 'z':
            link::reset_timing();
            control::reset_timing();
            printk("Timing maxima reset\n");
            break;
        case 'u':
            print_identity();
            break;
        case 'v':
            print_selftest();
            break;
        case 'r':
            /* Read-only: HRTIM configuration and output-enable status. */
            hrtim_diag::print_registers();
            break;
        case 'w':
            /* SM1 only: how the SYNC pulse is emitted (no PWM output). */
            if (app::is_master) {
                const bool extended =
                    hrtim_diag::sync_mode() != hrtim_diag::Extended;
                hrtim_diag::set_sync_mode(extended ? hrtim_diag::Extended
                                                   : hrtim_diag::Upstream);
                printk("SYNC output mode: %s\n",
                       extended ? "extended" : "upstream");
            }
            break;
        case 'i':
            /* Stop is always honoured, immediately and locally. The request
             * is stored first, so that the next control step cannot restart
             * what is stopped here. */
            control::request(Stop);
            if (app::is_master) {
                protection::stop_outputs();
            } else {
                protection::trip(wire::LocalStop);
            }
            printk("Stop requested\n");
            break;
        case 'c':
            printk(protection::clear_latched()
                       ? "Fault latch cleared\n"
                       : "Clear refused: stop first\n");
            break;
        case 'a':
            if (app::is_master && identity_ok) {
                control::request(Arm);
                k_sleep(K_MSEC(5));
                const control::Status s = control::status();
                if (s.out.armed) {
                    printk("Armed: send p within 10 s to start in %s\n",
                           s.out.power_possible
                               ? "POWER mode: GATES WILL BE DRIVEN"
                               : "DryRun mode: gates stay disabled");
                } else {
                    printk("Arm refused: start conditions not met (see s)\n");
                }
            }
            break;
        case 'p':
            if (app::is_master && identity_ok) {
                control::request(Start);
                k_sleep(K_MSEC(5));
                printk(control::status().out.run
                           ? "Started\n"
                           : "Start refused: arm with a first\n");
            }
            break;
        case 'h':
            print_help();
            break;
        default:
            break;
        }
    }
}

K_THREAD_STACK_DEFINE(console_stack, 3072);
struct k_thread console_thread;

[[noreturn]] void halt(const char* reason)
{
    while (true) {
        shield.power.stop(ALL);
        printk("SM%u HALTED: %s. Outputs stopped; no communication.\n", app::id,
               reason);
        print_identity();
        k_sleep(K_SECONDS(5));
    }
}

} // namespace

int main()
{
    /* Outputs stopped before anything else. */
    pspwm::init();
    timing::init();
    dwt_ok = timing::running();

    identity_ok =
        !app::uid_check_enabled || device_uid[0] == app::board.uid_word0;
    k_thread_create(&console_thread, console_stack,
                    K_THREAD_STACK_SIZEOF(console_stack), console_worker,
                    nullptr, nullptr, nullptr, K_PRIO_PREEMPT(5), 0, K_NO_WAIT);

    if (!identity_ok) {
        /* Wrong board for this image: no communication, synchronisation or
         * control is started. */
        halt("board UID does not match this image");
    }
    if (!dwt_ok) {
        /* The SM1 guard time and the reply freshness check need the counter. */
        halt("DWT cycle counter is not running");
    }

    measurements::init();
    protection::init();
    hrtim_diag::init();

    if (task.createCritical(control::step, param::control_period_us) != 0) {
        halt("control task creation failed");
    }

    link::init();
    if (app::is_master) {
        communication.sync.initMaster();
    } else {
        communication.sync.initSlave();
    }
    task.startCritical();

    print_identity();
    print_help();

    /* One line whenever the fault latch or the control tick state changes. */
    unsigned reported = 0;
    bool tick_reported = true;
    while (true) {
        const unsigned fault = protection::latched();
        if (fault != reported) {
            reported = fault;
            printk("SM%u FAULT latch=0x%02x (01 sensor, 02 limit, 04 watchdog, "
                   "08 local stop, 20 sync lost); outputs stopped\n",
                   app::id, fault);
        }
        const bool tick = protection::tick_present();
        if (tick != tick_reported) {
            tick_reported = tick;
            printk("SM%u control tick %s%s\n", app::id,
                   tick ? "present" : "ABSENT",
                   app::is_master ? "" : " (hardware SYNC from SM1)");
        }
        k_sleep(K_MSEC(200));
    }
}
