/*
 * Ring Neighbour Consensus + PS-PWM control kernel.
 *
 * Independent C++ translation of the original MATLAB function
 * hb_sm_local_ctrl_neighbor (MATLAB_reference/extracted/). It is NOT derived
 * from any other firmware translation: gain 0.2, exact tanhf, deadband 0.1 V,
 * saturation 0..1, no sorting, no ranking, no extra correction term.
 *
 * Hardware free. SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include <math.h>

#include "mmc/params.hpp"

namespace mmc {

/* ---- Logical topology: two independent rings ----------------------------- *
 * Upper: SM1-SM2-SM3-SM4-SM5-SM1.  Lower: SM6-SM7-SM8-SM9-SM10-SM6.
 * Carriers: 360/N apart inside an arm, lower arm offset by 180/N.
 * Indices are zero based (index = module id - 1). */
struct Node {
    unsigned self = 0;
    unsigned prev = 0;
    unsigned next = 0;
    unsigned phase_deg = 0;
    bool upper = true;
};

constexpr bool valid_id(unsigned id)
{
    return id >= 1 && id <= param::total;
}

constexpr Node node(unsigned id)
{
    const unsigned n = param::n_per_arm;
    const bool upper = id <= n;
    const unsigned base = upper ? 0U : n;
    const unsigned j = id - 1U - base;
    return Node{id - 1U, base + (j + n - 1U) % n, base + (j + 1U) % n,
                j * (360U / n) + (upper ? 0U : 180U / n), upper};
}

/* ---- The control law ------------------------------------------------------ *
 *   err = 0.5*(Vc_prev + Vc_next) - Vc_i;  |err| < deadband -> 0
 *   dir = tanh(i_arm / Iscale)
 *   m_i = min(max(m_arm + k_v*err*dir, 0), 1)                              */
inline float local_consensus_duty(float m_arm, float i_arm, float vc_self,
                                  float vc_prev, float vc_next)
{
    constexpr float Kv = param::consensus_gain;
    constexpr float deadband = param::voltage_deadband_v;
    constexpr float Iscale = param::current_scale_a;

    float error = 0.5f * (vc_prev + vc_next) - vc_self;

    if (fabsf(error) < deadband) {
        error = 0.0f;
    }

    const float direction = tanhf(i_arm / Iscale);

    const float duty = m_arm + Kv * error * direction;

    return fminf(1.0f, fmaxf(0.0f, duty));
}

/* Guarded call used by the firmware: refuses non-finite or out-of-range
 * inputs instead of producing a duty from them. Returns false -> stop. */
inline bool checked_duty(float m_arm, float i_arm, float vc_self, float vc_prev,
                         float vc_next, bool balance, float& duty)
{
    if (!isfinite(m_arm) || !isfinite(i_arm) || !isfinite(vc_self) ||
        !isfinite(vc_prev) || !isfinite(vc_next) || m_arm < 0.0f ||
        m_arm > 1.0f || vc_self < 0.0f || vc_prev < 0.0f || vc_next < 0.0f) {
        return false;
    }
    const float d = balance
                        ? local_consensus_duty(m_arm, i_arm, vc_self, vc_prev,
                                               vc_next)
                        : fminf(1.0f, fmaxf(0.0f, m_arm));
    if (!isfinite(d)) {
        return false;
    }
    duty = d;
    return true;
}

/* Arm modulation reference from the common sine s = M sin(wt).
 * Sign convention of the validated V2 firmware (upper 0.5(1 - s), lower
 * 0.5(1 + s)); to be confirmed on the bench before energising. */
inline bool arm_reference(float sine, bool upper, float& m_arm)
{
    if (!isfinite(sine) || sine < -1.0f || sine > 1.0f) {
        return false;
    }
    m_arm = 0.5f * (1.0f + (upper ? -sine : sine));
    return true;
}

} // namespace mmc
