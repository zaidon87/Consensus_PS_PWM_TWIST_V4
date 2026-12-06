/*
 * Single-producer / single-consumer lock-free ring. One slot is kept empty,
 * so a ring of capacity C holds C-1 entries.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#pragma once

#include "atomic.hpp"

namespace mmc::support {

template <typename T, unsigned Capacity>
class SpscQueue {
    static_assert(Capacity > 1, "The ring needs at least two slots");

    T entries_[Capacity]{};
    mmc::support::atomic<unsigned> head_{0};
    mmc::support::atomic<unsigned> tail_{0};

public:
    bool push(const T& value)
    {
        const unsigned head = head_.load(mmc::support::memory_order_relaxed);
        const unsigned next = (head + 1U) % Capacity;
        if (next == tail_.load(mmc::support::memory_order_acquire)) {
            return false;
        }

        entries_[head] = value;
        head_.store(next, mmc::support::memory_order_release);
        return true;
    }

    bool pop(T& value)
    {
        const unsigned tail = tail_.load(mmc::support::memory_order_relaxed);
        if (tail == head_.load(mmc::support::memory_order_acquire)) {
            return false;
        }

        value = entries_[tail];
        tail_.store((tail + 1U) % Capacity, mmc::support::memory_order_release);
        return true;
    }
};

} // namespace mmc::support
