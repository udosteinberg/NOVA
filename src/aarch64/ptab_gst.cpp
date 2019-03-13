/*
 * Guest Page Table (Stage-2)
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

#include "cpu.hpp"
#include "ptab_gst.hpp"
#include "stdio.hpp"

uint64_t Ptab_gst::current;

void Ptab_gst::init()
{
    // Reset at resume time to match vttbr
    current = 0;

    // OAS > 5 requires FEAT_LPA2
    auto const oas { min (Cpu::feature (Cpu::Mem_feature::PARANGE), uint8_t { 5 }) };

    // IPA must not be larger than OAS supported by the CPU
    if (Pte_gst::ibits > Pte_gst::pas (oas)) [[unlikely]]
        panic ("Configured address-space size is too large");

    bool const feat_vmid16 { Cpu::feature (Cpu::Mem_feature::VMIDBITS) == 2 };

    // Reduce the number of VMIDs according to what this CPU supports
    Vmid::allocator.reduce (BIT (feat_vmid16 ? 16 : 8));

    asm volatile ("msr vtcr_el2, %x0; isb" : : "r" (VTCR_RES1 | feat_vmid16 * BIT (19) | oas << 16 | TCR_TG0_4K | TCR_SH0_INNER | TCR_ORGN0_WB_RW | TCR_IRGN0_WB_RW | (Pte_gst::lev() - 2) << 6 | (64 - Pte_gst::ibits)) : "memory");
}
