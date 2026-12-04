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
 * @file LogManagerBPFunctionLibrary.h
 * @brief Blueprint Function Library exposing the LogManager logging operations to Blueprints.
 *
 * ULogManagerBPFunctionLibrary is the Blueprint-facing API of the LogManager plugin. It provides static
 * functions callable from both C++ and Unreal Engine Blueprints, grouped under the "LOGLibrary" category in
 * the Blueprint editor (except StartLogging(), which has no category).
 * 
 * WARNING: LogManager is not intended for multiplayer use. It is designed for single-player experiments 
 *          where a single participant's actions are logged.
 *
 * Each function delegates its work to FLogManagerModule, which forwards it to the logging core: entries are
 * serialized into pre-allocated buffers on the calling (game) thread and written to JSON files by a dedicated
 * writer thread, so these functions never wait for disk I/O.
 *
 * Typical usage flow in a Blueprint session:
 *   0. StartLogging()            - ensure the logging core is running (optional, done automatically when a file is opened)
 *   1. GetConfigFileInfos()      - read the current participant ID and XP setting
 *   2. WriteLog_StartSurvey()    - record the pre-XP survey in a separate file
 *                                  (only once per participant)
 *   3. WriteLog_XPStart()        - open a new log file and record the XP start event
 *   4. WriteLog_CubeInteraction() / WriteLog_BoxEvent() - record in-session events
 *   5. WriteLog_FinalSurvey()    - append the final survey answers to the current (still open) file
 *   6. WriteLog_XPStop()         - record the XP end event and close the log file
 *   7. Loop steps 3 to 6 with the same participant, or call
 *      CreateNewConfigFile()     - derive the next participant ID and cycle the setting
 *   8. StopLogging()             - (see StopLoggingAsyncAction.h) request the logging core to shut down (optional, done automatically at game exit)
 * All functions return false when an entry could not be written (see the LogManagerMsg log category).
 */

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LogManagerBPFunctionLibrary.generated.h"

/**
 * Static Blueprint-callable functions to write the experiment logs (see the file description for the
 * typical call sequence), plus a few functions used for performance benchmarks.
 */
UCLASS()
class LOGMANAGER_API ULogManagerBPFunctionLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
        /** Requests start of the logging core (buffers + writer thread) if it is not running. Safe to call repeatedly.
		 * Can be omitted, as the core is started automatically when a file is open for writing (OpenNewJSonFile).
         * @return True if the core is running on return. */
    UFUNCTION(BlueprintCallable)
    static bool StartLogging();

        /**
         * Records the start of an XP (experiment) run.
         * Creates and opens a new timestamped JSON log file in the log directory, then writes an XP_START event
         * with three data fields: PlayerId (string: the decimal participant ID), CurrentSetting (string) and StartLocation (x, y, z).
         *
         * File naming convention: `YYYY-MM-DD_HHhMMmSSs_id<userId>_<setting>.json`
         *
         * @param gameTime         In-game time (seconds) at the moment of the XP start.
         * @param userId           Unique identifier of the current participant: the decimal text of an unsigned 64-bit
         *                         integer (see IsValidParticipantId()); the call fails if it is invalid.
         * @param currentSetting   Current experiment condition (table position).
         * @param startLocation    World-space position of the player at XP start.
         * @return                 True if the file was opened and the event written, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "XP Start"), Category = "LOGLibrary")
    static bool WriteLog_XPStart(float gameTime, FString userId, ESetting currentSetting, FVector startLocation);

        /**
         * Records the end of an XP (experiment) run.
         * Writes an XP_STOP event to the currently open log file (no data field), then closes the file.
         * The presence of this event in the file confirms that the XP session completed normally.
         *
         * @param gameTime  In-game time (seconds) at the moment of the XP stop.
         * @return          True if the event was written and the file closed, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "XP Stop"), Category = "LOGLibrary")
    static bool WriteLog_XPStop(float gameTime);

        /**
         * Creates a new config.json file in the log directory (replacing the previous one) with the next participant
         * ID and the next experiment setting: a JSON array holding one object with the fields PlayerId and Setting.
         * The next participant ID is derived from the previous one via GetNextID() (a deterministic pseudo-random
         * value, not a sequential increment). The setting cycles through all ESetting values in order (wraps around
         * using ESetting::Count).
         *
         * This function should be called between each XP session to prepare for the next participant. The file is
         * written asynchronously by the writer thread; GetConfigFileInfos() retries reading it for a short time.
         *
         * @param previousUserId    ID of the participant who just completed the XP (decimal text, see IsValidParticipantId());
         *                         an empty string is accepted and starts the sequence.
         * @param previousSetting   Setting used during the just-completed XP.
         * @param nextId            [out] Generated ID for the next participant (decimal text).
         * @param nextSetting       [out] Setting to be used for the next participant.
         * @return                  True if the config file was written; false if previousUserId is invalid or if the file
         *                         could not be written.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Create Config File"), Category = "LOGLibrary")
    static bool CreateNewConfigFile(FString previousUserId, ESetting previousSetting, FString& nextId, ESetting& nextSetting);

        /**
         * Reads the current participant ID and experiment setting from the config.json file.
         * Should be called at the beginning of a session to initialize the XP parameters.
         *
         * @note The participant ID is stored as a string in config.json, so that it is never altered by a floating-point
         *       conversion. It must be a valid ID (see IsValidParticipantId()).
         *
         * @param userId           [out] Participant ID read from the config file.
         * @param currentSetting   [out] Experiment setting read from the config file.
         * @return                 True if the config file was successfully read and parsed and holds a valid participant ID,
         *                        false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Get Config File Infos"), Category = "LOGLibrary")
    static bool GetConfigFileInfos(FString& userId, ESetting& currentSetting);

        /**
         * Records the start-of-XP survey results in a dedicated log file.
         * Creates and opens a new timestamped JSON file whose name contains the participant ID and "_startSurvey",
         * writes a START_SURVEY event (fields Evaluation, Usefulness and Comment), then closes the file.
         *
         * File naming convention: `YYYY-MM-DD_HHhMMmSSs_id<userId>_startSurvey.json`
         *
         * @param gameTime     In-game time (seconds) at the moment the survey was submitted.
         * @param userId       Unique identifier of the current participant (decimal text, see IsValidParticipantId());
         *                     the call fails if it is invalid.
         * @param evaluation   Participant's self-evaluation score (numeric rating).
         * @param usefulness   Whether the participant found the XP setup useful (true/false).
         * @param comment      Free-text comment provided by the participant.
         * @return             True if the file was written and closed, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Start Survey"), Category = "LOGLibrary")
    static bool WriteLog_StartSurvey(float gameTime, FString userId, int evaluation, bool usefulness, FString comment);

        /**
         * Records the final survey answers in the currently open log file.
         * Writes a FINAL_SURVEY event containing a nested JSON object "Answers" with one string field per map entry (the question is the field name, the answer is the value).
         * The log file must already be open (e.g. from a prior WriteLog_XPStart() call); it is not closed by this
         * function, so WriteLog_XPStop() must be called afterwards.
         * @note The questions are written as JSON field names: they are neither JSON-escaped nor converted to UTF-8
         *       (TCHAR_TO_ANSI is used), so they should be plain text without quotes or backslashes. The answers are
         *       escaped and may contain any text.
         *
         * @param gameTime             In-game time (seconds) at the moment the survey was submitted.
         * @param questionsAndAnswers  Map of question strings (used as field names) to their answer strings (written as values).
         * @return                     True if the event was written, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Final Survey"), Category = "LOGLibrary")
    static bool WriteLog_FinalSurvey(float gameTime, TMap<FString, FString> questionsAndAnswers);

        /**
         * Records a participant interaction with a grabbable cube object.
         * Writes a CUBE_INTERACTION event to the currently open log file, with the fields IsGrabbed, Timer,
         * Distance and Name.
         *
         * @param gameTime   In-game time (seconds) at the moment of the interaction.
         * @param isGrabbed  True if the cube was grabbed, false if it was released.
         * @param timer      Duration (in seconds) since the last interaction with this cube.
         * @param distance   Distance (in Unreal units) between the participant and the cube.
         * @param name       Identifier name of the cube object involved in the interaction.
         * @return           True if the event was written, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Cube Interaction"), Category = "LOGLibrary")
    static bool WriteLog_CubeInteraction(float gameTime, bool isGrabbed, float timer, int64 distance, FName name);

        /**
         * Records a participant entering or exiting a defined spatial zone (box trigger).
         * Writes a BOX_EVENT event to the currently open log file, with the fields Number, Location (x, y, z)
         * and Inside.
         *
         * @param gameTime  In-game time (seconds) at the moment of the box event.
         * @param number    Index or identifier of the box/zone that triggered the event.
         * @param location  World-space position of the box trigger at the time of the event.
         * @param inside    True if the participant entered the zone, false if they exited it.
         * @return          True if the event was written, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Box Event"), Category = "LOGLibrary")
    static bool WriteLog_BoxEvent(float gameTime, int32 number, FVector location, bool inside);

    //-------------------------------------------------------------------------
    // For performance test only
    //-------------------------------------------------------------------------

        /**
         * Performance benchmark, step 1: opens the benchmark output file (LogManager_performance_test.json in the
         * log directory) and writes a PERF_START event. For performance tests only.
         *
         * @param gameTime  In-game time (seconds) at the start of the test.
         * @return          True if the file was opened and the event written, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Performance test Start"), Category = "LOGLibrary")
    static bool WriteLog_Perf_Start(float gameTime);

        /**
         * Performance benchmark, step 2: writes one PERF_TEST event (fields logPerFrame, deltaTime and numLog) and
         * measures the time spent doing so. When logNum equals logPerFrame (last log of the frame), the average
         * duration per log entry measured since logNum == 1 is reported through UE_LOG. For performance tests only.
         * The measurement accumulators are static: the function is not reentrant.
         *
         * @param gameTime    In-game time (seconds) of the log.
         * @param logPerFrame Number of log entries written per frame in this test.
         * @param deltaTime   Duration of the current frame (seconds).
         * @param logNum      Rank of this log within the current frame, starting at 1.
         * @return            True if the event was written, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Performance test"), Category = "LOGLibrary")
    static bool WriteLog_Perf_test(float gameTime, int logPerFrame, float deltaTime, int logNum);
    
        /**
         * Performance benchmark, step 3: writes a PERF_STOP event and closes the benchmark file.
         * For performance tests only.
         *
         * @param gameTime  In-game time (seconds) at the end of the test.
         * @return          True if the event was written and the file closed, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Performance test Stop"), Category = "LOGLibrary")
    static bool WriteLog_Perf_Stop(float gameTime);

        /**
         * Reference benchmark: same measurement as WriteLog_Perf_test(), but the entry is written with UE_LOG
         * instead of the plugin, to compare the cost of both approaches. For performance tests only.
         *
         * @param gameTime    In-game time (seconds) of the log.
         * @param logPerFrame Number of log entries written per frame in this test.
         * @param deltaTime   Duration of the current frame (seconds).
         * @param logNum      Rank of this log within the current frame, starting at 1.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Performance test with UE_LOG"), Category = "LOGLibrary")
    static void WriteLog_Perf_UE_LOG(float gameTime, int logPerFrame, float deltaTime, int logNum);
    
        /**
         * Reads the benchmark settings from the command line: `-LogBenchmark=LogManager` or `-LogBenchmark=UE_LOG`,
         * `-LogPerFrame=<number>` and `-TestDuration=<seconds>`. For performance tests only.
         *
         * @param uniqTest      [out] True if both -LogPerFrame and -TestDuration were given (a single test is run);
         *                      false if a group of tests must be run.
         * @param withPlugin    [out] True for -LogBenchmark=LogManager, false for -LogBenchmark=UE_LOG; left unchanged
         *                      if the option is missing or has another value.
         * @param logPerFrame   [out] Number of log entries per frame, if specified.
         * @param testDuration  [out] Duration of each test in seconds, if specified.
         * @return              True if the -LogBenchmark option was found, false otherwise.
         */
    UFUNCTION(BlueprintCallable, meta = (DisplayName = "Performance test Get Log Benchmark Mode"), Category = "LOGLibrary")
    static bool GetLogBenchmarkMode(bool& uniqTest, bool& withPlugin, int& logPerFrame, float& testDuration);
};
