// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file StopLoggingAsyncAction.cpp
 * @brief Implementation of the asynchronous Blueprint node "Stop Logging".
 */
#include "StopLoggingAsyncAction.h"
#include "LogManagerModule.h"

// Creates the action. The Blueprint node then calls Activate(); the action is kept alive by the GameInstance until it is ready to be destroyed.
UStopLoggingAsyncAction* UStopLoggingAsyncAction::StopLogging(UObject* WorldContextObject, float InPendingInterval)
{
    UStopLoggingAsyncAction* Action = NewObject<UStopLoggingAsyncAction>();
    Action->PendingInterval = FMath::Max(InPendingInterval, 0.0f);
    Action->RegisterWithGameInstance(WorldContextObject);   // keeps the action alive until SetReadyToDestroy()
    return Action;
}

// Requests the shutdown. Three outcomes: Failed (request refused), Completed at once (nothing to wait for), or a ticker
// that fires Pending until the writer thread has finished, then Completed.
void UStopLoggingAsyncAction::Activate()
{
    if (!FLogManagerModule::Get().RequestShutdown())
    {
        Failed.Broadcast();
        SetReadyToDestroy();
        return;
    }
    if (FLogManagerModule::Get().IsShutdownFinished())   // already stopped (or nothing to stop)
    {
        Completed.Broadcast();
        SetReadyToDestroy();
        return;
    }
    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UStopLoggingAsyncAction::Tick), PendingInterval);
}

// Called by the ticker every PendingInterval seconds (every frame if 0): Completed once the writer thread has finished,
// Pending otherwise.
bool UStopLoggingAsyncAction::Tick(float)
{
    if (FLogManagerModule::Get().IsShutdownFinished())
    {
        Completed.Broadcast();
        SetReadyToDestroy();
        return false;           // removes the ticker
    }
    Pending.Broadcast();
    return true;                // keep waiting
}

// Unregisters the ticker (RemoveTicker does nothing with an invalid handle).
void UStopLoggingAsyncAction::BeginDestroy()
{
    FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
    Super::BeginDestroy();
}