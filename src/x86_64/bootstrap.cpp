/*
 * Bootstrap Code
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

#include "ec.hpp"
#include "hip.hpp"
#include "smmu.hpp"
#include "stdio.hpp"

extern "C" [[noreturn]] void bootstrap()
{
    Cpu::init();

    // Create idle EC
    Ec::current = new Ec (Pd::current = &Pd::kern, Ec::idle, Cpu::id);
    Space_obj::insert_root (Sc::current = new Sc (&Pd::kern, Cpu::id, Ec::current));

    if (Cpu::bsp) [[unlikely]] {

        // Barrier: wait up to 1s per CPU for all non-BSP CPUs to do UART output and arrive here
        if (!Wait::until (Cpu::count * 1000, [] { return Cpu::online == Cpu::count - 1; })) [[unlikely]]
            panic ("Failed to start all APs");

        // SMMU must be active before CPUs pass barrier into userland
        if (!Smmu::initialize()) [[unlikely]]
            panic ("SMMU initialization failed");
    }

    // Barrier: wait for all CPUs to arrive here
    for (Cpu::online++; Cpu::online != Cpu::count; pause()) ;

    // Create root task
    if (Cpu::bsp) {
        Hip::hip->add_check();
        Ec *root_ec = new Ec (&Pd::root, NUM_EXC + 1, &Pd::root, Ec::root_invoke, Cpu::id, 0, USER_ADDR - 2 * PAGE_SIZE (0), 0);
        Sc *root_sc = new Sc (&Pd::root, NUM_EXC + 2, root_ec, Cpu::id, Sc::default_prio, Sc::default_quantum);
        root_sc->remote_enqueue();
    }

    Sc::schedule();
}
