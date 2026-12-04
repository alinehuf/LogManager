// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file JsonFileWriter.h
 * @brief Buffered text file writer used by the writer thread to produce the JSON files.
 */
#pragma once
#include "CoreMinimal.h"

class FArchive;

/**
 * High-throughput text file writer.
 *
 * The class maintains an internal output buffer and only writes to the
 * underlying file when that buffer becomes full, or when Flush()/Close()
 * is called.
 *
 * The writer is NOT thread-safe.
 * It is intended to be owned and used exclusively by the worker thread.
 */
class FJsonFileWriter
{
public:

        /**
         * @param InBufferSize  Size in bytes of the internal output buffer (write cache); must be greater than zero.
         *                      Defaults to 256 KiB.
         */
    explicit FJsonFileWriter(uint32 InBufferSize = 256 * 1024);
        /** Flushes the pending data and closes the file (see Close()). */
    ~FJsonFileWriter();

    // Non-copyable
    FJsonFileWriter(const FJsonFileWriter&) = delete;
    FJsonFileWriter& operator=(const FJsonFileWriter&) = delete;

        /**
         * Opens a file for writing. Existing file contents are replaced. A file that is already open is
         * flushed and closed first.
         *
         * @param FilePath  Full path of the file.
         * @return          True on success; false if the path is empty or the file could not be created.
         */
    bool Open(const FString& FilePath);

        /** Flushes the pending data and closes the file. Does nothing if no file is open. */
    void Close();

        /**
         * Flushes the internal output buffer to the file.
         *
         * Note that this asks the archive to flush its data; it does not necessarily mean a physical
         * disk cache flush.
         *
         * @return True on success, false if no file is open or if a write error occurred.
         */
    bool Flush();

        /** @return True if a file is currently open. */
    bool IsOpen() const;

        /**
         * Appends raw bytes to the internal output buffer. The buffer is flushed to the file first if the data
         * does not fit; data at least as large as the whole buffer is written directly to the file.
         *
         * @param Data    Bytes to write.
         * @param Length  Number of bytes to write.
         * @return        True on success; false if no file is open, Data is null, Length is zero, or a write error occurred.
         */
    bool Write(const char* Data, uint32 Length);

        /**
         * Appends a null-terminated string (without its terminator).
         *
         * @param Text  String to write.
         * @return      True on success; false if Text is null or empty, no file is open, or a write error occurred.
         */
    bool Write(const char* Text);

        /**
         * Appends formatted text using printf-style formatting.
         *
         * The normal path performs one vsnprintf() directly into the output buffer and does not allocate
         * memory. If the text does not fit in the space left, the buffer is flushed and the formatting is
         * retried; only if the text is larger than the whole buffer is a temporary buffer allocated.
         *
         * @param Format  printf-style format string.
         * @return        True on success; false if no file is open, Format is null, a formatting error occurred,
         *                or a write error occurred.
         */
    bool WriteFormat(const char* Format, ...);

        /**
         * Writes a string with JSON escaping (quotes, backslashes and control characters). 
         * The surrounding quotes are not written. UTF-8 multi-byte characters are copied unchanged.
         *
         * @param Text  Null-terminated UTF-8 string to write.
         * @return      True on success (an empty string is valid); false if Text is null, no file is open, or a write error occurred.
         */
    bool WriteEscaped(const char* Text);

private:

    /**
     * Flush only the internal memory buffer.
     *
     * Does not call Archive->Flush().
     * @return True on success, false on error.
     */
    bool FlushBuffer();

    /**
     * Underlying Unreal file archive.
     */
    TUniquePtr<FArchive> Archive;

    /**
     * Output buffer (its size is the write cache size).
     */
    TArray<char> OutputBuffer;

    /**
     * Number of valid bytes currently stored in OutputBuffer.
     */
    uint32 OutputOffset = 0;
};

