/*
 * Minimal lock-free atomic wrapper over the GCC __atomic builtins, usable from
 * interrupt context on Cortex-M4 (32-bit operations are lock-free).
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once
#include <stdint.h>

namespace mmc::support {
enum memory_order {
    memory_order_relaxed,
    memory_order_acquire,
    memory_order_release,
    memory_order_acq_rel,
    memory_order_seq_cst
};

template <typename T>
class atomic {
    T value_;

    static constexpr int builtin_order(memory_order order) {
        switch (order) {
        case memory_order_acquire: return 2;
        case memory_order_release: return 3;
        case memory_order_acq_rel: return 4;
        case memory_order_seq_cst: return 5;
        case memory_order_relaxed:
        default: return 0;
        }
    }

public:
    constexpr atomic() : value_(T()) {}
    constexpr atomic(T value) : value_(value) {}

    T load(memory_order order = memory_order_seq_cst) const {
        T result;
        __atomic_load(&value_, &result, builtin_order(order));
        return result;
    }

    void store(T value, memory_order order = memory_order_seq_cst) {
        __atomic_store(&value_, &value, builtin_order(order));
    }

    T exchange(T value, memory_order order = memory_order_seq_cst) {
        T result;
        __atomic_exchange(&value_, &value, &result, builtin_order(order));
        return result;
    }

    T fetch_or(T value, memory_order order = memory_order_seq_cst) {
        return __atomic_fetch_or(&value_, value, builtin_order(order));
    }

    T fetch_add(T value, memory_order order = memory_order_seq_cst) {
        return __atomic_fetch_add(&value_, value, builtin_order(order));
    }

    T operator++() {
        return fetch_add(T(1)) + T(1);
    }

    T operator++(int) {
        return fetch_add(T(1));
    }
};
}

static_assert(__atomic_always_lock_free(sizeof(uint32_t), nullptr),
              "Lock-free 32-bit atomics are required");
