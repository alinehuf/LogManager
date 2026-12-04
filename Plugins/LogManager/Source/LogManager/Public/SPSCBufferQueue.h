// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file SPSCBufferQueue.h
 * @brief Lock-free single-producer / single-consumer queue of LogBuffer pointers.
 */
#pragma once

#include "CoreMinimal.h"
#include "BufferPool.h"
#include <atomic>

/**
 * Bounded, lock-free FIFO queue of LogBuffer pointers (ring buffer).
 *
 * Exactly one thread may call Enqueue() (the producer) and exactly one thread may call
 * Dequeue() (the consumer); these may be different threads and run concurrently. Synchronization
 * relies on acquire/release atomic operations on the head and tail indices only. Neither operation
 * blocks: they report failure when the queue is full or empty.
 *
 * The plugin uses two instances: the "free" queue (buffers available for writing, worker -> producer)
 * and the "full" queue (buffers waiting to be written to disk, producer -> worker).
 * The queue does not own the buffers it contains.
 */
class SPSCBufferQueue
{
public:
        /**
         * Sets the capacity and resets the queue. Must be called before any other method and before the
         * queue is used concurrently.
         *
         * @param InCapacity  Maximum number of items the queue can hold.
         */
    void Init(int32 InCapacity);
        /**
         * Appends an item at the end of the queue. Producer thread only.
         *
         * @param Item  Buffer to enqueue (not owned by the queue).
         * @return      True on success; false (and a warning log) if the queue is full, in which case nothing is inserted.
         */
    bool Enqueue(LogBuffer* Item);
        /**
         * Removes the oldest item from the queue. Consumer thread only.
         *
         * @param OutItem  Receives the dequeued buffer; left unchanged if the queue is empty.
         * @return         True if an item was dequeued, false if the queue is empty.
         */
    bool Dequeue(LogBuffer*& OutItem);

        /**
         * Tells whether the queue is empty. Reliable when called by the consumer thread (an item, once
         * seen, stays available until the consumer removes it); a snapshot only when called by another thread.
         * @return True if the queue is empty.
         */
    bool IsEmpty() const;
        /**
         * Tells whether the queue is full. Reliable when called by the producer thread (if false, the next
         * Enqueue() succeeds); a snapshot only when called by another thread.
         * @return True if the queue is full.
         */
    bool IsFull() const;

private:
    TArray<LogBuffer*> bufferQueue;       ///< Ring buffer storage: capacity + 1 slots (one slot is always kept empty).
    int32 capacity = 64;                  ///< Maximum number of items held by the queue.
    std::atomic<uint32> head {0}; ///< Index of the next slot to write (modified by the producer only).
    std::atomic<uint32> tail {0}; ///< Index of the next slot to read (modified by the consumer only).
};