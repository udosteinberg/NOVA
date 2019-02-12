/*
 * Bit Functions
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

#include "assert.hpp"
#include "macros.hpp"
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

/*
 * Determine the bit number of the least significant 1-bit
 */
static constexpr int bit_scan_lsb (unsigned long v)
{
    return !v ? -1 : __builtin_ctzl (v);
}

/*
 * Determine the bit number of the most significant 1-bit
 */
static constexpr int bit_scan_msb (unsigned long v)
{
    return !v ? -1 : type_msbn<decltype (v)>() - __builtin_clzl (v);
}

/*
 * Determine the largest order under size and alignment constraints
 *
 * @param size  Must be non-zero and >= 2^o
 * @param addr  Must be a multiple of 2^o
 * @return      The largest o that satisfies the above constraints
 */
template<typename... T> static constexpr unsigned aligned_order (size_t size, T... addr)
{
    return min (bit_scan_msb (size), bit_scan_lsb (BITN (type_msbn<uintptr_t>()) | (addr | ...)));
}

/*
 * Compute the base-2 logarithm of a value, rounded up
 *
 * @param v     Value (must be > 0)
 * @return      Smallest o such that 2^o >= v
 */
static constexpr auto ceil_log2 (unsigned long v)
{
    assert (v);
    return static_cast<unsigned>(bit_scan_msb (v - 1) + 1);
}

/*
 * Round value up to a power of 2
 *
 * @param v     Value (must be non-zero and no larger than the largest power of 2 representable in T)
 * @return      Smallest power of 2 that is >= v
 */
template<std::unsigned_integral T> static constexpr auto ceil2 (T v)
{
    return static_cast<T>(T { 1 } << ceil_log2 (v));
}

/*
 * Determine if value is a power of 2
 */
template<std::unsigned_integral T> static constexpr bool is_pow2 (T v)
{
    return v && !(v & (v - 1));
}

/*
 * Align value down
 *
 * @param a     Alignment (must be a power of 2)
 * @param v     Value
 * @return      Aligned value
 */
static constexpr auto aligned_dn (uintptr_t a, uintptr_t v)
{
    assert (is_pow2 (a));
    v &= ~(a - 1);
    return v;
}

/*
 * Align value up
 *
 * @param a     Alignment (must be a power of 2)
 * @param v     Value
 * @return      Aligned value
 */
static constexpr auto aligned_up (uintptr_t a, uintptr_t v)
{
    assert (is_pow2 (a));
    v += (a - 1);
    return aligned_dn (a, v);
}

// Sanity Checks
static_assert (type_msbn<uint16_t>() == 15);
static_assert (type_msbn<uint32_t>() == 31);
static_assert (type_msbn<uint64_t>() == 63);
static_assert (bit_scan_lsb (0) == -1);
static_assert (bit_scan_msb (0) == -1);
static_assert (bit_scan_lsb (BIT64_RANGE (55, 5)) == 5);
static_assert (bit_scan_msb (BIT64_RANGE (55, 5)) == 55);
static_assert (ceil_log2 (1) == 0 && ceil_log2 (2) == 1 && ceil_log2 (3) == 2 && ceil_log2 (4096) == 12 && ceil_log2 (4097) == 13);
