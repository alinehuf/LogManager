// Copyright (C) 2026 [Your Name] <https://github.com/[you]/[repo]>
// SPDX-License-Identifier: GPL-3.0-only
//
// This file is part of LogManager.
//
// LogManager is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3 of the License.
//
// LogManager is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with LogManager. If not, see <https://www.gnu.org/licenses/>.

/**
 * @file LogManager.cpp
 * @brief Implementation of the producer side of the logging pipeline.
 *
 * Record layouts written by the Add*() functions (see LogType); every record is followed by one NUL byte:
 *   - T_NUMBER / T_BOOLEAN / T_STRING : [type] key '\0' value
 *   - T_COMPOSED / T_ARRAY            : [type] [nbSubPairs] key
 *   - T_NEWLOGFILE                    : [type] path
 *   - T_CLOSELOGFILE                  : [type]
 */
#include "LogManager.h"

// Builds the whole pipeline: buffer pool, free/full queues, writer thread. Everything is allocated here, once.
bool LogManager::Init(const LogManagerConstants::LogBufferConfig& Config)
{
    bufferPool = MakeUnique<BufferPool>();
    // Initialize the buffer pool with bufferCount buffers of size bufferSize
    if (!bufferPool->Init(Config.bufferCount, Config.bufferSize)) {
        bufferPool.Reset();
        UE_LOG(LogManagerMsg, Error, TEXT("LogManager: Failed to create BufferPool during initialization"));
        return false;
    }
    // Initialize the single-producer, single-consumer buffer queues with a capacity of queueCapacity
    buffersFree = MakeUnique<SPSCBufferQueue>();
    buffersFull = MakeUnique<SPSCBufferQueue>();
    buffersFree->Init(Config.queueCapacity); 
    buffersFull->Init(Config.queueCapacity);
    // place buffers in the free queue
    for (uint32 i = 0; i < bufferPool->GetNumBuffers(); ++i) {
        LogBuffer* buffer = bufferPool->GetBuffer(i);
        if (!buffersFree->Enqueue(buffer)) {
            UE_LOG(LogManagerMsg, Error, TEXT("LogManager: Failed to enqueue buffer %d into free queue during initialization"), i);
            return false;
        }
    }
    // create the worker thread that will handle writing buffers to JSON files
    worker = MakeUnique<BufferToJsonWorker>(*buffersFree, *buffersFull, Config.writeCacheSize);
    thread.Reset(FRunnableThread::Create(worker.Get(), TEXT("BufferToJsonWorker")));
    return true;
}

// SplitMix64 step: the input is advanced by the "golden gamma" constant, then mixed by two
// xor-shift/multiply rounds and a final xor-shift. Each operation is invertible, so the whole
// function is a bijection on 64-bit values. It does not use any member of the class.
long long LogManager::GetNextID(long long OriginalId)
{
    unsigned long long  z = static_cast<unsigned long long>(OriginalId);

    z += 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z = z ^ (z >> 31);

    return static_cast<long long>(z);
}

// Appends one record to the current buffer (see the class documentation). `what` only labels error messages.
// The producer works on a single buffer at a time; the buffer is handed over to the worker when it is full.
bool LogManager::SafeSnprintfAppend(const char* what, const char* format, ...)
{
    if (!format)
    {
        UE_LOG(LogManagerMsg, Error, TEXT("SafeSnprintfAppend: invalid format when writing %s"), *FString(what));
        return false;
    }
    if (!currentBuffer && !buffersFree->Dequeue(currentBuffer))
    {
        UE_LOG(LogManagerMsg, Error, TEXT("SafeSnprintfAppend: no free buffer available"));
        return false;
    }
    
    va_list args;
    va_start(args, format);
    va_list argsRetry;
    va_copy(argsRetry, args);
    // First attempt: format directly into the free space of the buffer. vsnprintf() returns the length the record
    // would have (without terminator) even if it was truncated, so `written` also tells whether it fitted.
    int written = vsnprintf(currentBuffer->data + currentBuffer->offset, currentBuffer->size - currentBuffer->offset, format, args);
    va_end(args);
    
    // Check for encoding error
    if (written < 0)
    {
        UE_LOG(LogManagerMsg, Error, TEXT("SafeSnprintfAppend: encoding error when writing %s"), *FString(what));
        va_end(argsRetry);
        return false;
    }
    // Check whether the record and its terminating NUL do not fit in the current buffer
    if (currentBuffer->offset + written + 1 > currentBuffer->size)
    {
        // Not enough space in the current buffer, we need to send it to the worker and get a new one
        if (!GetNewBuffer())
        {
            va_end(argsRetry);
            return false;
        }
        // An empty buffer should be large enough to hold the data, if not, it's an error
        if (uint32(written + 1) > currentBuffer->size)
        {
            va_end(argsRetry);
            UE_LOG(LogManagerMsg, Error, TEXT("SafeSnprintfAppend: Fatal Error ! data is larger than an entire buffer when writing %s. Increase the buffer size!"), *FString(what));
            return false;
        }
        // Retry in the new buffer, using the copy of the argument list (the first call consumed `args`)
        written = vsnprintf(currentBuffer->data + currentBuffer->offset, currentBuffer->size - currentBuffer->offset, format, argsRetry);
        va_end(argsRetry);

        if (written < 0)
        {
            UE_LOG(LogManagerMsg, Error, TEXT("SafeSnprintfAppend: encoding error when writing %s"), *FString(what));
            return false;
        }
    }
    // Commit the record: move the offset past its text and its terminating NUL byte
    currentBuffer->offset += static_cast<uint32>(written) + 1;
    return true;
}

// Hands the current (full) buffer over to the worker, wakes the worker up, then takes a free buffer as the new
// current buffer. Fails if the full queue has no room (currentBuffer is then unchanged),
// or if the worker has not returned any free buffer yet (currentBuffer is then null: the old buffer already
// belongs to the worker, and the next write tries to get a free buffer again).
bool LogManager::GetNewBuffer() {
    if (!buffersFull->Enqueue(currentBuffer))
    {
        UE_LOG(LogManagerMsg, Error, TEXT("SafeSnprintfAppend: can't enqueue full buffer"));
        return false;
    }
    // The old buffer now belongs to the worker: forget it (it must never be written or queued again)
    currentBuffer = nullptr; 
    worker->NotifySomethingToDo();
    // Get a new buffer from the free queue
    if (!buffersFree->Dequeue(currentBuffer))
    {
        UE_LOG(LogManagerMsg, Error, TEXT("SafeSnprintfAppend: no free buffer available"));
        return false;
    }
    currentBuffer->offset = 0; // Reset the offset for the new buffer
    return true;
}

// Record: [T_NEWLOGFILE] path. The path is converted with FTCHARToUTF8; the worker creates the file when it reaches the record.
bool LogManager::OpenNewJsonFile(const FString& filepath) {
    FTCHARToUTF8 filepathUtf8(*filepath);
    if (!SafeSnprintfAppend("newFile", "%c%s", T_NEWLOGFILE, filepathUtf8.Get()))
        return false;
    return true;
}

// Record: [T_CLOSELOGFILE]. The current buffer is then sent immediately, so that the worker closes the file
// without waiting for the buffer to fill up.
bool LogManager::CloseJSonFile()
{
    if (!SafeSnprintfAppend("closeFile", "%c", T_CLOSELOGFILE))
        return false;
    if (currentBuffer->offset != 0) {
        // Message to close the file is in the current buffer, send it for execution, and get a new buffer
        if(!GetNewBuffer()) {
            UE_LOG(LogManagerMsg, Error, TEXT("LogManager: can't enqueue buffer after writing T_CLOSELOGFILE"));
            return false;
        }
    }
    return true;
}

// Record: [T_STRING] key '\0' value. The value is written between double quotes by the worker, which JSON-escapes it (the key is not escaped).
bool LogManager::AddStringData(const char* value, const char* key) {
    if (!SafeSnprintfAppend("addStringData", "%c%s%c%s", T_STRING, key, 0, value))
        return false;
    return true;
}

// Record: [T_NUMBER] key '\0' value, the number being stored as text (same for the numeric functions below).
bool LogManager::AddIntData(int value, const char* key) {
    if (!SafeSnprintfAppend("addIntData", "%c%s%c%d", T_NUMBER, key, 0, value))
        return false;
    return true;
}

bool LogManager::AddFloatData(float value, const char* key) {
    if (!SafeSnprintfAppend("addFloatData", "%c%s%c%f", T_NUMBER, key, 0, value))
        return false;
    return true;
}

// The boolean is stored as the text "true" or "false".
bool LogManager::AddBoolData(bool value, const char* key) {
    if (!SafeSnprintfAppend("addBoolData", "%c%s%c%s", T_BOOLEAN, key, 0, (value ? "true" : "false")))
        return false;
    return true;
}

bool LogManager::AddUIntData(unsigned int value, const char* key) {
    if (!SafeSnprintfAppend("addUIntData", "%c%s%c%u", T_NUMBER, key, 0, value))
        return false;
    return true;
}

bool LogManager::AddLongLongData(signed long long value, const char* key) {
    if (!SafeSnprintfAppend("addLongLongData", "%c%s%c%lld", T_NUMBER, key, 0, value))
        return false;
    return true;
}

bool LogManager::AddULongLongData(unsigned long long value, const char* key) {
    if (!SafeSnprintfAppend("addULongLongData", "%c%s%c%llu", T_NUMBER, key, 0, value))
        return false;
    return true;
}

// Record: [T_COMPOSED] [nbSubPairs] key. nbSubPairs is written with %c, i.e. stored on one byte (0 to 255).
bool LogManager::AddComposedData(unsigned char nbSubPairs, const char* key) {
    if (!SafeSnprintfAppend("addComposedData", "%c%c%s", T_COMPOSED, nbSubPairs, key))
        return false;
    return true;
}

// Record: [T_ARRAY] [nbSubPairs] key. Same layout as a composed record, but the worker opens a JSON array.
bool LogManager::AddArrayData(unsigned char nbSubPairs, const char* key) {
    if (!SafeSnprintfAppend("addArrayData", "%c%c%s", T_ARRAY, nbSubPairs, key))
        return false;
    return true;
}

// Non-blocking: queues the last buffer and tells the worker to stop after draining the full queue.
// It can be called several times: once handed over, the current buffer is null and nothing is queued again.
bool LogManager::RequestShutdown()
{
    // Hand over the partially filled current buffer, so that its records are not lost
    if (currentBuffer != nullptr && currentBuffer->offset != 0) {
        //UE_LOG(LogManagerMsg, Warning, TEXT("LogManager: something to write remains in the current buffer"));
        if(!buffersFull->Enqueue(currentBuffer)) {
            UE_LOG(LogManagerMsg, Error, TEXT("LogManager: can't enqueue last buffer before shuting down"));
            return false;
        }
        currentBuffer = nullptr;   // the buffer now belongs to the worker
    }
    //UE_LOG(LogManagerMsg, Warning, TEXT("LogManager: request worker shutdown"));
    // Ask the worker to terminate once every queued buffer has been processed (non-blocking; see IsShutdownFinished())
    worker->RequestShutdown();
    return true;
}

// True once the worker has finished (or if there is no worker).
bool LogManager::IsShutdownFinished() const
{
    return !worker || worker->IsFinished();
}

// Stops the writer thread and joins it before releasing the objects it uses.
LogManager::~LogManager() 
{   
    // Wait for the worker thread to finish
    if (worker)
    {
        worker->RequestShutdown();
    }
    if (thread)
    {
        thread->WaitForCompletion();
    }
    // Clean up the worker and thread objects
    thread.Reset();
    worker.Reset();
    // free buffers memory
    bufferPool.Reset();
}