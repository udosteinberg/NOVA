/*
 * PIO Space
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
#include "space_obj.hpp"
#include "space_pio.hpp"

INIT_PRIORITY (PRIO_SPACE_PIO) ALIGNED (Kobject::alignment) Space_pio Space_pio::nova;

/*
 * Constructor (NOVA PIO Space)
 * FIXME: Bitmap allocation failure
 */
Space_pio::Space_pio() : bmp { new Bitmap_pio }
{
    (void) access_ctrl (0, Bitmap_pio::bits, Paging::R);
}

/*
 * Delegate PIO capability range
 *
 * @param pio   SRC PIO space
 * @param ssb   SRC selector base
 * @param dsb   DST selector base
 * @param ord   Order (2^ord selectors)
 * @param pmm   Permission mask
 * @return      SUCCESS (successful) or BAD_PAR (bad parameter)
 */
Status Space_pio::delegate (Space_pio const *pio, size_t ssb, size_t dsb, unsigned ord, unsigned pmm)
{
    if (ord > sbw || ssb != dsb || !bmp->valid (ssb)) [[unlikely]]
        return Status::BAD_PAR;

    assert (ssb % BITN (ord) == 0);

    bmp->delegate (*pio->bmp, ssb, ord, !(pmm & Paging::R));

    return Status::SUCCESS;
}
