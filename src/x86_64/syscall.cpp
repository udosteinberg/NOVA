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
#include "counter.hpp"
#include "ec_arch.hpp"
#include "hip.hpp"
#include "interrupt.hpp"
#include "lapic.hpp"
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

        Sc::current->ec->activate();
    }

    Sc::schedule (true);
}

template<Ec::cont_t C> void Ec::send_msg (Ec *const self)
{
    auto r { self->exc_regs() };

    auto const obj { self->regs.get_obj() };
    auto const cpt { obj->lookup (self->evt + r.ep()) };

    if (!cpt.validate (Capability::Perm_pt::EVENT)) [[unlikely]]
        self->kill ("PT not found");

    auto const pt { static_cast<Pt *>(cpt.obj()) };
    auto const ec { pt->ec };

    if (self->cpu != ec->cpu) [[unlikely]]
        self->kill ("PT wrong CPU");

    assert (ec->subtype == Kobject::Subtype::EC_LOCAL);

    self->rendezvous (ec, C, recv_kern, pt->ip, pt->id, pt->mtd);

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
    auto const ec { pt->ec };

    if (self->cpu != ec->cpu) [[unlikely]]
        sys_finish<Status::BAD_CPU> (self);

    assert (ec->subtype == Kobject::Subtype::EC_LOCAL);

    self->rendezvous (ec, Ec_arch::ret_user_hypercall, recv_user, pt->ip, pt->id, r.mtd());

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

    trace (TRACE_SYSCALL, "EC:%p %s SC:%#lx EC:%#lx P:%#x Q:%#x", static_cast<void *>(self), __func__, r.sel(), r.ec(), r.qpd().prio(), r.qpd().quantum());

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };
    auto const cec { obj->lookup (r.ec()) };

    if (!cpd.validate (Capability::Perm_pd::SC)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Non-PD CAP (%#lx)", __func__, r.pd());
        sys_finish<Status::BAD_CAP> (self);
    }

    if (!cec.validate (Capability::Perm_ec::BIND_SC)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Non-EC CAP (%#lx)", __func__, r.ec());
        sys_finish<Status::BAD_CAP> (self);
    }

    auto const ec { static_cast<Ec *>(cec.obj()) };

    if (ec->subtype == Kobject::Subtype::EC_LOCAL) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Cannot bind SC", __func__);
        sys_finish<Status::BAD_CAP> (self);
    }

    if (!r.qpd().prio() || !r.qpd().quantum()) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Invalid QPD", __func__);
        sys_finish<Status::BAD_PAR> (self);
    }

    auto sc = new Sc (nullptr, r.sel(), ec, ec->cpu, r.qpd().prio(), r.qpd().quantum());
    if (obj->insert (r.sel(), Capability { sc, static_cast<unsigned>(Capability::Perm_sc::DEFINED) }) != Status::SUCCESS) {
        trace (TRACE_ERROR, "%s: Non-NULL CAP (%#lx)", __func__, r.sel());
        sc->destroy();
        sys_finish<Status::BAD_CAP> (self);
    }

    sc->remote_enqueue();

    sys_finish<Status::SUCCESS> (self);
}

void Ec::sys_create_pt (Ec *const self)
{
    Sys_create_pt r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s PT:%#lx EC:%#lx EIP:%#lx", static_cast<void *>(self), __func__, r.sel(), r.ec(), r.eip());

    if (r.eip() >= Space_hst::user_boundary()) [[unlikely]]
        self->sys_finish_status (Status::BAD_PAR);

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };
    auto const cec { obj->lookup (r.ec()) };

    if (!cpd.validate (Capability::Perm_pd::PT)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Non-PD CAP (%#lx)", __func__, r.pd());
        sys_finish<Status::BAD_CAP> (self);
    }

    if (!cec.validate (Capability::Perm_ec::BIND_PT)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Non-EC CAP (%#lx)", __func__, r.ec());
        sys_finish<Status::BAD_CAP> (self);
    }

    auto const ec { static_cast<Ec *>(cec.obj()) };

    if (ec->subtype != Kobject::Subtype::EC_LOCAL) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Cannot bind PT", __func__);
        sys_finish<Status::BAD_CAP> (self);
    }

    auto pt = new Pt (nullptr, r.sel(), ec, r.mtd(), r.eip());
    if (obj->insert (r.sel(), Capability { pt, static_cast<unsigned>(Capability::Perm_pt::DEFINED) }) != Status::SUCCESS) {
        trace (TRACE_ERROR, "%s: Non-NULL CAP (%#lx)", __func__, r.sel());
        pt->destroy();
        sys_finish<Status::BAD_CAP> (self);
    }

    sys_finish<Status::SUCCESS> (self);
}

void Ec::sys_create_sm (Ec *const self)
{
    Sys_create_sm r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SM:%#lx CNT:%lu", static_cast<void *>(self), __func__, r.sel(), r.cnt());

    auto const obj { self->regs.get_obj() };
    auto const cpd { obj->lookup (r.pd()) };

    if (!cpd.validate (Capability::Perm_pd::SM)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Bad PD CAP (%#lx)", __func__, r.pd());
        sys_finish<Status::BAD_CAP> (self);
    }

    auto sm = new Sm (nullptr, r.sel(), r.cnt());
    if (obj->insert (r.sel(), Capability { sm, static_cast<unsigned>(Capability::Perm_sm::DEFINED) }) != Status::SUCCESS) {
        trace (TRACE_ERROR, "%s: Non-NULL CAP (%#lx)", __func__, r.sel());
        sm->destroy();
        sys_finish<Status::BAD_CAP> (self);
    }

    sys_finish<Status::SUCCESS> (self);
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

    if (!csc.validate (Capability::Perm_sc::CTRL)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Bad SC CAP (%#lx)", __func__, r.sc());
        sys_finish<Status::BAD_CAP> (self);
    }

    auto const sc { static_cast<Sc *>(csc.obj()) };

    r.set_time (sc->time);

    sys_finish<Status::SUCCESS> (self);
}

void Ec::sys_ctrl_pt (Ec *const self)
{
    Sys_ctrl_pt r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s PT:%#lx ID:%#lx", static_cast<void *>(self), __func__, r.pt(), r.id());

    auto const obj { self->regs.get_obj() };
    auto const cpt { obj->lookup (r.pt()) };

    if (!cpt.validate (Capability::Perm_pt::CTRL)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Bad PT CAP (%#lx)", __func__, r.pt());
        sys_finish<Status::BAD_CAP> (self);
    }

    auto const pt { static_cast<Pt *>(cpt.obj()) };

    pt->set_id (r.id());

    sys_finish<Status::SUCCESS> (self);
}

void Ec::sys_ctrl_sm (Ec *const self)
{
    Sys_ctrl_sm r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s SM:%#lx OP:%u", static_cast<void *>(self), __func__, r.sm(), r.op());

    auto const obj { self->regs.get_obj() };
    auto const csm { obj->lookup (r.sm()) };

    if (!csm.validate (r.op() ? Capability::Perm_sm::CTRL_DN : Capability::Perm_sm::CTRL_UP)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Bad SM CAP (%#lx)", __func__, r.sm());
        sys_finish<Status::BAD_CAP> (self);
    }

    auto const sm { static_cast<Sm *>(csm.obj()) };

    switch (r.op()) {

        case 0:
            sm->up();
            break;

        case 1:
#if 0       // FIXME
            if (sm->space == static_cast<Space_obj *>(&Pd::kern))
                Gsi::unmask (static_cast<unsigned>(sm->node_base - NUM_CPU));
#endif
            sm->dn (self, r.zc(), r.time());
            break;
    }

    sys_finish<Status::SUCCESS> (self);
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

    trace (TRACE_SYSCALL, "EC:%p %s SMMU:%#lx DMA:%#lx->%#lx DAD:%#lx", static_cast<void *>(self), __func__, r.smmu(), r.dma_old(), r.dma_new(), r.dad());

    // SMMU must be valid
    auto const smmu { Smmu::lookup_phys (r.smmu()) };
    if (!smmu) [[unlikely]]
        self->sys_finish_status (Status::BAD_DEV);

    auto const obj { self->regs.get_obj() };
    if (obj != Pd::root->get_obj()) [[unlikely]]
        self->sys_finish_status (Status::BAD_HYP);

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

    self->sys_finish_status (smmu->assign_dev (r.dad(), sdo, sdn, r.sbw()));
}

void Ec::sys_assign_int (Ec *const self)
{
    Sys_assign_int r { self->sys_regs() };

    trace (TRACE_SYSCALL, "EC:%p %s OP:%u SM:%#lx IDX:%#x CPU:%u VEC:%#x CFG:%#x", static_cast<void *>(self), __func__, r.op(), r.sm(), r.idx(), r.cpu(), r.vec(), r.cfg());

    auto const obj { self->regs.get_obj() };

    if (obj != Pd::root->get_obj()) [[unlikely]]
        self->sys_finish_status (Status::BAD_HYP);

    if (r.cpu() >= Cpu::count) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Invalid CPU (%#x)", __func__, r.cpu());
        sys_finish<Status::BAD_CPU> (self);
    }

    auto const csm { obj->lookup (r.sm()) };

    if (!csm.validate (Capability::Perm_sm::CTRL_UP)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Bad SM CAP (%#lx)", __func__, r.sm());
        sys_finish<Status::BAD_CAP> (self);
    }

#if 0       // FIXME
    auto sm = static_cast<Sm *>(csm.obj());

    if (sm->space != static_cast<Space_obj *>(&Pd::kern)) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Non-GSI SM (%#lx)", __func__, r.sm());
        sys_finish<Status::BAD_CAP> (self);
    }

    uint64 phys; unsigned o, rid = 0, gsi = static_cast<unsigned>(sm->node_base - NUM_CPU);
    if (!Gsi::gsi_table[gsi].ioapic && (!Pd::current->Space_mem::lookup (r.dev(), phys, o) || ((rid = Pci::phys_to_rid (phys)) == ~0U))) [[unlikely]] {
        trace (TRACE_ERROR, "%s: Non-DEV CAP (%#lx)", __func__, r.dev());
        sys_finish<Status::BAD_DEV> (self);
    }

    r.set_msi (Gsi::set (gsi, r.cpu(), rid));
#endif

    sys_finish<Status::SUCCESS> (self);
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
