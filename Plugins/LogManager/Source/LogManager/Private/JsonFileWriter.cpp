// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file JsonFileWriter.cpp
 * @brief Implementation of the buffered text file writer.
 */
#include "JsonFileWriter.h"
#include "Misc/FileHelper.h"
#include "Serialization/Archive.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>

// The output buffer is allocated once, here; its size is the write cache size. No file is open yet.
FJsonFileWriter::FJsonFileWriter(uint32 InBufferSize)
{
    checkf(InBufferSize > 0, TEXT("FJsonFileWriter: buffer size must be greater than zero"));
    OutputBuffer.SetNumUninitialized(InBufferSize);
}


// Flushes the pending data and closes the file.
FJsonFileWriter::~FJsonFileWriter()
{
    Close();
}


// Closes any previously open file, then creates (or truncates) the file through the engine file manager.
bool FJsonFileWriter::Open(const FString& FilePath)
{
    Close();
    if (FilePath.IsEmpty())
        return false;
    Archive.Reset(IFileManager::Get().CreateFileWriter(*FilePath));
    if (!Archive)
        return false;
    OutputOffset = 0;
    return true;
}


// Flushes the output buffer and the archive, then closes the file. Does nothing if no file is open.
void FJsonFileWriter::Close()
{
    if (!Archive)
        return;
    Flush();
    Archive.Reset();
    OutputOffset = 0;
}

// A file is open as long as the archive exists.
bool FJsonFileWriter::IsOpen() const
{
    return Archive.IsValid();
}


// Writes the pending bytes of the output buffer to the archive (without asking the archive to flush).
bool FJsonFileWriter::FlushBuffer()
{
    if (!Archive)
        return false;
    if (OutputOffset == 0)
        return true;

    Archive->Serialize(OutputBuffer.GetData(), OutputOffset);
    if (Archive->IsError())
        return false;
    OutputOffset = 0;
    return true;
}


// Writes the output buffer to the archive, then asks the archive to flush its own data.
bool FJsonFileWriter::Flush()
{
    if (!Archive)
        return false;
    if (!FlushBuffer())
        return false;
    Archive->Flush();
    return !Archive->IsError();
}


// Copies the bytes into the output buffer, flushing it first if needed. Data larger than the whole buffer bypasses it.
bool FJsonFileWriter::Write(const char* Data, uint32 Length)
{
    if (!Archive || !Data || Length == 0)
        return false;

    const uint32 BufferSize = static_cast<uint32>(OutputBuffer.Num());

    // Large write:
    // if the data is larger than the complete output buffer,
    // flush what is already buffered and write directly to the archive.
    if (Length >= BufferSize)
    {
        if (!FlushBuffer())
            return false;
        Archive->Serialize(const_cast<char*>(Data), Length);
        return !Archive->IsError();
    }

    // Not enough room in the output buffer.
    if (OutputOffset + Length > BufferSize)
    {
        if (!FlushBuffer())
            return false;
    }
    FMemory::Memcpy(OutputBuffer.GetData() + OutputOffset, Data, Length);
    OutputOffset += Length;

    return true;
}


// Convenience overload for null-terminated strings. An empty string writes nothing and returns false.
bool FJsonFileWriter::Write(const char* Text)
{
    if (!Text)
        return false;

    return Write(Text, static_cast<uint32>(FCStringAnsi::Strlen(Text)));
}


// printf-style write. Three cases, from the cheapest to the most expensive:
//   1. the text fits in the free space of the output buffer: formatted in place, no allocation;
//   2. otherwise the buffer is flushed and the formatting is retried in the now empty buffer;
//   3. if the text is larger than the whole buffer, it is formatted in a temporary buffer and written directly.
bool FJsonFileWriter::WriteFormat(const char* Format,...)
{
    if (!Archive || !Format)
        return false;
    const uint32 BufferSize = static_cast<uint32>(OutputBuffer.Num());

    /*
     * First attempt:
     *
     * Make a copy of the va_list because vsnprintf() consumes it.
     * The original Args remains available for a retry.
     */
    va_list Args;
    va_start(Args, Format);

    va_list ArgsCopy;
    va_copy(ArgsCopy, Args);

    const uint32 Remaining = BufferSize - OutputOffset;

    const int Written = vsnprintf(OutputBuffer.GetData() + OutputOffset, Remaining, Format, ArgsCopy);

    va_end(ArgsCopy);

    // Encoding / formatting error.
    if (Written < 0)
    {
        va_end(Args);
        return false;
    }

    /*
     * Written is the number of characters that WOULD have been written,
     * excluding the terminating '\0'.
     *
     * If Written < Remaining, everything fits in the output buffer.
     */
    if (static_cast<uint32>(Written) < Remaining) {
        OutputOffset += static_cast<uint32>(Written);
        va_end(Args);
        return true;
    }

    /*
     * The formatted string does not fit.
     *
     * The first vsnprintf() may have written a truncated string into
     * OutputBuffer, but OutputOffset has NOT changed, so those bytes
     * are still considered invalid.
     */

    if (!FlushBuffer()) {
        va_end(Args);
        return false;
    }

    /*
     * Try again in the now-empty output buffer.
     *
     * If it still doesn't fit, we need a temporary buffer.
     */
    const uint32 EmptyBufferSize = BufferSize;

    va_list ArgsRetry;
    va_copy(ArgsRetry, Args);

    const int RequiredAgain = vsnprintf(OutputBuffer.GetData(), EmptyBufferSize, Format, ArgsRetry);

    va_end(ArgsRetry);

    if (RequiredAgain < 0)
    {
        va_end(Args);
        return false;
    }

    if (static_cast<uint32>(RequiredAgain) < EmptyBufferSize)
    {
        OutputOffset = static_cast<uint32>(RequiredAgain);
        va_end(Args);
        return true;
    }

    /*
     * The formatted string is larger than the complete output buffer.
     *
     * Allocate a temporary buffer only for this exceptional case.
     */
    TArray<char> LargeBuffer;

    LargeBuffer.SetNumUninitialized(RequiredAgain + 1);

    va_list ArgsLarge;
    va_copy(ArgsLarge, Args);

    const int WrittenLarge = vsnprintf(LargeBuffer.GetData(), RequiredAgain + 1, Format, ArgsLarge);

    va_end(ArgsLarge);
    va_end(Args);

    if (WrittenLarge < 0)
        return false;

    return Write(LargeBuffer.GetData(), static_cast<uint32>(WrittenLarge));
}

// Writes Text with JSON string escaping; the surrounding double quotes are NOT written (the caller adds them).
// Escaped characters: '"' and '\' (backslash-prefixed), the usual control characters (\n \r \t \b \f), and any other
// control character below 0x20 as \u00XX. All other bytes, including UTF-8 multi-byte sequences, are copied unchanged.
// To limit the number of Write() calls, runs of characters that need no escaping are written in one piece: RunStart
// marks the beginning of the current run, which is flushed each time an escape sequence has to be inserted.
// Returns false if Text is null or if a write fails; an empty string is valid and writes nothing.
bool FJsonFileWriter::WriteEscaped(const char* Text)
{
    if (!Text) return false;

    // Start of the current run of characters that need no escaping
    const char* RunStart = Text;

    for (const char* p = Text; *p != '\0'; ++p)
    {
        const unsigned char c = static_cast<unsigned char>(*p);

        // Does this character need an escape sequence?
        const char* Escape = nullptr;
        char UnicodeEscape[8];
        if      (c == '"')  Escape = "\\\"";
        else if (c == '\\') Escape = "\\\\";
        else if (c == '\n') Escape = "\\n";
        else if (c == '\r') Escape = "\\r";
        else if (c == '\t') Escape = "\\t";
        else if (c == '\b') Escape = "\\b";
        else if (c == '\f') Escape = "\\f";
        else if (c < 0x20)
        {
            // Other control characters: \u00XX
            FCStringAnsi::Snprintf(UnicodeEscape, sizeof(UnicodeEscape), "\\u%04X", c);
            Escape = UnicodeEscape;
        }

        if (Escape == nullptr) continue;   // normal character: it stays in the current run

        // Write the run of normal characters that precedes this one (Write refuses a length of 0)
        if (p > RunStart)
        {
            if (!Write(RunStart, static_cast<uint32>(p - RunStart))) return false;
        }
        // Then write the escape sequence, and start a new run after the escaped character
        if (!Write(Escape)) return false;
        RunStart = p + 1;
    }

    // Write the last run (RunStart is at most the terminating NUL)
    const uint32 RemainingLength = static_cast<uint32>(FCStringAnsi::Strlen(RunStart));
    if (RemainingLength > 0)
    {
        if (!Write(RunStart, RemainingLength)) return false;
    }
    return true;
}