/* This file is part of the dynarmic project.
 * Copyright (c) 2016 MerryMage
 * SPDX-License-Identifier: 0BSD
 */

#include <array>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "./testenv.h"
#include "dynarmic/frontend/A32/a32_location_descriptor.h"
#include "dynarmic/interface/A32/a32.h"

using namespace Dynarmic;

static A32::UserConfig GetUserConfig(ArmTestEnv* testenv) {
    A32::UserConfig user_config;
    user_config.optimizations &= ~OptimizationFlag::FastDispatch;
    user_config.callbacks = testenv;
    return user_config;
}

TEST_CASE("arm: Opt Failure: Const folding in MostSignificantWord", "[arm][A32]") {
    // This was a randomized test-case that was failing.
    // This was due to constant folding for MostSignificantWord
    // failing to take into account an associated GetCarryFromOp
    // pseudoinstruction.

    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe30ad071,  // movw, sp, #41073
        0xe75efd3d,  // smmulr lr, sp, sp
        0xa637af1e,  // shadd16ge r10, r7, lr
        0xf57ff01f,  // clrex
        0x86b98879,  // sxtahhi r8, r9, r9, ror #16
        0xeafffffe,  // b +#0
    };

    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 6;
    jit.Run();

    // If we don't trigger the GetCarryFromOp ASSERT, we're fine.
}

TEST_CASE("arm: Unintended modification in SetCFlag", "[arm][A32]") {
    // This was a randomized test-case that was failing.
    //
    // IR produced for location {12, !T, !E} was:
    // %0     = GetRegister r1
    // %1     = SubWithCarry %0, #0x3e80000, #1
    // %2     = GetCarryFromOp %1
    // %3     = GetOverflowFromOp %1
    // %4     = MostSignificantBit %1
    //          SetNFlag %4
    // %6     = IsZero %1
    //          SetZFlag %6
    //          SetCFlag %2
    //          SetVFlag %3
    // %10    = GetRegister r5
    // %11    = AddWithCarry %10, #0x8a00, %2
    //          SetRegister r4, %11
    //
    // The reference to %2 in instruction %11 was the issue, because instruction %8
    // told the register allocator it was a Use but then modified the value.
    // Changing the EmitSet*Flag instruction to declare their arguments as UseScratch
    // solved this bug.

    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe35f0cd9,  // cmp pc, #55552
        0xe11c0474,  // tst r12, r4, ror r4
        0xe1a006a7,  // mov r0, r7, lsr #13
        0xe35107fa,  // cmp r1, #0x3E80000
        0xe2a54c8a,  // adc r4, r5, #35328
        0xeafffffe,  // b +#0
    };

    jit.Regs() = {
        0x6973b6bb, 0x267ea626, 0x69debf49, 0x8f976895, 0x4ecd2d0d, 0xcf89b8c7, 0xb6713f85, 0x15e2aa5,
        0xcd14336a, 0xafca0f3e, 0xace2efd9, 0x68fb82cd, 0x775447c0, 0xc9e1f8cd, 0xebe0e626, 0x0};
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 6;
    jit.Run();

    REQUIRE(jit.Regs()[0] == 0x00000af1);
    REQUIRE(jit.Regs()[1] == 0x267ea626);
    REQUIRE(jit.Regs()[2] == 0x69debf49);
    REQUIRE(jit.Regs()[3] == 0x8f976895);
    REQUIRE(jit.Regs()[4] == 0xcf8a42c8);
    REQUIRE(jit.Regs()[5] == 0xcf89b8c7);
    REQUIRE(jit.Regs()[6] == 0xb6713f85);
    REQUIRE(jit.Regs()[7] == 0x015e2aa5);
    REQUIRE(jit.Regs()[8] == 0xcd14336a);
    REQUIRE(jit.Regs()[9] == 0xafca0f3e);
    REQUIRE(jit.Regs()[10] == 0xace2efd9);
    REQUIRE(jit.Regs()[11] == 0x68fb82cd);
    REQUIRE(jit.Regs()[12] == 0x775447c0);
    REQUIRE(jit.Regs()[13] == 0xc9e1f8cd);
    REQUIRE(jit.Regs()[14] == 0xebe0e626);
    REQUIRE(jit.Regs()[15] == 0x00000014);
    REQUIRE(jit.Cpsr() == 0x200001d0);
}

TEST_CASE("arm: shsax (Edge-case)", "[arm][A32]") {
    // This was a randomized test-case that was failing.
    //
    // The issue here was one of the words to be subtracted was 0x8000.
    // When the 2s complement was calculated by (~a + 1), it was 0x8000.

    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe63dbf59,  // shsax r11, sp, r9
        0xeafffffe,  // b +#0
    };

    jit.Regs() = {
        0x3a3b8b18, 0x96156555, 0xffef039f, 0xafb946f2, 0x2030a69a, 0xafe09b2a, 0x896823c8, 0xabde0ded,
        0x9825d6a6, 0x17498000, 0x999d2c95, 0x8b812a59, 0x209bdb58, 0x2f7fb1d4, 0x0f378107, 0x00000000};
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.Regs()[0] == 0x3a3b8b18);
    REQUIRE(jit.Regs()[1] == 0x96156555);
    REQUIRE(jit.Regs()[2] == 0xffef039f);
    REQUIRE(jit.Regs()[3] == 0xafb946f2);
    REQUIRE(jit.Regs()[4] == 0x2030a69a);
    REQUIRE(jit.Regs()[5] == 0xafe09b2a);
    REQUIRE(jit.Regs()[6] == 0x896823c8);
    REQUIRE(jit.Regs()[7] == 0xabde0ded);
    REQUIRE(jit.Regs()[8] == 0x9825d6a6);
    REQUIRE(jit.Regs()[9] == 0x17498000);
    REQUIRE(jit.Regs()[10] == 0x999d2c95);
    REQUIRE(jit.Regs()[11] == 0x57bfe48e);
    REQUIRE(jit.Regs()[12] == 0x209bdb58);
    REQUIRE(jit.Regs()[13] == 0x2f7fb1d4);
    REQUIRE(jit.Regs()[14] == 0x0f378107);
    REQUIRE(jit.Regs()[15] == 0x00000004);
    REQUIRE(jit.Cpsr() == 0x000001d0);
}

TEST_CASE("arm: uasx (Edge-case)", "[arm][A32]") {
    // UASX's Rm<31:16> == 0x0000.
    // An implementation that depends on addition overflow to detect
    // if diff >= 0 will fail this testcase.

    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe6549f35,  // uasx r9, r4, r5
        0xeafffffe,  // b +#0
    };

    jit.Regs()[4] = 0x8ed38f4c;
    jit.Regs()[5] = 0x0000261d;
    jit.Regs()[15] = 0x00000000;
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.Regs()[4] == 0x8ed38f4c);
    REQUIRE(jit.Regs()[5] == 0x0000261d);
    REQUIRE(jit.Regs()[9] == 0xb4f08f4c);
    REQUIRE(jit.Regs()[15] == 0x00000004);
    REQUIRE(jit.Cpsr() == 0x000301d0);
}

TEST_CASE("arm: smuad (Edge-case)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xE700F211,  // smuad r0, r1, r2
        0xeafffffe,  // b +#0
    };

    jit.Regs() = {
        0,           // Rd
        0x80008000,  // Rn
        0x80008000,  // Rm
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
    };
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.Regs()[0] == 0x80000000);
    REQUIRE(jit.Regs()[1] == 0x80008000);
    REQUIRE(jit.Regs()[2] == 0x80008000);
    REQUIRE(jit.Cpsr() == 0x080001d0);
}

TEST_CASE("arm: Test InvalidateCacheRange", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe3a00005,  // mov r0, #5
        0xe3a0100D,  // mov r1, #13
        0xe0812000,  // add r2, r1, r0
        0xeafffffe,  // b +#0 (infinite loop)
    };

    jit.Regs() = {};
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 4;
    jit.Run();

    REQUIRE(jit.Regs()[0] == 5);
    REQUIRE(jit.Regs()[1] == 13);
    REQUIRE(jit.Regs()[2] == 18);
    REQUIRE(jit.Regs()[15] == 0x0000000c);
    REQUIRE(jit.Cpsr() == 0x000001d0);

    // Change the code
    test_env.code_mem[1] = 0xe3a01007;  // mov r1, #7
    jit.InvalidateCacheRange(/*start_memory_location = */ 4, /* length_in_bytes = */ 4);

    // Reset position of PC
    jit.Regs()[15] = 0;

    test_env.ticks_left = 4;
    jit.Run();
    jit.Run();

    REQUIRE(jit.Regs()[0] == 5);
    REQUIRE(jit.Regs()[1] == 7);
    REQUIRE(jit.Regs()[2] == 12);
    REQUIRE(jit.Regs()[15] == 0x0000000c);
    REQUIRE(jit.Cpsr() == 0x000001d0);
}

TEST_CASE("arm: Test InvalidateCacheRange (indirect branch target)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::UserConfig config = GetUserConfig(&test_env);
    config.optimizations |= OptimizationFlag::FastDispatch;
    A32::Jit jit{config};

    SECTION("bx r0") {
        test_env.code_mem = {0xe12fff10};
    }
    SECTION("bx lr, not in the return stack buffer") {
        test_env.code_mem = {0xe12fff1e};
    }
    test_env.code_mem.push_back(0xeafffffe);  // b +#0 (infinite loop)
    test_env.code_mem.push_back(0xe3a01005);  // mov r1, #5
    test_env.code_mem.push_back(0xeafffffe);  // b +#0 (infinite loop)

    const auto run = [&] {
        jit.Regs() = {};
        jit.Regs()[0] = 8;
        jit.Regs()[14] = 8;
        jit.SetCpsr(0x000001d0);  // User-mode
        test_env.ticks_left = 3;
        jit.Run();
    };

    run();
    REQUIRE(jit.Regs()[1] == 5);

    test_env.code_mem[2] = 0xe3a01007;  // mov r1, #7
    jit.InvalidateCacheRange(/*start_memory_location = */ 8, /* length_in_bytes = */ 4);

    run();
    REQUIRE(jit.Regs()[1] == 7);
    REQUIRE(jit.Regs()[15] == 0x0000000c);
}

TEST_CASE("arm: Step blx", "[arm]") {
    ArmTestEnv test_env;
    A32::UserConfig config = GetUserConfig(&test_env);
    config.optimizations |= OptimizationFlag::FastDispatch;
    Dynarmic::A32::Jit jit{config};
    test_env.code_mem = {
        0xe12fff30,  // blx r0
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xeafffffe,  // b +#0 (infinite loop)
    };

    jit.Regs()[0] = 8;
    jit.Regs()[15] = 0;       // PC = 0
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 10;
    jit.Step();

    REQUIRE(jit.Regs()[0] == 8);
    REQUIRE(jit.Regs()[14] == 4);
    REQUIRE(jit.Regs()[15] == 8);
    REQUIRE(jit.Cpsr() == 0x000001d0);
}

TEST_CASE("arm: Step bx", "[arm]") {
    ArmTestEnv test_env;
    A32::UserConfig config = GetUserConfig(&test_env);
    config.optimizations |= OptimizationFlag::FastDispatch;
    Dynarmic::A32::Jit jit{config};
    test_env.code_mem = {
        0xe12fff10,  // bx r0
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xeafffffe,  // b +#0 (infinite loop)
    };

    jit.Regs()[0] = 8;
    jit.Regs()[15] = 0;       // PC = 0
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 10;
    jit.Step();

    REQUIRE(jit.Regs()[0] == 8);
    REQUIRE(jit.Regs()[15] == 8);
    REQUIRE(jit.Cpsr() == 0x000001d0);
}

TEST_CASE("arm: Test stepping", "[arm]") {
    ArmTestEnv test_env;
    Dynarmic::A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xeafffffe,  // b +#0 (infinite loop)
    };

    jit.Regs()[0] = 8;
    jit.Regs()[15] = 0;       // PC = 0
    jit.SetCpsr(0x000001d0);  // User-mode

    for (size_t i = 0; i < 5; ++i) {
        test_env.ticks_left = 10;
        jit.Step();

        REQUIRE(jit.Regs()[15] == (i + 1) * 4);
        REQUIRE(jit.Cpsr() == 0x000001d0);
    }

    test_env.ticks_left = 20;
    jit.Run();

    REQUIRE(jit.Regs()[15] == 80);
    REQUIRE(jit.Cpsr() == 0x000001d0);
}

TEST_CASE("arm: Test stepping 2", "[arm]") {
    ArmTestEnv test_env;
    Dynarmic::A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe12fff10,  // bx r0
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xeafffffe,  // b +#0 (infinite loop)
    };

    jit.Regs()[0] = 4;
    jit.Regs()[15] = 0;       // PC = 0
    jit.SetCpsr(0x000001d0);  // User-mode

    for (size_t i = 0; i < 5; ++i) {
        test_env.ticks_left = 10;
        jit.Step();

        REQUIRE(jit.Regs()[15] == (i + 1) * 4);
        REQUIRE(jit.Cpsr() == 0x000001d0);
    }

    test_env.ticks_left = 20;
    jit.Run();

    REQUIRE(jit.Regs()[15] == 80);
    REQUIRE(jit.Cpsr() == 0x000001d0);
}

TEST_CASE("arm: Test stepping 3", "[arm]") {
    ArmTestEnv test_env;
    Dynarmic::A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe12fff10,  // bx r0
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop
        0xe320f000,  // nop

        0xeafffffe,  // b +#0 (infinite loop)
    };

    jit.Regs()[0] = 4;
    jit.Regs()[15] = 0;       // PC = 0
    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 10;
    jit.Step();

    REQUIRE(jit.Regs()[15] == 4);
    REQUIRE(jit.Cpsr() == 0x000001d0);

    test_env.ticks_left = 20;
    jit.Run();

    REQUIRE(jit.Regs()[15] == 20);
    REQUIRE(jit.Cpsr() == 0x000001d0);
}

TEST_CASE("arm: PackedAbsDiffSumS8", "[arm][A32]") {
    // This was a randomized test-case that was failing.
    // In circumstances there were cases when the upper 32 bits of an argument to psadbw were not zero.

    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0x87414354,  // smlsldhi r4, r1, r4, r3
        0xe7886412,  // usad8a r8, r2, r4, r6
        0xeafffffe,  // b +#0
    };

    jit.Regs() = {
        0xea85297c,
        0x417ad918,
        0x64f8b70b,
        0xcca0373e,
        0xbc722361,
        0xc528c69e,
        0xca926de8,
        0xd665d210,
        0xb5650555,
        0x4a24b25b,
        0xaed44144,
        0xe87230b2,
        0x98e391de,
        0x126efc0c,
        0xe591fd11,
        0x00000000,
    };
    jit.SetCpsr(0xb0000010);

    test_env.ticks_left = 3;
    jit.Run();

    REQUIRE(jit.Regs()[0] == 0xea85297c);
    REQUIRE(jit.Regs()[1] == 0x417ad918);
    REQUIRE(jit.Regs()[2] == 0x64f8b70b);
    REQUIRE(jit.Regs()[3] == 0xcca0373e);
    REQUIRE(jit.Regs()[4] == 0xb685ec9f);
    REQUIRE(jit.Regs()[5] == 0xc528c69e);
    REQUIRE(jit.Regs()[6] == 0xca926de8);
    REQUIRE(jit.Regs()[7] == 0xd665d210);
    REQUIRE(jit.Regs()[8] == 0xca926f76);
    REQUIRE(jit.Regs()[9] == 0x4a24b25b);
    REQUIRE(jit.Regs()[10] == 0xaed44144);
    REQUIRE(jit.Regs()[11] == 0xe87230b2);
    REQUIRE(jit.Regs()[12] == 0x98e391de);
    REQUIRE(jit.Regs()[13] == 0x126efc0c);
    REQUIRE(jit.Regs()[14] == 0xe591fd11);
    REQUIRE(jit.Regs()[15] == 0x00000008);
    REQUIRE(jit.Cpsr() == 0xb0000010);
}

TEST_CASE("arm: NEON preserves scalar FP modes within and across blocks", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf3400d52,  // vmul.f32 q8, q0, q1
        0xf2442d46,  // vadd.f32 q9, q2, q3
        0xee208a02,  // vmul.f32 s16, s0, s4
        0xf2604d42,  // vsub.f32 q10, q0, q1
        0xeaffffff,  // b +#4
        0xee748a06,  // vadd.f32 s17, s8, s12
        0xeafffffe,  // b +#0
    };

    jit.SetCpsr(0x000001d0);
    jit.SetFpscr(1u << 22);          // Round towards +infinity, FZ off
    jit.ExtRegs()[0] = 0x00800000;   // Smallest positive normal
    jit.ExtRegs()[4] = 0x3f000000;   // 0.5
    jit.ExtRegs()[8] = 0x3f800000;   // 1.0
    jit.ExtRegs()[12] = 0x33800000;  // Half an ULP at 1.0

    test_env.ticks_left = 7;
    jit.Run();

    CHECK(jit.ExtRegs()[32] == 0);           // NEON flushes the product to zero
    CHECK(jit.ExtRegs()[36] == 0x3f800000);  // NEON rounds to nearest
    CHECK(jit.ExtRegs()[16] == 0x00400000);  // Scalar product in the same block
    CHECK(jit.ExtRegs()[40] == 0xbf000000);  // NEON rounds to nearest again
    CHECK(jit.ExtRegs()[17] == 0x3f800001);  // Scalar sum in the next block
}

TEST_CASE("arm: NEON shuffles and core register moves preserve FP modes", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2400d42,  // vadd.f32 q8, q0, q1
        0xf2f024e0,  // vext.32 q9, q8, q8, #1
        0xf3f84062,  // vrev64.32 q10, q9
        0xf26461d6,  // vorr q11, q10, q3
        0xf3fa20e6,  // vtrn.32 q9, q11
        0xf3fa2166,  // vuzp.32 q9, q11
        0xe1a02001,  // mov r2, r1
        0xee222b90,  // vmov.32 d18[1], r2
        0xf3428dd8,  // vmul.f32 q12, q9, q4
        0xee30ca02,  // vadd.f32 s24, s0, s4
        0xeafffffe,  // b +#0
    };

    jit.SetCpsr(0x000001d0);
    jit.SetFpscr(1u << 22);        // Round towards +infinity, FZ off
    jit.Regs()[1] = 0x00800000;    // Smallest positive normal
    jit.ExtRegs()[0] = 0x3f800000;
    jit.ExtRegs()[1] = 0x40000000;
    jit.ExtRegs()[2] = 0x40400000;
    jit.ExtRegs()[3] = 0x40800000;
    jit.ExtRegs()[4] = 0x33800000;  // Half an ULP at 1.0
    for (size_t i = 0; i < 4; ++i) {
        jit.ExtRegs()[12 + i] = 0x80000000;
        jit.ExtRegs()[16 + i] = 0x3f000000;
    }

    test_env.ticks_left = 11;
    jit.Run();

    CHECK(jit.ExtRegs()[32] == 0x3f800000);  // NEON rounds to nearest
    CHECK(jit.Regs()[2] == 0x00800000);
    CHECK(jit.ExtRegs()[44] == 0xc0400000);  // First lane of q11 is -3
    CHECK(jit.ExtRegs()[48] == 0x3f800000);
    CHECK(jit.ExtRegs()[49] == 0);           // NEON flushes the product to zero
    CHECK(jit.ExtRegs()[50] == 0x3fc00000);
    CHECK(jit.ExtRegs()[51] == 0x3f000000);
    CHECK(jit.ExtRegs()[24] == 0x3f800001);  // Scalar rounds towards +infinity
}

TEST_CASE("arm: vclt.f32 with zero", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf3b93628,  // vclt.f32 d3, d24, #0
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[48] = 0x3a87d9f1;
    jit.ExtRegs()[49] = 0x80796dc0;

    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[6] == 0x00000000);
    REQUIRE(jit.ExtRegs()[7] == 0x00000000);
}

TEST_CASE("arm: vcvt.s16.f64", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xeebe8b45,  // vcvt.s16.f64 d8, d8, #6
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[16] = 0x9a7110b0;
    jit.ExtRegs()[17] = 0xcd78f4e7;

    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16] == 0xffff8000);
    REQUIRE(jit.ExtRegs()[17] == 0xffffffff);
}

TEST_CASE("arm: NEON across 64-bit fastmem accesses restores scalar rounding", "[arm][A32]") {
    alignas(4096) std::array<char, 4096> memory{};
    A32FastmemTestEnv env{memory.data()};
    A32::UserConfig config{&env};
    config.fastmem_pointer = reinterpret_cast<uintptr_t>(memory.data());
    config.check_halt_on_memory_access = true;
    A32::Jit jit{config};
    const std::array<u32, 7> code{
        0xf2400d42,  // vadd.f32 q8, q0, q1
        0xf4602a8f,  // vld1.32 {d18, d19}, [r0]
        0xf2404de2,  // vadd.f32 q10, q8, q9
        0xf4414a8f,  // vst1.32 {d20, d21}, [r1]
        0xf3446dd4,  // vmul.f32 q11, q10, q2
        0xee30ca02,  // vadd.f32 s24, s0, s4
        0xeafffffe,  // b .
    };

    memcpy(memory.data(), code.data(), sizeof(code));
    jit.SetCpsr(0x000001d0);
    jit.SetFpscr(1u << 22);  // Round towards +infinity, FZ off
    jit.Regs()[0] = 0x100;
    jit.Regs()[1] = 0x200;
    jit.ExtRegs()[0] = 0x3f800000;
    jit.ExtRegs()[1] = 0x00800000;  // Smallest positive normal
    jit.ExtRegs()[4] = 0x33800000;  // Half an ULP at 1.0
    jit.ExtRegs()[9] = 0x3f000000;
    const std::array<u32, 4> input{0x33800000, 0, 0x40000000, 0x40400000};
    memcpy(memory.data() + 0x100, input.data(), sizeof(input));

    env.ticks_left = 7;
    jit.Run();

    const std::array<u32, 4> expected{0x3f800000, 0x00800000, 0x40000000, 0x40400000};
    CHECK(memcmp(memory.data() + 0x200, expected.data(), sizeof(expected)) == 0);
    CHECK(jit.ExtRegs()[45] == 0);  // NEON flushes the product to zero
    CHECK(jit.ExtRegs()[24] == 0x3f800001);
}

TEST_CASE("arm: NEON comparisons flush subnormals and restore scalar rounding", "[arm][A32]") {
    ArmTestEnv env;
    env.code_mem = {
        0xf3400d52,  // vmul.f32 q8, q0, q1
        0xf2402ec4,  // vceq.f32 q9, q8, q2
        0xf3604ec4,  // vcgt.f32 q10, q8, q2
        0xf3406ec4,  // vcge.f32 q11, q8, q2
        0xee317a00,  // vadd.f32 s14, s2, s0
        0xeafffffe,  // b .
    };
    A32::Jit jit{GetUserConfig(&env)};
    jit.SetCpsr(0x1d0);
    jit.SetFpscr(1u << 22);  // Round towards +infinity, FZ disabled.
    auto& v = jit.ExtRegs();
    v[0] = 0x3f800000;
    v[1] = 1;           // Smallest positive subnormal
    v[2] = 0x33800000;  // Half an ulp at 1
    v[3] = 0x40800000;
    v[8] = 0x3f800000;
    v[9] = 0;
    v[10] = 0;
    v[11] = 0x41000000;
    for (size_t i = 4; i < 8; ++i) {
        v[i] = 0x3f800000;
    }
    env.ticks_left = 6;
    jit.Run();

    CHECK(v[33] == 0);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(v[36 + i] == (i < 2 ? 0xffffffffu : 0u));
        CHECK(v[40 + i] == (i == 2 ? 0xffffffffu : 0u));
        CHECK(v[44 + i] == (i < 3 ? 0xffffffffu : 0u));
    }
    CHECK(v[14] == 0x3f800001);
    CHECK((jit.Fpscr() & 0x03c00000) == (1u << 22));
}

TEST_CASE("arm: grouped NEON reciprocal and square root steps agree with single stepping", "[arm][A32]") {
    ArmTestEnv env;
    env.code_mem = {
        0xf3400d52,  // vmul.f32 q8, q0, q1
        0xf3fb25e0,  // vrsqrte.f32 q9, q8
        0xf3404df2,  // vmul.f32 q10, q8, q9
        0xf2646ff2,  // vrsqrts.f32 q11, q10, q9
        0xf3428df6,  // vmul.f32 q12, q9, q11
        0xf3fba540,  // vrecpe.f32 q13, q0
        0xf240cf7a,  // vrecps.f32 q14, q0, q13
        0xf34aedfc,  // vmul.f32 q15, q13, q14
        0xee316a60,  // vsub.f32 s12, s2, s1
        0xeafffffe,  // b .
    };
    A32::Jit grouped{GetUserConfig(&env)};
    A32::Jit stepped{GetUserConfig(&env)};
    for (u32 mode = 0; mode < 16; ++mode) {
        for (auto* jit : {&grouped, &stepped}) {
            jit->Regs()[15] = 0;
            jit->SetCpsr(0x1d0);
            jit->SetFpscr(mode << 22);
            auto& v = jit->ExtRegs();
            v.fill(0x3f800000);
            v[0] = 0x40400000;
            v[1] = 1;
            v[2] = 0x40000000;
            v[3] = 0x7fc12345;
        }
        env.ticks_left = env.code_mem.size();
        grouped.Run();
        env.ticks_left = env.code_mem.size();
        for (size_t i = 0; i < env.code_mem.size(); ++i) {
            stepped.Step();
        }
        CHECK(grouped.Regs()[15] == stepped.Regs()[15]);
        CHECK(grouped.ExtRegs() == stepped.ExtRegs());
        CHECK(grouped.Fpscr() == stepped.Fpscr());
    }
}

TEST_CASE("arm: NEON across 32-bit shifts and indexed loads preserves scalar rounding", "[arm][A32]") {
    alignas(4096) std::array<char, 4096> memory{};
    A32FastmemTestEnv env{memory.data()};
    env.MemoryWrite32(0, 0xf2400d42);   // vadd.f32 q8, q0, q1
    env.MemoryWrite32(4, 0xe1a03211);   // lsl r3, r1, r2
    env.MemoryWrite32(8, 0xf2402d42);   // vadd.f32 q9, q0, q1
    env.MemoryWrite32(12, 0xe7904101);  // ldr r4, [r0, r1, lsl #2]
    env.MemoryWrite32(16, 0xf2404d42);  // vadd.f32 q10, q0, q1
    env.MemoryWrite32(20, 0xee30ca02);  // vadd.f32 s24, s0, s4
    env.MemoryWrite32(24, 0xeafffffe);  // b .
    env.MemoryWrite32(0x10c, 0x12345678);

    for (bool fastmem : {false, true}) {
        A32::UserConfig config{&env};
        if (fastmem) {
            config.fastmem_pointer = reinterpret_cast<uintptr_t>(memory.data());
        }
        A32::Jit jit{config};
        for (const u32 shift : {0u, 2u, 31u, 32u, 255u}) {
            jit.SetCpsr(0x1d0);
            jit.SetFpscr(1u << 22);
            jit.Regs()[0] = 0x100;
            jit.Regs()[1] = 3;
            jit.Regs()[2] = shift;
            jit.Regs()[15] = 0;
            jit.ExtRegs()[0] = 0x3f800000;
            jit.ExtRegs()[4] = 0x33800000;
            env.ticks_left = 7;
            jit.Run();

            CHECK(jit.Regs()[3] == (shift < 32 ? 3u << shift : 0u));
            CHECK(jit.Regs()[4] == 0x12345678);
            CHECK(jit.ExtRegs()[32] == 0x3f800000);
            CHECK(jit.ExtRegs()[36] == 0x3f800000);
            CHECK(jit.ExtRegs()[40] == 0x3f800000);
            CHECK(jit.ExtRegs()[24] == 0x3f800001);
        }
    }
}

TEST_CASE("arm: A32 NEON links restore scalar mode when the target changes", "[arm][A32]") {
    ArmTestEnv env;
    env.code_mem = {
        0xf2400d42,  // vadd.f32 q8, q0, q1
        0xea000005,  // b 0x20
        0, 0, 0, 0, 0, 0,
        0xf2402d42,  // vadd.f32 q9, q0, q1
        0xee30ca02,  // vadd.f32 s24, s0, s4
        0xeafffffe,  // b .
    };
    A32::Jit jit{GetUserConfig(&env)};
    const auto run = [&](u64 ticks) {
        jit.Regs()[15] = 0;
        jit.SetCpsr(0x1d0);
        jit.SetFpscr(1u << 22);  // Round towards +infinity
        jit.ExtRegs().fill(0);
        jit.ExtRegs()[0] = 0x3f800000;
        jit.ExtRegs()[4] = 0x33800000;  // Half an ulp at 1
        env.ticks_left = ticks;
        jit.Run();
        CHECK(jit.ExtRegs()[32] == 0x3f800000);
    };
    for (int pass = 0; pass < 2; ++pass) {
        run(5);
        CHECK(jit.ExtRegs()[36] == 0x3f800000);
        CHECK(jit.ExtRegs()[24] == 0x3f800001);
    }
    run(2);
    CHECK(jit.Regs()[15] == 0x20);
    CHECK(jit.ExtRegs()[36] == 0);
    CHECK(jit.ExtRegs()[24] == 0);

    env.code_mem[8] = 0xee306a02;  // vadd.f32 s12, s0, s4
    jit.InvalidateCacheRange(0x20, 4);
    for (int pass = 0; pass < 2; ++pass) {
        run(5);
        CHECK(jit.ExtRegs()[12] == 0x3f800001);
        CHECK(jit.ExtRegs()[36] == 0);
        CHECK(jit.ExtRegs()[24] == 0x3f800001);
    }
}

TEST_CASE("arm: Memory access (fastmem)", "[arm][A32]") {
    constexpr size_t address_width = 12;
    constexpr size_t memory_size = 1ull << address_width;  // 4K
    constexpr size_t page_size = 4 * 1024;
    constexpr size_t buffer_size = 2 * page_size;
    char buffer[buffer_size];

    void* buffer_ptr = reinterpret_cast<void*>(buffer);
    size_t buffer_size_nconst = buffer_size;
    char* backing_memory = reinterpret_cast<char*>(std::align(page_size, memory_size, buffer_ptr, buffer_size_nconst));

    A32FastmemTestEnv env{backing_memory};
    Dynarmic::A32::UserConfig config{&env};
    config.fastmem_pointer = reinterpret_cast<uintptr_t>(backing_memory);
    config.recompile_on_fastmem_failure = false;
    config.processor_id = 0;

    Dynarmic::A32::Jit jit{config};
    memset(backing_memory, 0, memory_size);
    memcpy(backing_memory + 0x100, "Lorem ipsum dolor sit amet, consectetur adipiscing elit.", 57);

    env.MemoryWrite32(0, 0xE5904000);  // LDR R4, [R0]
    env.MemoryWrite32(4, 0xE5814000);  // STR R4, [R1]
    env.MemoryWrite32(8, 0xEAFFFFFE);  // B .
    jit.Regs()[0] = 0x100;
    jit.Regs()[1] = 0x1F0;
    jit.Regs()[15] = 0;       // PC = 0
    jit.SetCpsr(0x000001d0);  // User-mode
    env.ticks_left = 3;

    jit.Run();
    REQUIRE(strncmp(backing_memory + 0x100, backing_memory + 0x1F0, 4) == 0);
}

TEST_CASE("arm: vmsr, vcmp, vmrs", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xeee10a10,  // vmsr fpscr, r0
        0xeeb48a4a,  // vcmp.f32 s16, s20
        0xeef1fa10,  // vmrs apsr_nzcv, fpscr
        0xe12fff1e,  // bx lr
    };

    jit.ExtRegs()[16] = 0xFF7FFFFF;
    jit.ExtRegs()[20] = 0xFF7FFFFF;

    jit.Regs()[0] = 0x60000000;

    jit.SetFpscr(0x3ee22ac0);
    jit.SetCpsr(0x60000000);  // User-mode

    test_env.ticks_left = 4;
    jit.Run();
}

TEST_CASE("arm: vmsr updates scalar rounding and flush-to-zero within a run", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xeee10a10,  // vmsr fpscr, r0
        0xee302a20,  // vadd.f32 s4, s0, s1
        0xee612a21,  // vmul.f32 s5, s2, s3
        0xeee11a10,  // vmsr fpscr, r1
        0xee303a20,  // vadd.f32 s6, s0, s1
        0xee613a21,  // vmul.f32 s7, s2, s3
        0xeafffffe,  // b +#0
    };

    jit.SetCpsr(0x000001d0);
    jit.SetFpscr(0);
    jit.Regs()[0] = (1u << 24) | (1u << 22);  // FZ, round towards +infinity
    jit.Regs()[1] = 0;
    jit.ExtRegs()[0] = 0x3f800000;  // 1.0
    jit.ExtRegs()[1] = 0x33800000;  // Half an ULP at 1.0
    jit.ExtRegs()[2] = 0x00800000;  // Smallest positive normal
    jit.ExtRegs()[3] = 0x3f000000;  // 0.5

    test_env.ticks_left = 7;
    jit.Run();

    CHECK(jit.ExtRegs()[4] == 0x3f800001);
    CHECK(jit.ExtRegs()[5] == 0);
    CHECK(jit.ExtRegs()[6] == 0x3f800000);
    CHECK(jit.ExtRegs()[7] == 0x00400000);
}

TEST_CASE("arm: sdiv maximally", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xe712f011,  // sdiv r2, r1, r0
        0xeafffffe,  // b +#0
    };

    jit.Regs()[1] = 0x80000000;
    jit.Regs()[0] = 0xffffffff;

    jit.SetCpsr(0x000001d0);  // User-mode

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.Regs()[2] == 0x80000000);
}

TEST_CASE("arm: tbl", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};

    test_env.code_mem.emplace_back(0xf3f408a0);  // vtbl.8  d16, {d20               }, d16
    test_env.code_mem.emplace_back(0xf3f419a1);  // vtbl.8  d17, {d20, d21          }, d17
    test_env.code_mem.emplace_back(0xf3f42aa2);  // vtbl.8  d18, {d20, d21, d22     }, d18
    test_env.code_mem.emplace_back(0xf3f43ba3);  // vtbl.8  d19, {d20, d21, d22, d23}, d19
    test_env.code_mem.emplace_back(0xeafffffe);  // b +#0

    // Indices
    jit.ExtRegs()[16 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[16 * 2 + 1] = 0x20'1F'10'0F;

    jit.ExtRegs()[17 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[17 * 2 + 1] = 0x20'1F'10'0F;

    jit.ExtRegs()[18 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[18 * 2 + 1] = 0x20'1F'10'0F;

    jit.ExtRegs()[19 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[19 * 2 + 1] = 0x20'1F'10'0F;

    // Table
    jit.ExtRegs()[20 * 2 + 0] = 0x03'02'01'00;
    jit.ExtRegs()[20 * 2 + 1] = 0x07'06'05'04;
    jit.ExtRegs()[21 * 2 + 0] = 0x0B'0A'09'08;
    jit.ExtRegs()[21 * 2 + 1] = 0x0F'0E'0D'0C;
    jit.ExtRegs()[22 * 2 + 0] = 0x13'12'11'10;
    jit.ExtRegs()[22 * 2 + 1] = 0x17'16'15'14;
    jit.ExtRegs()[23 * 2 + 0] = 0x1B'1A'19'18;
    jit.ExtRegs()[23 * 2 + 1] = 0x1F'1E'1D'1C;

    test_env.ticks_left = 5;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[16 * 2 + 1] == 0x00'00'00'00);

    REQUIRE(jit.ExtRegs()[17 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[17 * 2 + 1] == 0x00'00'00'0F);

    REQUIRE(jit.ExtRegs()[18 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[18 * 2 + 1] == 0x00'00'10'0F);

    REQUIRE(jit.ExtRegs()[19 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[19 * 2 + 1] == 0x00'1F'10'0F);
}

TEST_CASE("arm: tbx", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};

    test_env.code_mem.emplace_back(0xf3f408e0);  // vtbx.8  d16, {d20               }, d16
    test_env.code_mem.emplace_back(0xf3f419e1);  // vtbx.8  d17, {d20, d21          }, d17
    test_env.code_mem.emplace_back(0xf3f42ae2);  // vtbx.8  d18, {d20, d21, d22     }, d18
    test_env.code_mem.emplace_back(0xf3f43be3);  // vtbx.8  d19, {d20, d21, d22, d23}, d19
    test_env.code_mem.emplace_back(0xeafffffe);  // b +#0

    // Indices
    jit.ExtRegs()[16 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[16 * 2 + 1] = 0x20'1F'10'0F;

    jit.ExtRegs()[17 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[17 * 2 + 1] = 0x20'1F'10'0F;

    jit.ExtRegs()[18 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[18 * 2 + 1] = 0x20'1F'10'0F;

    jit.ExtRegs()[19 * 2 + 0] = 0x05'02'01'00;
    jit.ExtRegs()[19 * 2 + 1] = 0x20'1F'10'0F;

    // Table
    jit.ExtRegs()[20 * 2 + 0] = 0x03'02'01'00;
    jit.ExtRegs()[20 * 2 + 1] = 0x07'06'05'04;

    jit.ExtRegs()[21 * 2 + 0] = 0x0B'0A'09'08;
    jit.ExtRegs()[21 * 2 + 1] = 0x0F'0E'0D'0C;

    jit.ExtRegs()[22 * 2 + 0] = 0x13'12'11'10;
    jit.ExtRegs()[22 * 2 + 1] = 0x17'16'15'14;

    jit.ExtRegs()[23 * 2 + 0] = 0x1B'1A'19'18;
    jit.ExtRegs()[23 * 2 + 1] = 0x1F'1E'1D'1C;

    test_env.ticks_left = 5;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[16 * 2 + 1] == 0x20'1F'10'0F);

    REQUIRE(jit.ExtRegs()[17 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[17 * 2 + 1] == 0x20'1F'10'0F);

    REQUIRE(jit.ExtRegs()[18 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[18 * 2 + 1] == 0x20'1F'10'0F);

    REQUIRE(jit.ExtRegs()[19 * 2 + 0] == 0x05'02'01'00);
    REQUIRE(jit.ExtRegs()[19 * 2 + 1] == 0x20'1F'10'0F);
}

TEST_CASE("arm: vqdmlal.s16 (saturating, N.O.V.A. 3 audio biquad)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2908921,  // vqdmlal.s16 q4, d0, d17
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x12348000;
    jit.ExtRegs()[0 * 2 + 1] = 0xfffe7fff;
    jit.ExtRegs()[8 * 2 + 0] = 0x00000001;
    jit.ExtRegs()[8 * 2 + 1] = 0x7fffff00;
    jit.ExtRegs()[9 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[9 * 2 + 1] = 0x00000010;
    jit.ExtRegs()[17 * 2 + 0] = 0x01008000;
    jit.ExtRegs()[17 * 2 + 1] = 0x00037fff;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0x7fffffff);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x7fffffff);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0xfffe0002);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x00000004);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmlsl.s16 (saturating)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2908b21,  // vqdmlsl.s16 q4, d0, d17
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x12348000;
    jit.ExtRegs()[0 * 2 + 1] = 0xfffe7fff;
    jit.ExtRegs()[8 * 2 + 0] = 0x00000001;
    jit.ExtRegs()[8 * 2 + 1] = 0x7fffff00;
    jit.ExtRegs()[9 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[9 * 2 + 1] = 0x00000010;
    jit.ExtRegs()[17 * 2 + 0] = 0x01008000;
    jit.ExtRegs()[17 * 2 + 1] = 0x00037fff;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0x80000002);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x7fdb9700);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0x80000000);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x0000001c);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmlal.s16 (no saturation leaves QC clear)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2908921,  // vqdmlal.s16 q4, d0, d17
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0xff380064;
    jit.ExtRegs()[0 * 2 + 1] = 0xfe70012c;
    jit.ExtRegs()[8 * 2 + 0] = 0x000003e8;
    jit.ExtRegs()[8 * 2 + 1] = 0x000007d0;
    jit.ExtRegs()[9 * 2 + 0] = 0xfffff448;
    jit.ExtRegs()[9 * 2 + 1] = 0x00000fa0;
    jit.ExtRegs()[17 * 2 + 0] = 0x00080007;
    jit.ExtRegs()[17 * 2 + 1] = 0x000afff7;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0x00000960);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0xfffffb50);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0xffffdf30);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0xfffff060);
    REQUIRE((jit.Fpscr() & (1 << 27)) == 0);  // FPSCR.QC
}

TEST_CASE("arm: vqdmlal.s32 (saturating)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2a08921,  // vqdmlal.s32 q4, d0, d17
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[0 * 2 + 1] = 0x00012345;
    jit.ExtRegs()[8 * 2 + 0] = 0x00000005;
    jit.ExtRegs()[8 * 2 + 1] = 0x00000000;
    jit.ExtRegs()[9 * 2 + 0] = 0xfffff000;
    jit.ExtRegs()[9 * 2 + 1] = 0x7fffffff;
    jit.ExtRegs()[17 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[17 * 2 + 1] = 0x00000100;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0xffffffff);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x7fffffff);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0xffffffff);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x7fffffff);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmlsl.s32 (saturating)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2a2ab03,  // vqdmlsl.s32 q5, d2, d3
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[2 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[2 * 2 + 1] = 0x00012345;
    jit.ExtRegs()[3 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[3 * 2 + 1] = 0x00000100;
    jit.ExtRegs()[10 * 2 + 0] = 0x00000003;
    jit.ExtRegs()[10 * 2 + 1] = 0x80000000;
    jit.ExtRegs()[11 * 2 + 0] = 0x00000007;
    jit.ExtRegs()[11 * 2 + 1] = 0x00000000;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[20 + 0] == 0x00000000);
    REQUIRE(jit.ExtRegs()[20 + 1] == 0x80000000);
    REQUIRE(jit.ExtRegs()[20 + 2] == 0xfdb97607);
    REQUIRE(jit.ExtRegs()[20 + 3] == 0xffffffff);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmull.s16", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2908d21,  // vqdmull.s16 q4, d0, d17
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x12348000;
    jit.ExtRegs()[0 * 2 + 1] = 0xfffe7fff;
    jit.ExtRegs()[8 * 2 + 0] = 0xdeadbeef;
    jit.ExtRegs()[8 * 2 + 1] = 0xdeadbeef;
    jit.ExtRegs()[9 * 2 + 0] = 0xdeadbeef;
    jit.ExtRegs()[9 * 2 + 1] = 0xdeadbeef;
    jit.ExtRegs()[17 * 2 + 0] = 0x01008000;
    jit.ExtRegs()[17 * 2 + 1] = 0x00037fff;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0x7fffffff);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x00246800);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0x7ffe0002);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0xfffffff4);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmull.s32", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2a08d21,  // vqdmull.s32 q4, d0, d17
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[0 * 2 + 1] = 0x00012345;
    jit.ExtRegs()[8 * 2 + 0] = 0x00000000;
    jit.ExtRegs()[8 * 2 + 1] = 0x00000000;
    jit.ExtRegs()[9 * 2 + 0] = 0x00000000;
    jit.ExtRegs()[9 * 2 + 1] = 0x00000000;
    jit.ExtRegs()[17 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[17 * 2 + 1] = 0x00000100;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0xffffffff);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x7fffffff);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0x02468a00);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x00000000);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmlal.s16 (by scalar)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf290834f,  // vqdmlal.s16 q4, d0, d7[1]
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x12348000;
    jit.ExtRegs()[0 * 2 + 1] = 0xfffe7fff;
    jit.ExtRegs()[7 * 2 + 0] = 0x8000000b;
    jit.ExtRegs()[7 * 2 + 1] = 0x0019000d;
    jit.ExtRegs()[8 * 2 + 0] = 0x00000001;
    jit.ExtRegs()[8 * 2 + 1] = 0x7fffff00;
    jit.ExtRegs()[9 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[9 * 2 + 1] = 0x00000010;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0x7fffffff);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x6dcbff00);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0x80000000);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x00020010);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmlsl.s16 (by scalar)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf290876f,  // vqdmlsl.s16 q4, d0, d7[3]
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0xff380064;
    jit.ExtRegs()[0 * 2 + 1] = 0xfe70012c;
    jit.ExtRegs()[7 * 2 + 0] = 0x8000000b;
    jit.ExtRegs()[7 * 2 + 1] = 0x0019000d;
    jit.ExtRegs()[8 * 2 + 0] = 0x000003e8;
    jit.ExtRegs()[8 * 2 + 1] = 0x000007d0;
    jit.ExtRegs()[9 * 2 + 0] = 0xfffff448;
    jit.ExtRegs()[9 * 2 + 1] = 0x00000fa0;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0xfffff060);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x00002ee0);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0xffffb9b0);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x00005dc0);
    REQUIRE((jit.Fpscr() & (1 << 27)) == 0);  // FPSCR.QC
}

TEST_CASE("arm: vqdmlal.s32 (by scalar)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2a0836f,  // vqdmlal.s32 q4, d0, d15[1]
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[0 * 2 + 1] = 0x00012345;
    jit.ExtRegs()[8 * 2 + 0] = 0x00000005;
    jit.ExtRegs()[8 * 2 + 1] = 0x00000000;
    jit.ExtRegs()[9 * 2 + 0] = 0xfffff000;
    jit.ExtRegs()[9 * 2 + 1] = 0x7fffffff;
    jit.ExtRegs()[15 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[15 * 2 + 1] = 0x7fffffff;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0x00000005);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x80000001);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0xffffffff);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x7fffffff);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmlsl.s32 (by scalar)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2a0874f,  // vqdmlsl.s32 q4, d0, d15[0]
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[0 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[0 * 2 + 1] = 0x00012345;
    jit.ExtRegs()[8 * 2 + 0] = 0x00000005;
    jit.ExtRegs()[8 * 2 + 1] = 0x00000000;
    jit.ExtRegs()[9 * 2 + 0] = 0xfffff000;
    jit.ExtRegs()[9 * 2 + 1] = 0x7fffffff;
    jit.ExtRegs()[15 * 2 + 0] = 0x80000000;
    jit.ExtRegs()[15 * 2 + 1] = 0x7fffffff;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0x00000006);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0x80000000);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0xffffffff);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x7fffffff);
    REQUIRE((jit.Fpscr() & (1 << 27)) == (1 << 27));  // FPSCR.QC
}

TEST_CASE("arm: vqdmlal.s16 (destination overlaps sources)", "[arm][A32]") {
    ArmTestEnv test_env;
    A32::Jit jit{GetUserConfig(&test_env)};
    test_env.code_mem = {
        0xf2988909,  // vqdmlal.s16 q4, d8, d9
        0xeafffffe,  // b +#0
    };

    jit.ExtRegs()[8 * 2 + 0] = 0xff380064;
    jit.ExtRegs()[8 * 2 + 1] = 0xfe70012c;
    jit.ExtRegs()[9 * 2 + 0] = 0x00080007;
    jit.ExtRegs()[9 * 2 + 1] = 0x000afff7;

    jit.SetCpsr(0x000001d0);  // User-mode
    jit.SetFpscr(0x00000000);

    test_env.ticks_left = 2;
    jit.Run();

    REQUIRE(jit.ExtRegs()[16 + 0] == 0xff3805dc);
    REQUIRE(jit.ExtRegs()[16 + 1] == 0xfe6ff4ac);
    REQUIRE(jit.ExtRegs()[16 + 2] == 0x0007eaef);
    REQUIRE(jit.ExtRegs()[16 + 3] == 0x000ae0b7);
    REQUIRE((jit.Fpscr() & (1 << 27)) == 0);  // FPSCR.QC
}

TEST_CASE("arm: vqrshl", "[arm][A32]") {
    struct TestCase {
        u32 instruction;
        std::array<u32, 4> value;     // Vm: d2 (q1)
        std::array<u32, 4> shift;     // Vn: d4 (q2)
        std::array<u32, 4> expected;  // Vd: d0 (q0)
        bool qc;
    };

    static const TestCase test_cases[] = {
#include "./vqrshl.inc"
    };

    // The rows are grouped by instruction; one JIT runs every row of a group.
    ArmTestEnv test_env;
    std::optional<A32::Jit> jit;
    u32 instruction = 0;

    for (size_t index = 0; index < std::size(test_cases); index++) {
        const TestCase& test_case = test_cases[index];
        CAPTURE(index, test_case.instruction);

        if (!jit || test_case.instruction != instruction) {
            instruction = test_case.instruction;
            test_env.code_mem = {
                instruction,
                0xeafffffe,  // b +#0
            };
            jit.emplace(GetUserConfig(&test_env));
        }

        for (size_t i = 0; i < 4; i++) {
            jit->ExtRegs()[i] = 0xdeadbeef;
            jit->ExtRegs()[4 + i] = test_case.value[i];
            jit->ExtRegs()[8 + i] = test_case.shift[i];
        }

        jit->Regs()[15] = 0;
        jit->SetCpsr(0x000001d0);  // User-mode
        jit->SetFpscr(0x00000000);

        test_env.ticks_left = 2;
        jit->Run();

        for (size_t i = 0; i < 4; i++) {
            REQUIRE(jit->ExtRegs()[i] == test_case.expected[i]);
        }
        REQUIRE(((jit->Fpscr() >> 27) & 1) == (test_case.qc ? 1u : 0u));  // FPSCR.QC
    }
}
