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
 * @file LogManagerBPFunctionLibrary.cpp
 * @brief Implementation of the Blueprint Function Library: builds the log entries of the experiment and
 *        forwards them to FLogManagerModule.
 */
#include "LogManagerBPFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "LogManagerModule.h"
#include "LogManagerConstants.h"

// Forwarded to the module.
bool ULogManagerBPFunctionLibrary::StartLogging() {
    return FLogManagerModule::Get().StartLogging();
}

// ----------------------------------------------------------------------------------------
// The Log Functions
// ----------------------------------------------------------------------------------------

// Signals the start of an XP run: a new log file is opened and the XP_START event is added.
// The file stays open: it is closed by WriteLog_XPStop().
bool ULogManagerBPFunctionLibrary::WriteLog_XPStart(float gameTime, FString userId, ESetting currentSetting, FVector startLocation)
{
    if (!IsValidParticipantId(userId)) return false;
    FDateTime date = FDateTime::Now();
    FString error;
    // Build a timestamped file name that encodes the date, time, participant ID, and setting.
    // Format: YYYY-MM-DD_HHhMMmSSs_id<userId>_<setting>.json
    FString filepath = LogManagerConstants::GetBaseLogDirectory() + FString::FromInt(date.GetYear()) + "-" +
        FString::Printf(TEXT("%02d"), date.GetMonth()) + "-" +
        FString::Printf(TEXT("%02d"), date.GetDay()) + "_" +
        FString::Printf(TEXT("%02d"), date.GetHour()) + "h" +
        FString::Printf(TEXT("%02d"), date.GetMinute()) + "m" +
        FString::Printf(TEXT("%02d"), date.GetSecond()) + "s_id" +
        userId + "_" + settingToString(currentSetting) + ".json";
    // Create/Open the file
    if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
    //UE_LOG(LogManagerMsg, Log, TEXT("ULogManagerBPFunctionLibrary: Create file %s\n"), *filepath);
    // Write the XP_START event with 3 top-level fields:
    //   - PlayerId (string)
    //   - CurrentSetting (string)
    //   - StartLocation (composed: x, y, z)
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::XP_START, gameTime, 3)) return false;
    // PlayerId and CurrentSetting
    if (!FLogManagerModule::Get().AddStringData(userId, "PlayerId")) return false;
    if (!FLogManagerModule::Get().AddStringData(settingToString(currentSetting), "CurrentSetting")) return false;
    // StartLocation is written as a nested JSON object with 3 sub-field
    if (!FLogManagerModule::Get().AddComposedData(3, "StartLocation")) return false;
    if (!   FLogManagerModule::Get().AddFloatData(startLocation.X, "x")) return false;
    if (!   FLogManagerModule::Get().AddFloatData(startLocation.Y, "y")) return false;
    if (!   FLogManagerModule::Get().AddFloatData(startLocation.Z, "z")) return false;
    return true;
}

// This event signal the end of an XP run: the event is added and log file is closed. 
bool ULogManagerBPFunctionLibrary::WriteLog_XPStop(float gameTime)
{
    // Write the XP_STOP event with no additional fields.
    // Its presence in the file confirms that the session ended normally.
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::XP_STOP, gameTime, 0)) return false;
    // Close the log file
    if (!FLogManagerModule::Get().CloseJSonFile()) return false;
    return true;
}

// Prepares the next participant: derives its ID from the previous one, cycles the setting, and writes both to
// config.json (a JSON array holding one object) in the log directory.
bool ULogManagerBPFunctionLibrary::CreateNewConfigFile(FString previousUserId, ESetting previousSetting, FString& nextId, ESetting& nextSetting) {
    FDateTime date = FDateTime::Now();
    FString error;
    // Derive the next participant ID from the previous one
    if (!FLogManagerModule::Get().GetNextID(previousUserId, nextId)) return false;
    // Cycle to the next setting in the ESetting enum sequence (wraps around using Count)
    nextSetting = static_cast<ESetting>((static_cast<uint8>(previousSetting) + 1) % static_cast<uint8>(ESetting::Count));
    // The config file is always written at a fixed path and overrides the previous one
    FString filepath = LogManagerConstants::GetBaseLogDirectory() + "config.json";
    // Create/Open the file
    if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
    // Write the config block with 2 fields: 
    if (!FLogManagerModule::Get().BeginConfigData(2)) return false;
    // PlayerId and Setting
    if (!FLogManagerModule::Get().AddStringData(nextId, "PlayerId")) return false;
    if (!FLogManagerModule::Get().AddStringData(settingToString(nextSetting), "Setting")) return false;
    // Close the log file
    if (!FLogManagerModule::Get().CloseJSonFile()) return false;
    return true;
}

// Reads PlayerId and Setting back from config.json.
bool ULogManagerBPFunctionLibrary::GetConfigFileInfos(FString& userId, ESetting& currentSetting) {
    FString filepath = LogManagerConstants::GetBaseLogDirectory() + "config.json";
    // Attempt to load and deserialize the config file (with built-in retry logic)
    TSharedPtr<FJsonObject> jsonObject = FLogManagerModule::Get().LoadConfigJson(filepath);
    if (!jsonObject) {
        //UE_LOG(LogManagerMsg, Error, TEXT("Failed to load config file %s\n"), *filepath);
        return false;
    }
    // Extract the participant ID: it is stored as a string (the decimal text of a 64-bit unsigned integer)
    if (!FLogManagerModule::Get().GetJsonField(jsonObject, "PlayerId", userId)) {
        UE_LOG(LogManagerMsg, Error, TEXT("Failed to get PlayerId in %s\n"), *filepath);
        return false;
    }
    if (!IsValidParticipantId(userId)) {
        UE_LOG(LogManagerMsg, Error, TEXT("Invalid PlayerId in %s\n"), *filepath);
        return false;
    }
    // Extract the setting name and convert it back to the ESetting enum value
    FString settingText;
    if (!FLogManagerModule::Get().GetJsonField(jsonObject, "Setting", settingText)) {
        UE_LOG(LogManagerMsg, Error, TEXT("Failed to get Setting in %s\n"), *filepath);
        return false;
    }
    else {
        currentSetting = stringToSetting(TCHAR_TO_ANSI(*settingText));
    }
    return true;
}

// Writes the start survey in its own file: open the file, write the START_SURVEY event, close the file.
bool ULogManagerBPFunctionLibrary::WriteLog_StartSurvey(float gameTime, FString userId, int evaluation, bool usefulness, FString comment)
{
    if (!IsValidParticipantId(userId)) return false;
    FDateTime date = FDateTime::Now();
    FString error;
    // Build the file path with a "_startSurvey" suffix to distinguish it from XP log files.
    // Format: YYYY-MM-DD_HHhMMmSSs_id<userId>_startSurvey.json
    FString filepath = LogManagerConstants::GetBaseLogDirectory() + FString::FromInt(date.GetYear()) + "-" +
        FString::Printf(TEXT("%02d"), date.GetMonth()) + "-" +
        FString::Printf(TEXT("%02d"), date.GetDay()) + "_" +
        FString::Printf(TEXT("%02d"), date.GetHour()) + "h" +
        FString::Printf(TEXT("%02d"), date.GetMinute()) + "m" +
        FString::Printf(TEXT("%02d"), date.GetSecond()) + "s_id" +
        userId + "_startSurvey.json";
    // Create/Open the file
    if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
    //UE_LOG(LogManagerMsg, Log, TEXT("Create file %s\n"), *filepath);
    // Write the START_SURVEY event with 3 fields: Evaluation, Usefulness, Comment
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::START_SURVEY, gameTime, 3)) return false;
    if (!FLogManagerModule::Get().AddIntData(evaluation, "Evaluation")) return false;
    if (!FLogManagerModule::Get().AddBoolData(usefulness, "Usefulness")) return false;
    if (!FLogManagerModule::Get().AddStringData(comment, "Comment")) return false;
    // Close the log file
    if (!FLogManagerModule::Get().CloseJSonFile()) return false;
    return true;
}

// Adds the FINAL_SURVEY event to the file that is currently open (the file is not closed here).
bool ULogManagerBPFunctionLibrary::WriteLog_FinalSurvey(float gameTime, TMap<FString, FString> questionsAndAnswers)
{
    // Write the FINAL_SURVEY event with a single composed field "Answers"
    // containing one sub-field per question-answer pair.
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::FINAL_SURVEY, gameTime, 1)) return false;
    if (!FLogManagerModule::Get().AddComposedData(questionsAndAnswers.Num(), "Answers")) return false;
    // Each map entry becomes one string field: the question is the field name, the answer is the value.
    for (const auto& Elem : questionsAndAnswers) {
        if (!FLogManagerModule::Get().AddStringData(Elem.Value, Elem.Key)) return false;
    }
    return true;
}

// Adds a CUBE_INTERACTION event to the currently open file.
bool ULogManagerBPFunctionLibrary::WriteLog_CubeInteraction(float gameTime, bool isGrabbed, float timer, int64 distance, FName name)
{
    // Write the CUBE_INTERACTION event with 4 fields:
    //   - IsGrabbed (bool): true = grab, false = release
    //   - Timer (float): seconds elapsed since last interaction with this cube
    //   - Distance (int64): distance in Unreal units between participant and cube
    //   - Name (string): identifier of the cube involved
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::CUBE_INTERACTION, gameTime, 4)) return false;
    if (!FLogManagerModule::Get().AddBoolData(isGrabbed, "IsGrabbed")) return false;
    if (!FLogManagerModule::Get().AddFloatData(timer, "Timer")) return false;
    if (!FLogManagerModule::Get().AddLongLongData(distance, "Distance")) return false;
    if (!FLogManagerModule::Get().AddStringData(name.ToString(), "Name")) return false;
    return true;
}

// Adds a BOX_EVENT event to the currently open file.
bool ULogManagerBPFunctionLibrary::WriteLog_BoxEvent(float gameTime, int32 number, FVector location, bool inside)
{
    // Write the BOX_EVENT event with 3 fields:
    //   - Number (uint32): index of the box/zone that triggered the event
    //   - Location (composed: x, y, z): world-space position of the zone
    //   - Inside (bool): true = participant entered the zone, false = exited
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::BOX_EVENT, gameTime, 3)) return false;
    if (!FLogManagerModule::Get().AddUIntData(static_cast<uint32>(number), "Number")) return false;
    // Location is written as a nested JSON object with 3 sub-fields
    if (!FLogManagerModule::Get().AddComposedData(3, "Location")) return false;
    if (!FLogManagerModule::Get().AddFloatData(location.X, "x")) return false;
    if (!FLogManagerModule::Get().AddFloatData(location.Y, "y")) return false;
    if (!FLogManagerModule::Get().AddFloatData(location.Z, "z")) return false;
    if (!FLogManagerModule::Get().AddBoolData(inside, "Inside")) return false;
    return true;
}








    //-------------------------------------------------------------------------
    // For performance test only
    //-------------------------------------------------------------------------

// Performance benchmark: opens the benchmark file and writes the PERF_START event.
bool ULogManagerBPFunctionLibrary::WriteLog_Perf_Start(float gameTime)
{
    FDateTime date = FDateTime::Now();
    FString error;
    // The benchmark output file has a fixed name: it is overwritten at each run
    FString filepath = LogManagerConstants::GetBaseLogDirectory() + "LogManager_performance_test.json";
    // Create/Open the file
    if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
    // Write PERF_START event with 0 fields
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::PERF_START, gameTime, 0)) return false;
    return true;
}

// Performance benchmark of the plugin: writes one PERF_TEST event and measures the time spent writing it.
// The static counters accumulate the measurements between calls (benchmark only: not reentrant).
bool ULogManagerBPFunctionLibrary::WriteLog_Perf_test(float gameTime, int logPerFrame, float deltaTime, int logNum)
{
    static int countBlocs = 1;
    static int countLogs = 0;
    static double Total = 0;
    if (logNum == 1) {
        Total = 0; // reset total duration at the beginning of the test
        countLogs = 0;
    }

    // Log logNum/logPerFrame
    double Start = FPlatformTime::Seconds();
    // Write PERF_TEST event with 3 top-level fields:
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::PERF_TEST, gameTime, 3)) return false;
    if (!FLogManagerModule::Get().AddIntData(logPerFrame, "logPerFrame")) return false;
    if (!FLogManagerModule::Get().AddFloatData(deltaTime, "deltaTime")) return false;
    if (!FLogManagerModule::Get().AddIntData(logNum, "numLog")) return false;

    double End = FPlatformTime::Seconds();
    Total += (End - Start);  
    ++countLogs;

    // end of a block of tests: compute and log the average duration per log entry for this bloc
    if (logNum == logPerFrame) {
        double AvgMs = (Total / logPerFrame) * 1000.0; // ms
        FDateTime date = FDateTime::Now();
        UE_LOG(LogManagerMsg, Log, TEXT("Performance result PLUGIN: gametime=%f unixTime=%d unixMs=%d frame=%d logPerFrame=%d realLogPerFrame=%d DurationPerLog=%f count=%d\n"), gameTime, date.ToUnixTimestamp(), date.GetMillisecond(), (uint64)GFrameNumber, logPerFrame, countLogs, AvgMs, countBlocs++);
    }
    return true;
}

// Performance benchmark: writes the PERF_STOP event and closes the benchmark file.
bool ULogManagerBPFunctionLibrary::WriteLog_Perf_Stop(float gameTime)
{
    // Write PERF_STOP event (no data field)
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::PERF_STOP, gameTime, 0)) return false;
    // Close the log file
    if (!FLogManagerModule::Get().CloseJSonFile()) return false;
    return true;
}

// Reference benchmark: same measurement as WriteLog_Perf_test(), but the entry is written with UE_LOG.
void ULogManagerBPFunctionLibrary::WriteLog_Perf_UE_LOG(float gameTime, int logPerFrame, float deltaTime, int logNum)
{
    static int countBlocs = 1;
    static int countLogs = 0;
    static double Total = 0;
    if (logNum == 1) {
        Total = 0; // reset total duration at the beginning of the test
        countLogs = 0;
    }

    // Log logNum/logPerFrame
    double Start = FPlatformTime::Seconds();
    FDateTime now = FDateTime::Now();
    UE_LOG(LogManagerMsg, Log, TEXT("Performance test: gametime=%f unixTime=%d unixMs=%d frame=%d logPerFrame=%d deltaTime=%f numLog=%d\n"), gameTime, now.ToUnixTimestamp(), now.GetMillisecond(), (uint64)GFrameNumber, logPerFrame, deltaTime, logNum);
    double End = FPlatformTime::Seconds();
    Total += (End - Start);
    ++countLogs;

    // end of a block of tests: compute and log the average duration per log entry for this bloc
    if (logNum == logPerFrame) {
        double AvgMs = (Total / logPerFrame) * 1000.0; // ms
        FDateTime date = FDateTime::Now();
        UE_LOG(LogManagerMsg, Log, TEXT("Performance result UE_LOG: gametime=%f unixTime=%d unixMs=%d frame=%d logPerFrame=%d realLogPerFrame=%d DurationPerLog=%f count=%d\n"), gameTime, date.ToUnixTimestamp(), date.GetMillisecond(), (uint64)GFrameNumber, logPerFrame, countLogs, AvgMs, countBlocs++);
    }
}

// Reads the benchmark settings from the command line (-LogBenchmark=, -LogPerFrame=, -TestDuration=).
// Returns false if -LogBenchmark is missing; uniqTest is true only if -LogPerFrame and -TestDuration are both given.
bool ULogManagerBPFunctionLibrary::GetLogBenchmarkMode(bool& uniqTest, bool& withPlugin, int& logPerFrame, float& testDuration)
{
    FString Mode;
    bool success = true;
    uniqTest = true;
    // mode can be specified via command line argument -LogBenchmark=LogManager or -LogBenchmark=UE_LOG
    if (FParse::Value(FCommandLine::Get(), TEXT("LogBenchmark="), Mode))
    {
        UE_LOG(LogManagerMsg, Warning, TEXT("LogBenchmark mode specified: %s"), *Mode);
        if (Mode.Equals(TEXT("LogManager"), ESearchCase::IgnoreCase)) withPlugin = true;
        else if (Mode.Equals(TEXT("UE_LOG"), ESearchCase::IgnoreCase)) withPlugin = false;
    }
    else {
        success = false;
        UE_LOG(LogManagerMsg, Warning, TEXT("Invalid LogBenchmark mode specified: %s. Valid options are 'LogManager' or 'UE_LOG'."), *Mode);
    }
    // Number of log entries per frame can be specified via command line argument LogPerFrame=<number>
    if (!FParse::Value(FCommandLine::Get(), TEXT("LogPerFrame="), logPerFrame))
    {
        uniqTest = false;
        UE_LOG(LogManagerMsg, Warning, TEXT("Invalid LogPerFrame value specified. A group of tests will be done."));
    } else UE_LOG(LogManagerMsg, Warning, TEXT("LogPerFrame value specified: %d"), logPerFrame);
    // Test duration can be specified via command line argument TestDuration=<seconds>
    if (!FParse::Value(FCommandLine::Get(), TEXT("TestDuration="), testDuration))
    {
        uniqTest = false;
        UE_LOG(LogManagerMsg, Warning, TEXT("Invalid TestDuration value specified. A group of tests will be done."));
    }
    else UE_LOG(LogManagerMsg, Warning, TEXT("TestDuration value specified: %f"), testDuration);
    return success;
}
