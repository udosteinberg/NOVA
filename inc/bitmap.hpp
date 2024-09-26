/*
 * Atomic Bitmap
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

#include "atomic.hpp"
#include "bits.hpp"

/*
 * Atomic Bitmap with B Bits, each initialized with I
 */
template<size_t B, bool I, int L = __ATOMIC_ACQUIRE, int S = __ATOMIC_RELEASE, int M = __ATOMIC_ACQ_REL> class Bitmap
{
    protected:
        // Constraints
        static_assert (B > 0, "Bitmap size must be non-zero");

        using bitmap_t = uintptr_t;

        static constexpr auto bp0 {  bitmap_t {} };             // Bit-Pattern 0
        static constexpr auto bp1 { ~bitmap_t {} };             // Bit-Pattern 1
        static constexpr auto cnt { type_bits<bitmap_t>() };
        static constexpr auto ord { static_cast<unsigned>(bit_scan_msb (cnt)) };

        [[nodiscard]] static constexpr auto bit (size_t w, size_t b) { return w * cnt + b; }
        [[nodiscard]] static constexpr auto idx (size_t n) { assert (n < B); return n / cnt; }
        [[nodiscard]] static constexpr auto msk (size_t n) { return bitmap_t { 1 } << n % cnt; }
        [[nodiscard]] static constexpr auto msk (size_t n, unsigned o) { return (msk (n) << BITN (o)) - msk (n); }

        struct { Atomic<bitmap_t, L, S, M> val { I ? bp1 : bp0 }; } bitmap[aligned_up (cnt, B) / cnt];

    public:
        __attribute__((always_inline)) void clr_all() { for (auto &i : bitmap) i.val = bp0; }
        __attribute__((always_inline)) void set_all() { for (auto &i : bitmap) i.val = bp1; }

        __attribute__((always_inline)) void clr (size_t n) { bitmap[idx (n)].val &= ~msk (n); }
        __attribute__((always_inline)) void set (size_t n) { bitmap[idx (n)].val |=  msk (n); }
        __attribute__((always_inline)) void cfg (size_t n, bool b) { b ? set (n) : clr (n); }

        [[nodiscard]] __attribute__((always_inline)) bool tac (size_t n) { return bitmap[idx (n)].val.test_and_clr (msk (n)); }
        [[nodiscard]] __attribute__((always_inline)) bool tas (size_t n) { return bitmap[idx (n)].val.test_and_set (msk (n)); }
        [[nodiscard]] __attribute__((always_inline)) bool tst (size_t n) const { return bitmap[idx (n)].val & msk (n); }

        /*
         * Configure 2^o bits starting at o-aligned bit n to b
         */
        void cfg (size_t n, unsigned o, bool b)
        {
            assert (n % BITN (o) == 0 && n + BITN (o) <= B);

            if (o < ord) [[likely]] {   // Configure partial bitmap_t
                auto &w { bitmap[idx (n)].val };
                auto const m { msk (n, o) };
                b ? w |= m : w &= ~m;
            } else                      // Configure full bitmap_t
                for (auto i { idx (n) }, e { i + BITN (o - ord) }; i < e; i++)
                    bitmap[i].val = b ? bp1 : bp0;
        }

        /*
         * Delegate 2^o bits starting at o-aligned bit n from source bitmap, or reset them to the initial value I if r is set
         */
        void delegate (Bitmap const &src, size_t n, unsigned o, bool r)
        {
            assert (n % BITN (o) == 0 && n + BITN (o) <= B);

            if (r)                      // Revoke access if r is true
                return cfg (n, o, I);

            if (o < ord) [[likely]] {   // Delegate partial bitmap_t
                auto &w { bitmap[idx (n)].val };
                auto const m { msk (n, o) };
                auto const v { bitmap_t { src.bitmap[idx (n)].val } & m };
                w |= v;
                w &= ~(m ^ v);
            } else                      // Delegate full bitmap_t
                for (auto i { idx (n) }, e { i + BITN (o - ord) }; i < e; i++)
                    bitmap[i].val = bitmap_t { src.bitmap[i].val };
        }
};

// Sanity Checks
static_assert (sizeof (Bitmap<sizeof (uintptr_t) * __CHAR_BIT__ * 0 + 1, false>) == sizeof (uintptr_t) * 1);
static_assert (sizeof (Bitmap<sizeof (uintptr_t) * __CHAR_BIT__ * 1 + 0, false>) == sizeof (uintptr_t) * 1);
static_assert (sizeof (Bitmap<sizeof (uintptr_t) * __CHAR_BIT__ * 1 + 1, false>) == sizeof (uintptr_t) * 2);
static_assert (sizeof (Bitmap<sizeof (uintptr_t) * __CHAR_BIT__ * 2 + 0, false>) == sizeof (uintptr_t) * 2);
static_assert (sizeof (Bitmap<sizeof (uintptr_t) * __CHAR_BIT__ * 2 + 1, false>) == sizeof (uintptr_t) * 3);
