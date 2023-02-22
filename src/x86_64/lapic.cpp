/*
 * Local Advanced Programmable Interrupt Controller (LAPIC)
 *
 * Copyright (C) 2009-2011 Udo Steinberg <udo@hypervisor.org>
 * Economic rights: Technische Universitaet Dresden (Germany)
 *
 * Copyright (C) 2012-2013 Udo Steinberg, Intel Corporation.
 * Copyright (C) 2014 Udo Steinberg, FireEye, Inc.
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

#include "acpi.hpp"
#include "barrier.hpp"
#include "lapic.hpp"
#include "mca.hpp"
#include "msr.hpp"
#include "space_hst.hpp"
#include "stc.hpp"
#include "stdio.hpp"
#include "timeout.hpp"
#include "txt.hpp"
#include "vectors.hpp"
#include "wait.hpp"

void Lapic::init (uint32_t clk, uint32_t rat)
{
    auto const apic_base { Msr::read (Msr::Reg64::IA32_APIC_BASE) };

    if (!Acpi::resume) {

        // Reserve MSI region
        Space_hst::access_ctrl (msi_base, msi_size, Paging::NONE);

        // Reserve MMIO region
        Space_hst::access_ctrl (apic_base & ~OFFS_MASK (0), PAGE_SIZE (0), Paging::NONE);

        // Map MMIO region
        Ptab_hst::current().update (mmio_base, apic_base & ~OFFS_MASK (0), 0, Paging::Permissions (Paging::G | Paging::W | Paging::R), Memattr::dev());

        // Determine CPU number from the APIC ID of the currently enabled interface
        Cpu::id = lookup (apic_base & BIT (10) ? x2apic_read (Reg32::IDR) : Mmio_regs::read (Reg32::IDR) >> 24);

        if (Cpu::id == 0xffff) [[unlikely]]
            panic ("APIC ID lookup failed");
    }

    // HW enable
    Msr::write (Msr::Reg64::IA32_APIC_BASE, apic_base | BIT (11) | BIT (10) * x2apic);

    // EOI broadcast suppression is mandatory
    if (!ebs()) [[unlikely]]
        panic ("EOI broadcast suppression not supported");

    // SW enable with EOI broadcast suppression
    write (Reg32::SVR, read (Reg32::SVR) | BIT (12) | BIT (8) | VEC_SVI);

    bool const dl { Cpu::feature (Cpu::Feature::TSC_DEADLINE) };

    switch (mle()) {
        default:            // 7 entries since NHM
            set_lvt (Reg32::LVT_CMCHK, Delivery::DLV_FIXED, VEC_LVT + 4);
            [[fallthrough]];
        case 5:             // 6 entries since WMT
            set_lvt (Reg32::LVT_THERM, Delivery::DLV_FIXED, VEC_LVT + 3);
            [[fallthrough]];
        case 4:             // 5 entries since P6
            set_lvt (Reg32::LVT_PERFM, Delivery::DLV_FIXED, VEC_LVT + 2);
            [[fallthrough]];
        case 3:             // 4 entries since P5
            set_lvt (Reg32::LVT_ERROR, Delivery::DLV_FIXED, VEC_LVT + 1);
            [[fallthrough]];
        case 2:
            set_lvt (Reg32::LVT_LINT1, Delivery::DLV_NMI, 0);
            [[fallthrough]];
        case 1:
            set_lvt (Reg32::LVT_LINT0, Delivery::DLV_EXTINT, 0, BIT (16));
            [[fallthrough]];
        case 0:
            set_lvt (Reg32::LVT_TIMER, Delivery::DLV_FIXED, VEC_LVT + 0, BIT (18) * dl);
    }

    write (Reg32::TPR, 0x10);
    write (Reg32::TMR_DCR, 0xb);

    if ((Cpu::bsp = apic_base & BIT (8))) {

        // Check if all APIC IDs are valid for the operational mode
        for (cpu_t c { 0 }; c < Cpu::count; c++)
            if (!valid_dst (id[c], x2apic)) [[unlikely]]
                panic ("APIC ID %#x is not a valid destination", id[c]);

        if (!Txt::launched)
            send_exc (0, Delivery::DLV_INIT);

        write (Reg32::TMR_ICR, ~0U);

        auto const c1 { read (Reg32::TMR_CCR) };
        auto const t1 { time() };
        Acpi_fixed::delay (10);
        auto const c2 { read (Reg32::TMR_CCR) };
        auto const t2 { time() };

        auto const c { c1 - c2 };
        auto const t { t2 - t1 };
        auto const f { static_cast<uint64_t>(clk) * rat };

        ratio = dl ? 0 : f ? rat : static_cast<unsigned>((t + c / 2) / c);

        Stc::freq = f ? f : t * 100;

        if (!Stc::valid (Stc::freq)) [[unlikely]]
            panic ("Invalid STC frequency");

        trace (TRACE_CPU, "FREQ: %lu Hz (%s) Ratio:%u", Stc::freq, f ? "enumerated" : "measured", ratio);

        if (!Txt::launched) {
            send_exc (Acpi::sipi >> PAGE_BITS, Delivery::DLV_SIPI);
            Acpi_fixed::delay (1);
            send_exc (Acpi::sipi >> PAGE_BITS, Delivery::DLV_SIPI);
        }
    }

    write (Reg32::TMR_ICR, 0);

    // Enforce ordering between the LVT MMIO write that enables TSC deadline mode and later WRMSRs to IA32_TSC_DEADLINE
    Barrier::fmb();

    trace (TRACE_INTR, "APIC: %#0*x VER:%#x LVT:%#x (%s Mode)", x2apic ? 6 : 4, id[Cpu::id], ver(), mle(), ratio ? "OS" : "DL");
}

/*
 * Write Interrupt Command Register
 *
 * @param v     LAPIC register value
 */
bool Lapic::set_icr (uint64_t v)
{
    if (x2apic) [[likely]] {

        Barrier::fmb();     // MFENCE ensures older stores are globally visible
        Barrier::rmb();     // LFENCE ensures WRMSR cannot start until MFENCE completes

        Msr::write (Msr::Arr64::IA32_X2APIC, 1, std::to_underlying (Reg32::ICR_LO), v);

    } else {

        // The ICR poll/write sequence must be nonpreemptible
        assert (!Cpu::preemptible());

        // Wait 1ms for the ICR to become idle
        if (!Wait::until (1, [] { return !(Mmio_regs::read (Reg32::ICR_LO) & BIT (12)); })) [[unlikely]]
            return false;

        Mmio_regs::write (Reg32::ICR_HI, static_cast<uint32_t>(v >> 32));
        Mmio_regs::write (Reg32::ICR_LO, static_cast<uint32_t>(v));
    }

    return true;
}

void Lapic::handle_timer()
{
    bool const expired { (ratio ? read (Reg32::TMR_CCR) : Msr::read (Msr::Reg64::IA32_TSC_DEADLINE)) == 0 };

    if (expired)
        Timeout::check();
}

void Lapic::handle_error()
{
    write (Reg32::ESR, 0);
    write (Reg32::ESR, 0);
}

void Lapic::handle_cmchk()
{
    Mca::handler();
}
