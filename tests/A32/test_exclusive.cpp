/* This file is part of the dynarmic project.
 * Copyright (c) 2026 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#include <array>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#if defined(__linux__)
#    include <sys/mman.h>
#    include <unistd.h>
#endif

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "./testenv.h"
#include "dynarmic/interface/A32/a32.h"
#include "dynarmic/interface/exclusive_monitor.h"

using namespace Dynarmic;

namespace {

constexpr u32 data_address = 0x800;

constexpr u32 ldrexb = 0xe1d10f9f;  // LDREXB R0, [R1]
constexpr u32 ldrexh = 0xe1f10f9f;  // LDREXH R0, [R1]
constexpr u32 ldrex = 0xe1910f9f;   // LDREX  R0, [R1]
constexpr u32 ldrexd = 0xe1b14f9f;  // LDREXD R4, R5, [R1]
constexpr u32 strexb = 0xe1c12f93;  // STREXB R2, R3, [R1]
constexpr u32 strexh = 0xe1e12f93;  // STREXH R2, R3, [R1]
constexpr u32 strex = 0xe1812f93;   // STREX  R2, R3, [R1]
constexpr u32 strexd = 0xe1a12f96;  // STREXD R2, R6, R7, [R1]
constexpr u32 clrex = 0xf57ff01f;   // CLREX
constexpr u32 b_self = 0xeafffffe;  // B .

// Exclusive stores as a host has to do them: atomic, and only over the value
// the guest read.
class ExclusiveTestEnv final : public A32FastmemTestEnv {
public:
    using A32FastmemTestEnv::A32FastmemTestEnv;

    size_t exclusive_callbacks = 0;
    bool access_memory = true;

    bool MemoryWriteExclusive8(u32 vaddr, u8 value, u8 expected) override { return Exchange(vaddr, value, expected); }
    bool MemoryWriteExclusive16(u32 vaddr, u16 value, u16 expected) override { return Exchange(vaddr, value, expected); }
    bool MemoryWriteExclusive32(u32 vaddr, u32 value, u32 expected) override { return Exchange(vaddr, value, expected); }
    bool MemoryWriteExclusive64(u32 vaddr, u64 value, u64 expected) override { return Exchange(vaddr, value, expected); }

private:
    template<typename T>
    bool Exchange(u32 vaddr, T value, T expected) {
        exclusive_callbacks++;
        if (!access_memory || vaddr % sizeof(T) != 0) {
            return true;
        }
        return __atomic_compare_exchange_n(reinterpret_cast<T*>(backing_memory + vaddr), &expected, value, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }
};

struct Processor {
    Processor(char* memory, ExclusiveMonitor& monitor, size_t id, bool fastmem_exclusive, bool recompile = true)
            : env(memory) {
        A32::UserConfig config{};
        config.callbacks = &env;
        config.global_monitor = &monitor;
        config.processor_id = id;
        config.fastmem_pointer = reinterpret_cast<uintptr_t>(memory);
        config.fastmem_exclusive_access = fastmem_exclusive;
        config.recompile_on_exclusive_fastmem_failure = recompile;
        config.code_cache_size = 8 * 1024 * 1024;
        jit = std::make_unique<A32::Jit>(config);
        jit->SetCpsr(0x000001d0);  // User-mode
        jit->Regs()[1] = data_address;
    }

    void Run(u32 pc, size_t instructions) {
        jit->Regs()[15] = pc;
        env.ticks_left = instructions;
        jit->Run();
    }

    ExclusiveTestEnv env;
    std::unique_ptr<A32::Jit> jit;
};

void WriteCode(char* memory, u32 address, std::vector<u32> code) {
    code.push_back(b_self);
    std::memcpy(memory + address, code.data(), code.size() * sizeof(u32));
}

}  // namespace

TEST_CASE("arm: Exclusive access of every size", "[arm][A32]") {
    const bool fastmem_exclusive = GENERATE(false, true);
    const auto [size, load, store] = GENERATE(std::array<u32, 3>{1, ldrexb, strexb},
                                              std::array<u32, 3>{2, ldrexh, strexh},
                                              std::array<u32, 3>{4, ldrex, strex},
                                              std::array<u32, 3>{8, ldrexd, strexd});

    alignas(16) std::array<char, 4096> memory{};
    ExclusiveMonitor monitor{1};
    Processor cpu{memory.data(), monitor, 0, fastmem_exclusive};

    WriteCode(memory.data(), 0, {load, store, 0xe1a08002 /* MOV R8, R2 */, store});
    const u64 before = 0x8877'6655'4433'2211;
    std::memcpy(&memory[data_address], &before, sizeof(before));
    cpu.jit->Regs()[3] = 0xa4a3a2a1;
    cpu.jit->Regs()[6] = 0xa4a3a2a1;
    cpu.jit->Regs()[7] = 0xa8a7a6a5;
    cpu.Run(0, 5);

    const u64 mask = size == 8 ? ~u64(0) : (u64(1) << (size * 8)) - 1;
    const auto& regs = cpu.jit->Regs();
    const u64 loaded = size == 8 ? regs[4] | u64(regs[5]) << 32 : regs[0];
    u64 after;
    std::memcpy(&after, &memory[data_address], sizeof(after));

    CHECK(loaded == (before & mask));
    CHECK(after == ((before & ~mask) | (0xa8a7'a6a5'a4a3'a2a1 & mask)));
    CHECK(regs[8] == 0);
    CHECK(regs[2] == 1);  // The reservation was used up by the first store.
    CHECK(cpu.env.exclusive_callbacks == (fastmem_exclusive ? 0 : 1));
}

TEST_CASE("arm: Exclusive store without a valid reservation", "[arm][A32]") {
    const bool fastmem_exclusive = GENERATE(false, true);

    alignas(16) std::array<char, 4096> memory{};
    ExclusiveMonitor monitor{1};
    Processor cpu{memory.data(), monitor, 0, fastmem_exclusive};

    SECTION("No load") {
        WriteCode(memory.data(), 0, {strex});
    }
    SECTION("CLREX") {
        WriteCode(memory.data(), 0, {ldrex, clrex, strex});
    }
    SECTION("Another address") {
        WriteCode(memory.data(), 0, {ldrex, 0xe2811020 /* ADD R1, R1, #32 */, strex});
    }
    SECTION("The word has changed") {
        WriteCode(memory.data(), 0, {ldrex, 0xe5813000 /* STR R3, [R1] */, strex});
        cpu.jit->Regs()[3] = 7;
    }

    cpu.jit->Regs()[2] = 0xdead;
    cpu.Run(0, 5);
    CHECK(cpu.jit->Regs()[2] == 1);
}

TEST_CASE("arm: Exclusive accesses of two processors", "[arm][A32]") {
    const bool fastmem_exclusive0 = GENERATE(false, true);
    const bool fastmem_exclusive1 = GENERATE(false, true);

    alignas(16) std::array<char, 4096> memory{};
    ExclusiveMonitor monitor{2};
    Processor cpu0{memory.data(), monitor, 0, fastmem_exclusive0};
    Processor cpu1{memory.data(), monitor, 1, fastmem_exclusive1};

    WriteCode(memory.data(), 0x00, {ldrex});
    WriteCode(memory.data(), 0x10, {strex});
    cpu0.jit->Regs()[3] = 10;
    cpu1.jit->Regs()[3] = 11;

    SECTION("A load leaves the other reservation alone") {
        cpu0.Run(0x00, 2);
        cpu1.Run(0x00, 2);
        cpu0.Run(0x10, 2);
        cpu1.Run(0x10, 2);
        CHECK(cpu0.jit->Regs()[2] == 0);
        CHECK(cpu1.jit->Regs()[2] == 1);
        CHECK(memory[data_address] == 10);
    }

    SECTION("A word that changed and changed back") {
        cpu0.Run(0x00, 2);
        cpu1.Run(0x00, 2);
        cpu1.Run(0x10, 2);
        CHECK(cpu1.jit->Regs()[2] == 0);
        cpu1.jit->Regs()[3] = 0;
        cpu1.Run(0x00, 2);
        cpu1.Run(0x10, 2);
        CHECK(cpu1.jit->Regs()[2] == 0);
        CHECK(memory[data_address] == 0);
        cpu0.Run(0x10, 2);
        CHECK(cpu0.jit->Regs()[2] == 1);
        CHECK(memory[data_address] == 0);
    }
}

TEST_CASE("arm: Misaligned exclusive access goes to the callbacks", "[arm][A32]") {
    alignas(16) std::array<char, 4096> memory{};
    ExclusiveMonitor monitor{1};
    Processor cpu{memory.data(), monitor, 0, true};

    WriteCode(memory.data(), 0, {ldrex, strex});
    cpu.jit->Regs()[1] = data_address + 2;
    cpu.Run(0, 3);
    CHECK(cpu.jit->Regs()[2] == 0);
    CHECK(cpu.env.exclusive_callbacks == 1);
}

#if defined(__linux__)
// Hidden: Catch2 puts its own SIGSEGV handler in front of ours before every
// test, so this one only works in a process where no other test ran before it.
TEST_CASE("arm: Exclusive store to a read-only page goes to the callbacks", "[arm][A32][.]") {
    const size_t page_size = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    char* const memory = static_cast<char*>(mmap(nullptr, 2 * page_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    REQUIRE(memory != MAP_FAILED);
    WriteCode(memory, 0, {ldrex, strex});
    REQUIRE(mprotect(memory + page_size, page_size, PROT_READ) == 0);
    for (const bool recompile : {false, true}) {
        ExclusiveMonitor monitor{1};
        Processor cpu{memory, monitor, 0, true, recompile};
        cpu.env.access_memory = false;
        cpu.jit->Regs()[1] = static_cast<u32>(page_size);
        for (size_t runs = 1; runs <= 2; ++runs) {
            cpu.jit->Regs()[2] = 0xdead;
            cpu.Run(0, 3);
            CHECK(cpu.jit->Regs()[2] == 0);
            CHECK(cpu.env.exclusive_callbacks == runs);
        }
    }
    munmap(memory, 2 * page_size);
}
#endif

TEST_CASE("arm: Counter incremented by several processors", "[arm][A32]") {
    constexpr size_t processor_count = 4;
    constexpr u32 increments = 50000;
    const bool fastmem_exclusive = GENERATE(false, true);

    alignas(16) std::array<char, 4096> memory{};
    ExclusiveMonitor monitor{processor_count};
    WriteCode(memory.data(), 0, {
                                    ldrex,
                                    0xe2803001,  // ADD R3, R0, #1
                                    strex,
                                    0xe3520000,  // CMP R2, #0
                                    0x1afffffa,  // BNE -6 (LDREX)
                                    0xe25aa001,  // SUBS R10, R10, #1
                                    0x1afffff8,  // BNE -8 (LDREX)
                                });

    std::vector<std::unique_ptr<Processor>> processors;
    for (size_t i = 0; i < processor_count; ++i) {
        processors.push_back(std::make_unique<Processor>(memory.data(), monitor, i, fastmem_exclusive));
        processors.back()->jit->Regs()[10] = increments;
    }
    std::vector<std::thread> threads;
    for (auto& processor : processors) {
        threads.emplace_back([&cpu = *processor] {
            while (cpu.jit->Regs()[10] != 0) {
                cpu.env.ticks_left = 10000;
                cpu.jit->Run();
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }

    u32 counter;
    std::memcpy(&counter, &memory[data_address], sizeof(counter));
    CHECK(counter == processor_count * increments);
}
