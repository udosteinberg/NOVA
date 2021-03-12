/*
 * Guest Memory Space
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

#include "cpuset.hpp"
#include "ptab_gst_amd.hpp"
#include "ptab_gst_itl.hpp"
#include "space_mem.hpp"
#include "tlb.hpp"
#include "virt.hpp"

class Space_gst final : public Space_mem<Space_gst>
{
    private:
        Ptab_gst_amd    gst_amd;
        Ptab_gst_itl    gst_itl;

        [[nodiscard]] bool root_init()
        {
            switch (Virt::type) {
                case Virt::Type::AMD: return gst_amd.root_init();
                case Virt::Type::ITL: return gst_itl.root_init();
                default: return false;
            }
        }

        explicit Space_gst (Refptr<Pd> &ref_pd) : Space_mem { Kobject::Subtype::GST, ref_pd } { gtlb.set_all(); }

        void collect() override final
        {
            trace (TRACE_DESTROY, "KOBJ: GST %p collected", static_cast<void *>(this));
        }

    public:
        Cpuset gtlb;

        [[nodiscard]] static Space_gst *create (Status &, Pd *);

        void destroy() override final;

        [[nodiscard]] auto get_root_amd() const { return gst_amd.root_hw(); }
        [[nodiscard]] auto get_root_itl() const { return gst_itl.root_hw(); }

        static uint8_t sbw()
        {
            switch (Virt::type) {
                case Virt::Type::AMD: return Pte_gst_amd::ibits - PAGE_BITS;
                case Virt::Type::ITL: return Pte_gst_itl::ibits - PAGE_BITS;
                default: return 0;
            }
        }

        static uint8_t mco()
        {
            switch (Virt::type) {
                case Virt::Type::AMD: return static_cast<uint8_t>(Pte_gst_amd::lev_ord());
                case Virt::Type::ITL: return static_cast<uint8_t>(Pte_gst_itl::lev_ord());
                default: return 0;
            }
        }

        auto lookup (uint64_t v, uint64_t &p, unsigned &o, Memattr &ma) const
        {
            switch (Virt::type) {
                case Virt::Type::AMD: return gst_amd.lookup (v, p, o, ma);
                case Virt::Type::ITL: return gst_itl.lookup (v, p, o, ma);
                default: return Paging::NONE;
            }
        }

        auto update (uint64_t v, uint64_t p, unsigned o, Paging::Permissions pm, Memattr ma, Tlb::Invalidate &inv, Buddy::Qpage &q)
        {
            switch (Virt::type) {
                case Virt::Type::AMD: return gst_amd.update (v, p, o, pm, ma, inv, q);
                case Virt::Type::ITL: return gst_itl.update (v, p, o, pm, ma, inv, q);
                default: return Status::BAD_FTR;
            }
        }

        [[nodiscard]] bool invalidate (Tlb::Invalidate inv)
        {
            switch (inv) {

                case Tlb::Invalidate::SELF:
                    gtlb.set (Cpu::id);
                    return true;

                default:
                    gtlb.set_all();
                    return Tlb::shootdown (this);
            }
        }

        [[nodiscard]] auto invalidate() const { return gst_itl.invalidate(); }
};
