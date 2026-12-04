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
 * @file LogManagerConstants.h
 * @brief Constants, default pipeline configuration and Blueprint-visible enums of the LogManager plugin.
 *
 * This header is included by the plugin module, by the Blueprint Function Library and by the
 * logging core, so it must not contain code that could cause static linkage issues (for example
 * static variables or non-inline function definitions). Free functions defined here are
 * therefore declared `inline`.
 *
 * It provides:
 *   - LogManagerConstants::GetBaseLogDirectory(): output directory of all JSON files.
 *   - LogManagerConstants::LogBufferConfig and GetBufferConfig(): sizing of the buffering pipeline.
 *   - ESetting and EEvent: enums exposed to Blueprints (UENUM).
 */
#pragma once
#include "CoreMinimal.h"
#include "Misc/Paths.h"
#include "LogManagerConstants.generated.h"


/**
 * Constants and default parameters shared by the whole plugin.
 * Functions are defined `inline` to avoid static linkage issues across translation units.
 */
namespace LogManagerConstants
{
    /**
     * Returns the base directory path where log files are stored.
     * Resolves to `FPaths::ProjectPersistentDownloadDir()/LOGS/`.
     * Using an inline function avoids static linkage issues across translation units.
     *
     * @return Absolute path to the log output directory (with trailing slash).
     */
    inline FString GetBaseLogDirectory() {
        // log files directory
        return FPaths::Combine(FPaths::ProjectPersistentDownloadDir(), "LOGS/");
    }

    /**
     * Parameters of the buffering pipeline: size and number of log buffers, capacity of the SPSC queues
     * and size of the write cache of the JSON file writer (see BufferPool, SPSCBufferQueue, FJsonFileWriter).
     */
    struct LogBufferConfig
    {
        int32 bufferSize;     ///< Size in bytes of each log buffer. 
        int32 bufferCount;    ///< Number of pre-allocated log buffers. 
        int32 queueCapacity;  ///< Capacity of each SPSC queue; must be at least bufferCount so that every buffer fits in the free queue.
        int32 writeCacheSize; ///< Size in bytes of the in-memory write cache of the JSON file writer.
    };
    // TODO: benchmark several buffer sizes (1 MiB, 4 MiB, 16 MiB) and several counts (4, 8, 16)?
    // TODO: benchmark several cache size 64 KiB, 256 KiB, 1 MiB?
    
    /**
     * Returns the default configuration of the buffering pipeline for the current platform.
     * Current defaults: 16 MiB x 8 buffers, queue capacity 8 and 256 KiB write cache on Windows, Mac and
     * Linux; 3 MiB buffers (other values unchanged) on Android and on any other platform.
     * If platforms differ in memory constraints or performance characteristics, this function is the
     * place to provide appropriate defaults.
     * @return A LogBufferConfig struct with the default values for the current platform.
     */
    inline LogBufferConfig GetBufferConfig()
    { 
#if PLATFORM_WINDOWS
        return { 16ull * 1024ull * 1024ull, 8, 8, 256 * 1024 }; // 16 MiB per buffer, 8 buffers, queue capacity of 8, 256 KiB write cache
#elif PLATFORM_MAC
        return { 16ull * 1024ull * 1024ull, 8, 8, 256 * 1024 }; 
#elif PLATFORM_LINUX
        return { 16ull * 1024ull * 1024ull, 8, 8, 256 * 1024 }; 
#elif PLATFORM_ANDROID
        return { 3ull * 1024ull * 1024ull, 8, 8, 256 * 1024 }; // 3 MiB per buffer (other values unchanged)
#else
        return { 3ull * 1024ull * 1024ull, 8, 8, 256 * 1024 };
#endif
    }
}

/**
 * Experimental condition (setting) of a session.
 *
 * ESetting represents the physical configuration of the experiment setup, specifically the
 * position of an optional table relative to the participant. The enumerator names are what is
 * serialized in the JSON files (see settingToString() and stringToSetting()).
 *
 * The enumerators are cycled in declaration order by ULogManagerBPFunctionLibrary::CreateNewConfigFile(),
 * using the Count sentinel to wrap around.
 *
 * @warning Do not rename this enum nor change its underlying type: it is used in the signatures of the
 *          Blueprint Function Library and by the Blueprints that reference it.
 */
UENUM(BlueprintType)
enum class ESetting : uint8 {
    TableLeft       UMETA(DisplayName = "Table On The Left"),   ///< Table placed to the left of the participant
    NoTable         UMETA(DisplayName = "No Table"),            ///< No table present during the XP
    TableRight      UMETA(DisplayName = "Table On The Right"),  ///< Table placed to the right of the participant
    Count           UMETA(Hidden)                               ///< Sentinel value (number of settings): used to cycle through settings, do not use directly
};

/**
 * Type of a log entry written to a JSON log file (value of its "event" field).
 *
 * Each value corresponds to a specific stage or action of an experiment (XP) session. The
 * enumerator names are serialized as strings in the log files (see eventToString()).
 *
 * @warning Do not rename this enum nor change its underlying type: it is used in the signatures of the
 *          Blueprint Function Library and by the Blueprints that reference it. The numeric values
 *          themselves are not significant.
 */
UENUM(BlueprintType)
enum class EEvent : uint8 {
    /** Survey answered before the experiment; stored in a dedicated file (see ULogManagerBPFunctionLibrary::WriteLog_StartSurvey()). */
    START_SURVEY,
    /** Start of an XP run: records the participant ID, the setting and the start location. */
    XP_START,
    /** The participant enters or leaves a spatial zone (box trigger). */
    BOX_EVENT,
    /** The participant grabs or releases a cube. */
    CUBE_INTERACTION,
    /** End of an XP run: its presence allows to check that the log file was properly completed. */
    XP_STOP,
    /** Survey answered at the end of each XP run. */
    FINAL_SURVEY,

    /** Beginning of a performance benchmark (the PERF_* events are for performance tests only). */
    PERF_START,
    /** One log entry of a performance benchmark. */
    PERF_TEST,
    /** End of a performance benchmark. */
    PERF_STOP
};
