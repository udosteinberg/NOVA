/*
 * Barriers
 *
 * Copyright (C) 2019-2026 Udo Steinberg, BlueRock Security, Inc.
 *
 * This file is part of the NOVA microhypervisor.
 *
 * NOVA is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * NOVA is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License version 2 for more details.
 */

#pragma once

#include "std.hpp"

class Barrier final
{
    public:
        enum class Domain : unsigned
        {
            OSH = 0,    // Outer Shareable
            NSH = 1,    // Non-Shareable
            ISH = 2,    // Inner Shareable
            SY  = 3,    // Full System
        };

        enum class Type : unsigned
        {
            LD  = 1,    // Loads
            ST  = 2,    // Stores
            ALL = 3,    // Loads and Stores
        };

        /*
         * Read Data Memory Barrier (OSH/NSH/ISH forms are now deprecated)
         *
         * LD -->|
         * ST ---|-->
         *       |<--LD
         *       |<--ST
         */
        __attribute__((always_inline)) static void rmb() { dmb (Domain::SY, Type::LD); }

        /*
         * Write Data Memory Barrier (OSH/NSH/ISH forms are now deprecated)
         *
         * LD ---|-->
         * ST -->|
         *    <--|--- LD
         *       |<-- ST
         */
        __attribute__((always_inline)) static void wmb() { dmb (Domain::SY, Type::ST); }

        /*
         * Full Data Memory Barrier (OSH/NSH/ISH forms are now deprecated)
         *
         * LD -->|
         * ST -->|
         *       |<-- LD
         *       |<-- ST
         */
        __attribute__((always_inline)) static void fmb() { dmb (Domain::SY, Type::ALL); }

        /*
         * Read Data Synchronization Barrier (OSH/NSH/ISH forms are now deprecated)
         *
         * Like rmb, but additionally ensures completion of LD memory accesses before the barrier
         */
        __attribute__((always_inline)) static void rsb() { dsb (Domain::SY, Type::LD); }

        /*
         * Write Data Synchronization Barrier (OSH/NSH/ISH forms are now deprecated)
         *
         * Like wmb, but additionally ensures completion of ST memory accesses before the barrier
         */
        __attribute__((always_inline)) static void wsb() { dsb (Domain::SY, Type::ST); }

        /*
         * Full Data Synchronization Barrier
         *
         * Like fmb, but additionally ensures completion of ALL memory accesses before the barrier
         */
        __attribute__((always_inline)) static void fsb (Domain d) { dsb (d, Type::ALL); }

        /*
         * Instruction Synchronization Barrier
         */
        __attribute__((always_inline)) static void isb() { asm volatile ("isb" : : : "memory"); }

    private:
        /*
         * Compile-Time CRm Encoder
         */
        __attribute__((always_inline)) static constexpr auto encode (Domain d, Type t) { return std::to_underlying (d) << 2 | std::to_underlying (t); }

        /*
         * Data Memory Barrier
         */
        __attribute__((always_inline)) static void dmb (Domain d, Type t) { asm volatile ("dmb #%0" : : "i" (encode (d, t)) : "memory"); }

        /*
         * Data Synchronization Barrier
         */
        __attribute__((always_inline)) static void dsb (Domain d, Type t) { asm volatile ("dsb #%0" : : "i" (encode (d, t)) : "memory"); }
};
