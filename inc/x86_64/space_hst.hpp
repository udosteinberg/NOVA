/*
 * Host Memory Space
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

#include "cpu.hpp"
#include "cpuset.hpp"
#include "hazard.hpp"
#include "pcid.hpp"
#include "ptab_hst.hpp"
#include "space_mem.hpp"
#include "tlb.hpp"

class Space_hst final : public Space_mem<Space_hst>
{
    private:
        uint16_t const pcid;

        explicit Space_hst();

        // Constructor
        explicit Space_hst (Refptr<Pd> &ref_pd, uint16_t p) : Space_mem { Kobject::Subtype::HST, ref_pd }, pcid { p } { htlb.set_all(); }

        // Destructor
        ~Space_hst() { Pcid::allocator.free (pcid); }

        void collect() override final
        {
            trace (TRACE_DESTROY, "KOBJ: HST %p collected", static_cast<void *>(this));
        }

    public:
        Ptab_hst    hst;
        Ptab_hst    loc[NUM_CPU];
        Cpuset      cpus;
        Cpuset      htlb;

        static Space_hst nova;
        static Space_hst *current CPULOCAL;

        static constexpr uint8_t sbw() { return Pte_hst::ibits - PAGE_BITS - 1; }
        static           uint8_t mco() { return static_cast<uint8_t>(Pte_hst::lev_ord()); }

        [[nodiscard]] auto get_ptab (unsigned cpu) { return loc[cpu].root_init(); }

        [[nodiscard]] static Space_hst *create (Status &, Pd *);

        void destroy() override final;

        auto lookup (uint64_t v, uint64_t &p, unsigned &o, Memattr &ma) const { return hst.lookup (v, p, o, ma); }

        auto update (uint64_t v, uint64_t p, unsigned o, Paging::Permissions pm, Memattr ma) { return hst.update (v, p, o, pm, ma); }
        auto update (uint64_t v, uint64_t p, unsigned o, Paging::Permissions pm, Memattr ma, Tlb::Invalidate &inv, Buddy::Qpage &q) { return hst.update (v, p, o, pm, ma, inv, q); }

        [[nodiscard]] bool invalidate (Tlb::Invalidate inv)
        {
            switch (inv) {

                case Tlb::Invalidate::SELF:
                    htlb.set (Cpu::id);
                    if (current == this)
                        Cpu::hazard |= Hazard::SCHED;
                    return true;

                default:
                    htlb.set_all();
                    return Tlb::shootdown (this);
            }
        }

        ALWAYS_INLINE
        void make_current()
        {
            uintptr_t p { pcid };

            if (htlb.tst (Cpu::id)) [[unlikely]]
                htlb.clr (Cpu::id);

            else {

                if (current == this) [[likely]]
                    return;

                p |= BIT64 (63);
            }

            current = this;

            loc[Cpu::id].make_current (Cpu::feature (Cpu::Feature::PCID) ? p : 0);
        }

        auto get_pcid() const { return pcid; }

        void init (cpu_t);

        static void access_ctrl (uint64_t phys, size_t size, Paging::Permissions perm) { Space_mem::access_ctrl (nova, phys, size, perm, Memattr::dev()); }
};
