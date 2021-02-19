/*
 * Cache Maintenance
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

#pragma once

#include "bits.hpp"

class Cache final
{
    private:
        static inline constinit unsigned d_line_size { 64 };
        static inline constinit unsigned i_line_size { 64 };

    public:
        /*
         * Reduce system-wide cacheline size
         *
         * @param d     CPU D-Cache line size (must be a power of 2)
         * @param i     CPU I-Cache line size (must be a power of 2)
         */
        static void reduce (unsigned d, unsigned i)
        {
            assert (is_pow2 (d) && is_pow2 (i));

            d_line_size = min (d_line_size, d);
            i_line_size = min (i_line_size, i);
        }

        static void data_clean()
        {
            // FIXME: Unimplemented
        }

        __attribute__((nonnull)) static void data_clean (void const *ptr)
        {
            asm volatile ("dc cvac, %0; dsb sy" : : "r" (ptr) : "memory");
        }

        /*
         * @pre size > 0
         */
        __attribute__((nonnull)) static void data_clean (void const *ptr, size_t size)
        {
            // Must be uintptr_t to retain all bits during negation
            uintptr_t const l { d_line_size };

            // Handle region that splits across cache lines
            auto       s { reinterpret_cast<uintptr_t>(ptr) & ~(l - 1) };
            auto const e { reinterpret_cast<uintptr_t>(ptr) + size };

            asm volatile ("1:   dc    cvac, %0      ;"
                          "     add     %0, %0, %1  ;"
                          "     cmp     %0, %2      ;"
                          "     blo     1b          ;"
                          "     dsb     sy          ;"
                          : "+&r" (s) : "r" (l), "r" (e) : "memory");
        }

        __attribute__((nonnull)) static void data_inval (void const *ptr)
        {
            asm volatile ("dc ivac, %0; dsb sy" : : "r" (ptr) : "memory");
        }

        /*
         * @pre size > 0 and ptr + size does not wrap
         */
        __attribute__((nonnull)) static void data_inval (void const *ptr, size_t size)
        {
            // Must be uintptr_t to retain all bits during negation
            uintptr_t const l { d_line_size };

            // Handle region that splits across cache lines
            auto       s { reinterpret_cast<uintptr_t>(ptr) & ~(l - 1) };
            auto const e { reinterpret_cast<uintptr_t>(ptr) + size };

            asm volatile ("1:   dc    ivac, %0      ;"
                          "     add     %0, %0, %1  ;"
                          "     cmp     %0, %2      ;"
                          "     blo     1b          ;"
                          "     dsb     sy          ;"
                          : "+&r" (s) : "r" (l), "r" (e) : "memory");
        }

        /*
         * Invalidation Scope
         *
         * IC IALLU   + DSB NSH (this PE only)
         * IC IALLUIS + DSB ISH (every PE in Inner Shareable)
         */
        static void inst_inval()
        {
            asm volatile ("     ic      iallu       ;"  // Invalidate I$ to PoU
                          "     dsb     nsh         ;"  // Ensure cache invalidation completed
                          "     isb                 ;"  // Ensure fetched instructions use new cache state
                          : : : "memory");
        }
};
