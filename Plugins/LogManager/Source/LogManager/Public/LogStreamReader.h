// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file LogStreamReader.h
 * @brief Sequential reader of the binary log stream spread over several LogBuffer objects.
 */
#pragma once

#include "SPSCBufferQueue.h"

/**
 * Reads the binary log stream (see LogType) produced by LogManager, on the writer thread.
 *
 * The stream is split over a sequence of buffers: the reader takes them one by one from the "full"
 * queue and, as soon as a buffer has been entirely consumed, resets it and gives it back through
 * the "free" queue. Because a record is never split across two buffers, a single ReadByte() or
 * ReadString() call never needs to straddle a buffer boundary.
 *
 * Not thread-safe: it is meant to be used by the consumer thread only. It does not own the queues.
 */
class LogStreamReader
{
public:
        /**
         * @param inBuffersFree  Queue receiving the buffers once they are fully read (reader acts as its producer).
         * @param inBuffersFull  Queue providing the buffers to read (reader acts as its consumer).
         */
    LogStreamReader(SPSCBufferQueue& inBuffersFree, SPSCBufferQueue& inBuffersFull);
        /** Gives the current buffer (if any) back to the free queue. In development builds, asserts that it was fully read. */
    ~LogStreamReader();

        /**
         * Reads the next byte of the stream, fetching the next buffer if the current one is exhausted.
         *
         * @param OutValue  Receives the byte.
         * @return          True on success, false if no more data is currently available.
         */
    bool ReadByte(uint8& OutValue);
        /**
         * Reads the next NUL-terminated string of the stream, without copying it.
         *
         * @param OutString  Receives a pointer to the string inside the buffer. It stays valid only until
         *                   the next call to a Read function, which may recycle the buffer.
         * @return           True on success; false if no more data is available or if the string is not
         *                   NUL-terminated inside the current buffer (error log).
         */
    bool ReadString(const char*& OutString);
    /** @return True if the current buffer still contains unread data. */
    bool HasData() const;
    /** @return True if the reader holds no buffer and no buffer is waiting in the full queue (nothing left to read). */
    bool IsEmpty() const;

private:
        /** Makes sure unread data is available: releases the current buffer if exhausted, then acquires the next one. @return False if there is no data. */
    bool EnsureBuffer();
        /** Takes the next buffer from the full queue and resets the read position. @return False if the queue is empty. */
    bool AcquireNextBuffer();
        /** Empties the (fully read) current buffer and gives it back to the free queue. */
    void ReleaseCurrentBuffer();

private:
    SPSCBufferQueue& buffersFree;    ///< Queue receiving the emptied buffers (not owned).
    SPSCBufferQueue& buffersFull;    ///< Queue providing the buffers to read (not owned).

    LogBuffer* currentBuffer = nullptr; ///< Buffer being read, or nullptr if none is held.
    uint32 readHead = 0;                ///< Read position (byte index) inside currentBuffer.
};