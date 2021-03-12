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

#pragma once

#include "bitmap_msr_amd.hpp"
#include "bitmap_msr_itl.hpp"
#include "kmem.hpp"
#include "msr.hpp"
#include "paging.hpp"
#include "space.hpp"
#include "virt.hpp"

class Space_msr final : public Space
{
    private:
        static constexpr Msr::Reg64 rw[]
        {
            Msr::Reg64::IA32_SYSENTER_CS,
            Msr::Reg64::IA32_SYSENTER_ESP,
            Msr::Reg64::IA32_SYSENTER_EIP,
            Msr::Reg64::IA32_PAT,
            Msr::Reg64::IA32_EFER,
            Msr::Reg64::IA32_FS_BASE,
            Msr::Reg64::IA32_GS_BASE,
            Msr::Reg64::IA32_KERNEL_GS_BASE,
        };

        static constexpr Msr::Reg64 wo[]
        {
            Msr::Reg64::IA32_PRED_CMD,
            Msr::Reg64::IA32_FLUSH_CMD,
        };

        static constexpr Msr::Reg64 ro[]
        {
            Msr::Reg64::IA32_TSC,
            Msr::Reg64::IA32_PLATFORM_ID,
            Msr::Reg64::IA32_BIOS_SIGN_ID,
            Msr::Reg64::IA32_SGXLEPUBKEYHASH0,
            Msr::Reg64::IA32_SGXLEPUBKEYHASH1,
            Msr::Reg64::IA32_SGXLEPUBKEYHASH2,
            Msr::Reg64::IA32_SGXLEPUBKEYHASH3,
            Msr::Reg64::IA32_CORE_CAPABILITIES,
            Msr::Reg64::IA32_MPERF,
            Msr::Reg64::IA32_APERF,
            Msr::Reg64::IA32_MTRR_CAP,
            Msr::Reg64::IA32_ARCH_CAPABILITIES,
            Msr::Reg64::IA32_MCU_OPT_CTRL,
            Msr::Reg64::IA32_OVERCLOCKING_STATUS,
            Msr::Reg64::IA32_PERF_STATUS,
            Msr::Reg64::IA32_THERM_STATUS,
            Msr::Reg64::IA32_PACKAGE_THERM_STATUS,
            Msr::Reg64::IA32_SGX_SVN_STATUS,
            Msr::Reg64::IA32_XSS,
            Msr::Reg64::IA32_STAR,
            Msr::Reg64::IA32_LSTAR,
            Msr::Reg64::IA32_FMASK,
            Msr::Reg64::IA32_TSC_AUX,
        };

        Bitmap_msr_amd *const bmp_amd;
        Bitmap_msr_itl *const bmp_itl;

        static Space_msr nova;

        Space_msr();

        Space_msr (Refptr<Pd> &ref_pd, Bitmap_msr_amd *a, Bitmap_msr_itl *i) : Space { Kobject::Subtype::MSR, ref_pd }, bmp_amd { a }, bmp_itl { i } {}

        ~Space_msr() { delete bmp_amd; delete bmp_itl; }

        static bool valid (size_t s)
        {
            switch (Virt::type) {
                case Virt::Type::AMD: return Bitmap_msr_amd::valid (s);
                case Virt::Type::ITL: return Bitmap_msr_itl::valid (s);
                default:              return false;
            }
        }

        void collect() override final
        {
            trace (TRACE_DESTROY, "KOBJ: MSR %p collected", static_cast<void *>(this));
        }

    public:
        static uint8_t sbw()
        {
            switch (Virt::type) {
                case Virt::Type::AMD: return bit_scan_msb (Bitmap_msr_amd::bits);
                case Virt::Type::ITL: return bit_scan_msb (Bitmap_msr_itl::bits);
                default: return 0;
            }
        }

        static uint8_t mco() { return sbw(); }

        [[nodiscard]] Status delegate (Space_msr const *, size_t, size_t, unsigned, unsigned);

        [[nodiscard]] auto get_phys_amd() const { return Kmem::ptr_to_phys (bmp_amd); }
        [[nodiscard]] auto get_phys_itl() const { return Kmem::ptr_to_phys (bmp_itl); }

        [[nodiscard]] static Space_msr *create (Status &, Pd *);

        void destroy() override final;

        static void access_ctrl (Msr::Reg64 r, Paging::Permissions p)
        {
            auto const s { std::to_underlying (r) };

            assert (valid (s));

            switch (Virt::type) {
                case Virt::Type::AMD:
                    nova.bmp_amd->cfg_w (s, 0, !(p & Paging::W));
                    nova.bmp_amd->cfg_r (s, 0, !(p & Paging::R));
                    break;
                case Virt::Type::ITL:
                    nova.bmp_itl->cfg_w (s, 0, !(p & Paging::W));
                    nova.bmp_itl->cfg_r (s, 0, !(p & Paging::R));
                    break;
                default:
                    break;
            }
        }
};
