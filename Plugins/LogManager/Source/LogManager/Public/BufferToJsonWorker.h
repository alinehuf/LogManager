// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file BufferToJsonWorker.h
 * @brief Writer thread: converts the binary log stream into JSON text files.
 */
#pragma once

#include "HAL/Runnable.h"
#include "HAL/ThreadSafeBool.h"
#include "HAL/Event.h"
#include "SPSCBufferQueue.h"
#include "LogStreamReader.h"
#include "JsonFileWriter.h"

/**
 * Runnable executed by the writer thread of the logging pipeline (consumer side).
 *
 * The worker is the consumer of the "full" queue and the producer of the "free" queue. It decodes the
 * binary records (see LogType) with a LogStreamReader and writes JSON text through an FJsonFileWriter,
 * which is the only object that touches the disk.
 *
 * Output format: each file is a JSON array, and every top-level composed/array record becomes one element
 * of it. Nested objects and arrays are tracked with a small stack (maximum nesting depth: 10) that
 * remembers, for each open container, its type and how many children it still has to receive; this is
 * how separators (',') and closing brackets are generated.
 *
 * The thread sleeps on an event and is woken up by the producer when a buffer is queued or when a
 * shutdown is requested.
 */
class BufferToJsonWorker : public FRunnable
{
public:
        /**
         * @param inBuffersFree  Queue receiving the emptied buffers.
         * @param inBuffersFull  Queue providing the filled buffers.
         * @param inCacheSize    Size in bytes of the in-memory write cache of the JSON file writer.
         */
    explicit BufferToJsonWorker(SPSCBufferQueue& inBuffersFree, SPSCBufferQueue& inBuffersFull, uint32 inCacheSize);
        /** Returns the synchronization event to the engine pool. The thread must have terminated beforehand. */
    virtual ~BufferToJsonWorker() override;

        /**
         * Thread entry point. Repeatedly processes all the queued buffers, then sleeps until notified. When a
         * shutdown is requested it processes the buffers still queued, terminates the top-level JSON array of the file
         * still open (if any), closes it and terminates.
         *
         * @return Always 0.
         */
    virtual uint32 Run() override;

    /** Wakes up the worker thread if it is waiting for work (a buffer in the full queue or a shutdown request). Called by the producer thread. */
    void NotifySomethingToDo();
 
    /** Requests a clean shutdown: the worker keeps processing every buffer already present in the full queue before terminating. */
    void RequestShutdown();
    /** @return True once the worker has finished its work and is about to return from Run(). */
    bool IsFinished() const;
private:
        /**
         * Decodes the stream and writes JSON until one complete top-level element has been written (including all
         * its nested children). File commands (T_NEWLOGFILE, T_CLOSELOGFILE) found on the way are executed.
         *
         * @return True when a top-level element was completely written; false on a read or write error, or if the
         *         stream ended before a complete element was available.
         */
    bool WriteBufferToJSon();
        /**
         * To be called each time a leaf field, or an empty container, has been written. Decrements the number of
         * children still expected by the innermost open container: if some remain, writes the ',' separator;
         * otherwise writes the closing bracket, pops the container and repeats the operation on its parent.
         *
         * @return True on success, false if a write failed.
         */
    bool UpdateStack();

private:

        /** Polling period in seconds. Currently unused: the worker waits on somethingToDoEvent without time-out. */
    static constexpr float WORKER_TICK_SECONDS = 0.01f;

    FThreadSafeBool bShutdownRequested; ///< Set by the producer (manager) thread: the worker keeps processing buffers until the full queue is empty.
    FThreadSafeBool bFinished; ///< Set by the worker itself immediately before Run() returns.

    SPSCBufferQueue& buffersFree; ///< SPSC queue worker -> producer: emptied buffers are returned here.
    SPSCBufferQueue& buffersFull; ///< SPSC queue producer -> worker: filled buffers to be written.
    
        /** Decoder of the binary stream (consumes the full queue, feeds the free queue). */
    LogStreamReader reader;
    bool startOfFile = true;     ///< True right after a file is opened: no ',' separator is needed before the first top-level element.
    int stack[10] = { 0 };       ///< For each open container (innermost last): number of children it still has to receive.
    uint8 stackType[10] = { 0 }; ///< For each open container (innermost last): its type (T_COMPOSED or T_ARRAY).
    int sizeStack = 0;           ///< Number of currently open containers (current depth of the stacks above).
    FJsonFileWriter jsonWriter;  ///< JSON file writer. Used exclusively by this worker thread.

        /**
         * Auto-reset event (taken from the engine pool) signalling that there is something to do: a buffer has been
         * enqueued in the full queue, or a shutdown is requested. Set by the producer thread, waited on by the worker.
         */
    FEvent* somethingToDoEvent = nullptr; 
};