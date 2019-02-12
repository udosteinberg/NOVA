/*
 * Advanced Configuration and Power Interface (ACPI)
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

#include "endian.hpp"

/*
 * 5.2.3.2: Generic Address Structure (GAS)
 */
class Acpi_gas final
{
    public:
        enum class Asid : uint8_t
        {
            MEM         = 0x0,      // System Memory Space
            PIO         = 0x1,      // System I/O Space
            PCI_CFG     = 0x2,      // PCI Configuration Space
            EC          = 0x3,      // Embedded Controller
            SMBUS       = 0x4,      // SMBus
            CMOS        = 0x5,      // System CMOS
            PCI_BAR     = 0x6,      // PCI BAR
            IPMI        = 0x7,      // IPMI
            GPIO        = 0x8,      // General Purpose I/O
            SERIAL      = 0x9,      // Generic Serial Bus
            PCC         = 0xa,      // Platform Communication Channel
            PRM         = 0xb,      // Platform Runtime Mechanism
            FFH         = 0x7f,     // Functional Fixed Hardware
        };

        Asid                    asid { 0 };     // Address space where the data structure or register exists
        Unaligned_le<uint8_t>   bits { 0 };     // Number of bits in the given register (0=non-existent)
        Unaligned_le<uint8_t>   offs { 0 };     // Bit offset of the given register at the given address
        Unaligned_le<uint8_t>   accs { 0 };     // Access size (0=undefined, 1=8bit, 2=16bit, 3=32bit, 4=64bit)
        Unaligned_le<uint64_t>  addr { 0 };     // Address of the data structure or register in the given address space

        bool valid() const { return bits; }

        constexpr Acpi_gas() = default;

        // Constructor for non-GPE block
        Acpi_gas (Acpi_gas x_blk, uint32_t blk, uint8_t l, unsigned c, unsigned i)
        {
            if (x_blk.bits && (x_blk.asid == Asid::PIO || x_blk.asid == Asid::MEM)) {
                asid = x_blk.asid;
                bits = static_cast<uint8_t>(x_blk.bits / c);
                addr = x_blk.addr + bits / __CHAR_BIT__ * i;
            } else if (blk) {
                asid = Asid::PIO;
                bits = static_cast<uint8_t>(__CHAR_BIT__ * l / c);
                addr = blk + bits / __CHAR_BIT__ * i;
            }
        }

        // Constructor for GPE block
        Acpi_gas (Acpi_gas x_blk, uint32_t blk, unsigned o)
        {
            if (x_blk.addr && (x_blk.asid == Asid::PIO || x_blk.asid == Asid::MEM)) {
                asid = x_blk.asid;
                addr = x_blk.addr + o;
            } else if (blk) {
                asid = Asid::PIO;
                addr = blk + o;
            }
        }
};

static_assert (__is_standard_layout (Acpi_gas) && alignof (Acpi_gas) == 1 && sizeof (Acpi_gas) == 12);
