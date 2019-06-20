/*
 * Circular Queue
 *
 * Copyright (C) 2009-2011 Udo Steinberg <udo@hypervisor.org>
 * Economic rights: Technische Universitaet Dresden (Germany)
 *
 * Copyright (C) 2012-2013 Udo Steinberg, Intel Corporation.
 * Copyright (C) 2014 Udo Steinberg, FireEye, Inc.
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

template<typename T> class Queue
{
    public:
        class Element
        {
            private:
                Element *prev { nullptr };
                Element *next { nullptr };

            public:
                constexpr auto get_prev() const { return prev; }
                constexpr auto get_next() const { return next; }

                void set_prev (Element *e) { prev = e; }
                void set_next (Element *e) { next = e; }
        };

        /*
         * Determine if this queue is empty
         *
         * @return      True if the queue is empty, false otherwise
         */
        [[nodiscard]] constexpr bool empty() const { return !head; }

        /*
         * Move all elements of queue q into this queue
         *
         * @param q     Queue whose elements are moved
         * @param h     Insert at head (true = prepend) or tail (false = append)
         */
        __attribute__((always_inline)) void splice (Queue &q, bool h)
        {
            // Sanity check: Queue must not splice with itself
            assert (this != &q);

            auto &head_dst { head };
            auto &head_src { q.head };

            if (!head_src)
                return;

            if (!head_dst)
                head_dst = head_src;

            else {
                auto const tail_dst { head_dst->get_prev() };
                auto const tail_src { head_src->get_prev() };

                tail_dst->set_next (head_src);
                tail_src->set_next (head_dst);
                head_dst->set_prev (tail_src);
                head_src->set_prev (tail_dst);

                if (h)
                    head_dst = head_src;
            }

            head_src = nullptr;
        }

        __attribute__((always_inline)) auto splice_head (Queue &q) { return splice (q, true); }
        __attribute__((always_inline)) auto splice_tail (Queue &q) { return splice (q, false); }

        /*
         * Enqueue T* element into this queue
         *
         * @param e     Element to enqueue
         * @param h     Insert at head (true = prepend) or tail (false = append)
         * @return      True if the queue was empty, false otherwise
         */
        [[nodiscard]] __attribute__((always_inline, nonnull)) bool enqueue (T *e, bool h)
        {
            // Sanity check: Element must be dequeued
            assert (!e->get_prev() && !e->get_next());

            if (!head) {
                e->set_prev (e);
                e->set_next (e);
                head = e;
                return true;
            }

            auto const tail { head->get_prev() };

            e->set_prev (tail);
            e->set_next (head);
            head->set_prev (e);
            tail->set_next (e);

            if (h)
                head = e;

            return false;
        }

        __attribute__((always_inline, nonnull)) auto enqueue_head (T *e) { return enqueue (e, true); }
        __attribute__((always_inline, nonnull)) auto enqueue_tail (T *e) { return enqueue (e, false); }

        /*
         * Dequeue T* element from this queue
         *
         * @param e     Element to dequeue
         */
        __attribute__((always_inline, nonnull)) void dequeue (T *e)
        {
            // Sanity check: Element must be enqueued
            assert (e->get_prev() && e->get_next());

            auto const p { e->get_prev() };
            auto const n { e->get_next() };

            if (e == n)
                head = nullptr;

            else {
                n->set_prev (p);
                p->set_next (n);
                if (e == head)
                    head = n;
            }

            e->set_prev (nullptr);
            e->set_next (nullptr);
        }

        /*
         * Dequeue T* head element from this queue
         *
         * @return      Element that was dequeued or nullptr
         */
        [[nodiscard]] __attribute__((always_inline)) auto dequeue_head()
        {
            auto const h { static_cast<T *>(head) };

            if (h)
                dequeue (h);

            return h;
        }

    private:
        Element *head { nullptr };
};
