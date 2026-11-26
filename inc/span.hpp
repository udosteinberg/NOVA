/*
 * Span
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

#include "types.hpp"

template<typename T> class Span final
{
    private:
        T *    const ptr;
        size_t const cnt;

    public:
        __attribute__((always_inline)) constexpr T *    begin() const { return ptr; }
        __attribute__((always_inline)) constexpr T *    end()   const { return ptr + cnt; }
        __attribute__((always_inline)) constexpr size_t size()  const { return cnt; }

        __attribute__((always_inline)) constexpr T &operator[] (size_t c) const { return ptr[c]; }

        __attribute__((always_inline)) constexpr Span (T *p, size_t c) : ptr { p }, cnt { c } {}

        template<size_t C> __attribute__((always_inline)) constexpr Span (T (&p)[C]) : ptr { p }, cnt { C } {}
};
