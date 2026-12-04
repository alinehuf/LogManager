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
 * @file LogManagerModule.cpp
 * @brief Implementation of FLogManagerModule: module lifecycle, logging API and JSON config file loading.
 */
#include "LogManagerModule.h"
#include "Modules/ModuleManager.h"
#include "Interfaces/IPluginManager.h"
#include "HAL/PlatformProcess.h"

/** Localization namespace used by the LOCTEXT macros (Unreal module boilerplate). */
#define LOCTEXT_NAMESPACE "FLogManagerModule"

IMPLEMENT_MODULE(FLogManagerModule, LogManager)

// ----------------------------------------------------------------------------------------
// Getter for the singleton
// ----------------------------------------------------------------------------------------

FLogManagerModule& FLogManagerModule::Get()
{
    return FModuleManager::LoadModuleChecked<FLogManagerModule>("LogManager");
}

// ----------------------------------------------------------------------------------------
// Start / Stop the module (create the log directory, start and stop the logging core)
// ----------------------------------------------------------------------------------------

void FLogManagerModule::StartupModule()
{
    // Executed after the module is loaded into memory; the exact timing is specified per module in the .uplugin file



    // The logging core is NOT created here: it is started for each game session
    // by ULogManagerSubsystem (or on demand by OpenNewJSonFile()), see StartLogging().
}

void FLogManagerModule::ShutdownModule()
{
    // Called on shutdown, and before unloading for modules that support dynamic reloading.
    // Normally the logging core is already stopped (by ULogManagerSubsystem::Deinitialize());
    // StopLogging() does nothing in that case, and otherwise flushes everything and waits for the writer thread.
    StopLogging();
    logManager.Reset();    // destroys the core (no-op if it was never created)
}

// Starts the logging core: log directory, buffer pool, queues and writer thread. Does nothing if the core is running.
// If a previous core still exists (its shutdown was requested), waits for its writer thread to stop and destroys it first.
bool FLogManagerModule::StartLogging()
{
    if (logManager && bLoggingActive) return true;      // already running

    if (logManager)                                     // previous core: its shutdown was requested (possibly unsuccessfully: requesting it again is harmless)
    {
        logManager->RequestShutdown();
        while (!logManager->IsShutdownFinished())
            FPlatformProcess::Sleep(0.01f);
        logManager.Reset();                             // joins the finished thread, frees the buffers
    }

    // Directory where the JSON log files are written
    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    FString baseDirectory = LogManagerConstants::GetBaseLogDirectory();
    // Directory Exists?
    if (!platformFile.DirectoryExists(*baseDirectory))
    {
        // Create the full directory tree if it doesn't exist yet
        platformFile.CreateDirectoryTree(*baseDirectory);
    }
	// Create the logging core (LogManager) and start the writer thread. The core is destroyed on StopLogging().
    logManager = MakeUnique<LogManager>();
    if (!logManager->Init(LogManagerConstants::GetBufferConfig()))
    {
        UE_LOG(LogManagerMsg, Error, TEXT("StartLogging: LogManager initialization failed\n"));
        logManager.Reset();
        return false;
    }
    bLoggingActive = true;
    UE_LOG(LogManagerMsg, Log, TEXT("StartLogging: LogManager initialization succeeded\n"));
    return true;
}

// Marks the core as inactive and asks it to shut down (non-blocking; see IsShutdownFinished()).
// Does nothing if there is no core or if a shutdown was already requested: the current buffer is never handed over twice.
bool FLogManagerModule::RequestShutdown()
{
    if (!logManager || !bLoggingActive) return true;    // nothing to do: never request twice
    bLoggingActive = false;
    // Hands the pending data over to the writer thread and asks it to terminate (does not wait for it)
    return logManager->RequestShutdown();
}
// True if there is no core, or if its writer thread has terminated.
bool FLogManagerModule::IsShutdownFinished() const {
    return !logManager || logManager->IsShutdownFinished();
}

// Synchronous stop: requests the shutdown, waits (polling every 100 ms) until the writer thread has written everything and
// terminated, then destroys the core. Returns false if the shutdown request could not be issued.
bool FLogManagerModule::StopLogging()
{
    if (!logManager) return true;
    if (!RequestShutdown()) {
        UE_LOG(LogManagerMsg, Error, TEXT("FLogManagerModule: error while requesting shutdown"));
        return false;
    }
    while (!logManager->IsShutdownFinished())
        FPlatformProcess::Sleep(0.1f);
    logManager.Reset();   // thread joined, buffers freed: nothing stays allocated between two sessions
    return true;
}



// ----------------------------------------------------------------------------------------
// Helper functions
// ----------------------------------------------------------------------------------------

// Uses Unreal's reflection system (StaticEnum) to retrieve the string name of an EEvent value.
// Returns "?" if the enum metadata is unavailable.
FString eventToString(EEvent event) {
    const UEnum* Enum = StaticEnum<EEvent>();
    if (!Enum) return "?";
    return Enum->GetNameStringByValue((int64)event);
}

// Uses Unreal's reflection system (StaticEnum) to retrieve the string name of an ESetting value.
// Returns "?" if the enum metadata is unavailable.
FString settingToString(ESetting setting) {
    const UEnum* Enum = StaticEnum<ESetting>();
    if (!Enum) return "?";
    return Enum->GetNameStringByValue((int64)setting);
}

// Converts a C string back to an ESetting enum value.
// The string must match one of the enum entry names exactly (as returned by settingToString()).
// Falls back to the first enum value (index 0) on null input, unknown string, or missing enum.
ESetting stringToSetting(const char* str)
{
    if (!str) return static_cast<ESetting>(0); // default value (first enumerator)
    // Convert the UTF-8 C string to an FString
    FString strF = UTF8_TO_TCHAR(str);
    // Get the UEnum describing ESetting (reflection data)
    const UEnum* EnumPtr = StaticEnum<ESetting>();
    if (!EnumPtr) return static_cast<ESetting>(0);
    // Look the name up in the enum; INDEX_NONE means that no enumerator has this name
    int64 enumValue = EnumPtr->GetValueByName(FName(*strF));
    if (enumValue == INDEX_NONE)
        return static_cast<ESetting>(0);
    return static_cast<ESetting>(enumValue);
}

// Checks whether Id is a valid participant identifier: the decimal representation of a 64-bit
// unsigned integer (numbers only, without signs or leading zeros)
bool IsValidParticipantId(const FString& Id)
{
    // Round trip: parse then print again. Rejects empty strings, signs, spaces,
    // non-digits, leading zeros and values that do not fit in 64 bits.
    const uint64 Value = FCString::Strtoui64(*Id, nullptr, 10);
    return LexToString(Value) == Id;
}

// ----------------------------------------------------------------------------------------
// Manage id for current user
// ----------------------------------------------------------------------------------------

// Delegates to LogManager::GetNextID() (SplitMix64: deterministic and pseudo-random, not sequential).
// An empty OriginalId is accepted and treated as 0. The logging core must exist: it is used here without any check.
bool FLogManagerModule::GetNextID(const FString& OriginalId, FString& OutNextId)
{
    uint64 Original = 0;
    if (!OriginalId.IsEmpty()) {
        if (!IsValidParticipantId(OriginalId)) return false;
        Original = FCString::Strtoui64(*OriginalId, nullptr, 10);
    }
    const uint64 Next = static_cast<uint64>(LogManager::GetNextID(static_cast<long long>(Original)));
    OutNextId = LexToString(Next);
    return true;
}

// ----------------------------------------------------------------------------------------
// Open/Close a log file
// ----------------------------------------------------------------------------------------

// Queues the opening of a new JSON file; the file is created later by the writer thread.
// The logging core is started first if needed (no-op during a normal session); the call fails if it cannot be started.
bool FLogManagerModule::OpenNewJSonFile(FString& filepath)
{
    StartLogging();
    if (!logManager || !bLoggingActive) { UE_LOG(LogManagerMsg, Error, TEXT("Logging is not active\n")); return false; }
    
    if (!logManager->OpenNewJsonFile(filepath)) {
        UE_LOG(LogManagerMsg, Error, TEXT("FLogManagerModule: Fail to open %s for writing"), *filepath);
        return false;
    }
    //UE_LOG(LogManagerMsg, Warning, TEXT("open %s for writing logs"), *filepath);
    return true;
}

// Queues the closing of the current JSON file (terminates the top-level array) and hands the pending data over to the writer thread.
// Fails if there is no logging core.
bool FLogManagerModule::CloseJSonFile()
{
    if (!logManager) { UE_LOG(LogManagerMsg, Error, TEXT("Logging is not active\n")); return false; }
    
    if (!logManager->CloseJSonFile()) {
        UE_LOG(LogManagerMsg, Error, TEXT("FLogManagerModule: fail to close current file \n"));
        return false;
    }
    //UE_LOG(LogManagerMsg, Warning, TEXT("FLogManagerModule:   current file closed\n"));
    return true;
}

// ----------------------------------------------------------------------------------------
// Helper functions to start a log entry or a config data block
// ----------------------------------------------------------------------------------------

// Starts a log entry: a top-level JSON object with 6 children, followed by the user fields.
//   - "event"                : name of the event (string)
//   - "gameTime"             : in-game time in seconds (float)
//   - "unixTimeSeconds"      : wall-clock time, whole seconds since the Unix epoch
//   - "unixTimeMilliseconds" : milliseconds part of the wall-clock time
//   - "frameCount"           : value of the engine frame counter (GFrameNumber)
//   - "data"                 : nested object that receives the nbFields user fields
// Returns false if there is no logging core.
bool FLogManagerModule::BeginLogEntry(EEvent ename, float gameTime, int nbFields)
{
    if (!logManager) { UE_LOG(LogManagerMsg, Error, TEXT("Logging is not active\n")); return false; }

    // Register a log entry for the current event
    // Capture the current wall-clock timestamp alongside the in-game time
    FDateTime date = FDateTime::Now();
    FString EventStr = eventToString(ename);
    FTCHARToUTF8 EventUtf8(*EventStr); // keeps the converted buffer alive while EventUtf8 is used

    // Open the entry object: 6 direct children, the last one being the nested "data" object
    if (!logManager->AddComposedData(6)) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to start entry composed of 6 fields\n"));
        return false;
    }
    if (!logManager->AddStringData(EventUtf8.Get(), "event")) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to write (\"event\": %s)\n"), *EventStr);
        return false;
    }
    if (!logManager->AddFloatData(gameTime, "gameTime")) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to write (\"gameTime\": %f)\n"), gameTime);
        return false;
    }
    if (!logManager->AddLongLongData(date.ToUnixTimestamp(), "unixTimeSeconds")) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to write (\"unixTimeSeconds\": %lld)\n"), date.ToUnixTimestamp());
        return false;
    }
    if (!logManager->AddLongLongData(date.GetMillisecond(), "unixTimeMilliseconds")) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to write (\"unixTimeMilliseconds\": %d)\n"), date.GetMillisecond());
        return false;
    }
    if (!logManager->AddLongLongData((uint64)GFrameNumber, "frameCount")) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to write (\"frameCount\": %lld)\n"), (uint64)GFrameNumber);
        return false;
    }
    // Nested "data" object (6th child of the entry): the next nbFields fields become its children
    if (!logManager->AddComposedData(nbFields, "data")) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to start entry data composed of %d fields\n"), nbFields);
        return false;
    }
    return true;
}

// Starts a config block: an anonymous top-level JSON object (no event header) with nbFields children.
// Returns false if there is no logging core.
bool FLogManagerModule::BeginConfigData(int nbFields) {
    if (!logManager) { UE_LOG(LogManagerMsg, Error, TEXT("Logging is not active\n")); return false; }
    
    if (!logManager->AddComposedData(nbFields)) {
        UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to start entry composed of %d fields\n"), nbFields);
        return false;
    }
    return true;
}


// ----------------------------------------------------------------------------------------
// Add data to a log entry
// ----------------------------------------------------------------------------------------

// The Add*Data() functions below convert their FString key arguments and, for AddStringData(), 
// the FString value argument, to UTF-8 C strings (char*) using FTCHARToUTF8, forward to the 
// logging core and log an error if the field could not be written. They do not check that the 
// logging core exists: call them only after BeginLogEntry() or BeginConfigData() has succeeded.
bool FLogManagerModule::AddStringData(const FString& value, const FString& key)
{
    FTCHARToUTF8 ValueUtf8(*value);   // the objects own the converted buffers
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
    if (!logManager->AddStringData(ValueUtf8.Get(), KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddStringData: fail to write (%s:%s)\n"), *key, *value);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddIntData(int value, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
     if (!logManager->AddIntData(value, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddIntData: fail to write (%s:%d)\n"), *key, value);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddFloatData(float value, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
    if (!logManager->AddFloatData(value, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddFloatData: fail to write (%s:%f)\n"), *key, value);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddBoolData(bool value, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
    if (!logManager->AddBoolData(value, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddBoolData: fail to write (%s:%d)\n"), *key, value);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddUIntData(unsigned int value, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
     if (!logManager->AddUIntData(value, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddUIntData: fail to write (%s:%u)\n"), *key, value);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddLongLongData(signed long long value, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
    if (!logManager->AddLongLongData(value, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddLongLongData: fail to write (%s:%lld)\n"), *key, value);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddULongLongData(unsigned long long value, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
    if (!logManager->AddULongLongData(value, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddULongLongData: fail to write (%s:%lld)\n"), *key, value);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddComposedData(unsigned char nbSubPairs, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
    if (!logManager->AddComposedData(nbSubPairs, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddComposedData: fail to write (%s:%d)\n"), *key, nbSubPairs);
        return false;
    }
    return true;
}

bool FLogManagerModule::AddArrayData(unsigned char nbSubPairs, const FString& key)
{
    FTCHARToUTF8 KeyUtf8(*key);   // the objects own the converted buffers
    if (!logManager->AddArrayData(nbSubPairs, KeyUtf8.Get())) {
        UE_LOG(LogManagerMsg, Error, TEXT("AddArrayData: fail to write (%s:%d)\n"), *key, nbSubPairs);
        return false;
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// Get a json config file content
// ----------------------------------------------------------------------------------------

// Reads and parses a JSON config file (a JSON array whose first element is an object), retrying a few times because
// the file may have just been written by the writer thread. Returns nullptr on failure.
TSharedPtr<FJsonObject> FLogManagerModule::LoadConfigJson(const FString& filePath)
{
    const int32 maxRetries = 10;
    const float delay = 0.1f; // 100 ms
    int32 attempt = 0;

    // file exists? 
    if (!FPaths::FileExists(filePath))
    {
        UE_LOG(LogManagerMsg, Warning, TEXT("LoadConfigJson: the file (%s) does not exist for now\n"), *filePath);
        return nullptr;
    }
    // Retry loop: the file may be briefly locked if it was just written by CreateNewConfigFile()
    FString fileContent = "";
    while (attempt < maxRetries)
    {
        if (FFileHelper::LoadFileToString(fileContent, *filePath))
            break;

        // wait before retry
        FPlatformProcess::Sleep(delay);
        attempt++;
    }
    // nothing read?
    if (attempt == maxRetries) {
        UE_LOG(LogManagerMsg, Error, TEXT("LoadConfigJson: fail to read file content after %d tries (%s)\n"), maxRetries, *filePath);
        return nullptr;
    }
    else if (fileContent == "") {
        UE_LOG(LogManagerMsg, Error, TEXT("LoadConfigJson: fail to get file content or file is empty (%s)\n"), *filePath);
        return nullptr;
    }
    // Deserialize the JSON content
    // The config file is expected to be a JSON array containing a single object: [{ ... }]
    TArray<TSharedPtr<FJsonValue>> JsonArray;
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(fileContent);
    if (FJsonSerializer::Deserialize(Reader, JsonArray))
    {
        if (JsonArray.Num() == 0) {
            UE_LOG(LogManagerMsg, Error, TEXT("LoadConfigJson: JSON array is empty (%s). The config file is expected to be a JSON array containing a single object: [{ ... }]\n"), *filePath);
            return nullptr;
        }
        else if (JsonArray.Num() > 1) {
            UE_LOG(LogManagerMsg, Warning, TEXT("LoadConfigJson: JSON array has more than one element (%d) in file %s. The config file is expected to be a JSON array containing a single object: [{ ... }]\n"), JsonArray.Num(), *filePath);
        }
        // The first element is the config object (the array is assumed not to be empty)
        TSharedPtr<FJsonObject> Object = JsonArray[0]->AsObject();
        return Object;
    }
    UE_LOG(LogManagerMsg, Error, TEXT("Failed to deserialize JSON data: %s"), *filePath);
    return nullptr;
}


#undef LOCTEXT_NAMESPACE
