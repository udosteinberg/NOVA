/*
 * PIO Bitmap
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

class Bitmap_pio final
{
    public:
        static constexpr auto bits { BIT (16) };

        [[nodiscard]] static constexpr bool valid (size_t n) { return n < bits; }

        void cfg (size_t n, unsigned o, bool b) { pio.cfg (n, o, b); }

        void delegate (Bitmap_pio const &src, size_t n, unsigned o, bool r) { pio.delegate (src.pio, n, o, r); }

        /*
         * Allocate PIO bitmap
         *
         * @param s     Bitmap size
         * @return      Pointer to PIO bitmap (success) or nullptr (failure)
         */
        [[nodiscard]] static void *operator new (size_t s) noexcept { return Buddy::alloc (Buddy::size_to_ord (s)); }

        /*
         * Deallocate PIO bitmap
         *
         * @param ptr   Pointer to PIO bitmap or nullptr
         */
        static void operator delete (void *ptr) { Buddy::free (ptr); }

    private:
        Bitmap<bits, true> pio;
};

// Sanity Checks
static_assert (sizeof (Bitmap_pio) == 2 * PAGE_SIZE (0));
