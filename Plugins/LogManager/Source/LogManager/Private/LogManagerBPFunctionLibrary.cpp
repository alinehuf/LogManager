// =============================================================================
// LogManagerBPFunctionLibrary.cpp
// LogManager Plugin for Unreal Engine 5
//
// Copyright (c) 2025 AIPIC Team, Research Center of Saint-Cyr Coetquidan
// All rights reserved.
//
// This file is part of the LogManager Plugin, licensed under the
// Creative Commons Attribution-NonCommercial 4.0 International License
// (CC BY-NC 4.0) with additional terms for software usage.
//
// You are free to:
//   - Share: copy and redistribute the material in any medium or format
//   - Adapt: remix, transform, and build upon the material
//
// Under the following terms:
//   - Attribution: You must give appropriate credit to the AIPIC Team,
//     Research Center of Saint-Cyr Coetquidan, provide a link to the license,
//     and indicate if changes were made.
//   - NonCommercial: You may not use the material for commercial purposes.
//
// Additional Terms for Software Usage:
//   - This plugin may be integrated into Unreal Engine projects for research,
//     educational, and non-commercial purposes only.
//   - Any derivative work or project using this plugin must retain this header
//     and provide attribution in accompanying documentation.
//   - Redistribution of this plugin, modified or unmodified, must preserve
//     this license header and must not be sold or sublicensed.
//
// Full license text: https://creativecommons.org/licenses/by-nc/4.0/legalcode
//
// For commercial licensing inquiries, contact:
//   AIPIC Team - Research Center of Saint-Cyr Coetquidan
// =============================================================================

#include "LogManagerBPFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "LogManagerModule.h"
#include "LogManagerConstants.h"

bool ULogManagerBPFunctionLibrary::RequestShutdown() {
	FLogManagerModule::Get().RequestShutdown();
}

bool ULogManagerBPFunctionLibrary::IsShutdownFinished()
{
	return FLogManagerModule::Get().IsShutdownFinished();
}

// ----------------------------------------------------------------------------------------
// The Log Functions
// ----------------------------------------------------------------------------------------

// This event signals the start of an XP run: a file is open and the start event is added
bool ULogManagerBPFunctionLibrary::WriteLog_XPStart(float gameTime, int64 userId, ESetting currentSetting, FVector startLocation)
{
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
		LexToString((uint64)userId) + "_" + settingToString(currentSetting) + ".json";
	// Create/Open the file
	if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
	//UE_LOG(LogManagerMsg, Log, TEXT("ULogManagerBPFunctionLibrary: Create file %s\n"), *filepath);
	// Write the XP_START event with 3 top-level fields:
	//   - PlayerId (uint64)
	//   - CurrentSetting (string)
	//   - StartLocation (composed: x, y, z)
	if (!FLogManagerModule::Get().BeginLogEntry(EEvent::XP_START, gameTime, 3)) return false;
	// PlayerId and CurrentSetting
	if (!FLogManagerModule::Get().AddULongLongData((uint64)userId, "PlayerId")) return false;
	if (!FLogManagerModule::Get().AddStringData(settingToString(currentSetting), "CurrentSetting")) return false;
	// StartLocation is written as a nested JSON object with 3 sub-field
	if (!FLogManagerModule::Get().AddComposedData(3, "StartLocation")) return false;
	if (!	FLogManagerModule::Get().AddFloatData(startLocation.X, "x")) return false;
	if (!	FLogManagerModule::Get().AddFloatData(startLocation.Y, "y")) return false;
	if (!	FLogManagerModule::Get().AddFloatData(startLocation.Z, "z")) return false;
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

bool ULogManagerBPFunctionLibrary::CreateNewConfigFile(int64 previousUserId, ESetting previousSetting, int64& nextId, ESetting& nextSetting) {
	FDateTime date = FDateTime::Now();
	FString error;
	// Derive the next participant ID from the previous one
	nextId = FLogManagerModule::Get().GetNextID(previousUserId);
	// Cycle to the next setting in the ESetting enum sequence (wraps around using Count)
	nextSetting = static_cast<ESetting>((static_cast<uint8>(previousSetting) + 1) % static_cast<uint8>(ESetting::Count));
	// The config file is always written at a fixed path and overrides the previous one
	FString filepath = LogManagerConstants::GetBaseLogDirectory() + "config.json";
	// Create/Open the file
	if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
	//UE_LOG(LogManagerMsg, Log, TEXT("Create file %s\n"), *filepath);
	// Write the config block with 2 fields: 
	if (!FLogManagerModule::Get().BeginConfigData(2)) return false;
	// PlayerId and Setting
	if (!FLogManagerModule::Get().AddULongLongData((uint64)nextId, "PlayerId")) return false;
	if (!FLogManagerModule::Get().AddStringData(settingToString(nextSetting), "Setting")) return false;
	// Close the log file
	if (!FLogManagerModule::Get().CloseJSonFile()) return false;
	return true;
}

bool ULogManagerBPFunctionLibrary::GetConfigFileInfos(int64& userId, ESetting& currentSetting) {
	FString filepath = LogManagerConstants::GetBaseLogDirectory() + "config.json";
	// Attempt to load and deserialize the config file (with built-in retry logic)
	TSharedPtr<FJsonObject> jsonObject = FLogManagerModule::Get().LoadConfigJson(filepath);
	if (!jsonObject) {
		UE_LOG(LogManagerMsg, Error, TEXT("Failed to load config file %s\n"), *filepath);
		return false;
	}
	// Extract the participant ID (stored as uint64, read back as int64)
	if (!FLogManagerModule::Get().GetJsonField(jsonObject, "PlayerId", userId)) {
		UE_LOG(LogManagerMsg, Error, TEXT("Failed to get user id in %s\n"), *filepath);
		return false;
	}
	// Extract the setting name and convert it back to the ESetting enum value
	FString settingText;
	if (!FLogManagerModule::Get().GetJsonField(jsonObject, "Setting", settingText)) {
		UE_LOG(LogManagerMsg, Error, TEXT("Failed to get setting in %s\n"), *filepath);
		return false;
	}
	else {
		currentSetting = stringToSetting(TCHAR_TO_ANSI(*settingText));
	}
	return true;
}

bool ULogManagerBPFunctionLibrary::WriteLog_StartSurvey(float gameTime, int64 userId, int evaluation, bool usefullness, FString comment)
{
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
		LexToString((uint64)userId) + "_startSurvey.json";
	// Create/Open the file
	if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
	//UE_LOG(LogManagerMsg, Log, TEXT("Create file %s\n"), *filepath);
	// Write the START_SURVEY event with 3 fields: Evaluation, Usefulness, Comment
	if (!FLogManagerModule::Get().BeginLogEntry(EEvent::START_SURVEY, gameTime, 3)) return false;
	if (!FLogManagerModule::Get().AddIntData(evaluation, "Evaluation")) return false;
	if (!FLogManagerModule::Get().AddBoolData(usefullness, "Usefullness")) return false;
	if (!FLogManagerModule::Get().AddStringData(comment, "Comment")) return false;
	// Close the log file
	if (!FLogManagerModule::Get().CloseJSonFile()) return false;
	return true;
}

bool ULogManagerBPFunctionLibrary::WriteLog_FinalSurvey(float gameTime, TMap<FString, FString> questionsAndAnswers)
{
	// Write the FINAL_SURVEY event with a single composed field "Answers"
	// containing one sub-field per question-answer pair.
	if (!FLogManagerModule::Get().BeginLogEntry(EEvent::FINAL_SURVEY, gameTime, 1)) return false;
	if (!FLogManagerModule::Get().AddComposedData(questionsAndAnswers.Num(), "Answers")) return false;
	for (const auto& Elem : questionsAndAnswers) {
		if (!FLogManagerModule::Get().AddStringData(Elem.Key, Elem.Value)) return false;
	}
	return true;
}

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


/**
 * For performance test only
 */
bool ULogManagerBPFunctionLibrary::WriteLog_Perf_Start(float gameTime)
{
	FDateTime date = FDateTime::Now();
	FString error;
	// Build a timestamped file name that encodes the date, time, participant ID, and setting.
	// Format: LogManager_logPerFrame_N.json
	FString filepath = LogManagerConstants::GetBaseLogDirectory() + "LogManager_performance_test.json";
	// Create/Open the file
	if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;
	// Write PERF_START event with 0 fields
	if (!FLogManagerModule::Get().BeginLogEntry(EEvent::PERF_START, gameTime, 0)) return false;
	return true;
}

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

	// end of a bloc of tests: compute and log the average duration per log entry for this bloc
	if (logNum == logPerFrame) {
		double AvgMs = (Total / logPerFrame) * 1000.0; // ms
		FDateTime date = FDateTime::Now();
		UE_LOG(LogManagerMsg, Log, TEXT("Performance result PLUGIN: gametime=%f unixTime=%d unixMs=%d frame=%d logPerFrame=%d realLogPerFrame=%d DurationPerLog=%f count=%d\n"), gameTime, date.ToUnixTimestamp(), date.GetMillisecond(), (uint64)GFrameNumber, logPerFrame, countLogs, AvgMs, countBlocs++);
	}
	return true;
}

bool ULogManagerBPFunctionLibrary::WriteLog_Perf_Stop(float gameTime)
{
	// Write PERF_STOP event with 3 top-level fields:
	if (!FLogManagerModule::Get().BeginLogEntry(EEvent::PERF_STOP, gameTime, 0)) return false;
	// Close the log file
	if (!FLogManagerModule::Get().CloseJSonFile()) return false;
	return true;
}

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

	// end of a bloc of tests: compute and log the average duration per log entry for this bloc
	if (logNum == logPerFrame) {
		double AvgMs = (Total / logPerFrame) * 1000.0; // ms
		FDateTime date = FDateTime::Now();
		UE_LOG(LogManagerMsg, Log, TEXT("Performance result UE_LOG: gametime=%f unixTime=%d unixMs=%d frame=%d logPerFrame=%d realLogPerFrame=%d DurationPerLog=%f count=%d\n"), gameTime, date.ToUnixTimestamp(), date.GetMillisecond(), (uint64)GFrameNumber, logPerFrame, countLogs, AvgMs, countBlocs++);
	}
}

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
