/* This file is part of the dynarmic project.
 * Copyright (c) 2026 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#pragma once

#include <cstddef>

#include <mcl/stdint.hpp>

#include "dynarmic/interface/exclusive_monitor.h"

namespace Dynarmic {

/// What emitted code has to know about ExclusiveMonitor.
struct ExclusiveMonitorLayout {
    using Reservation = ExclusiveMonitor::Reservation;

    static constexpr u64 generation_step = ExclusiveMonitor::GENERATION_STEP;
    static constexpr size_t generation_granule_bits = ExclusiveMonitor::GENERATION_GRANULE_BITS;
    static constexpr size_t generation_slot_bits = ExclusiveMonitor::GENERATION_SLOT_BITS;

    static Reservation* GetReservation(ExclusiveMonitor* monitor, size_t processor_id) {
        return &monitor->reservations[processor_id];
    }

    static u64* GetGenerations(ExclusiveMonitor* monitor) {
        return monitor->generations.data();
    }
};

}  // namespace Dynarmic
