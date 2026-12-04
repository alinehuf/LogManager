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
 * @file LogManagerModule.h
 * @brief Declaration of the FLogManagerModule class (module entry point) and of the enum/string helpers.
 *
 * FLogManagerModule is the core Unreal Engine module of the LogManager plugin. It owns the logging core
 * (class LogManager), which serializes log entries into pre-allocated buffers that a dedicated writer
 * thread converts into JSON files (see LogManager.h for the architecture). The module is implemented as a
 * singleton accessible through FLogManagerModule::Get().
 *
 * Responsibilities:
 *   - Starting the logging core (StartLogging(), which also creates the log directory) and shutting it
 *     down cleanly (StopLogging(): all pending entries are written). ULogManagerSubsystem does this for each game
 *     session, so the core only exists while a session is running, not for the whole life of the module
 *     (which, in the editor, is the life of the editor).
 *   - Exposing a high-level API to open/close JSON log files, to start log entries and to append typed
 *     key-value fields, converting Unreal types (FString, enums) to the plain C strings used by the core.
 *   - Providing utilities to load a JSON configuration file and to query its fields.
 *
 * The module is used through the Blueprint Function Library (ULogManagerBPFunctionLibrary), which provides
 * Blueprint-accessible wrappers for all logging operations.
 *
 * Threading: the logging API follows the single-producer rule of LogManager. It must be called from one
 * thread at a time (the game thread, in practice).
 * 
 * To preserve performance, the state of the logging core is checked only at the entry points, not for every field:
 *   - OpenNewJSonFile() starts the core if needed (StartLogging()), then checks that it is active;
 *   - BeginLogEntry(), BeginConfigData() and CloseJSonFile() only check that the core exists (this avoids a crash
 *     when they are called outside a session, i.e. before StartLogging() or after StopLogging());
 *   - the Add*Data() functions and GetNextID() check nothing: they assume that the core exists, which is the case
 *     when they are called after one of the functions above has succeeded.
 * After a shutdown request, writes are still accepted as long as buffers are available, but they never reach a file
 * (the writer thread is stopping).
 */

#pragma once

#include "Modules/ModuleManager.h"
#include "LogManager.h"
#include "LogManagerConstants.h"

#include "Json.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// ----------------------------------------------------------------------------------------
// Helper functions
// ----------------------------------------------------------------------------------------

/**
 * Converts an EEvent enum value to its string representation (using Unreal reflection).
 * Used when writing the "event" field of JSON log entries.
 *
 * @param event  The EEvent value to convert.
 * @return       The name of the enumerator, or "?" if the enum metadata is unavailable.
 */
FString eventToString(EEvent event);

/**
 * Converts an ESetting enum value to its string representation (using Unreal reflection).
 * Used when writing the experiment setting in log file names, log entries and the config file.
 *
 * @param setting  The ESetting value to convert.
 * @return         The name of the enumerator, or "?" if the enum metadata is unavailable.
 */
FString settingToString(ESetting setting);

/**
 * Converts a C string back to the corresponding ESetting enum value (inverse of settingToString()).
 * Used when reading the setting back from the JSON config file.
 * Falls back to the first enumerator (value 0) if the string is null or unrecognized, or if the enum
 * metadata is unavailable.
 *
 * @param str  A null-terminated UTF-8 string holding an ESetting enumerator name.
 * @return     The matching ESetting value, or the default (value 0) if not found.
 */
ESetting stringToSetting(const char* str);

/** Check participant ID: it must be the decimal text of an unsigned 64-bit integer 
 * (digits only, no sign, no leading zeros). 
 * @param Id The participant ID (uint64) as a FString
 * @return   True if Id is valid
 * */
bool IsValidParticipantId(const FString& Id);

// ----------------------------------------------------------------------------------------


/**
 * FLogManagerModule
 *
 * Main module class of the LogManager plugin. Manages the lifecycle of the logging core and exposes its
 * functionality to the rest of the plugin through a C++ API that uses Unreal types.
 *
 * This class is a singleton managed by the engine's module manager: use FLogManagerModule::Get() to access
 * it and do not instantiate it directly.
 *
 * Architecture overview:
 *   - StartLogging() creates the log directory and a LogManager instance (once per game session).
 *   - LogManager formats every field into a pre-allocated buffer on the calling thread (no disk access, no
 *     allocation) and a dedicated writer thread turns the buffers into JSON files in the LOGS/ directory.
 *   - The producer side is not thread-safe: log from one thread at a time.
 *
 * Typical write sequence for a log file (the logging core must be running: see StartLogging()):
 *   1. OpenNewJSonFile()          - ask the writer thread to create and open a new JSON log file
 *   2. BeginLogEntry()            - start a new log entry (a JSON object with a standard header)
 *   3. Add*Data() calls           - append the typed key-value fields of the entry
 *   4. Repeat steps 2 and 3 for each entry
 *   5. CloseJSonFile()            - terminate the file and hand the pending data over to the writer thread
 *
 * The config file (config.json) follows the same pattern, with BeginConfigData() instead of BeginLogEntry().
 */
class FLogManagerModule : public IModuleInterface
{
public:
        /**
         * Returns the singleton instance of this module.
         * Equivalent to FModuleManager::LoadModuleChecked<FLogManagerModule>("LogManager").
         *
         * @return Reference to the active FLogManagerModule instance.
         */
    static FLogManagerModule& Get();

        /** Called by Unreal Engine when the module is loaded. It does not start the logging core: this is done for each
         * game session by StartLogging() (see ULogManagerSubsystem). */
    virtual void StartupModule() override;

        /** Called by Unreal Engine when the module is unloaded: calls StopLogging() (a safety net: the core is normally
         * already stopped at the end of the game session) and destroys the logging core. */
    virtual void ShutdownModule() override;

        /** Starts the logging core (buffers + writer thread) if it is not running. Safe to call repeatedly. 
         * Also creates the log directory if it does not exist. If a previous core is still shutting down, the call
         * blocks until its writer thread has terminated, then starts a new one.
         * @return True if the core is running on return. */
    bool StartLogging();

        /** Shuts the logging core down cleanly and blocks until the writer thread has terminated. Safe to call repeatedly. 
         * Requests the shutdown (see RequestShutdown()), waits for the writer thread (polling every 100 ms), then
         * destroys the core, which frees its buffers.
         * @return True if the core is stopped on return; false if the shutdown request could not be issued
         *         (the core then keeps running). */
    bool StopLogging();

        /**
         * Requests the logging core to begin its shutdown process: pending data is handed over to the writer
         * thread, which writes it and terminates. This does not block; use IsShutdownFinished() to check completion.
         *
         * Does nothing (and returns true) if the core is not running or if a shutdown was already requested.
         * @return True if the request was successfully issued (or was not needed), false otherwise.
         */
    bool RequestShutdown();
        /**
         * Checks whether the shutdown process of the logging core has completed, i.e. all pending entries have
         * been written and the writer thread has stopped.
         *
         * @return True if the shutdown is finished (or if no logging core exists), false if it is still in progress.
         */
    bool IsShutdownFinished() const;

        /**
         * Asks the writer thread to create and open a new JSON log file at the specified path (an existing file is
         * replaced). The operation is asynchronous: the file is created by the writer thread shortly afterwards.
         * Any previously open file must be closed before calling this.
         * The logging core is started first if needed (see StartLogging()): after a shutdown request, this call waits
         * for the old core to stop and starts a new one.
         *
         * @param fileName  Full path of the JSON file to create.
         * @return          True if the request was recorded, false otherwise.
         */
    bool OpenNewJSonFile(FString& fileName);

        /**
         * Asks the writer thread to terminate the JSON array and close the currently open file. The pending data
         * is handed over to the writer thread immediately. Must be called once all entries of a file have been written.
         * Fails if the logging core does not exist.
         *
         * @return True if the request was recorded, false otherwise.
         */
    bool CloseJSonFile();

        /**
         * Begins a new log entry in the currently open JSON file.
         *
         * The entry is a JSON object with six children: "event" (name of ename), "gameTime", the wall-clock time
         * (seconds and milliseconds), the frame number ("frameCount"), and "data", a nested object that receives the
         * user fields. It must be followed by exactly nbFields Add*Data() calls (a nested composed/array entry
         * counts as one); the entry is then closed automatically by the writer thread.
         *
         * @param ename     The event type (EEvent) to associate with this log entry.
         * @param gameTime  In-game time (in seconds) at the moment of the event.
         * @param nbFields  Number of key-value fields that will be added to the "data" object.
         * @return          True if the entry header was successfully written, false otherwise (including when the logging core
         *                  does not exist).
         */
    bool BeginLogEntry(EEvent ename, float gameTime, int nbFields);

        /**
         * Begins a configuration data block in the currently open JSON file: an anonymous top-level JSON object
         * without the standard event header. Used to write the config.json file (player ID + setting).
         * It must be followed by exactly nbFields Add*Data() calls.
         *
         * @param nbFields  Number of key-value fields that will be added to this config block.
         * @return          True if the config block was successfully started, false otherwise (including when the logging core
         *                  does not exist).
         */
    bool BeginConfigData(int nbFields);

        /**
         * Appends a string key-value pair to the current entry.
         * Must be called after BeginLogEntry()/BeginConfigData() (or inside a composed/array entry).
         * The value is converted to UTF-8 (FTCHARToUTF8) and JSON-escaped by the writer thread. The key is converted
         * with TCHAR_TO_ANSI (characters outside the ANSI range may not be preserved) and is NOT escaped: it must not
         * contain quotes, backslashes or control characters.
         *
         * @param value  The string value to write.
         * @param key    The field name.
         * @return       True on success, false on write failure.
         */
    bool AddStringData(const FString& value, const FString& key = "");

        /**
         * Appends a signed integer (int) key-value pair to the current entry.
         *
         * @param value  The integer value to write.
         * @param key    The field name.
         * @return       True on success, false on write failure.
         */
    bool AddIntData(int value, const FString& key = "");

        /**
         * Appends a float key-value pair to the current entry (written with 6 decimals).
         *
         * @param value  The float value to write.
         * @param key    The field name.
         * @return       True on success, false on write failure.
         */
    bool AddFloatData(float value, const FString& key = "");

        /**
         * Appends a boolean key-value pair to the current entry (written as true or false).
         *
         * @param value  The boolean value to write.
         * @param key    The field name.
         * @return       True on success, false on write failure.
         */
    bool AddBoolData(bool value, const FString& key = "");

        /**
         * Appends an unsigned integer (uint32) key-value pair to the current entry.
         *
         * @param value  The unsigned integer value to write.
         * @param key    The field name.
         * @return       True on success, false on write failure.
         */
    bool AddUIntData(unsigned int value, const FString& key = "");

        /**
         * Appends a signed 64-bit integer key-value pair to the current entry.
         *
         * @param value  The signed long long value to write.
         * @param key    The field name.
         * @return       True on success, false on write failure.
         */
    bool AddLongLongData(signed long long value, const FString& key = "");

        /**
         * Appends an unsigned 64-bit integer key-value pair to the current entry.
         * Typically used for participant IDs to avoid sign issues with large values.
         *
         * @param value  The unsigned long long value to write.
         * @param key    The field name.
         * @return       True on success, false on write failure.
         */
    bool AddULongLongData(unsigned long long value, const FString& key = "");

        /**
         * Begins a nested JSON object within the current entry.
         * The following nbSubPairs fields (a nested object or array counts as one) are written as children of
         * this object, which is closed automatically after the last one. Typically used for structured data
         * like 3D vectors (x, y, z).
         *
         * @param nbSubPairs  Number of child fields that will follow (0 to 255).
         * @param key         The field name of the nested object.
         * @return            True on success, false on write failure.
         */
    bool AddComposedData(unsigned char nbSubPairs, const FString& key = "");
        /**
         * Begins a nested JSON array within the current entry.
         * The following nbSubPairs fields are written as elements of this array (their keys are ignored), and the
         * array is closed automatically after the last one.
         *
         * @param nbSubPairs  Number of elements that will follow (0 to 255).
         * @param key         The field name of the array.
         * @return            True on success, false on write failure.
         */
    bool AddArrayData(unsigned char nbSubPairs, const FString& key = "");

         /**
          * Derives the next unique participant/session ID from the previous one.
          * Delegates to LogManager::GetNextID(): the result is a deterministic pseudo-random 64-bit value
          * (SplitMix64), not a sequential increment. An empty OriginalId is accepted and is treated as 0.
          * @note The logging core must exist (see StartLogging()): the function calls LogManager::GetNextID() on it.
          *
          * @param OriginalId  The previous participant ID.
          * @param OutNextId  A new ID derived from OriginalId.
          * @return            True if a new ID was successfully generated; false if OriginalId is invalid
          */
     bool GetNextID(const FString& OriginalId, FString& OutNextId);

        /**
         * Loads and deserializes a JSON config file from the specified path.
         * Retries up to 10 times with 100 ms delays if the file cannot be read (e.g. while it is still being
         * written by the writer thread). The config file is expected to contain a JSON array whose first
         * element is an object; only that first element is returned.
         *
         * @param FilePath  Full path to the JSON config file to read.
         * @return          A shared pointer to the parsed JSON object, or nullptr on failure.
         */
    TSharedPtr<FJsonObject> LoadConfigJson(const FString& FilePath);

        /**
         * Retrieves a typed value from a JSON object by field name.
         * Supported types: FString, int32, uint32, int64, uint64, float, double.
         * Returns false if the JSON object is invalid, the field does not exist, or the template type T is not
         * one of the supported types.
         *
         * The type is resolved at compile time via if constexpr. The function is defined in the header because a
         * template definition must be visible to every translation unit that instantiates it.
         *
         * @note Numeric values are read through a double (FJsonValue::AsNumber()), so integers beyond 2^53
         *       cannot be retrieved exactly. It is recommended to store values greater than 2^53 as strings. 
         *
         * @param JsonObject  The JSON object to query.
         * @param FieldName   The name of the field to retrieve.
         * @param OutValue    Output variable that receives the field value on success.
         * @return            True if the field was found and converted to T, false otherwise.
         */
    template<typename T>
    bool GetJsonField(const TSharedPtr<FJsonObject>& JsonObject, const FString& FieldName, T& OutValue)
    {
        if (!JsonObject.IsValid() || !JsonObject->HasField(FieldName))
            return false;

        const TSharedPtr<FJsonValue> Value = JsonObject->TryGetField(FieldName);

        if constexpr (std::is_same_v<T, FString>)
        {
            OutValue = Value->AsString();
            return true;
        }
        else if constexpr (std::is_same_v<T, int32>)
        {
            OutValue = (int32)Value->AsNumber();
            return true;
        }
        else if constexpr (std::is_same_v<T, uint32>)
        {
            OutValue = (uint32)Value->AsNumber();
            return true;
        }
        else if constexpr (std::is_same_v<T, int64>)
        {
            OutValue = (int64)Value->AsNumber();
            return true;
        }
        else if constexpr (std::is_same_v<T, uint64>)
        {
            OutValue = (uint64)Value->AsNumber();
            return true;
        }
        else if constexpr (std::is_same_v<T, float>)
        {
            OutValue = (float)Value->AsNumber();
            return true;
        }
        else if constexpr (std::is_same_v<T, double>)
        {
            OutValue = (double)Value->AsNumber();
            return true;
        }
        return false;
    }

    private:
        TUniquePtr<LogManager> logManager; ///< The logging core (buffers, queues and writer thread); created by StartLogging() and destroyed by StopLogging().
        bool bLoggingActive = false;   ///< True between StartLogging() and the shutdown request.
};
