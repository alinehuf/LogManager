// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file BufferPool.h
 * @brief Pre-allocated log buffers and the type tags of the binary log stream.
 *
 * The logging pipeline never allocates memory while logging: all buffers are allocated once, at
 * start-up, by BufferPool, and then circulate between the producer thread and the writer thread
 * through two SPSCBufferQueue instances.
 */
#pragma once
#include "CoreMinimal.h"

/** Declares the log category used throughout the LogManager plugin (defined in BufferPool.cpp).*/ 
DECLARE_LOG_CATEGORY_EXTERN(LogManagerMsg, Log, All);

/**
 * A fixed-size memory area holding a sequence of binary records (see LogType).
 *
 * A LogBuffer is only a descriptor: the memory it points to belongs to the BufferPool that created it.
 * At any time a buffer is owned by exactly one party: the free queue, the producer thread (as its
 * current buffer), the full queue, or the writer thread.
 */
struct LogBuffer
{
    char* data = nullptr;   ///< Start of the memory area (not owned; points into the pool's memory block).
    uint32 size = 0;        ///< Capacity of the memory area, in bytes.
    uint32 offset = 0;      ///< Number of bytes currently used (write position for the producer, end of valid data for the reader).
}; 
/**
 * Type tag of a record in the binary log stream.
 *
 * Every record starts with one byte holding one of these values, and is stored contiguously
 * inside a single LogBuffer (a record is never split across two buffers). Strings are NUL-terminated.
 * Numbers and booleans are stored as their text representation, ready to be copied into the JSON file.
 * Record layouts:
 * @code
 * T_NEWLOGFILE                  : [type] path '\0'
 * T_CLOSELOGFILE                : [type] '\0'
 * T_NUMBER, T_BOOLEAN, T_STRING : [type] key '\0' value '\0'
 * T_COMPOSED, T_ARRAY           : [type] [nbSubPairs] key '\0'
 * @endcode
 * where `nbSubPairs` is a single byte (0..255) giving the number of direct children of the JSON object
 * (T_COMPOSED) or array (T_ARRAY) that follow.
 *
 * Values: T_UNKNOWN (0, unused marker), T_NUMBER (1), T_STRING (2), T_BOOLEAN (3), T_COMPOSED (4),
 * T_ARRAY (5), T_NEWLOGFILE (7: open/create the output file) and T_CLOSELOGFILE (8: close the output file).
 */
enum LogType { T_UNKNOWN = 0, T_NUMBER = 1, T_STRING = 2, T_BOOLEAN = 3, T_COMPOSED = 4, T_ARRAY = 5, T_NEWLOGFILE = 7, T_CLOSELOGFILE = 8 };

/**
 * Pool of equally sized LogBuffer objects carved out of one single memory block.
 *
 * Using a single contiguous allocation improves cache locality and avoids fragmentation. The pool
 * only hands out pointers to its buffers; it never recycles them itself (recycling is done through
 * the queues). All buffers stay valid until the pool is destroyed.
 * The pool is not thread-safe: Init() must complete before the buffers are shared between threads.
 */
class BufferPool
{
public:
        /**
         * Allocates the memory block and creates the buffers.
         *
         * @param numBuffers  Number of buffers to create.
         * @param bufferSize  Size in bytes of each buffer. The total allocation is numBuffers * bufferSize bytes.
         * @return            True on success; false (and an error log) if the pool was already initialized.
         */
    bool Init(uint32 numBuffers, uint32 bufferSize);
        /** @return The number of buffers in the pool. */
    uint32 GetNumBuffers() const;
        /**
         * Gives access to one buffer of the pool.
         *
         * @param index  Index of the buffer, in [0, GetNumBuffers()).
         * @return       Pointer to the buffer; valid until the pool is destroyed.
         */
    LogBuffer* GetBuffer(uint32 index);
        /** Releases the memory block. All buffers become invalid. */
    ~BufferPool();

private:
    char* bigMemoryBlock = nullptr; ///< Single allocation shared by all buffers (owned).
    TArray<LogBuffer> buffers;      ///< Descriptors of the buffers, each pointing into bigMemoryBlock.
};