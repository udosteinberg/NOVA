/*
 * Slab Allocator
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

#include "buddy.hpp"

class Slab_cache final
{
    private:
        static constexpr auto slab_size { PAGE_SIZE (0) };

        uint16_t const bps;                                 // Buffers per Slab
        uint16_t const bso;                                 // Buffer Size or Order

        struct alignas (slab_size) Slab
        {
            struct Buffer
            {
                Buffer *const next;                         // Intra-Slab Buffer Linkage

                explicit constexpr Buffer (Buffer *n) : next { n } {}
            };

            static_assert (alignof (Buffer) == sizeof (uintptr_t) && sizeof (Buffer) == sizeof (uintptr_t));

            struct Metadata
            {
                Slab_cache * const  cache;                  // Slab_cache for this Slab
                Slab *              prev    { nullptr };    // Prev Slab in Slab_cache
                Slab *              next    { nullptr };    // Next Slab in Slab_cache
                Buffer *            head    { nullptr };    // Head of Buffer List
                unsigned            acnt    { 0 };          // Available Buffer Count

                constexpr bool full() const   { return acnt == 0; }
                constexpr bool empty() const  { return acnt == cache->bps; }

                /*
                 * Buffer Allocator
                 *
                 * @return      Buffer pointer
                 */
                [[nodiscard]] __attribute__((returns_nonnull)) constexpr void *alloc()
                {
                    // Unlink buffer
                    auto const ptr { head };
                    head = head->next;

                    // Update available buffer count
                    acnt--;

                    // The buffer link will now be used as storage
                    return ptr;
                }

                /*
                 * Buffer Deallocator
                 *
                 * @param ptr   Buffer pointer
                 * @return      true if slab was previously full, false otherwise
                 */
                __attribute__((nonnull)) bool free (void *ptr)
                {
                    // The storage will now be used as a buffer link
                    head = new (ptr) Buffer { head };

                    // Update available buffer count
                    return acnt++ == 0;
                }

                /*
                 * Slab Metadata Constructor
                 *
                 * @param c     Slab cache to which this slab belongs
                 */
                __attribute__((nonnull)) explicit constexpr Metadata (Slab_cache *c) : cache { c } {}
            };

            Metadata        meta;
            unsigned char   data[slab_size - sizeof (meta)];

            /*
             * Slab Constructor
             *
             * @param c     Slab_cache to which this Slab belongs
             */
            __attribute__((nonnull)) explicit Slab (Slab_cache *c) : meta { c }
            {
                auto p { data + sizeof (data) };

                // Free all buffers in this slab
                for (auto i { c->bps }; i--; )
                    meta.free (p -= c->bso);
            }

            /*
             * Unlink Slab from neighbors
             */
            void unlink()
            {
                if (meta.prev)
                    meta.prev->meta.next = meta.next;

                if (meta.next)
                    meta.next->meta.prev = meta.prev;
            }

            /*
             * Convert Buffer pointer to Slab
             *
             * @param ptr   Buffer pointer
             * @return      Slab to which the specified buffer belongs
             */
            [[nodiscard]] __attribute__((nonnull, returns_nonnull)) static Slab *from_buffer (void *ptr)
            {
                // Masking off the page offset rounds the buffer pointer down to the Slab it belongs to
                return std::launder (reinterpret_cast<Slab *>(reinterpret_cast<uintptr_t>(ptr) & ~OFFS_MASK (0)));
            }

            /*
             * Slab Allocator
             *
             * @return      Pointer to the Slab (success) or nullptr (failure)
             */
            [[nodiscard]] static void *operator new (size_t s) noexcept { return Buddy::alloc (Buddy::size_to_ord (s)); }

            /*
             * Slab Deallocator
             *
             * @param ptr   Pointer to the Slab
             */
            __attribute__((nonnull)) static void operator delete (void *ptr) { Buddy::free (ptr); }
        };

        static_assert (alignof (Slab) == slab_size && sizeof (Slab) == slab_size);

        Slab *      curr { nullptr };   // Current (Partial) Slab
        Slab *      head { nullptr };   // Head of Slab List
        Spinlock    lock;               // Allocator Spinlock

        /*
         * Target Constructor
         *
         * @param s     Aligned buffer size
         */
        explicit constexpr Slab_cache (size_t s) : bps { static_cast<uint16_t>(sizeof (Slab::data) / s) }, bso { static_cast<uint16_t>(bps ? s : Buddy::size_to_ord (s)) } {}

    public:
        /*
         * Delegating Constructor
         *
         * @param s     Required buffer size
         * @param a     Required buffer alignment (must be a power of 2)
         */
        explicit Slab_cache (size_t s, size_t a) : Slab_cache { aligned_up (max (alignof (Slab::Buffer), a), max (sizeof (Slab::Buffer), s)) } {}

        [[nodiscard]] void *alloc();

        void free (void *);
};
