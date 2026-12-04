// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file BufferToJsonWorker.cpp
 * @brief Implementation of the writer thread: decodes the binary log stream and writes JSON files.
 */
#include "BufferToJsonWorker.h"
#include "HAL/PlatformProcess.h"
#include "LogManager.h"

// The worker only references the two queues (owned by LogManager). The reader consumes the full queue and feeds
// the free queue; the JSON writer gets a write cache of inCacheSize bytes.
BufferToJsonWorker::BufferToJsonWorker(SPSCBufferQueue& inBuffersFree, SPSCBufferQueue& inBuffersFull, uint32 inCacheSize) : buffersFree(inBuffersFree), buffersFull(inBuffersFull), reader(inBuffersFree, inBuffersFull), jsonWriter(inCacheSize)
{
    // Flags used for a clean shutdown: the manager thread sets bShutdownRequested, the worker sets bFinished when done
    bShutdownRequested = false;
    bFinished = false;
    // Auto-reset event (bIsManualReset = false) taken from the engine pool: one Trigger() releases one Wait()
    somethingToDoEvent = FPlatformProcess::GetSynchEventFromPool(false);
}

// Gives the synchronization event back to the engine pool.
BufferToJsonWorker::~BufferToJsonWorker()
{
    if (somethingToDoEvent)
    {
        FPlatformProcess::ReturnSynchEventToPool(somethingToDoEvent);
        somethingToDoEvent = nullptr;
    }
}

// Thread main loop: process every available buffer, then sleep until the producer signals new work.
// Once a shutdown is requested, the buffers still queued are processed, then the top-level array of the file still
// open (if any) is terminated and the file is closed.
// The shutdown flag is read BEFORE the queue is drained: the producer queues its last buffer before raising the
// flag, so a worker that sees the flag is sure to find that buffer in the queue.
uint32 BufferToJsonWorker::Run()
{
    while (true)
    {
        // Read the flag first (see above): buffers queued before it was raised are drained below
        const bool bStop = bShutdownRequested; 
        // Process all the buffers currently available (full queue not empty or a buffer being read)
        while (!reader.IsEmpty())
        {
            WriteBufferToJSon();
        } 
        // Shutdown requested and everything drained: leave the loop (an open file is terminated below)
        if (bStop) break;
        // Nothing left to do: sleep until NotifySomethingToDo() or RequestShutdown() triggers the event
        somethingToDoEvent->Wait();
    }

    // If a file is still open, terminate the top-level JSON array and close it
    if (jsonWriter.IsOpen())
    {
        jsonWriter.Write("]\n");
        jsonWriter.Close();
    }
    UE_LOG(LogManagerMsg, Display, TEXT("BufferToJsonWorker: all buffers written, terminating"));
    // Tell the manager thread (see IsFinished()) that the worker has completed
    bFinished = true;
    return 0;
}

// Called by the producer thread after queueing a filled buffer.
void BufferToJsonWorker::NotifySomethingToDo()
{
    somethingToDoEvent->Trigger();
}

// Sets the shutdown flag, then wakes the worker so that it notices it.
void BufferToJsonWorker::RequestShutdown()
{
    bShutdownRequested = true;
    somethingToDoEvent->Trigger();
}

// True once Run() has completed its work.
bool BufferToJsonWorker::IsFinished() const
{
    return bFinished;
}

// Decodes records from the stream and writes the corresponding JSON text, until one complete top-level element
// (with all its nested children) has been written, i.e. until the stack of open containers is empty again.
//   - T_NEWLOGFILE / T_CLOSELOGFILE : commands that open a file (and start the top-level array) or terminate the
//                                     array and close the file;
//   - T_COMPOSED / T_ARRAY          : writes '{' or '[' (preceded by "key": inside an object) and pushes the container
//                                     on the stack with its number of children;
//   - T_NUMBER / T_BOOLEAN / T_STRING : writes "key": (inside an object only), then the value (string values are
//                                       JSON-escaped; keys are written as is).
// Separators and closing brackets are produced by UpdateStack(). Returns false on a read or write error.
bool BufferToJsonWorker::WriteBufferToJSon() {
    int finish = 0;

    while (!finish)
    {
        uint8 type;
        if (!reader.ReadByte(type)) return false;

        // Command: create/open the output file and start the top-level JSON array
        if (type == T_NEWLOGFILE)
        {
            const char* filePath;
            if (!reader.ReadString(filePath))
                return false;
            //UE_LOG(LogManagerMsg, Display, TEXT("WriteBufferToJSon: open file %s"), *FString(filePath));
            if (!jsonWriter.Open(FString(filePath)))
            {
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to open json file %s"), *FString(filePath));
                return false;
            }
            if (!jsonWriter.Write("[\n"))
                return false;
            startOfFile = true;
        }
        // Command: terminate the top-level JSON array and close the output file
        else if (type == T_CLOSELOGFILE)
        {
            // Every record is followed by a NUL byte: consume the one of this record, otherwise it would be misread
                        // as the type of the next record
            uint8 term = 0xFF;
            if (!reader.ReadByte(term) || term != 0)
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: byte after T_CLOSELOGFILE is not null."));
            if (jsonWriter.IsOpen())
            {
                if (!jsonWriter.Write("\n]\n"))
                    return false;
                jsonWriter.Close();
            }
        }
        // Start of a JSON object (T_COMPOSED) or array (T_ARRAY)
        else if (type == T_COMPOSED || type == T_ARRAY)
        {
            // if level is the zero level, we need to write a comma and newline before the next field
            if (sizeStack == 0 && !startOfFile) {
                if (!jsonWriter.Write(",\n")) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write ',' before next field"));
                    return false;
                }
            }
            else startOfFile = false;
            // read the number of sub-pairs for this composed data
            uint8 nb;
            if (!reader.ReadByte(nb)) {
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read number of sub-pairs for type=%d"), type);
                return false;
            }
            // get the field name for this composed data
            const char* Key;
            if (!reader.ReadString(Key)) {
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read key for type=%d"), type);
                return false;
            }
            // opening char
            char openingChar = (type == T_COMPOSED) ? '{' : '[';
            // if we are inside a composed data, we write the field name for the sub-pairs
            if (sizeStack > 0 && stackType[sizeStack - 1] == T_COMPOSED) {
                // if the field is anonymous in a T_COMPOSED, create a named field for the sub-pairs to avoid JSON parsing errors
                if (Key[0] == '\0') {
                    UE_LOG(LogManagerMsg, Warning, TEXT("WriteBufferToJSon: anonymous field in a T_COMPOSED, creating the name field_%d for the sub-pairs"), stack[sizeStack - 1]);
                    if (!jsonWriter.WriteFormat("\"field_%d\":%c", stack[sizeStack - 1], openingChar)) {
                        UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=field_%d for type=%d"), stack[sizeStack - 1], type);
                        return false;
                    }
                }
                // write the field name as is: keys are NOT JSON-escaped (they must not contain quotes, backslashes or control characters)
                else if (!jsonWriter.WriteFormat("\"%s\":%c", Key, openingChar)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=%s for type=%d"), *FString(Key), type);
                    return false;
                }
            }
            // if we are inside an array or at level 0, we don't write the field name for the sub-pairs
            else {
                if (!jsonWriter.WriteFormat("%c", openingChar)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write '%c' for type=%d"), openingChar, type);
                    return false;
                }
            }
            // push the type T_COMPOSED or T_ARRAY and number of sub-pairs onto the stack
            if (nb != 0) {
                if (sizeStack >= static_cast<int>(UE_ARRAY_COUNT(stack))) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: nesting depth exceeded (%d)"), sizeStack);
                    return false;
                }
                stackType[sizeStack] = type;
                stack[sizeStack++] = nb;
            }
            else {
                // if there are no sub-pairs, we need to close the composed data immediately
                char closingChar = (type == T_COMPOSED) ? '}' : ']';
                if (!jsonWriter.WriteFormat("%c", closingChar)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write '%c' for type=%d"), closingChar, type);
                    return false;
                }
                // if there are no sub-pairs, we need to pop the stack and close any composed data that has been completed
                if (!UpdateStack()) return false;
                finish = (sizeStack == 0);
            }
        }
        // Scalar field (T_NUMBER, T_BOOLEAN, T_STRING): [type] key value
        else {
            const char* Key;
            // Read the field name
            if (!reader.ReadString(Key)) return false;
            // if we are inside a composed data, we write the field name for the sub-pairs
            if (sizeStack > 0 && stackType[sizeStack - 1] == T_COMPOSED) {
                // if the field is anonymous in a T_COMPOSED, create a named field for the sub-pairs to avoid JSON parsing errors
                if (Key[0] == '\0') {
                    UE_LOG(LogManagerMsg, Warning, TEXT("WriteBufferToJSon: anonymous field in a T_COMPOSED, creating the name field_%d for the sub-pairs"), stack[sizeStack - 1]);
                    if (!jsonWriter.WriteFormat("\"field_%d\":", stack[sizeStack - 1])) {
                        UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=field_%d for type=%d"), stack[sizeStack - 1], type);
                        return false;
                    }
                }
                // write the field name as is: keys are NOT JSON-escaped (they must not contain quotes, backslashes or control characters)
                else if (!jsonWriter.Write("\"") || !jsonWriter.WriteEscaped(Key) || !jsonWriter.Write("\":")) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write key=%s for type=%d"), *FString(Key), type);
                    return false;
                }
            }
            // Read and write the field value
            const char* Value;
            switch (type)
            {
                // numbers and booleans are stored as JSON text: copy the value as is
            case T_NUMBER:
            case T_BOOLEAN:
                if (!reader.ReadString(Value)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read value for key=%s type=%d"), *FString(Key), type);
                    return false;
                }
                if (!jsonWriter.Write(Value)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write value=%s for key=%s type=%d"), *FString(Value), *FString(Key), type);
                    return false;
                }
                break;
                // strings are written between double quotes, after JSON escaping of the value (WriteEscaped)
            case T_STRING:
                if (!reader.ReadString(Value)) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to read value for key=%s type=%d"), *FString(Key), type);
                    return false;
                }
                if (!jsonWriter.Write("\"") || !jsonWriter.WriteEscaped(Value) || !jsonWriter.Write("\"")) {
                    UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write value=%s for key=%s type=%d"), *FString(Value), *FString(Key), type);
                    return false;
                }
                break;
            default:
                UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: unexpected type=%d (T_NEWLOGFILE=%d, T_CLOSELOGFILE=%d, T_COMPOSED=%d, T_ARRAY=%d, T_NUMBER=%d, T_BOOLEAN=%d, T_STRING=%d)"), type, T_NEWLOGFILE, T_CLOSELOGFILE, T_COMPOSED, T_ARRAY, T_NUMBER, T_BOOLEAN, T_STRING);
                return false;
            }
            // After writing a field, we need to pop the stack and close any composed data that has been completed
            if (!UpdateStack()) return false;
            finish = (sizeStack == 0);
        }
    }
    return true;
}

// Called each time a scalar field, or an empty container, has been written. Decrements the number of children still
// expected by the innermost open container: if some remain, writes the ',' separator and stops; otherwise writes the
// closing bracket, pops the container, and repeats with its parent (a closed container counts as one child of it).
bool BufferToJsonWorker::UpdateStack() {
    while (sizeStack > 0)
    {
        stack[sizeStack - 1]--;
        if (stack[sizeStack - 1] > 0) {
            if (!jsonWriter.Write(",")) {
                UE_LOG(LogManagerMsg, Error, TEXT("UpdateStack: failed to write ',' to separate data fields"));
                return false;
            }
            return true;
        }
        char closingChar = (stackType[sizeStack - 1] == T_COMPOSED) ? '}' : ']';
        if (!jsonWriter.WriteFormat("%c", closingChar)) {
            UE_LOG(LogManagerMsg, Error, TEXT("WriteBufferToJSon: failed to write '%c' for type=%d"), closingChar, stackType[sizeStack - 1]);
            return false;
        }
        sizeStack--;
    }
    return true;
}