/*
 * System-Call Interface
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
#include "cos.hpp"
#include "counter.hpp"
#include "dc.hpp"
#include "ec_arch.hpp"
#include "interrupt.hpp"
#include "lowlevel.hpp"
#include "pt.hpp"
#include "sm.hpp"
#include "smmu.hpp"
#include "space_dma.hpp"
#include "space_gst.hpp"
#include "space_hst.hpp"
#include "space_msr.hpp"
#include "space_obj.hpp"
#include "space_pio.hpp"
#include "stdio.hpp"
#include "syscall.hpp"
#include "syscall_tmp.hpp"
#include "utcb.hpp"

void Ec::recv_kern (Ec *const self)
{
    auto const ec { self->caller };

    assert (ec);

    assert (self);
    assert (self->get_utcb());
    assert (self->subtype == Kobject::Subtype::EC_LOCAL);
    assert (self->cont == recv_kern);

    auto const mtd { Sys_ipc_reply (self->sys_regs()).mtd_a() };

    static_cast<Ec_arch *>(ec)->state_load (self, mtd);

    Ec_arch::ret_user_hypercall (self);
}

void Ec::recv_user (Ec *const self)
{
    auto const ec { self->caller };

    assert (ec);
    assert (ec->get_utcb());
    assert (ec->cont == Ec_arch::ret_user_hypercall);

    assert (self);
    assert (self->get_utcb());
    assert (self->subtype == Kobject::Subtype::EC_LOCAL);
    assert (self->cont == recv_user);

    auto const mtd { Sys_ipc_reply (self->sys_regs()).mtd_u() };

    ec->get_utcb()->copy (mtd, self->get_utcb());

    Ec_arch::ret_user_hypercall (self);
}

void Ec::rendezvous (Ec *const ec, cont_t c, cont_t e, uintptr_t ip, uintptr_t id, uintptr_t mtd)
{
    if (ec->cont) [[unlikely]]
        return;

    cont = c;
    set_partner (ec);

    ec->cont = e;
    ec->exc_regs().ip() = ip;

    Sys_abi abi { ec->sys_regs() };
    abi.p0() = id;
    abi.p1() = mtd;

    static_cast<Ec_arch *>(ec)->make_current();
}

void Ec::reply (cont_t c)
{
    cont = c;

    auto const ec { caller };

    if (ec) [[likely]] {

        assert (subtype == Kobject::Subtype::EC_LOCAL);

        if (ec->clr_partner()) [[likely]]
            static_cast<Ec_arch *>(ec)->make_current();

        Scheduler::get_current()->get_ec()->activate();
    }

    Scheduler::schedule (true);
}

template<Ec::cont_t C> void Ec::send_msg (Ec *const self)
{
    auto r { self->exc_regs() };

    auto const obj { self->regs.get_obj() };
    auto const cpt { obj->lookup (self->evt + r.ep()) };

    if (!cpt.validate (Capability::Perm_pt::EVENT)) [[unlikely]]
        self->kill ("PT not found");

    auto const pt { static_cast<Pt *>(cpt.obj()) };
    auto const ec { pt->get_ec() };

    if (self->cpu != ec->cpu) [[unlikely]]
        self->kill ("PT wrong CPU");

    assert (ec->subtype == Kobject::Subtype::EC_LOCAL);

    self->rendezvous (ec, C, recv_kern, pt->get_ip(), pt->get_id(), pt->get_mtd());

    self->help (ec, send_msg<C>);

    self->kill ("IPC Abort");
}

void Ec::sys_ipc_call (Ec *const self)
{
    Sys_ipc_call r { self->sys_regs() };

    auto const obj { self->regs.get_obj() };
    auto const cpt { obj->lookup (r.pt()) };

    if (!cpt.validate (Capability::Perm_pt::CALL)) [[unlikely]]
        sys_finish<Status::BAD_CAP> (self);

    auto const pt { static_cast<Pt *>(cpt.obj()) };
    auto const ec { pt->get_ec() };

    if (self->cpu != ec->cpu) [[unlikely]]
        sys_finish<Status::BAD_CPU> (self);

    assert (ec->subtype == Kobject::Subtype::EC_LOCAL);

    self->rendezvous (ec, Ec_arch::ret_user_hypercall, recv_user, pt->get_ip(), pt->get_id(), r.mtd());

    if (r.timeout()) [[unlikely]]
        sys_finish<Status::TIMEOUT> (self);

    self->help (ec, sys_ipc_call);

    sys_finish<Status::ABORTED> (self);
}

void Ec::sys_ipc_reply (Ec *const self)
{
    Sys_ipc_reply r { self->sys_regs() };

    auto const ec { self->caller };

    if (ec) [[likely]] {

        if (ec->cont == Ec_arch::ret_user_hypercall) [[likely]] {
            Sys_abi (ec->sys_regs()).p1() = r.mtd_u();
            self->get_utcb()->copy (r.mtd_u(), ec->get_utcb());
        }

        else if (!static_cast<Ec_arch *>(ec)->state_save (self, r.mtd_a())) [[unlikely]]
            ec->regs.hazard.set (Hazard::ILLEGAL);
    }

    self->reply();
}

void Ec::sys_create_pd (Ec *const self)
{
    Sys_create_pd r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SEL:%#lx PD:%#lx (OP:%u)", static_cast<void *>(self), __func__, r.sel(), r.pd(), r.op());

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };

    if (!cpd.validate (Capability::Perm_pd::PD)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Determine owner PD
    auto const pd { static_cast<Pd *>(cpd.obj()) };

    Status s;

    switch (static_cast<Kobject::Subtype>(r.op())) {
        default: s = Status::BAD_PAR; break;
        case Kobject::Subtype::PD:  pd->create_pd  (s, obj, r.sel(), cpd.prm()); break;
        case Kobject::Subtype::OBJ: pd->create_obj (s, obj, r.sel()); break;
        case Kobject::Subtype::HST: pd->create_hst (s, obj, r.sel()); break;
        case Kobject::Subtype::GST: pd->create_gst (s, obj, r.sel()); break;
        case Kobject::Subtype::DMA: pd->create_dma (s, obj, r.sel()); break;
        case Kobject::Subtype::PIO: pd->create_pio (s, obj, r.sel()); break;
        case Kobject::Subtype::MSR: pd->create_msr (s, obj, r.sel()); break;
    }

    self->sys_finish_status (s);
}

void Ec::sys_create_ec (Ec *const self)
{
    Sys_create_ec r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SEL:%#lx PD:%#lx CPU:%#x HVA:%#lx SP:%#lx EVT:%#lx", static_cast<void *>(self), __func__, r.sel(), r.pd(), r.cpu(), r.hva(), r.sp(), r.evt());

    if (r.hva() >= Space_hst::user_boundary() || r.sp() >= Space_hst::user_boundary()) [[unlikely]]
        self->sys_finish_status (Status::BAD_PAR);

    if (r.cpu() >= Cpu::count) [[unlikely]]
        self->sys_finish_status (Status::BAD_CPU);

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };

    if (!cpd.validate (Capability::Perm_pd::EC)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Determine owner PD
    auto const pd { static_cast<Pd *>(cpd.obj()) };

    Status s;
    pd->create_ec (s, obj, r.sel(), r.cpu(), r.evt(), r.sp(), r.hva(), r.flg());

    self->sys_finish_status (s);
}

void Ec::sys_create_sc (Ec *const self)
{
    Sys_create_sc r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SEL:%#lx PD:%#lx EC:%#lx P:%u B:%u C:%u", static_cast<void *>(self), __func__, r.sel(), r.pd(), r.ec(), r.prio(), r.budget(), r.cos());

    if (!r.budget() || !r.prio() || !(r.prio() < Scheduler::priorities)) [[unlikely]]
        self->sys_finish_status (Status::BAD_PAR);

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };
    auto const cec { obj->lookup (r.ec()) };

    if (!cpd.validate (Capability::Perm_pd::SC) || !cec.validate (Capability::Perm_ec::BIND_SC)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Determine owner PD and bound EC
    auto const pd { static_cast<Pd *>(cpd.obj()) };
    auto const ec { static_cast<Ec *>(cec.obj()) };

    // EC and SC must belong to the same PD
    if (ec->get_pd() != pd || ec->subtype == Kobject::Subtype::EC_LOCAL) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // COS must be valid on the SC's CPU
    if (!Cos::valid_cos (ec->cpu, r.cos())) [[unlikely]]
        self->sys_finish_status (Status::BAD_PAR);

    Status s;
    auto const sc { pd->create_sc (s, obj, r.sel(), ec, ec->cpu, r.budget(), r.prio(), r.cos()) };

    if (sc) [[likely]]
        Scheduler::unblock (sc);

    self->sys_finish_status (s);
}

void Ec::sys_create_pt (Ec *const self)
{
    Sys_create_pt r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SEL:%#lx PD:%#lx EC:%#lx IP:%#lx", static_cast<void *>(self), __func__, r.sel(), r.pd(), r.ec(), r.ip());

    if (r.ip() >= Space_hst::user_boundary()) [[unlikely]]
        self->sys_finish_status (Status::BAD_PAR);

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };
    auto const cec { obj->lookup (r.ec()) };

    if (!cpd.validate (Capability::Perm_pd::PT) || !cec.validate (Capability::Perm_ec::BIND_PT)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Determine owner PD and bound EC
    auto const pd { static_cast<Pd *>(cpd.obj()) };
    auto const ec { static_cast<Ec *>(cec.obj()) };

    // EC and PT must belong to the same PD
    if (ec->get_pd() != pd || ec->subtype != Kobject::Subtype::EC_LOCAL) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    Status s;
    pd->create_pt (s, obj, r.sel(), ec, r.ip());

    self->sys_finish_status (s);
}

void Ec::sys_create_sm (Ec *const self)
{
    Sys_create_sm r { self->sys_regs() };

    bool const i { !!(r.flg() & BIT (0)) };

    trace (TRACE_SYSCALL, "EC:%p %s SEL:%#lx PD:%#lx %s:%#lx", static_cast<void *>(self), __func__, r.sel(), r.pd(), i ? "GSI" : "CNT", r.val());

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };

    if (!cpd.validate (i ? Capability::Perm_pd::DC : Capability::Perm_pd::SM)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Determine owner PD
    auto const pd { static_cast<Pd *>(cpd.obj()) };

    if (i && !Interrupt::valid (Intid { r.iid() })) [[unlikely]]
        self->sys_finish_status (Status::BAD_PAR);

    Status s;
    pd->create_sm (s, obj, r.sel(), i ? Kobject::Subtype::SM_INT : Kobject::Subtype::SM_REG, r.val());

    self->sys_finish_status (s);
}

void Ec::sys_create_dc (Ec *const self)
{
    Sys_create_dc r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SEL:%#lx PD:%#lx", static_cast<void *>(self), __func__, r.sel(), r.pd());

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };

    if (!cpd.validate (Capability::Perm_pd::DC)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Determine owner PD
    auto const pd { static_cast<Pd *>(cpd.obj()) };

    Status s;
    pd->create_dc (s, obj, r.sel(), r.topo(), r.dmar(), r.intr());

    self->sys_finish_status (s);
}

void Ec::sys_ctrl_pd (Ec *const self)
{
    Sys_ctrl_pd r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SRC:%#lx DST:%#lx SSB:%#lx DSB:%#lx ORD:%u PMM:%#x", static_cast<void *>(self), __func__, r.src(), r.dst(), r.ssb(), r.dsb(), r.ord(), r.pmm());

    if ((r.ssb() | r.dsb()) & (BITN (r.ord()) - 1)) [[unlikely]]
        self->sys_finish_status (Status::BAD_PAR);

    auto const obj { self->regs.get_obj() };
    auto const cst { obj->lookup (r.src()) };
    auto const cdt { obj->lookup (r.dst()) };

    Kobject *src, *dst;

    if (Capability::validate_take_grant (cst, cdt, src, dst)) [[likely]] {

        auto const st { src->subtype }, dt { dst->subtype };

        if (st == Kobject::Subtype::HST) {
            if (static_cast<Space_hst *>(src) == &Space_hst::nova && !r.ma().valid())
                self->sys_finish_status (Status::BAD_PAR);
            if (dt == Kobject::Subtype::HST)
                self->sys_finish_status (static_cast<Space_hst *>(dst)->delegate (static_cast<Space_hst *>(src), r.ssb(), r.dsb(), r.ord(), r.pmm(), r.ma()));
            if (dt == Kobject::Subtype::GST)
                self->sys_finish_status (static_cast<Space_gst *>(dst)->delegate (static_cast<Space_hst *>(src), r.ssb(), r.dsb(), r.ord(), r.pmm(), r.ma()));
            if (dt == Kobject::Subtype::DMA)
                self->sys_finish_status (static_cast<Space_dma *>(dst)->delegate (static_cast<Space_hst *>(src), r.ssb(), r.dsb(), r.ord(), r.pmm(), r.ma()));
        }

        else if (st == Kobject::Subtype::OBJ && dt == st)
            self->sys_finish_status (static_cast<Space_obj *>(dst)->delegate (static_cast<Space_obj *>(src), r.ssb(), r.dsb(), r.ord(), r.pmm()));
        else if (st == Kobject::Subtype::PIO && dt == st)
            self->sys_finish_status (static_cast<Space_pio *>(dst)->delegate (static_cast<Space_pio *>(src), r.ssb(), r.dsb(), r.ord(), r.pmm()));
        else if (st == Kobject::Subtype::MSR && dt == st)
            self->sys_finish_status (static_cast<Space_msr *>(dst)->delegate (static_cast<Space_msr *>(src), r.ssb(), r.dsb(), r.ord(), r.pmm()));
    }

    self->sys_finish_status (Status::BAD_CAP);
}

void Ec::sys_ctrl_ec (Ec *const self)
{
    Sys_ctrl_ec r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s EC:%#lx (%c)", static_cast<void *>(self), __func__, r.ec(), r.strong() ? 'S' : 'W');

    auto const obj { self->regs.get_obj() };
    auto const cec { obj->lookup (r.ec()) };

    if (!cec.validate (Capability::Perm_ec::CTRL)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    auto const ec { static_cast<Ec *>(cec.obj()) };

    // Strong: Must wait for observation even if the hazard was set already
    if (r.strong()) {

        ec->regs.hazard.set (Hazard::RECALL);

        // Send IPI only if the EC is remote and current on its core
        if (Cpu::id != ec->cpu && Ec::remote_current (ec->cpu) == ec) {

            // Snapshot counter
            auto const cnt { Counter::req[Interrupt::Request::RKE].get (ec->cpu) };

            // Must be nonpreemptible
            if (!Interrupt::send_cpu (Interrupt::Request::RKE, ec->cpu)) [[unlikely]]
                self->sys_finish_status (Status::TIMEOUT);

            Cpu::preemption_enable();

            // Must be preemptible
            while (Counter::req[Interrupt::Request::RKE].get (ec->cpu) == cnt)
                pause();

            Cpu::preemption_disable();
        }

    // Weak: Send IPI only if the hazard was not set already and the EC is remote and current on its core
    } else if (!ec->regs.hazard.tas (Hazard::RECALL) && Cpu::id != ec->cpu && Ec::remote_current (ec->cpu) == ec) {

        if (!Interrupt::send_cpu (Interrupt::Request::RKE, ec->cpu)) [[unlikely]]
            self->sys_finish_status (Status::TIMEOUT);
    }

    self->sys_finish_status (Status::SUCCESS);
}

void Ec::sys_ctrl_sc (Ec *const self)
{
    Sys_ctrl_sc r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SC:%#lx", static_cast<void *>(self), __func__, r.sc());

    auto const obj { self->regs.get_obj() };
    auto const csc { obj->lookup (r.sc()) };

    if (!csc.validate (Capability::Perm_sc::CTRL)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    auto const sc { static_cast<Sc *>(csc.obj()) };

    r.set_time_ticks (sc->get_used());

    self->sys_finish_status (Status::SUCCESS);
}

void Ec::sys_ctrl_pt (Ec *const self)
{
    Sys_ctrl_pt r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s PT:%#lx ID:%#lx MTD:%#x", static_cast<void *>(self), __func__, r.pt(), r.id(), static_cast<unsigned>(r.mtd()));

    auto const obj { self->regs.get_obj() };
    auto const cpt { obj->lookup (r.pt()) };

    if (!cpt.validate (Capability::Perm_pt::CTRL)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    auto const pt { static_cast<Pt *>(cpt.obj()) };

    pt->set_id (r.id());
    pt->set_mtd (r.mtd());

    self->sys_finish_status (Status::SUCCESS);
}

void Ec::sys_ctrl_sm (Ec *const self)
{
    Sys_ctrl_sm r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SM:%#lx OP:%u", static_cast<void *>(self), __func__, r.sm(), r.op());

    auto const obj { self->regs.get_obj() };
    auto const csm { obj->lookup (r.sm()) };

    if (!csm.validate (r.op() ? Capability::Perm_sm::CTRL_DN : Capability::Perm_sm::CTRL_UP)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    auto const sm { static_cast<Sm *>(csm.obj()) };

    Status s;

    if (r.op()) {           // Down

        if (sm->subtype == Kobject::Subtype::SM_INT)
            Interrupt::deactivate (sm);

        s = sm->dn (self, r.zc(), r.time_ticks());

    } else                  // Up
        s = sm->up();

    self->sys_finish_status (s);
}

void Ec::sys_ctrl_hw (Ec *const self)
{
    Sys_ctrl_hw r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s OP:%u DESC:%#lx", static_cast<void *>(self), __func__, r.op(), r.desc());

    auto const obj { self->regs.get_obj() };

    if (obj != Pd::root->get_obj()) [[unlikely]]
        self->sys_finish_status (Status::BAD_HYP);

    switch (r.op()) {

        default:            // Invalid Operation
            self->sys_finish_status (Status::BAD_PAR);

        case 7:             // MBA L2 Delay
            self->sys_finish_status (Cos::cfg_mb_thrt (static_cast<uint16_t>(r.desc()), static_cast<uint16_t>(r.desc() >> 16)));

        case 6:             // CAT L2 Capacity Bitmask
            self->sys_finish_status (Cos::cfg_l2_mask (static_cast<uint16_t>(r.desc()), static_cast<uint32_t>(r.desc() >> 16)));

        case 5:             // CAT L3 Capacity Bitmask
            self->sys_finish_status (Cos::cfg_l3_mask (static_cast<uint16_t>(r.desc()), static_cast<uint32_t>(r.desc() >> 16)));

        case 4:             // QOS Configuration
            self->sys_finish_status (Cos::cfg_qos (static_cast<uint8_t>(r.desc())));

        case 0:             // S-State Transition
            Acpi_fixed::Transition t { static_cast<uint16_t>(BIT (15) | r.desc()) };

            if (!Acpi_fixed::supported (t)) [[unlikely]]
                self->sys_finish_status (Status::BAD_FTR);

            if (!Acpi::set_transition (t)) [[unlikely]]
                self->sys_finish_status (Status::ABORTED);

            Interrupt::send_exc (Interrupt::Request::RKE);

            Cpu::hazard |= Hazard::SLEEP;

            self->sys_finish_status (Status::SUCCESS);
    }
}

void Ec::sys_assign_dev (Ec *const self)
{
    Sys_assign_dev r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s DC:%#lx DMA:%#lx->%#lx", static_cast<void *>(self), __func__, r.dc(), r.dma_old(), r.dma_new());

    auto const obj { self->regs.get_obj() };

    // Check DC capability
    auto const cdc { obj->lookup (r.dc()) };
    if (!cdc.validate (Capability::Perm_dc::ASSIGN_DEV)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    auto const dc { static_cast<Dc *>(cdc.obj()) };

    // SMMU must be valid
    if (!dc->smmu) [[unlikely]]
        self->sys_finish_status (Status::BAD_DEV);

    // Check DMA-old capability
    auto const cdo { obj->lookup (r.dma_old()) };
    auto const sdo { static_cast<Space_dma *>(cdo.obj()) };
    if (sdo && !cdo.validate (Capability::Perm_sp::ASSIGN, Kobject::Subtype::DMA)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Check DMA-new capability
    auto const cdn { obj->lookup (r.dma_new()) };
    auto const sdn { static_cast<Space_dma *>(cdn.obj()) };
    if (sdn && !cdn.validate (Capability::Perm_sp::ASSIGN, Kobject::Subtype::DMA)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // Error if both are null capabilities
    if (!sdo && !sdn) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    self->sys_finish_status (dc->smmu->assign_dev (dc, sdo, sdn, r.sbw()));
}

void Ec::sys_assign_int (Ec *const self)
{
    Sys_assign_int r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s OP:%u SM:%#lx DC:%#lx IDX:%#x CPU:%u VEC:%#x CFG:%#x", static_cast<void *>(self), __func__, r.op(), r.sm(), r.dc(), r.idx(), r.cpu(), r.vec(), r.cfg());

    if (r.cpu() >= Cpu::count) [[unlikely]]
        self->sys_finish_status (Status::BAD_CPU);

    auto const obj { self->regs.get_obj() };

    // Check SM capability
    auto const csm { obj->lookup (r.sm()) };
    if (!csm.validate (Capability::Perm_sm::ASSIGN, Kobject::Subtype::SM_INT)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    // SM must be non-null
    auto const sm { static_cast<Sm *>(csm.obj()) };

    // Check DC capability
    auto const cdc { obj->lookup (r.dc()) };
    auto const dc { static_cast<Dc *>(cdc.obj()) };

    // DC can be nullptr for pin-based interrupts
    if (dc && !cdc.validate (Capability::Perm_dc::ASSIGN_INT)) [[unlikely]]
        self->sys_finish_status (Status::BAD_CAP);

    self->sys_finish_status (Interrupt::assign (r.op(), sm, dc, r.idx(), r.cpu(), r.vec(), r.cfg(), r.msi_addr(), r.msi_data()));
}

void Ec::sys_finish_status (Status s)
{
    Sys_abi (sys_regs()).p0() = std::to_underlying (s);

    Ec_arch::ret_user_hypercall (this);
}

template<Status S, bool T> void Ec::sys_finish (Ec *const self)
{
    if (T)
        self->clr_timeout();

    self->sys_finish_status (S);
}
