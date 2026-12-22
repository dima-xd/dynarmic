/* This file is part of the dynarmic project.
 * Copyright (c) 2018 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include <dynarmic/common/spin_lock.h>

namespace Dynarmic {

using VAddr = std::uint64_t;
using Vector = std::array<std::uint64_t, 2>;

class ExclusiveMonitor {
public:
    /// @param processor_count Maximum number of processors using this global
    ///                        exclusive monitor. Each processor must have a
    ///                        unique id.
    explicit ExclusiveMonitor(size_t processor_count);

    size_t GetProcessorCount() const;

    /// Marks a region containing [address, address+size) to be exclusive to
    /// processor processor_id.
    template<typename T, typename Function>
    T ReadAndMark(size_t processor_id, VAddr address, Function op) {
        static_assert(std::is_trivially_copyable_v<T>);
        Reservation& reservation = reservations[processor_id];

        // The guest's LDREX, and no lock: a processor only writes its own
        // reservation. The generation is read before the word, so a store in
        // between makes the reservation fail rather than succeed wrongly.
        __atomic_store_n(&reservation.address, address & RESERVATION_GRANULE_MASK, __ATOMIC_RELAXED);
        reservation.generation = __atomic_load_n(&generations[GenerationSlot(address)], __ATOMIC_ACQUIRE);
        const T value = op();
        std::memcpy(reservation.value.data(), &value, sizeof(T));
        return value;
    }

    /// Checks to see if processor processor_id has exclusive access to the
    /// specified region and, if it does, executes the operation.
    ///
    /// The store behind `op` is an atomic compare-exchange of the guest word
    /// (the host's MemoryWriteExclusive* callbacks), so a store that changed the
    /// word loses the reservation there. The generation covers what a
    /// compare-exchange cannot see: a word that was written and then written
    /// back to the value this processor read.
    template<typename T, typename Function>
    bool DoExclusiveOperation(size_t processor_id, VAddr address, Function op) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (!CheckAndClear(processor_id, address)) {
            return false;
        }
        Reservation& reservation = reservations[processor_id];
        std::uint64_t& generation = generations[GenerationSlot(address)];
        if (__atomic_load_n(&generation, __ATOMIC_ACQUIRE) != reservation.generation) {
            return false;
        }
        // Published before the store, so that whoever reads the new word also
        // finds the new generation.
        reservation.next_generation += GENERATION_STEP;
        __atomic_store_n(&generation, reservation.next_generation, __ATOMIC_RELEASE);

        T saved_value;
        std::memcpy(&saved_value, reservation.value.data(), sizeof(T));
        return op(saved_value);
    }

    /// Unmark everything.
    void Clear();
    /// Unmark processor id
    void ClearProcessor(size_t processor_id);

private:
    bool CheckAndClear(size_t processor_id, VAddr address);

    // On its own cache line: processors take reservations all the time, and
    // must not take each other's line away while doing so.
    struct alignas(64) Reservation {
        VAddr address = INVALID_EXCLUSIVE_ADDRESS;
        // What the granule's generation was when the word was read.
        std::uint64_t generation = 0;
        // The last generation this processor gave out. The low bits are the
        // processor's index, so no generation is ever used twice.
        std::uint64_t next_generation = 0;
        alignas(16) Vector value{};
    };

    static constexpr VAddr RESERVATION_GRANULE_MASK = 0xFFFF'FFFF'FFFF'FFFFull;
    static constexpr VAddr INVALID_EXCLUSIVE_ADDRESS = 0xDEAD'DEAD'DEAD'DEADull;

    // Every exclusive store gives its granule a new generation. Granules share
    // the slots of a fixed table; a collision makes a reservation fail
    // needlessly, which the architecture allows and the guest retries.
    static constexpr std::uint64_t GENERATION_STEP = 1 << 16;
    static constexpr size_t GENERATION_GRANULE_BITS = 4;
    static constexpr size_t GENERATION_SLOT_BITS = 13;

    static size_t GenerationSlot(VAddr address) {
        return static_cast<size_t>(address >> GENERATION_GRANULE_BITS) & ((size_t{1} << GENERATION_SLOT_BITS) - 1);
    }

    void Lock();
    void Unlock();

    friend volatile int* GetExclusiveMonitorLockPointer(ExclusiveMonitor*);
    friend size_t GetExclusiveMonitorProcessorCount(ExclusiveMonitor*);
    friend VAddr* GetExclusiveMonitorAddressPointer(ExclusiveMonitor*, size_t index);
    friend Vector* GetExclusiveMonitorValuePointer(ExclusiveMonitor*, size_t index);
    friend struct ExclusiveMonitorLayout;

    SpinLock lock;
    std::vector<Reservation> reservations;
    std::array<std::uint64_t, size_t{1} << GENERATION_SLOT_BITS> generations{};
};

}  // namespace Dynarmic
