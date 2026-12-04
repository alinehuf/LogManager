// Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-only
// See the LICENSE file in the repository root.

/**
 * @file LogManagerSubsystem.h
 * @brief Game instance subsystem that ties the logging core to the lifetime of a game session.
 */
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "LogManagerSubsystem.generated.h"

/**
 * Ties the logging core to the lifetime of a game session (PIE session, standalone game, packaged game).
 *
 * The module lives as long as the editor, whereas the logging core (buffers + writer thread) is created and
 * destroyed for each session: this subsystem starts it when the GameInstance is created, and stops it (all pending
 * entries are written and the open file is closed) when the GameInstance is destroyed. It therefore also covers a
 * PIE session stopped abruptly, without any Blueprint calling the Stop Logging node.
 *
 * The engine creates the subsystem automatically for every GameInstance: nothing has to be added to the project.
 */
UCLASS()
class LOGMANAGER_API ULogManagerSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    /**
     * Starts the logging core (see FLogManagerModule::StartLogging()). The returned status is not checked: a failure is
     * reported in the log, and the core is started again when a file is opened.
     *
     * @param Collection  Subsystem collection of the GameInstance (forwarded to the parent class).
     */
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    /**
     * Stops the logging core (see FLogManagerModule::StopLogging()): blocks until all pending entries are written and
     * the open file is closed.
     */
    virtual void Deinitialize() override;                                  
};