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
 * @file LogManager.h
 * @brief Producer side of the logging pipeline: serializes log fields into pre-allocated buffers
 *        and hands them over to a dedicated writer thread.
 */
#pragma once

#include "CoreMinimal.h"
#include "BufferToJsonWorker.h"
#include "LogManagerConstants.h"
#include "SPSCBufferQueue.h"

/**
 * Lock-free logging front-end (producer side of the pipeline).
 *
 * LogManager serializes typed key/value fields into a compact binary stream (see LogType) stored in
 * large pre-allocated buffers, and delegates the conversion to JSON text and all file I/O to a
 * dedicated worker thread (BufferToJsonWorker). The calling thread therefore never touches the disk
 * and never allocates memory while logging.
 *
 * Data flow:
 *   1. The producer thread appends records to its current buffer, taken from the free queue.
 *   2. When that buffer is full, or when a file is closed, it is pushed to the full queue and the
 *      worker thread is woken up.
 *   3. The worker decodes the records (LogStreamReader), writes JSON through an FJsonFileWriter and
 *      gives the emptied buffer back through the free queue.
 *
 * Threading model: single producer, single consumer. All the methods below, except
 * IsShutdownFinished(), must be called by one thread at a time (the producer thread, in practice the
 * game thread); IsShutdownFinished() may be called from any thread.
 *
 * Failure policy: calls never block. If no free buffer is available (the worker is too slow), the
 * call fails, returns false and the field is dropped.
 *
 * Structure of the generated JSON (enforced by the worker thread, not by this class):
 *   - Each output file is a JSON array; every top-level composed or array entry becomes one element.
 *   - A composed entry (JSON object) or array entry declares how many direct children follow it. It is
 *     closed automatically once that many children have been written (a nested composed/array entry
 *     counts as one child of its parent). The caller must declare the right number of children.
 *   - Keys are only written for the children of a composed entry; keys of array elements are ignored.
 *     An empty key inside a composed entry is replaced by a generated name (`field_<n>`).
 *   - Strings are written between double quotes: JSON escaping is performed for keys and values.
 */
class LogManager
{
public:
        /**
         * Allocates the buffer pool, creates the two queues, places all buffers in the free queue and
         * starts the writer thread.
         *
         * @param Config  Sizing of the pipeline (see LogManagerConstants::GetBufferConfig()).
         * @return        True on success; false if the pool could not be created or the buffers could not be queued.
         */
    bool Init(const LogManagerConstants::LogBufferConfig& Config);
        /**
         * Asks the writer thread to stop, waits for it to terminate and frees the buffers.
         * Data still held in the current (partially filled) buffer is only written if RequestShutdown()
         * was called beforehand.
         */
    ~LogManager();

        /**
         * Derives a new identifier from a previous one.
         *
         * The computation is deterministic and uses the SplitMix64 mixing function: the result is a
         * well-distributed pseudo-random 64-bit value (not OriginalId + 1), and two distinct inputs
         * always give two distinct outputs.
         *
         * @note The function is pure: it does not use any member of the class.
         * @param OriginalId  Previous identifier.
         * @return            The derived identifier (may be negative when interpreted as a signed value).
         */
    static long long GetNextID(long long OriginalId);

        /**
         * Starts a clean shutdown without blocking: the partially filled current buffer (if any) is handed
         * over to the worker, which processes all queued buffers, closes the output file and terminates.
         * No more data should be logged afterwards. Use IsShutdownFinished() to wait for completion.
         * It can safely be called several times: the current buffer is handed over only once.
         *
         * @return True on success; false if the last buffer could not be enqueued.
         */
    bool RequestShutdown();
        /** @return True once the worker thread has terminated (or was never created). Callable from any thread. */
    bool IsShutdownFinished() const;

        /**
         * Queues a command asking the worker to create (or overwrite) a JSON output file; the worker writes
         * the opening bracket of the top-level array. The operation is asynchronous: a successful return only
         * means that the command was recorded, not that the file already exists.
         *
         * @param filepath  Full path of the file to create (converted with TCHAR_TO_ANSI: characters outside the ANSI range may not be preserved).
         * @return          True if the command was recorded, false otherwise.
         */
    bool OpenNewJsonFile(const FString& filepath);
        /**
         * Queues a command asking the worker to terminate the top-level array and close the current output
         * file. The current buffer is handed over to the worker immediately, so that the file is closed
         * without waiting for the buffer to fill up.
         *
         * @return True if the command was recorded and the buffer handed over, false otherwise.
         */
    bool CloseJSonFile();

        /**
         * Appends a string field. The value is written between double quotes, with JSON escaping applied by the worker thread.
         * The key is written as is (NOT escaped).
         *
         * @param value  NUL-terminated string.
         * @param key    Field name; may be empty (see the rules in the class description).
         * @return       True on success, false if the record could not be written.
         */
    bool AddStringData(const char* value, const char* key = "");
        /** Appends a signed integer field (stored as text). @param value Value. @param key Field name. @return True on success. */
    bool AddIntData(int value, const char* key = "");
        /** Appends a float field, written with printf "%f" (6 decimals). @param value Value. @param key Field name. @return True on success. */
    bool AddFloatData(float value, const char* key = "");
        /** Appends a boolean field, written as the JSON literal true or false. @param value Value. @param key Field name. @return True on success. */
    bool AddBoolData(bool value, const char* key = "");
        /** Appends an unsigned integer field (stored as text). @param value Value. @param key Field name. @return True on success. */
    bool AddUIntData(unsigned int value, const char* key = "");
        /** Appends a signed 64-bit integer field (stored as text). @param value Value. @param key Field name. @return True on success. */
    bool AddLongLongData(signed long long value, const char* key = "");
        /** Appends an unsigned 64-bit integer field (stored as text). @param value Value. @param key Field name. @return True on success. */
    bool AddULongLongData(unsigned long long value, const char* key = "");
        /**
         * Opens a JSON object. The next nbSubPairs fields (a nested object or array counts as one) become its
         * children; the worker closes the object automatically after the last one.
         *
         * @param nbSubPairs  Number of direct children that follow (stored on one byte: 0 to 255).
         * @param key         Field name of the object (ignored for a top-level entry or inside an array).
         * @return            True on success, false if the record could not be written.
         */
    bool AddComposedData(unsigned char nbSubPairs, const char* key = "");
        /**
         * Opens a JSON array. The next nbSubPairs fields (a nested object or array counts as one) become its
         * elements; the worker closes the array automatically after the last one. Keys of the elements are ignored.
         *
         * @param nbSubPairs  Number of elements that follow (stored on one byte: 0 to 255).
         * @param key         Field name of the array (ignored for a top-level entry or inside another array).
         * @return            True on success, false if the record could not be written.
         */
    bool AddArrayData(unsigned char nbSubPairs, const char* key = "");

private:
        /**
         * Formats one record directly into the current buffer, without any memory allocation.
         *
         * The record is produced with vsnprintf() and followed by one NUL byte. If it does not fit in the space
         * left in the current buffer, that buffer is handed over to the worker and the record is written at the
         * beginning of a fresh buffer. If there is no current buffer yet, one is taken from the free queue.
         *
         * @param what    Short label of the calling operation, used in error messages only.
         * @param format  printf-style format describing the record (type byte, key, value...).
         * @return        True on success; false if the format is null, if no free buffer is available,
         *                on a formatting error, or if the record is larger than a whole buffer.
         */
    bool SafeSnprintfAppend(const char* what, const char* format, ...);
        /**
         * Hands the current buffer over to the worker (full queue, then wakes it up) and takes an empty one
         * from the free queue as the new current buffer. Once handed over, the old buffer belongs to the worker and
         * currentBuffer is reset to nullptr; if no free buffer is available it stays null, and the next write tries again.
         *
         * @return True on success, false if either queue operation failed.
         */
    bool GetNewBuffer();

    // worker and thread (FRunnable and FRunnableThread)
    TUniquePtr<BufferToJsonWorker> worker;  ///< Runnable executed by the writer thread (consumer of the full queue).
    TUniquePtr<FRunnableThread> thread;      ///< The writer thread itself.

    // buffers
    TUniquePtr<BufferPool> bufferPool;       ///< Owner of the pre-allocated buffers.
    TUniquePtr<SPSCBufferQueue> buffersFree; ///< Queue of buffers available for writing (worker -> producer).
    TUniquePtr<SPSCBufferQueue> buffersFull; ///< Queue of filled buffers waiting to be written to disk (producer -> worker).
    LogBuffer* currentBuffer = nullptr; ///< Buffer currently being filled by the producer thread (nullptr until the first write).
};