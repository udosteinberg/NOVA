/*
 * Bit Scan Functions
 *
 * Copyright (C) 2009-2011 Udo Steinberg <udo@hypervisor.org>
 * Economic rights: Technische Universitaet Dresden (Germany)
 *
 * Copyright (C) 2012 Udo Steinberg, Intel Corporation.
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

#include "assert.hpp"
#include "macros.hpp"
#include "types.hpp"
#include "util.hpp"

/*
 * Determine the number of bits for type T
 */
template<typename T> static constexpr auto type_bits() { return sizeof (T) * __CHAR_BIT__; }

/*
 * Determine the most significant bit number for type T
 */
template<typename T> static constexpr auto type_msbn() { return type_bits<T>() - 1; }

template<typename T> static constexpr T shr (T x, unsigned n) { constexpr unsigned m { type_msbn<T>() }; assert (n <= m); return x >> n; }
template<typename T> static constexpr T rol (T x, unsigned n) { constexpr unsigned m { type_msbn<T>() }; assert (n <= m); return x << n | x >> (-n & m); }
template<typename T> static constexpr T ror (T x, unsigned n) { constexpr unsigned m { type_msbn<T>() }; assert (n <= m); return x >> n | x << (-n & m); }

ALWAYS_INLINE
inline long int bit_scan_reverse (mword val)
{
    if (EXPECT_FALSE (!val))
        return -1;

    asm volatile ("bsr %1, %0" : "=r" (val) : "rm" (val));

    return val;
}

ALWAYS_INLINE
inline long int bit_scan_forward (mword val)
{
    if (EXPECT_FALSE (!val))
        return -1;

    asm volatile ("bsf %1, %0" : "=r" (val) : "rm" (val));

    return val;
}

ALWAYS_INLINE
inline unsigned long max_order (mword base, size_t size)
{
    long int o = bit_scan_reverse (size);

    if (base)
        o = min (bit_scan_forward (base), o);

    return o;
}

ALWAYS_INLINE
inline uint64 div64 (uint64 n, uint32 d, uint32 *r)
{
    uint64 q;

#ifdef __i386__
    asm volatile ("divl %5;"
                  "xchg %1, %2;"
                  "divl %5;"
                  "xchg %1, %3;"
                  : "=A" (q),   // quotient
                    "=r" (*r)   // remainder
                  : "a"  (static_cast<uint32>(n >> 32)),
                    "d"  (0),
                    "1"  (static_cast<uint32>(n)),
                    "rm" (d));
#else
     q = n / d;
    *r = static_cast<uint32>(n % d);
#endif

    return q;
}

ALWAYS_INLINE
static inline mword align_dn (mword val, mword align)
{
    val &= ~(align - 1);                // Expect power-of-2
    return val;
}

ALWAYS_INLINE
static inline mword align_up (mword val, mword align)
{
    val += (align - 1);                 // Expect power-of-2
    return align_dn (val, align);
}

// Sanity Checks
static_assert (type_msbn<uint16_t>() == 15);
static_assert (type_msbn<uint32_t>() == 31);
static_assert (type_msbn<uint64_t>() == 63);
