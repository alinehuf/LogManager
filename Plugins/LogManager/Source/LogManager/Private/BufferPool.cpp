// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file BufferPool.cpp
 * @brief Implementation of BufferPool and definition of the LogManagerMsg log category.
 */
#include "BufferPool.h"

// Definition of the log category declared in BufferPool.h (used by every file of the plugin).
DEFINE_LOG_CATEGORY(LogManagerMsg);

// Allocates one contiguous block of numBuffers * bufferSize bytes and carves it into numBuffers buffers.
// Returns false if the pool was already initialized. Note: the total size is computed on 32 bits.
bool BufferPool::Init(uint32 numBuffers, uint32 bufferSize)
{
    // Must be called only once: a second call is rejected and the existing memory block is left untouched
    if (bigMemoryBlock)
    {
        UE_LOG(LogManagerMsg, Error, TEXT("Init called again in BufferPool! This should not happen!"));
        return false;
    }
    // allocate a single large memory block for all buffers to improve cache locality and reduce fragmentation
    bigMemoryBlock = static_cast<char*>(FMemory::Malloc(bufferSize * numBuffers));
    if (!bigMemoryBlock)
		UE_LOG(LogManagerMsg, Error, TEXT("Unable to allocate log buffer (%llu bytes)"), bufferSize * numBuffers);  
    // carve bigMemoryBlock into pieces, one LogBuffer per piece (queueing the buffers is up to the caller) 
    buffers.SetNum(numBuffers); // create the LogBuffer descriptors (their offset starts at 0: the buffers are empty)
    for (uint32 i = 0; i < numBuffers; ++i)
    {
        buffers[i].data = bigMemoryBlock + i * bufferSize;
        buffers[i].size = bufferSize;
    }
    return true;
}

// Number of buffers created by Init() (0 before initialization).
uint32 BufferPool::GetNumBuffers() const {
    return buffers.Num(); 
}

// Returns the buffer at the given index; the index is checked by check() in development builds.
LogBuffer* BufferPool::GetBuffer(uint32 index) {
    check(index < (uint32) buffers.Num());
    return &buffers[index];
}

// Releases the whole memory block: every LogBuffer pointer obtained from this pool becomes invalid.
BufferPool::~BufferPool()
{
    if (bigMemoryBlock)
    {
        FMemory::Free(bigMemoryBlock);
        bigMemoryBlock = nullptr;
    }
}