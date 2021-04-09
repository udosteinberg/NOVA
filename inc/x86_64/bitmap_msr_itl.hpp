/*
 * MSR Bitmap (Intel Format)
 *
 * Copyright (C) 2009-2011 Udo Steinberg <udo@hypervisor.org>
 * Economic rights: Technische Universitaet Dresden (Germany)
 *
 * Copyright (C) 2012-2013 Udo Steinberg, Intel Corporation.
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

#include "bitmap.hpp"
#include "buddy.hpp"

class Bitmap_msr_itl final
{
    public:
        static constexpr auto bits { BIT (13) };

        [[nodiscard]] static constexpr bool valid (size_t n) { auto const w { n - n % bits }; return w == 0 || w == 0xc0000000; }

        void cfg_r (size_t n, unsigned o, bool b) { bmp.cfg (pos (false, n), o, b); }
        void cfg_w (size_t n, unsigned o, bool b) { bmp.cfg (pos (true,  n), o, b); }

        void delegate_r (Bitmap_msr_itl const &src, size_t n, unsigned o, bool r) { bmp.delegate (src.bmp, pos (false, n), o, r); }
        void delegate_w (Bitmap_msr_itl const &src, size_t n, unsigned o, bool r) { bmp.delegate (src.bmp, pos (true,  n), o, r); }

        /*
         * Allocate MSR bitmap
         *
         * @param s     Bitmap size
         * @return      Pointer to MSR bitmap (success) or nullptr (failure)
         */
        [[nodiscard]] static void *operator new (size_t s) noexcept { return Buddy::alloc (Buddy::size_to_ord (s)); }

        /*
         * Deallocate MSR bitmap
         *
         * @param ptr   Pointer to MSR bitmap or nullptr
         */
        static void operator delete (void *ptr) { Buddy::free (ptr); }

    private:
        Bitmap<4 * bits, true> bmp;

        /*
         * Determine MSR access bit position
         *
         * @param w     Access type read (false) or write (true)
         * @param n     MSR number in range [0x0, 0x1fff] or [0xc0000000, 0xc0001fff]
         * @return      Bit position
         */
        [[nodiscard]] __attribute__((always_inline)) static constexpr size_t pos (bool w, size_t n) { return (w * 2 + (n >= 0xc0000000)) * bits + n % bits; }
};

// Sanity Checks
static_assert (sizeof (Bitmap_msr_itl) == PAGE_SIZE (0));
