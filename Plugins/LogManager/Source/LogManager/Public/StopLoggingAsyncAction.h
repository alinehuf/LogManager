// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file StopLoggingAsyncAction.h
 * @brief Asynchronous Blueprint node "Stop Logging".
 */
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "StopLoggingAsyncAction.generated.h"

/** Type of the output pins (execution pins without parameter) of the Stop Logging node. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FStopLoggingOutputPin);

/**
 * Blueprint node that stops the logging system without blocking the game thread.
 * The Pending pin fires at regular intervals until the writer thread has terminated and the files are closed;
 * then the Completed pin fires once.
 *
 * Usage: call it from an object that outlives the shutdown (for instance the PlayerController, or at the end of the
 * experiment, after the last XP Stop) and quit the game from the Completed pin. Do not call it from the End Play
 * event of the GameMode: the world is being destroyed at that point and the output pins would never fire.
 * The node is optional: ULogManagerSubsystem stops the logging core anyway when the game session ends (blocking the
 * game thread until the data is written).
 */
UCLASS()
class LOGMANAGER_API UStopLoggingAsyncAction : public UBlueprintAsyncActionBase
{
    GENERATED_BODY()

public:
    /**
     * Requests the shutdown of the logging system and reports its progress.
     * @param WorldContextObject  Any object of the current world (used to keep the action alive).
     * @param PendingInterval     Delay in seconds between two checks of the shutdown state, hence between two Pending
     *                            events (0 = at every frame). The first check is also delayed by this interval.
     * @return The action object (activated by the Blueprint node).
     */
    UFUNCTION(BlueprintCallable, meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Stop Logging", Category = "LOGLibrary"))
    static UStopLoggingAsyncAction* StopLogging(UObject* WorldContextObject, float PendingInterval = 0.0f);

    UPROPERTY(BlueprintAssignable) FStopLoggingOutputPin Pending;    ///< Fired at each interval while the shutdown is in progress.
    UPROPERTY(BlueprintAssignable) FStopLoggingOutputPin Completed;  ///< Fired once the writer thread has terminated.
    UPROPERTY(BlueprintAssignable) FStopLoggingOutputPin Failed;     ///< Fired if the shutdown request could not be issued.

    /** Called when the node is executed: requests the shutdown, then either reports the result at once (Failed, or Completed
     *  if the writer thread has already terminated) or registers the ticker that reports the progress. */
    virtual void Activate() override;
    /** Unregisters the ticker, so that Tick() is never called on a destroyed action. */
    virtual void BeginDestroy() override;

private:
    /**
     * Ticker callback.
     *
     * @param DeltaTime  Time since the previous call, in seconds (unused).
     * @return           True to stay registered; false to unregister (the shutdown has completed).
     */
    bool Tick(float DeltaTime);

    float PendingInterval = 0.0f;               ///< Delay between two Pending events, in seconds. Default 0.0f == tick runs every 0.0 seconds
    FTSTicker::FDelegateHandle TickerHandle;    ///< Handle of the registered ticker. 
};