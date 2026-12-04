// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file LogManagerSubsystem.cpp
 * @brief Implementation of ULogManagerSubsystem.
 */
#include "LogManagerSubsystem.h"
#include "LogManagerModule.h"

// Called when the GameInstance is created: starts the logging core for this session.
void ULogManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    FLogManagerModule::Get().StartLogging();
}

// Called when the GameInstance is destroyed (end of the game, or end of the PIE session).
void ULogManagerSubsystem::Deinitialize()
{
    FLogManagerModule::Get().StopLogging();   // flushes the pending data and closes the file
    Super::Deinitialize();
}