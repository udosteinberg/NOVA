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

#include "lock_guard.hpp"
#include "slab.hpp"

/*
 * Slab Linkage Example (P:partial precede F:full)
 *
 * nullptr <- P <-> P <-> P <-> P <-> F <-> F -> nullptr
 *            ^                 ^
 *          head              curr
 *
 *  head && !curr => slab cache contains only F-Slabs => no buffer available
 *  head &&  curr => slab cache contains some P-Slabs => buffer in curr available
 * !head && !curr => slab cache contains no slabs => initial state
 * !head &&  curr => illegal
 */

/*
 * Allocate an element in this slab cache
 *
 * @return  Pointer to the element (success) or nullptr (failure)
 */
void *Slab_cache::alloc()
{
    if (!bps) [[unlikely]]
        return Buddy::alloc (static_cast<Buddy::order_t>(bso));

    Lock_guard <Spinlock> guard { lock };

    // Cache contains no slabs or only full slabs
    if (!curr) [[unlikely]] {

        // Allocate a new slab
        auto const slab { new Slab (this) };

        // Allocation failed
        if (!slab) [[unlikely]]
            return nullptr;

        // Link slab as head and curr (with no predecessor)
        slab->meta.next = head;

        if (head)
            head->meta.prev = slab;

        head = curr = slab;
    }

    // The current slab must be either empty or partial
    assert (!curr->meta.full());

    // If we have a successor slab, it must be full
    assert (!curr->meta.next || curr->meta.next->meta.full());

    // Allocate element in current slab
    auto const p { curr->meta.alloc() };

    // If the current slab is now full, make its predecessor current
    if (curr->meta.full()) [[unlikely]]
        curr = curr->meta.prev;

    return p;
}

/*
 * Free an element in this slab cache
 *
 * @param p Pointer to the element (or nullptr)
 */
void Slab_cache::free (void *p)
{
    if (!p) [[unlikely]]
        return;

    if (!bps) [[unlikely]]
        return Buddy::free (p);

    Lock_guard <Spinlock> guard { lock };

    // Compute slab for this element
    auto const slab { Slab::from_buffer (p) };

    // Ensure we use the correct cache
    assert (slab->meta.cache == this);

    // Free element in slab
    auto const was_full { slab->meta.free (p) };

    // Slab Transition Full/Partial => Empty
    if (slab->meta.empty()) [[unlikely]] {

        // If the slab was curr, new curr is the slab's predecessor
        if (slab == curr)
            curr = slab->meta.prev;

        // If the slab was head, new head is the slab's successor
        if (slab == head)
            head = slab->meta.next;

        // Unlink slab
        slab->unlink();

        // Deallocate slab
        delete slab;

    // Slab Transition Full => Partial
    } else if (was_full) [[unlikely]] {

        // Slab is now partial and there are full slabs in front of it => requeue
        if (slab->meta.prev && slab->meta.prev->meta.full()) {

            // Unlink slab
            slab->unlink();

            if (curr) {         // Link as successor of curr
                slab->meta.prev = curr;
                slab->meta.next = curr->meta.next;
                curr->meta.next = curr->meta.next->meta.prev = slab;
            } else {            // Link as head
                slab->meta.prev = nullptr;
                slab->meta.next = head;
                head = head->meta.prev = slab;
            }
        }

        curr = slab;
    }
}
