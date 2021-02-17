/*
 * Atomic Variables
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

#include "std.hpp"

/*
 * Constraints for Memory Orders [atomics.types.operations]
 */
constexpr bool acquires (int o) { return o == __ATOMIC_SEQ_CST || o == __ATOMIC_ACQ_REL || o == __ATOMIC_ACQUIRE || o == __ATOMIC_CONSUME; }
constexpr bool releases (int o) { return o == __ATOMIC_SEQ_CST || o == __ATOMIC_ACQ_REL || o == __ATOMIC_RELEASE; }

template<int L, int S, int M> concept Valid_MO =
   (!acquires (L) || acquires (M))                                              &&  // Acquire LD implies Acquire RMW
   (!releases (S) || releases (M))                                              &&  // Release ST implies Release RMW
   (L != __ATOMIC_SEQ_CST && S != __ATOMIC_SEQ_CST || M == __ATOMIC_SEQ_CST)    &&  // SEQ_CST LD/ST implies SEQ_CST RMW
    L != __ATOMIC_ACQ_REL && L != __ATOMIC_RELEASE                              &&  // Forbidden LD memory orders
    S != __ATOMIC_ACQ_REL && S != __ATOMIC_ACQUIRE && S != __ATOMIC_CONSUME;        // Forbidden ST memory orders

/*
 * Atomic Type T
 */
template<typename T, int L = __ATOMIC_ACQUIRE, int S = __ATOMIC_RELEASE, int M = __ATOMIC_ACQ_REL> class Atomic;

/*
 * Atomic Integral/Pointer Type T
 */
template<typename T, int L, int S, int M> requires (Valid_MO<L, S, M> && (std::integral<T> || std::pointer<T>)) class Atomic<T, L, S, M> final
{
    private:
        T val;

        // Increment Step: sizeof (pointee) for pointer T, 1 for integral T
        static consteval auto step() { if constexpr (std::pointer<T>) return sizeof (std::remove_pointer_t<T>); else return 1; }

        // Offset Type: ptrdiff_t (element count) for pointer T, T for integral T
        using offset_t = std::conditional_t<std::pointer<T>, ptrdiff_t, T>;

    public:
        constexpr Atomic() = default;

        explicit constexpr Atomic (T v) : val { v } {}

        // Integral + Pointer Type (Load, Store)
        [[nodiscard]] __attribute__((always_inline)) auto load  (     int m = L) const { return __atomic_load_n  (&val,    m); }
                      __attribute__((always_inline)) void store (T v, int m = S)       {        __atomic_store_n (&val, v, m); }

        // Integral + Pointer Type (Swap)
        [[nodiscard]] __attribute__((always_inline)) auto compare_exchange_n (T &o, T  n) { return __atomic_compare_exchange_n (&val, &o,  n, false, M, L); }
        [[nodiscard]] __attribute__((always_inline)) auto compare_exchange   (T &o, T &n) { return __atomic_compare_exchange   (&val, &o, &n, false, M, L); }
        [[nodiscard]] __attribute__((always_inline)) auto exchange_n         (      T  n) { return __atomic_exchange_n         (&val,  n,            M); }
                      __attribute__((always_inline)) void exchange           (T &o, T &n) {        __atomic_exchange           (&val, &n, &o,        M); }

        // Integral + Pointer Type (Arithmetic)
        __attribute__((always_inline)) T operator++()           { return __atomic_add_fetch (&val, step(),     M); }
        __attribute__((always_inline)) T operator--()           { return __atomic_sub_fetch (&val, step(),     M); }
        __attribute__((always_inline)) T operator++(int)        { return __atomic_fetch_add (&val, step(),     M); }
        __attribute__((always_inline)) T operator--(int)        { return __atomic_fetch_sub (&val, step(),     M); }
        __attribute__((always_inline)) T operator+=(offset_t v) { return __atomic_add_fetch (&val, step() * v, M); }
        __attribute__((always_inline)) T operator-=(offset_t v) { return __atomic_sub_fetch (&val, step() * v, M); }

        // Integral Type (Bit Manipulation)
        __attribute__((always_inline)) T operator^= (T v) requires (std::integral<T>) { return __atomic_xor_fetch (&val, v, M); }
        __attribute__((always_inline)) T operator|= (T v) requires (std::integral<T>) { return __atomic_or_fetch  (&val, v, M); }
        __attribute__((always_inline)) T operator&= (T v) requires (std::integral<T>) { return __atomic_and_fetch (&val, v, M); }

        [[nodiscard]] __attribute__((always_inline)) T fetch_add    (T v) requires (std::integral<T>) { return __atomic_fetch_add (&val, v, M); }
        [[nodiscard]] __attribute__((always_inline)) T fetch_sub    (T v) requires (std::integral<T>) { return __atomic_fetch_sub (&val, v, M); }
        [[nodiscard]] __attribute__((always_inline)) T fetch_xor    (T v) requires (std::integral<T>) { return __atomic_fetch_xor (&val, v, M); }
        [[nodiscard]] __attribute__((always_inline)) T fetch_or     (T v) requires (std::integral<T>) { return __atomic_fetch_or  (&val, v, M); }
        [[nodiscard]] __attribute__((always_inline)) T fetch_and    (T v) requires (std::integral<T>) { return __atomic_fetch_and (&val, v, M); }
        [[nodiscard]] __attribute__((always_inline)) T test_and_set (T v) requires (std::integral<T>) { return fetch_or   (v) & v; }
        [[nodiscard]] __attribute__((always_inline)) T test_and_clr (T v) requires (std::integral<T>) { return fetch_and (~v) & v; }

        // Pointer Type (Member Access, Dereference)
        [[nodiscard]] __attribute__((always_inline)) auto  operator->() const requires (std::pointer<T>) { return  load(); }
        [[nodiscard]] __attribute__((always_inline)) auto& operator*()  const requires (std::pointer<T>) { return *load(); }

        [[nodiscard]] __attribute__((always_inline)) operator T() const { return load(); }
                      __attribute__((always_inline)) T operator= (T v)  { store (v); return v; }

        // No copy/move for atomic objects
        Atomic            (Atomic const &) = delete;
        Atomic& operator= (Atomic const &) = delete;
};

/*
 * Atomic Trait-Bearing Type T that exposes an atomic member via T::atomic_member()
 */
template<typename T, int L, int S, int M> requires (Valid_MO<L, S, M> && requires (T t) { requires std::pointer<decltype (t.atomic_member())>; }) class Atomic<T, L, S, M> final
{
    private:
        mutable T val;

    public:
        constexpr Atomic() = default;

        explicit constexpr Atomic (T v) : val { v } {}

        // Trait-Bearing Type (Load, Store)
        [[nodiscard]] __attribute__((always_inline)) auto load  (     int m = L) const { return __atomic_load_n (val.atomic_member(), m); }
                      __attribute__((always_inline)) void store (T v, int m = S)       {        __atomic_store  (val.atomic_member(), v.atomic_member(), m); }

        // Trait-Bearing Type (Swap)
        [[nodiscard]] __attribute__((always_inline)) auto compare_exchange (T &o, T &n) { return __atomic_compare_exchange (val.atomic_member(), o.atomic_member(), n.atomic_member(), false, M, L); }
                      __attribute__((always_inline)) void exchange         (T &o, T &n) {        __atomic_exchange         (val.atomic_member(), n.atomic_member(), o.atomic_member(), M); }

        // No copy/move for atomic objects
        Atomic            (Atomic const &) = delete;
        Atomic& operator= (Atomic const &) = delete;
};
