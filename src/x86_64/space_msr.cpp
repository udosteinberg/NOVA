/*
 * MSR Space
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

#include "space_msr.hpp"
#include "space_obj.hpp"

INIT_PRIORITY (PRIO_SPACE_MSR) ALIGNED (Kobject::alignment) Space_msr Space_msr::nova;

/*
 * Constructor (NOVA MSR Space)
 * FIXME: Bitmap allocation failure
 */
Space_msr::Space_msr() : Space { Kobject::Subtype::MSR }, bmp_amd { Virt::type == Virt::Type::AMD ? new Bitmap_msr_amd : nullptr }, bmp_itl { Virt::type == Virt::Type::ITL ? new Bitmap_msr_itl : nullptr }
{
    Space_obj::nova.insert (Space_obj::Selector::NOVA_MSR, Capability { this, std::to_underlying (Capability::Perm_sp::TAKE) });

    for (auto msr : rw)
        access_ctrl (msr, Paging::Permissions (Paging::W | Paging::R));

    for (auto msr : wo)
        access_ctrl (msr, Paging::Permissions (Paging::W));

    for (auto msr : ro)
        access_ctrl (msr, Paging::Permissions (Paging::R));
}

Space_msr *Space_msr::create (Status &s, Pd *pd)
{
    if (Virt::type == Virt::Type::NONE) [[unlikely]] {
        s = Status::BAD_FTR;
        return nullptr;
    }

    // Acquire reference
    Refptr<Pd> ref_pd { pd };

    // Failed to acquire reference
    if (!ref_pd) [[unlikely]]
        s = Status::ABORTED;

    else {

        auto const amd { Virt::type == Virt::Type::AMD ? new Bitmap_msr_amd : nullptr };
        auto const itl { Virt::type == Virt::Type::ITL ? new Bitmap_msr_itl : nullptr };

        if (amd || itl) [[likely]] {

            // Create new MSR object
            auto const obj { new (ref_pd->msr_cache) Space_msr { ref_pd, amd, itl } };

            // If creation succeeded, then reference must have been consumed
            if (obj) [[likely]] {
                assert (!ref_pd);
                return obj;
            }

            delete amd;
            delete itl;
        }

        // Failed to create MSR object
        s = Status::MEM_OBJ;
    }

    return nullptr;
}

void Space_msr::destroy()
{
    auto &cache { get_pd()->msr_cache };

    this->~Space_msr();

    operator delete (this, cache);
}

/*
 * Delegate MSR capability range
 *
 * @param msr   SRC MSR space
 * @param ssb   SRC selector base
 * @param dsb   DST selector base
 * @param ord   Order (2^ord selectors)
 * @param pmm   Permission mask
 * @return      SUCCESS (successful) or BAD_PAR (bad parameter)
 */
Status Space_msr::delegate (Space_msr const *msr, size_t ssb, size_t dsb, unsigned ord, unsigned pmm)
{
    if (ord > sbw() || ssb != dsb || !valid (ssb)) [[unlikely]]
        return Status::BAD_PAR;

    assert (ssb % BITN (ord) == 0);

    switch (Virt::type) {
        case Virt::Type::AMD:
            bmp_amd->delegate_r (*msr->bmp_amd, ssb, ord, !(pmm & Paging::R));
            bmp_amd->delegate_w (*msr->bmp_amd, ssb, ord, !(pmm & Paging::W));
            break;
        case Virt::Type::ITL:
            bmp_itl->delegate_r (*msr->bmp_itl, ssb, ord, !(pmm & Paging::R));
            bmp_itl->delegate_w (*msr->bmp_itl, ssb, ord, !(pmm & Paging::W));
            break;
        default:
            break;
    }

    return Status::SUCCESS;
}
