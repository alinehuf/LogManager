// =============================================================================
// LogManager.cpp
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

#include "LogManagerModule.h"
#include "Modules/ModuleManager.h"
#include "Interfaces/IPluginManager.h"
#include "HAL/PlatformProcess.h"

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
// Start / Stop the module (init/stop the thirdparty DLL and manage the handles)
// ----------------------------------------------------------------------------------------

void FLogManagerModule::StartupModule()
{
	// This code will execute after your module is loaded into memory; the exact timing is specified in the .uplugin file per-module

	// Path to your log directory
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
	FString baseDirectory = LogManagerConstants::GetBaseLogDirectory();
	// Directory Exists?
	if (!platformFile.DirectoryExists(*baseDirectory))
	{
		// Create the full directory tree if it doesn't exist yet
		platformFile.CreateDirectoryTree(*baseDirectory);
	}
	// Initialize the LogManager instance
	logManager = MakeUnique<LogManager>();
	logManager->Init(LogManagerConstants::GetBufferConfig());
}

void FLogManagerModule::ShutdownModule()
{
	// This function may be called during shutdown to clean up your module.
	// For modules that support dynamic reloading,
	// we call this function before unloading the module.
	if (!logManager->RequestShutdown()) {
		UE_LOG(LogManagerMsg, Error, TEXT("FLogManagerModule: error while requesting shutdown"));
	}
	while(!logManager->IsShutdownFinished()) {
		FPlatformProcess::Sleep(0.1f);
	}
}

bool FLogManagerModule::RequestShutdown() {
	return logManager->RequestShutdown();
}
bool FLogManagerModule::IsShutdownFinished() const {
	return logManager->IsShutdownFinished();
}

// ----------------------------------------------------------------------------------------
// Helper functions
// ----------------------------------------------------------------------------------------

/**
 * Uses Unreal's reflection system (StaticEnum) to retrieve the string name
 * of an EEvent value. Returns "?" if the enum metadata is unavailable.
 */
FString eventToString(EEvent event) {
	const UEnum* Enum = StaticEnum<EEvent>();
	if (!Enum) return "?";
	return Enum->GetNameStringByValue((int64)event);
}

/**
 * Uses Unreal's reflection system (StaticEnum) to retrieve the string name
 * of an ESetting value. Returns "?" if the enum metadata is unavailable.
 */
FString settingToString(ESetting setting) {
	const UEnum* Enum = StaticEnum<ESetting>();
	if (!Enum) return "?";
	return Enum->GetNameStringByValue((int64)setting);
}

/**
 * Converts a C-string (ANSI) back to an ESetting enum value.
 * The string must match one of the enum entry names exactly (as returned by settingToString).
 * Falls back to the first enum value (index 0) on null input, unknown string, or missing enum.
 */
ESetting stringToSetting(const char* str)
{
	if (!str) return static_cast<ESetting>(0); // ou une valeur par défaut
	// Convertir le const char* en FString
	FString strF = UTF8_TO_TCHAR(str);
	// Récupérer la UEnum correspondant à ton enum
	const UEnum* EnumPtr = StaticEnum<ESetting>();
	if (!EnumPtr) return static_cast<ESetting>(0);
	// Convertir le FString en valeur enum
	int64 enumValue = EnumPtr->GetValueByName(FName(*strF));
	if (enumValue == INDEX_NONE)
		return static_cast<ESetting>(0);
	return static_cast<ESetting>(enumValue);
}

// ----------------------------------------------------------------------------------------
// Manage id for current user
// ----------------------------------------------------------------------------------------

long long FLogManagerModule::GetNextID(long long OriginalId)
{
	return logManager->GetNextID(OriginalId);
}

// ----------------------------------------------------------------------------------------
// Open/Close a log file
// ----------------------------------------------------------------------------------------

bool FLogManagerModule::OpenNewJSonFile(FString& filepath)
{
	if (!logManager->OpenNewJsonFile(filepath)) {
		UE_LOG(LogManagerMsg, Error, TEXT("FLogManagerModule: Fail to open %s for writing"), *filepath);
		return false;
	}
	//UE_LOG(LogManagerMsg, Warning, TEXT("open %s for writing logs"), *filepath);
	return true;
}

bool FLogManagerModule::CloseJSonFile()
{
	if (!logManager->CloseJSonFile()) {
		UE_LOG(LogManagerMsg, Error, TEXT("FLogManagerModule: fail to close current file \n"));
		return false;
	}
	//UE_LOG(LogManagerMsg, Warning, TEXT("FLogManagerModule:	current file closed\n"));
	return true;
}

// ----------------------------------------------------------------------------------------
// Helper functions to start a log entry or a config data block
// ----------------------------------------------------------------------------------------

bool FLogManagerModule::BeginLogEntry(EEvent ename, float gameTime, int nbFields)
{
	// Register a log entry for the current event
	// Capture the current wall-clock timestamp alongside the in-game time
	FDateTime date = FDateTime::Now();
	FString EventStr = eventToString(ename);
	FTCHARToUTF8 Converted(*EventStr); // persistant convertion
	const char* EventAnsi = Converted.Get();

	if (!logManager->AddComposedData(6)) {
		UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to start entry composed of 6 fields\n"));
		return false;
	}
	if (!logManager->AddStringData(EventAnsi, "event")) {
		UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to write (\"event\": %s)\n"), UTF8_TO_TCHAR(EventAnsi));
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
	if (!logManager->AddLongLongData((uint64)GFrameNumber, "unixTimeSeconds")) {
		UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to write (\"unixTimeSeconds\": %lld)\n"), (uint64)GFrameNumber);
		return false;
	}
	if (!logManager->AddComposedData(nbFields, "data")) {
		UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to start entry data composed of %d fields\n"), nbFields);
		return false;
	}
	return true;
}

bool FLogManagerModule::BeginConfigData(int nbFields) {
	if (!logManager->AddComposedData(nbFields)) {
		UE_LOG(LogManagerMsg, Error, TEXT("BeginLogEntry: fail to start entry composed of %d fields\n"), nbFields);
		return false;
	}
	return true;
}


// ----------------------------------------------------------------------------------------
// Add data to a log entry
// ----------------------------------------------------------------------------------------

bool FLogManagerModule::AddStringData(const FString& value, const FString& key)
{
	if (!logManager->AddStringData(TCHAR_TO_ANSI(*value), TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddStringData: fail to write (%s:%s)\n"), UTF8_TO_TCHAR(*key), UTF8_TO_TCHAR(*value));
		return false;
	}
	return true;
}

bool FLogManagerModule::AddIntData(int value, const FString& key)
{
	if (!logManager->AddIntData(value, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddIntData: fail to write (%s:%d)\n"), UTF8_TO_TCHAR(*key), value);
		return false;
	}
	return true;
}

bool FLogManagerModule::AddFloatData(float value, const FString& key)
{
	if (!logManager->AddFloatData(value, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddFloatData: fail to write (%s:%f)\n"), UTF8_TO_TCHAR(*key), value);
		return false;
	}
	return true;
}

bool FLogManagerModule::AddBoolData(bool value, const FString& key)
{
	if (!logManager->AddBoolData(value, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddBoolData: fail to write (%s:%d)\n"), UTF8_TO_TCHAR(*key), value);
		return false;
	}
	return true;
}

bool FLogManagerModule::AddUIntData(unsigned int value, const FString& key)
{
	if (!logManager->AddUIntData(value, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddUIntData: fail to write (%s:%u)\n"), UTF8_TO_TCHAR(*key), value);
		return false;
	}
	return true;
}

bool FLogManagerModule::AddLongLongData(signed long long value, const FString& key)
{
	if (!logManager->AddLongLongData(value, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddLongLongData: fail to write (%s:%lld)\n"), UTF8_TO_TCHAR(*key), value);
		return false;
	}
	return true;
}

bool FLogManagerModule::AddULongLongData(unsigned long long value, const FString& key)
{
	if (!logManager->AddULongLongData(value, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddULongLongData: fail to write (%s:%lld)\n"), UTF8_TO_TCHAR(*key), value);
		return false;
	}
	return true;
}

bool FLogManagerModule::AddComposedData(unsigned int nbSubPairs, const FString& key)
{
	if (!logManager->AddComposedData(nbSubPairs, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddComposedData: fail to write (%s:%d)\n"), UTF8_TO_TCHAR(*key), nbSubPairs);
		return false;
	}
	return true;
}

bool FLogManagerModule::AddArrayData(unsigned int nbSubPairs, const FString& key)
{
	if (!logManager->AddArrayData(nbSubPairs, TCHAR_TO_ANSI(*key))) {
		UE_LOG(LogManagerMsg, Error, TEXT("AddArrayData: fail to write (%s:%d)\n"), UTF8_TO_TCHAR(*key), nbSubPairs);
		return false;
	}
	return true;
}

// ----------------------------------------------------------------------------------------
// Get a json config file content
// ----------------------------------------------------------------------------------------

TSharedPtr<FJsonObject> FLogManagerModule::LoadConfigJson(const FString& filePath)
{
	const int32 maxRetries = 10;
	const float delay = 0.1f; // 100 ms
	int32 attempt = 0;

	// file exists? 
	if (!FPaths::FileExists(filePath))
	{
		UE_LOG(LogManagerMsg, Error, TEXT("LoadConfigJson: the file (%s) does not exist\n"), *filePath);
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
		TSharedPtr<FJsonObject> Object = JsonArray[0]->AsObject();
		return Object;
	}
	UE_LOG(LogManagerMsg, Error, TEXT("Failed to deserialize JSON data: %s"), *filePath);
	return nullptr;
}


#undef LOCTEXT_NAMESPACE
