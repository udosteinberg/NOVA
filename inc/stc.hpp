/*
 * System Time Counter (STC)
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

#include "util.hpp"

class Stc
{
    public:
        static constexpr uint32_t ms_per_s { 1000 };        // ms per second
        static constexpr uint32_t us_per_s { 1000 * 1000 }; // us per second

        /*
         * STC frequency in Hz
         *
         * - Must be uint64_t to express frequencies > 4.2 GHz
         * - Default of 10 GHz stretches timeouts until bootstrap code provides the definitive value
         */
        static inline constinit uint64_t freq { 10'000'000'000 };

        /*
         * Check if frequency is valid
         *
         * @param f     Frequency to check
         * - Must be >= 1 KHz to convert 1 ms to non-zero ticks
         * - Must be < 2^32 KHz so that the conversion of a 32-bit ms value does not overflow
         */
        [[nodiscard]] static constexpr bool valid (uint64_t f)
        {
            return f >= ms_per_s && f < uint64_t { ms_per_s } << 32;
        }

        /*
         * Convert relative wall clock time to relative system time
         *
         * @param ms    Relative wall clock time in ms
         * @return      Relative system time in STC ticks
         */
        [[nodiscard]] static auto ms_to_ticks (uint32_t ms)
        {
            return div_mul (freq, ms_per_s, ms);
        }

        /*
         * Convert relative system time to relative wall clock time
         *
         * @param ticks Relative system time in STC ticks
         * @return      Relative wall clock time in milliseconds
         */
        [[nodiscard]] static auto ticks_to_ms (uint64_t ticks)
        {
            return div_mul (ticks, freq, ms_per_s);
        }

        /*
         * Convert relative system time to relative wall clock time
         *
         * @param ticks Relative system time in STC ticks
         * @return      Relative wall clock time in microseconds
         */
        [[nodiscard]] static auto ticks_to_us (uint64_t ticks)
        {
            return div_mul (ticks, freq, us_per_s);
        }
};
