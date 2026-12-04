// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file SPSCBufferQueue.cpp
 * @brief Implementation of the lock-free single-producer / single-consumer queue.
 *
 * Only the producer writes `head` and only the consumer writes `tail`. Each side reads the other side's
 * index with acquire semantics and publishes its own with release semantics, which guarantees that a slot
 * is fully written before the consumer sees it, and fully read before the producer reuses it.
 */
#include "SPSCBufferQueue.h"

// Sets the capacity and empties the queue. Not thread-safe: call it before the queue is shared.
void SPSCBufferQueue::Init(int32 InCapacity)
{
    capacity = InCapacity;
    bufferQueue.SetNum(capacity + 1); // keep one slot empty to distinguish between full and empty states
    head.store(0);
    tail.store(0);
}

// Producer side. Stores the item in the slot at `head`, then publishes it by advancing `head` (release).
bool SPSCBufferQueue::Enqueue(LogBuffer* Item) {
    const uint32 currentHead = head.load(std::memory_order_relaxed); // Load the current head index without synchronization
    const uint32 currentTail = tail.load(std::memory_order_acquire); // Ensure we see the latest tail value
    const uint32 nextHead = (currentHead + 1) % (capacity+1);
    if (nextHead == currentTail) {
        UE_LOG(LogManagerMsg, Warning, TEXT("SPSCBufferQueue: queue full"));
        return false; // queue full
    }
    // Only the producer writes this slot; the release store below makes it visible to the consumer.
    bufferQueue[currentHead] = Item;
    head.store(nextHead, std::memory_order_release); // Ensure the new head value is visible to the consumer
    //UE_LOG(LogManagerMsg, Warning, TEXT("SPSCBufferQueue: buffer Enqueue with success"));
    return true;
}

// Consumer side. Reads the item at `tail` (the acquire load of `head` makes the producer's write visible), then frees the slot by advancing `tail` (release).
bool SPSCBufferQueue::Dequeue(LogBuffer*& OutItem) {
    const uint32 currentTail = tail.load(std::memory_order_relaxed);
    const uint32 currentHead = head.load(std::memory_order_acquire);
    if (currentTail == currentHead)
        return false; // queue empty
    OutItem = bufferQueue[currentTail];
    const uint32 nextTail = (currentTail + 1) % (capacity+1);
    tail.store(nextTail, std::memory_order_release);
    return true;
}

// Empty when the consumer has caught up with the producer (tail == head).
bool SPSCBufferQueue::IsEmpty() const {
    const uint32 currentTail = tail.load(std::memory_order_relaxed);
    const uint32 currentHead = head.load(std::memory_order_acquire);
    return currentTail == currentHead;
}
// Full when advancing `head` would make it reach `tail`: one slot always stays unused to tell full from empty.
bool  SPSCBufferQueue::IsFull() const {
    const uint32 currentHead = head.load(std::memory_order_relaxed);
    const uint32 currentTail = tail.load(std::memory_order_acquire);
    const uint32 nextHead = (currentHead + 1) % (capacity+1);
    return nextHead == currentTail;
}