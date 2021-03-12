/*
 * Memory Space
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

#include "rcu.hpp"
#include "space_dma.hpp"
#include "space_gst.hpp"
#include "space_hst.hpp"

template<typename T> Status Space_mem<T>::delegate (Space_hst const *hst, unsigned long const ssb, unsigned long const dsb, unsigned const ord, unsigned const pmm, Memattr ma)
{
    auto const sse { ssb + BITN (ord) }, dse { dsb + BITN (ord) };

    if (sse > hst->selectors() || dse > T::selectors()) [[unlikely]]
        return Status::BAD_PAR;

    unsigned o;

    auto sts { Status::SUCCESS };

    // Any changed or abandoned PTE requires at least SELF invalidation: we cannot know what our own
    // core cached from the PTE's history, which we have not observed. ALL is determined per change.
    auto inv { Tlb::Invalidate::SELF };

    // Queue of pages for deferred freeing after TLB invalidation succeeds
    Buddy::Qpage q;

    for (auto src { ssb }, dst { dsb }; src < sse; src += BITN (o), dst += BITN (o)) {

        uintptr_t s { src << PAGE_BITS };
        uintptr_t d { dst << PAGE_BITS };
        Pte_hst::OAddr p;
        Memattr a;

        auto pm { Paging::Permissions (hst->lookup (s, p, o, a) & (Paging::K | Paging::U | pmm)) };

        // Kernel memory cannot be delegated
        if (pm & Paging::K)
            pm = Paging::NONE;

        // Memory attributes are inherited for virt/virt delegations
        if (hst != &Space_hst::nova)
            ma = a;

        o = min (o, ord);

        d &= ~Pte_hst::offs_mask (o);
        p &= ~Pte_hst::offs_mask (o);

        if ((sts = static_cast<T *>(this)->update (d, p, o, pm, ma, inv, q)) != Status::SUCCESS)
            break;
    }

    // TLB invalidation failure deliberately leaks the pages
    if (!static_cast<T *>(this)->invalidate (inv)) [[unlikely]]
        return Status::TIMEOUT;

    // Submit pages to RCU
    Rcu::submit (std::move (q));

    return sts;
}

template class Space_mem<Space_hst>;
template class Space_mem<Space_gst>;
template class Space_mem<Space_dma>;
