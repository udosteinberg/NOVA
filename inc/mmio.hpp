/*
 * Memory-Mapped I/O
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

#include "ptab_hst.hpp"
#include "space_hst.hpp"

class Mmio
{
    private:
        static inline constinit Atomic<uintptr_t> mmio_base { MMAP_GLB_MMIO };

    protected:
        uintptr_t const phys;       // Phys Base
        uintptr_t const mmio;       // MMIO Base
        size_t    const mmio_size;  // MMIO Size

        __attribute__((noinline)) static uintptr_t alloc_mmio (uintptr_t const phys, size_t const size, Memattr const a, bool const r)
        {
            // Skip MMIO allocation if size is 0
            if (!size) [[unlikely]]
                return 0;

            // Round physical address and size to full pages
            auto p { aligned_dn (Pte_hst::page_size (0), phys) };
            auto s { aligned_up (Pte_hst::page_size (0), phys + size) - p };

            // Reserve physical memory region
            if (r) [[likely]]
                Space_hst::access_ctrl (p, s, Paging::NONE);

            // Allocate MMIO region
            auto v { mmio_base.fetch_add (s) };
            auto m { v | (phys & Pte_hst::offs_mask (0)) };

            // Map MMIO region
            for (unsigned o; s; s -= BITN (o), p += BITN (o), v += BITN (o))
                Ptab_hst::master_map (v, p, (o = aligned_order (s, p, v)) - PAGE_BITS, Paging::Permissions (Paging::G | Paging::W | Paging::R), a);

            return m;
        }

        explicit Mmio (uintptr_t p, size_t s, Memattr a, bool r = true) : phys { p }, mmio { alloc_mmio (p, s, a, r) }, mmio_size { s } {}
};

template<typename T, unsigned S = 0> class Mmio_regs
{
    protected:
        // Using member function templates delays type checking of the derived class T, which is not yet fully defined here
        template<typename X = T> static auto read (typename X::Reg8  r) { return *std::start_lifetime_as<uint8_t  const volatile> (X::mmio_base + (std::to_underlying (r) << S)); }
        template<typename X = T> static auto read (typename X::Reg16 r) { return *std::start_lifetime_as<uint16_t const volatile> (X::mmio_base + (std::to_underlying (r) << S)); }
        template<typename X = T> static auto read (typename X::Reg32 r) { return *std::start_lifetime_as<uint32_t const volatile> (X::mmio_base + (std::to_underlying (r) << S)); }
        template<typename X = T> static auto read (typename X::Reg64 r) { return *std::start_lifetime_as<uint64_t const volatile> (X::mmio_base + (std::to_underlying (r) << S)); }

        template<typename X = T> static void write (typename X::Reg8  r, uint8_t  v) { *std::start_lifetime_as<uint8_t  volatile> (X::mmio_base + (std::to_underlying (r) << S)) = v; }
        template<typename X = T> static void write (typename X::Reg16 r, uint16_t v) { *std::start_lifetime_as<uint16_t volatile> (X::mmio_base + (std::to_underlying (r) << S)) = v; }
        template<typename X = T> static void write (typename X::Reg32 r, uint32_t v) { *std::start_lifetime_as<uint32_t volatile> (X::mmio_base + (std::to_underlying (r) << S)) = v; }
        template<typename X = T> static void write (typename X::Reg64 r, uint64_t v) { *std::start_lifetime_as<uint64_t volatile> (X::mmio_base + (std::to_underlying (r) << S)) = v; }

        template<typename X = T> static auto read (typename X::Arr32 r, unsigned n) { return *std::start_lifetime_as<uint32_t const volatile> (X::mmio_base + std::to_underlying (r) + n * sizeof (uint32_t)); }
        template<typename X = T> static auto read (typename X::Arr64 r, unsigned n) { return *std::start_lifetime_as<uint64_t const volatile> (X::mmio_base + std::to_underlying (r) + n * sizeof (uint64_t)); }

        template<typename X = T> static void write (typename X::Arr32 r, unsigned n, uint32_t v) { *std::start_lifetime_as<uint32_t volatile> (X::mmio_base + std::to_underlying (r) + n * sizeof (uint32_t)) = v; }
        template<typename X = T> static void write (typename X::Arr64 r, unsigned n, uint64_t v) { *std::start_lifetime_as<uint64_t volatile> (X::mmio_base + std::to_underlying (r) + n * sizeof (uint64_t)) = v; }
};
