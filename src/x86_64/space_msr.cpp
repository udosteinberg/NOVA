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

#include "initprio.hpp"
#include "space_msr.hpp"
#include "space_obj.hpp"

INIT_PRIORITY (PRIO_SPACE_MSR) ALIGNED (Kobject::alignment) Space_msr Space_msr::nova;

/*
 * Constructor (NOVA MSR Space)
 * FIXME: Bitmap allocation failure
 */
Space_msr::Space_msr() : bmp_amd { Virt::type == Virt::Type::AMD ? new Bitmap_msr_amd : nullptr }, bmp_itl { Virt::type == Virt::Type::ITL ? new Bitmap_msr_itl : nullptr }
{
    for (auto msr : rw)
        access_ctrl (msr, Paging::Permissions (Paging::W | Paging::R));

    for (auto msr : wo)
        access_ctrl (msr, Paging::Permissions (Paging::W));

    for (auto msr : ro)
        access_ctrl (msr, Paging::Permissions (Paging::R));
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
