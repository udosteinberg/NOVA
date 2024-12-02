/*
 * DMA Memory Space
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

#include "ptab_dma.hpp"
#include "sdid.hpp"
#include "smmu.hpp"
#include "space_mem.hpp"

class Space_dma final : public Space_mem<Space_dma>
{
    private:
        uint16_t const  sdid;
        Ptab_dma        dma;

        // Constructor
        explicit Space_dma (Refptr<Pd> &ref_pd, uint16_t s) : Space_mem { Kobject::Subtype::DMA, ref_pd }, sdid { s } {}

        // Destructor
        ~Space_dma() { Sdid::allocator.free (sdid); }

        void collect() override final
        {
            trace (TRACE_DESTROY, "KOBJ: DMA %p collected", static_cast<void *>(this));
        }

    public:
        [[nodiscard]] static Space_dma *create (Status &, Pd *);

        void destroy() override final;

        [[nodiscard]] auto get_sdid() const { return sdid; }
        [[nodiscard]] auto get_root (unsigned l) { return dma.root_init (l - 1); }

        static constexpr uint8_t sbw() { return Pte_dma::ibits - PAGE_BITS; }
        static           uint8_t mco() { return static_cast<uint8_t>(Pte_dma::lev_ord()); }

        auto update (uint64_t v, uint64_t p, unsigned o, Paging::Permissions pm, Memattr ma, Tlb::Invalidate &inv, Buddy::Qpage &q) { return dma.update (v, p, o, pm, ma, inv, q); }

        [[nodiscard]] bool invalidate (Tlb::Invalidate) const { return Smmu::all_invalidate_tlb (sdid); }
};
