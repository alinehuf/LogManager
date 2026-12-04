// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file LogStreamReader.cpp
 * @brief Implementation of the sequential reader of the binary log stream.
 */
#include "LogStreamReader.h"
#include "LogManager.h"

// The reader only keeps references to the two queues; it holds no buffer until the first read.
LogStreamReader::LogStreamReader(SPSCBufferQueue& inBuffersFree, SPSCBufferQueue& inBuffersFull) : buffersFree(inBuffersFree), buffersFull(inBuffersFull)
{
}

// Gives the current buffer (if any) back to the free queue. In development builds, checks that it was fully read.
LogStreamReader::~LogStreamReader()
{
    if (currentBuffer)
    {
        checkf(readHead >= currentBuffer->offset, TEXT("LogStreamReader destroyed with unread data"));
        ReleaseCurrentBuffer();
    }
}

// Reads one byte of the stream, moving on to the next buffer if the current one is exhausted.
bool LogStreamReader::ReadByte(uint8& outValue)
{
    if (!EnsureBuffer()) return false;
    outValue = static_cast<uint8>(currentBuffer->data[readHead++]);
    return true;
}

// Reads a NUL-terminated string without copying it: outString points into the current buffer.
// Records are never split across buffers, so the string must be entirely inside the current buffer.
bool LogStreamReader::ReadString(const char*& outString)
{
    if (!EnsureBuffer()) return false;

    // Number of valid bytes left in the current buffer
    const uint32 remaining = currentBuffer->offset - readHead;
    const char* stringStart = currentBuffer->data + readHead;
    // If no NUL is found in the valid bytes (length == remaining), the string is not terminated: the stream is corrupted
    const size_t length = strnlen(stringStart, remaining);
    if (length >= remaining)
    {
        UE_LOG(LogManagerMsg, Error, TEXT("LogStreamReader: string is not null-terminated inside current buffer"));
        return false;
    }
    outString = stringStart;
    readHead += static_cast<uint32>(length) + 1;
    return true;
}

// True if the current buffer still contains unread bytes.
bool LogStreamReader::HasData() const
{
    return currentBuffer && readHead < currentBuffer->offset;
}

// True if no buffer is held and none is waiting in the full queue.
bool LogStreamReader::IsEmpty() const
{
    return currentBuffer == nullptr && buffersFull.IsEmpty();
}

// Guarantees that readHead points to unread data, switching to the next buffer if needed. Returns false when there is no more data.
bool LogStreamReader::EnsureBuffer()
{
    // If we have a current buffer and the read head is still within its bounds, we can continue reading from it.
    if (currentBuffer && readHead < currentBuffer->offset)
        return true;
    // The current buffer is exhausted, we need to release it and acquire the next one.
    if (currentBuffer)
        ReleaseCurrentBuffer();
    // Try to acquire the next buffer from the full queue. If there are no more buffers, return false.
    return AcquireNextBuffer();
}

// Takes the next filled buffer from the full queue and starts reading it from its beginning.
bool LogStreamReader::AcquireNextBuffer()
{
    readHead = 0;
    if (!buffersFull.Dequeue(currentBuffer))
    {
        currentBuffer = nullptr;
        return false;
    }
    return true;
}

// Empties the fully read buffer (offset = 0) and gives it back to the producer through the free queue.
void LogStreamReader::ReleaseCurrentBuffer()
{
    check(currentBuffer != nullptr);
    check(readHead >= currentBuffer->offset);

    currentBuffer->offset = 0;
    if (!buffersFree.Enqueue(currentBuffer))
        UE_LOG(LogManagerMsg, Error, TEXT("LogStreamReader: failed to return processed buffer to free queue"));
    
    currentBuffer = nullptr;
    readHead = 0;
}