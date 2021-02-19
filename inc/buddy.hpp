/*
 * Buddy Allocator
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

#include "bits.hpp"
#include "memory.hpp"
#include "queue.hpp"
#include "spinlock.hpp"

class Buddy final
{
    public:
        using order_t = uint8_t;

        // Maximum allocation order depends on ALIGNMENT_NOVA
        static constexpr order_t max_order { ALIGNMENT_NOVA - PAGE_BITS };

        // Smallest allocation order that covers size s
        [[nodiscard]] __attribute__((always_inline)) static constexpr auto size_to_ord (size_t s)
        {
            return static_cast<order_t>(max (ceil_log2 (s), PAGE_BITS) - PAGE_BITS);
        }

        // Allocation fill pattern
        enum class Fill { NONE, BITS0, BITS1 };

        [[nodiscard]] static void *alloc (order_t, Fill = Fill::NONE);

        static void free (void *);

        static void init();

    private:
        class Block final : public Queue<Block>::Element
        {
            public:
                enum class Tag : uint8_t { USED, FREE };

                order_t ord { 0 };
                Tag     tag { Tag::USED };
        };

        class Qfree final
        {
            private:
                Queue<Block> queue[max_order + 1];      // 0 ... max_order

            public:
                __attribute__((nonnull)) void enqueue (Block *b) { queue[b->ord].enqueue_head (b); }
                __attribute__((nonnull)) void dequeue (Block *b) { queue[b->ord].dequeue (b); }

                [[nodiscard]] auto dequeue (order_t o) { return queue[o].dequeue_head(); }
        };

        static inline constinit Spinlock    lock;       // Allocator Spinlock
        static inline constinit size_t      min_idx;    // Minimum Block Index
        static inline constinit size_t      max_idx;    // Maximum Block Index
        static inline constinit Block *     blk_base;   // Block Array (base at min_idx)
        static inline constinit Qfree       blk_free;   // Block Free Queue

        [[nodiscard]] static bool valid (size_t x) { return x >= min_idx && x < max_idx; }

        [[nodiscard]] static auto index_to_block (size_t x) { return blk_base + (x - min_idx); }
        [[nodiscard]] __attribute__((nonnull)) static auto block_to_index (Block *x) { return static_cast<size_t>(x - blk_base) + min_idx; }

        [[nodiscard]] static constexpr auto index_to_page (size_t x)   { return static_cast<uintptr_t>(LINK_ADDR + x * PAGE_SIZE (0)); }
        [[nodiscard]] static constexpr auto page_to_index (uintptr_t x) { return static_cast<size_t>((x - LINK_ADDR) / PAGE_SIZE (0)); }

        /*
         * Validate to-be-freed pointer
         *
         * @param ptr       Pointer to naturally aligned virtual memory region
         * @return          Metadata block
         */
        __attribute__((nonnull)) static auto get_block (void *ptr)
        {
            auto const idx { page_to_index (reinterpret_cast<uintptr_t>(ptr)) };

            // Ensure memory region is within allocator range
            assert (valid (idx));

            auto const block { index_to_block (idx) };

            // Ensure block is currently allocated
            assert (block->tag == Block::Tag::USED);

            // Ensure pointer is aligned to the block size
            assert (((BITN (PAGE_BITS + block->ord) - 1) & reinterpret_cast<uintptr_t>(ptr)) == 0);

            return block;
        }

        __attribute__((nonnull)) static void coalesce (Block *);

    public:
        class Qpage final
        {
            private:
                Queue<Block> queue;

            public:
                explicit operator bool() const { return !queue.empty(); }

                Qpage &operator= (Qpage &&l)
                {
                    assert (!*this);

                    append (std::move (l));

                    return *this;
                }

                void append (Qpage &&l) { queue.splice_tail (l.queue); }

                __attribute__((nonnull)) void append (void *ptr) { queue.enqueue_tail (get_block (ptr)); }

                void drain()
                {
                    while (auto const b { queue.dequeue_head() })
                        coalesce (b);
                }
        };
};
