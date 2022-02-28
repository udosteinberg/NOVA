/*
 * Linker Script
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

#include "arch.hpp"
#include "memory.hpp"

OUTPUT_ARCH(BFD_ARCH)
OUTPUT_FORMAT(BFD_FORMAT)
ENTRY(__init_bsp)

PHDRS
{
    init PT_LOAD FLAGS (6);
    kern PT_LOAD FLAGS (6);
}

SECTIONS
{
    . = LOAD_ADDR;

    PROVIDE_HIDDEN (NOVA_HPAS = .);

    .init :
    {
        *(.init .init.*)
        KEEP (*(.head))
    } : init

    .text . + OFFSET : AT (ADDR (.text) - OFFSET)
    {
        *(.text.hot .text.hot.*)
        *(.text .text.* .gnu.linkonce.t.*)
    } : kern

    .patch : AT (ADDR (.patch) - OFFSET)
    {
        PROVIDE_HIDDEN (PATCH_S = .);
        KEEP (*(.patch.data))
        PROVIDE_HIDDEN (PATCH_E = .);
        KEEP (*(.patch.code))
    } : kern

    .rodata : AT (ADDR (.rodata) - OFFSET)
    {
        *(.rodata .rodata.* .gnu.linkonce.r.*)
    } : kern

    .init_array : AT (ADDR (.init_array) - OFFSET)
    {
        /*
         * Portability note: Some compilers (e.g., on MacOS) still use
         * .ctors instead of .init_array, so we need to handle both.
         */
        PROVIDE_HIDDEN (CTORS_L = .);
        KEEP (*(SORT_BY_INIT_PRIORITY (.init_array.65534) SORT_BY_INIT_PRIORITY (.ctors.00001)))
        PROVIDE_HIDDEN (CTORS_C = .);
        KEEP (*(SORT_BY_INIT_PRIORITY (.init_array.65533) SORT_BY_INIT_PRIORITY (.ctors.00002)))
        PROVIDE_HIDDEN (CTORS_S = .);
        KEEP (*(SORT_BY_INIT_PRIORITY (.init_array.*) SORT_BY_INIT_PRIORITY (.ctors.*)))
        KEEP (*(.init_array .ctors))
        PROVIDE_HIDDEN (CTORS_E = .);
    } : kern

    .data : AT (ADDR (.data) - OFFSET)
    {
        *(.data .data.* .gnu.linkonce.d.*)
    } : kern

    .bss : AT (ADDR (.bss) - OFFSET)
    {
        . = ALIGN(4K) + 4K;
        PROVIDE_HIDDEN (STACK = . - OFFSET);

        _mempool_l = .; PROVIDE_HIDDEN (_mempool_p = _mempool_l - OFFSET);

        PROVIDE_HIDDEN (PAGE_0 = .); . += 4K;
        PROVIDE_HIDDEN (PAGE_1 = .); . += 4K;
        PROVIDE_HIDDEN (PAGE_H = .); . += 4K;

        PROVIDE_HIDDEN (PTAB_HPAS = . - OFFSET);
        PROVIDE_HIDDEN (PT3S_HPAS = . - OFFSET); . += 4K;
        PROVIDE_HIDDEN (PT2H_HPAS = . - OFFSET); . += 4K;
        PROVIDE_HIDDEN (PT1H_HPAS = . - OFFSET); . += 4K;
        PROVIDE_HIDDEN (PT2L_HPAS = . - OFFSET); . += 4K;
        PROVIDE_HIDDEN (PT1L_HPAS = . - OFFSET); . += 4K;

        PROVIDE_HIDDEN (ZERO_HPAS = . - OFFSET);

        *(.bss .bss.* .gnu.linkonce.b.*)

        . = ALIGN(4K);

        PROVIDE_HIDDEN (_mempool_f = .);

        . = ALIGN (ABSOLUTE (.) + 62M, PAGE_SIZE (1));

        PROVIDE_HIDDEN (_mempool_e = .);

    } : kern

    PROVIDE_HIDDEN (NOVA_HPAE = . - OFFSET);

    PROVIDE_HIDDEN (DSTK_TOP = MMAP_CPU_DSTT);

    .cpulocal MMAP_CPU_DATA :
    {
        *(SORT_BY_ALIGNMENT (.cpulocal.hot))
        *(SORT_BY_ALIGNMENT (.cpulocal))
    }

    /DISCARD/ :
    {
        *(.comment*)
        *(.note*)
    }

    // Size Constraints
    . = ASSERT (NOVA_HPAE + OFFSET <= MMAP_GLB_MMIO, "NOVA total image too large");
    . = ASSERT (SIZEOF (.cpulocal) <= PAGE_SIZE (0), "CPULOCAL section too large");

    // Alignment Constraints
    . = ASSERT ((NOVA_HPAS & ALIGNMENT_OFFS (ALIGNMENT_NOVA)) == 0, "NOVA_HPAS misaligned");
    . = ASSERT ((PTAB_HPAS & OFFS_MASK (0))                   == 0, "PTAB_HPAS misaligned");
    . = ASSERT ((ZERO_HPAS & OFFS_MASK (0))                   == 0, "ZERO_HPAS misaligned");
    . = ASSERT ((NOVA_HPAE & OFFS_MASK (1))                   == 0, "NOVA_HPAE misaligned");
}
