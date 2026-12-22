/* This file is part of the dynarmic project.
 * Copyright (c) 2022 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#include "dynarmic/interface/exclusive_monitor.h"

#include <mcl/assert.hpp>

namespace Dynarmic {

ExclusiveMonitor::ExclusiveMonitor(size_t processor_count)
        : reservations(processor_count) {
    ASSERT(processor_count <= GENERATION_STEP);
    for (size_t i = 0; i < processor_count; ++i) {
        reservations[i].next_generation = i;
    }
}

size_t ExclusiveMonitor::GetProcessorCount() const {
    return reservations.size();
}

void ExclusiveMonitor::Lock() {
    lock.Lock();
}

void ExclusiveMonitor::Unlock() {
    lock.Unlock();
}

bool ExclusiveMonitor::CheckAndClear(size_t processor_id, VAddr address) {
    const VAddr masked_address = address & RESERVATION_GRANULE_MASK;

    // Only this processor's own slot is examined. Invalidating every other
    // processor's reservation - and taking a process-wide lock to do it - is
    // how upstream models a store to the granule, but the host's
    // MemoryWriteExclusive* callbacks already perform that store as an atomic
    // compare-exchange of the guest word, so a reservation that should be lost
    // fails there instead. What is left for the monitor is the part the guest
    // cannot get from a compare-exchange: a store with no matching load of the
    // same address has to fail.
    const VAddr reserved = __atomic_load_n(&reservations[processor_id].address, __ATOMIC_RELAXED);
    if (reserved != masked_address) {
        return false;
    }

    __atomic_store_n(&reservations[processor_id].address, INVALID_EXCLUSIVE_ADDRESS,
                     __ATOMIC_RELAXED);
    return true;
}

void ExclusiveMonitor::Clear() {
    Lock();
    for (Reservation& reservation : reservations) {
        reservation.address = INVALID_EXCLUSIVE_ADDRESS;
    }
    Unlock();
}

void ExclusiveMonitor::ClearProcessor(size_t processor_id) {
    Lock();
    reservations[processor_id].address = INVALID_EXCLUSIVE_ADDRESS;
    Unlock();
}

}  // namespace Dynarmic
