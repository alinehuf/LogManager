# Adapting the LogManager Plugin to Your Experiment
### A Step-by-Step Guide for Developers New to C++

> **Who is this guide for?**
> You are comfortable with Unreal Engine 5 and Blueprints, but you have little or no experience with C++.
> This guide walks you through every file you need to modify to adapt the LogManager plugin to a new experiment, using a real research study as a concrete example throughout.

---

## Table of Contents

1. [Overview: How the Plugin Works](#1-overview-how-the-plugin-works)
2. [A Concrete Example: A VR Pedestrian Study](#2-the-concrete-example-a-vr-pedestrian-study)
3. [Step 1 — Identify the Events You Need to Log](#step-1--identify-the-events-you-need-to-log)
4. [Step 2 — Define Your Events in `LogManagerConstants.h`](#step-2--define-your-events-in-logmanagerconstantsh)
5. [Step 3 — Define Your Experimental Conditions in `LogManagerConstants.h`](#step-3--define-your-experimental-conditions-in-logmanagerconstantsh)
6. [Step 4 — Declare Your Blueprint Functions in `LogManagerBPFunctionLibrary.h`](#step-4--declare-your-blueprint-functions-in-logmanagerbpfunctionlibraryh)
7. [Step 5 — Implement Your Blueprint Functions in `LogManagerBPFunctionLibrary.cpp`](#step-5--implement-your-blueprint-functions-in-logmanagerbpfunctionlibrarycpp)
8. [Step 6 — Call Your Functions from Blueprints](#step-6--call-your-functions-from-blueprints)
9. [Understanding the JSON Output](#understanding-the-json-output)
10. [Common Mistakes and How to Avoid Them](#common-mistakes-and-how-to-avoid-them)
11. [Quick Reference: C++ Types vs Blueprint Types](#quick-reference-c-types-vs-blueprint-types)

---

## 1. Overview: How the Plugin Works

Before touching any file, it helps to understand the overall architecture with three layers:

```
Your Blueprint  ──calls──►  LogManagerBPFunctionLibrary  ──calls──►  LogManagerModule
(UE5 visual)                (the file you modify)                    (do not modify)
```

- **`LogManagerModule`** (`LogManagerModule.h` / `LogManagerModule.cpp`) — the UE5 module. It starts and stops the logging core (`StartLogging()` / `StopLogging()`) and offers the generic functions used by your library (`OpenNewJSonFile`, `BeginLogEntry`, `Add*Data`, `CloseJSonFile`...). You never touch this.
- **`ULogManagerSubsystem`** and **`UStopLoggingAsyncAction`** (`LogManagerSubsystem.*`, `StopLoggingAsyncAction.*`) — start and stop the logging core for each game session, and provide the **Stop Logging** Blueprint node. You never touch these.
- **`LogManager`**, **`SPSCBufferQueue`**, **`BufferPool`**, **`LogStreamReader`**, **`JsonFileWriter`**, **`BufferToJsonWorker`** (`.h` / `.cpp`) — the internal classes of the logging core: your log entries are written on the game thread into pre-allocated memory buffers, and a dedicated writer thread converts them to JSON and writes them to disk. You never touch these either. 
- **`LogManagerBPFunctionLibrary`** — this is your workspace. You add one C++ function here for each event you want to log.
- **`LogManagerConstants.h`** — you define your event names and experimental conditions here.

**The files you will modify:**
| File | What you change |
|---|---|
| `LogManagerConstants.h` | Add your event names (`EEvent`) and conditions (`ESetting`) |
| `LogManagerBPFunctionLibrary.h` | Declare a function for each event |
| `LogManagerBPFunctionLibrary.cpp` | Implement each function (what data gets written) |

---

## 2. A Concrete Example: A VR Pedestrian Study

Throughout this guide, we use a real experiment as our working example: a study investigating how footstep sounds influence collision-avoidance behavior between a real participant and a virtual agent in VR (**You Walkin' to Me?, IEEE VR 2026**).

**The experiment in a nutshell:**
- A participant walks in a 15m × 15m virtual room toward a target (a fox statue).
- A virtual agent (VA) crosses their path from the left or right.
- Two conditions are compared: with footstep sounds (FS) vs. without (NFS).
- The study records locomotion, gaze, and head tracking at 20 Hz throughout each trial.

**The events that need to be logged:**

| Event name | When it fires | Key data recorded |
|---|---|---|
| `XP_START` | Start of a trial | Participant ID, condition (FS/NFS), agent side (left/right), sound volume range, walking speed |
| `PLAYER_INFOS` | Every simulation step (~20 Hz) | Head position/rotation/velocity, hand positions, 2D walking direction |
| `NPC_INFOS` | Every simulation step (~20 Hz) | Agent position, velocity, sound volume, occlusion state |
| `EYE_TRACKING` | Every simulation step (~20 Hz) | Gaze origin, gaze direction, focused object |
| `XP_END` | End of a trial | *(no extra data — just marks the end)* |

---

## Step 1 — Identify the Events You Need to Log

Before writing a single line of code, answer these questions on paper:

**1. What are the distinct moments in your experiment that need to be recorded?**

Think of each *type* of thing that happens, not individual instances. In the pedestrian study:
- The trial starts → `XP_START`
- Every frame, the participant's body moves → `PLAYER_INFOS`
- Every frame, the agent moves → `NPC_INFOS`
- Every frame, the participant looks somewhere → `EYE_TRACKING`
- The trial ends → `XP_END`

**2. For each event, what data do you need?**

Write it down as a simple list. For `PLAYER_INFOS`:
- 2D walking direction (x, y)
- Head position (x, y, z)
- Head rotation (x, y, z)
- Head velocity (x, y, z)
- Left hand position (x, y, z)
- Left hand rotation (x, y, z)
- Right hand position (x, y, z)
- Right hand rotation (x, y, z)

**3. What are your experimental conditions?**

In the pedestrian study: `FootstepSound` (FS) vs `NoFootstepSound` (NFS). These go into `ESetting`.

> **Tip:** Sketch the JSON structure you want on paper before coding. It is much easier to adjust a sketch than to rewrite C++ code.

---

## Step 2 — Define Your Events in `LogManagerConstants.h`

Open `LogManagerConstants.h`. Find the `EEvent` enum and **replace** the existing values with yours.

**⚠️ Important rules:**
- Do **not** rename the enum itself (`EEvent`). Only change the values inside it.
- Each value becomes the `"event"` field name in your JSON log files.
- Keep the values in the logical order they occur in your experiment.

**Before (original plugin):**
```cpp
UENUM(BlueprintType)
enum class EEvent : uint8 {
    START_SURVEY,
    XP_START,
    BOX_EVENT,
    CUBE_INTERACTION,
    XP_STOP,
    FINAL_SURVEY,

    PERF_START,   // performance benchmark only
    PERF_TEST,    // performance benchmark only
    PERF_STOP     // performance benchmark only
};
```

**After (adapted for the pedestrian study):**
```cpp
UENUM(BlueprintType)
enum class EEvent : uint8 {
    // Marks the beginning of a trial: records participant ID, condition, VA side, and calibration data
    XP_START,
    // Records the participant's head, hand positions and walking direction at each simulation step
    PLAYER_INFOS,
    // Records the virtual agent's position, velocity, sound level, and occlusion state at each simulation step
    NPC_INFOS,
    // Records gaze origin, gaze direction, and focused object at each simulation step
    EYE_TRACKING,
    // Marks the end of a trial; its presence confirms the trial completed normally
    XP_END
};
```

> **⚠️ The demo functions use these values.** `LogManagerBPFunctionLibrary` contains the functions of the demo experiment (`WriteLog_StartSurvey`, `WriteLog_BoxEvent`, `WriteLog_CubeInteraction`, `WriteLog_FinalSurvey`, ...) and the performance benchmark functions (`WriteLog_Perf_*`, which use `PERF_START`, `PERF_TEST` and `PERF_STOP`). If you remove a value from `EEvent`, also delete the functions that use it, in both the `.h` and the `.cpp` file, otherwise the plugin no longer compiles. Keep `StartLogging`, `CreateNewConfigFile` and `GetConfigFileInfos`: they are generic.

> **Why add comments?** The `EEvent` enum is the central reference for everyone working on the project. Clear comments make it immediately obvious what each event represents without having to open other files.

**How to change the directory used to store the log files ?**

The logs directory is defined by the `GetBaseLogDirectory()` function in `LogManagerConstants.h`. We recommend creating your log directory inside the `Project Persistent Download Dir` folder, which will be present and accessible on both Windows and Android (`<ProjectName>/Saved/PersistentDownloadDir` on Windows or `/sdcard/Android/data/<PackageName>/files` on Android). If you want, for example, to rename the directory "PedestrianLogs" : 

```cpp
	inline FString GetBaseLogDirectory() {
		// log files directory
		return FPaths::Combine(FPaths::ProjectPersistentDownloadDir(), "PedestrianLogs/");
	}
```

**What are LogBufferConfig and GetBufferConfig() ?**

The `LogBufferConfig` structure and the `GetBufferConfig` function provide access, for each platform, to settings regarding the size and number of buffers used by LogManager to store data awaiting writing, the size of the queue (preferably equal to the number of buffers), and the size of the write cache used by JsonFileWriter. Unless you have a specific need, you can keep the default settings.

```cpp
	inline LogBufferConfig GetBufferConfig()
	{
#if PLATFORM_WINDOWS
		return { 16ull * 1024ull * 1024ull, 8, 8, 256 * 1024 }; // 16 MiB per buffer, 8 buffers, queue capacity of 8, 256 KiB write cache
#elif PLATFORM_MAC
		return { 16ull * 1024ull * 1024ull, 8, 8, 256 * 1024 };
#elif PLATFORM_LINUX
		return { 16ull * 1024ull * 1024ull, 8, 8, 256 * 1024 };
#elif PLATFORM_ANDROID
		return { 3ull * 1024ull * 1024ull, 8, 8, 256 * 1024 }; // 3 MiB per buffer
#else
		return { 3ull * 1024ull * 1024ull, 8, 8, 256 * 1024 };
#endif
	}
```

---

## Step 3 — Define Your Experimental Conditions in `LogManagerConstants.h`

Find the `ESetting` enum in the same file. **Replace** its values with your own experimental conditions.

**⚠️ Important rules:**
- Do **not** rename the enum itself (`ESetting`). Only change the values inside it.
- Always keep the `Count` sentinel at the end — it is used internally to cycle through conditions automatically.
- The `DisplayName` in `UMETA` is what appears in the Blueprint editor dropdown.

**Before (original plugin):**
```cpp
UENUM(BlueprintType)
enum class ESetting : uint8 {
    TableLeft    UMETA(DisplayName = "Table On The Left"),
    NoTable      UMETA(DisplayName = "No Table"),
    TableRight   UMETA(DisplayName = "Table On The Right"),
    Count        UMETA(Hidden)
};
```

**After (adapted for the pedestrian study):**
```cpp
UENUM(BlueprintType)
enum class ESetting : uint8 {
    FootstepSound      UMETA(DisplayName = "Footstep Sound"),      // FS condition: VA footsteps are audible
    NoFootstepSound    UMETA(DisplayName = "No Footstep Sound"),   // NFS condition: VA footsteps are silent
    Count              UMETA(Hidden)
};
```

---

## Step 4 — Declare Your Blueprint Functions in `LogManagerBPFunctionLibrary.h`

Open `LogManagerBPFunctionLibrary.h`. This file is the *menu* of functions available in Blueprints.

For each event you defined in Step 2, add one `UFUNCTION` declaration. The pattern is always the same:

```cpp
UFUNCTION(BlueprintCallable, meta = (DisplayName = "Your Display Name"), Category = "LOGLibrary")
static bool WriteLog_YourEventName(float gameTime, /* your parameters here */);
```

**Rules for parameters:**
- Always start with `float gameTime` — this is the in-game timestamp, required by every log entry.
- Use `FVector` for 3D positions, rotations, and velocities.
- Use `FVector2D` for 2D directions.
- Use `float` for scalar values (volumes, speeds).
- Use `bool` for binary states (is occluded, is visible).
- Use `FString` for text labels.
- Use `FString` for participant IDs: the ID is a 64-bit number written as decimal text (see `IsValidParticipantId()`), which keeps it exact in the JSON files.
- Use `int32` for counters and step indices (and `int64` for very large counters).

**Complete declaration for the pedestrian study** — add these inside the `UCLASS` block, replacing the demo functions (see the warning in Step 2):

```cpp
/**
 * Marks the start of a trial. Opens a new log file and records the initial
 * experimental parameters: participant ID, condition, agent side, and audio calibration data.
 */
UFUNCTION(BlueprintCallable, meta = (DisplayName = "XP Start"), Category = "LOGLibrary")
static bool WriteLog_XPStart(float gameTime, FString userId, ESetting currentSetting,
                              FString npcSide, float ambientVolume,
                              float minVolume, float maxVolume,
                              float playerMedianWalkSpeed, float umansTimeStep);

/**
 * Records the participant's body state at one simulation step.
 * Intended to be called every frame or at a fixed frequency (e.g. 20 Hz).
 */
UFUNCTION(BlueprintCallable, meta = (DisplayName = "Player Infos"), Category = "LOGLibrary")
static bool WriteLog_PlayerInfos(float gameTime, float umansStartTime, int32 simulationStep,
                                  FVector2D direction2D,
                                  FVector headLocation, FVector headRotation, FVector headVelocity,
                                  FVector handLLocation, FVector handLRotation,
                                  FVector handRLocation, FVector handRRotation);

/**
 * Records the virtual agent's state at one simulation step.
 * Intended to be called every frame or at a fixed frequency (e.g. 20 Hz).
 */
UFUNCTION(BlueprintCallable, meta = (DisplayName = "NPC Infos"), Category = "LOGLibrary")
static bool WriteLog_NpcInfos(float gameTime, float umansStartTime, int32 simulationStep,
                               FVector2D direction2D,
                               FVector location3D, FVector rotation3D, FVector velocity3D,
                               float soundVolume, bool isOccluded,
                               FString occlusionType, bool isVisibleByPlayer);

/**
 * Records the participant's eye-tracking data at one simulation step.
 * Intended to be called every frame or at a fixed frequency (e.g. 20 Hz).
 */
UFUNCTION(BlueprintCallable, meta = (DisplayName = "Eye Tracking"), Category = "LOGLibrary")
static bool WriteLog_EyeTracking(float gameTime, float umansStartTime, int32 simulationStep,
                                  FVector gazeOrigin, FVector gazeDirection,
                                  FString focusObject, FString focusObjectSide);

/**
 * Marks the end of a trial and closes the log file.
 * The presence of this event in the file confirms the trial ended normally.
 */
UFUNCTION(BlueprintCallable, meta = (DisplayName = "XP End"), Category = "LOGLibrary")
static bool WriteLog_XPEnd(float gameTime);
```

> **What is `UFUNCTION(BlueprintCallable, ...)`?**
> This is the Unreal Engine macro that makes your C++ function visible and callable from a Blueprint graph. Without it, Blueprint editor cannot see the function at all. `DisplayName` controls the label shown on the Blueprint node. `Category` controls which section of the Blueprint search menu it appears in.

---

## Step 5 — Implement Your Blueprint Functions in `LogManagerBPFunctionLibrary.cpp`

Open `LogManagerBPFunctionLibrary.cpp`. This is where you specify exactly what data gets written for each event.

Every function follows the same pattern — here is the template to understand before writing your own:

```cpp
bool ULogManagerBPFunctionLibrary::WriteLog_YourEvent(float gameTime, /* parameters */)
{
    // --- Write a log entry i.e. an event ---
    // nbFields = the number of top-level key-value pairs you will write in data
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::YOUR_EVENT, gameTime, nbFields)) return false;

    // --- Write your data fields here ---
    if (!FLogManagerModule::Get().AddFloatData(myFloatValue, "MyFloat")) return false;
    if (!FLogManagerModule::Get().AddBoolData(myBoolValue, "MyBool")) return false;
    if (!FLogManagerModule::Get().AddStringData(myStringValue, "MyString")) return false;

    // For a nested object (e.g. a 3D vector), use AddComposedData:
    if (!FLogManagerModule::Get().AddComposedData(3, "MyVector")) return false; // 3 sub-fields follow
    if (!FLogManagerModule::Get().AddFloatData(myVector.X, "x")) return false;
    if (!FLogManagerModule::Get().AddFloatData(myVector.Y, "y")) return false;
    if (!FLogManagerModule::Get().AddFloatData(myVector.Z, "z")) return false;

    // if no error occurs: return true
    return true;
}
```

**Key rules:**
- `nbFields` must match exactly the number of `Add*Data` and `AddComposedData` calls at the top level. A nested object (`AddComposedData`) counts as **one** top-level field.
- Call the `Add*Data` functions only after `BeginLogEntry` (or `BeginConfigData`) succeeded, and always from the game thread.
- Each call to `FLogManagerModule` is enclosed in an `if (!...) return false;` statement to ensure that any failure is immediately reported: this makes debugging easier.

---

### The file lifecycle: open in `XP_START`, close in `XP_END`

A critical concept to understand before writing any implementation: **the plugin writes all events for a trial into a single JSON file**. That file must be explicitly opened at the start of the trial and explicitly closed at the end. This is the responsibility of `WriteLog_XPStart` and `WriteLog_XPEnd` respectively — no other function opens or closes a file.

The diagram below shows the full lifecycle of a log file across one trial:

```
WriteLog_XPStart()     WriteLog_PlayerInfos()       WriteLog_XPEnd()
       │               WriteLog_NpcInfos()                  │
       │               WriteLog_EyeTracking()               │
       ▼                      ▼                             ▼
 ┌────────────────┐     ┌───────────────────┐         ┌─────────────────┐
 │ OpenNewFile    │     │  BeginLogEntry()  │         │ BeginLogEntry() │
 │ BeginLogEntry()│─────│  Add*Data() ...   │── ... ──│ CloseFile()     │
 │ Add*Data()     │     └───────────────────┘         └─────────────────┘
 └────────────────┘                           
File is open here                                   File is closed here
```

**What happens in `WriteLog_XPStart` — opening the file:**

```cpp
bool ULogManagerBPFunctionLibrary::WriteLog_XPStart(...)
{
    // ⓪ The ID is used in a file name: refuse anything that is not a valid participant ID
    //    (digits only), so that no path separator or special character can get in.
    if (!IsValidParticipantId(userId)) return false;

    // ① Get the current date and time from the system clock
    FDateTime date = FDateTime::Now();

    // ② Build the full file path by concatenating strings.
    //    LogManagerConstants::GetBaseLogDirectory() returns the LOGS/ folder path.
    //    The file name encodes the timestamp, participant ID, and condition,
    //    so that each trial produces a uniquely named file that cannot be overwritten.
    //    Example result: .../LOGS/2026-01-15_14h32m05s_id3055647633038352039_FootstepSound.json
    FString filepath = LogManagerConstants::GetBaseLogDirectory() +
        FString::FromInt(date.GetYear()) + "-" +
        FString::Printf(TEXT("%02d"), date.GetMonth()) + "-" +   // %02d = always 2 digits, e.g. "06"
        FString::Printf(TEXT("%02d"), date.GetDay()) + "_" +
        FString::Printf(TEXT("%02d"), date.GetHour()) + "h" +
        FString::Printf(TEXT("%02d"), date.GetMinute()) + "m" +
        FString::Printf(TEXT("%02d"), date.GetSecond()) + "s_id" +
        userId + "_" +                                           // the ID is already a string (decimal digits)
        settingToString(currentSetting) + ".json";               // settingToString converts ESetting to text

    // ③ Actually create and open the file on disk.
    //    If this fails (e.g. the LOGS/ directory does not exist or is read-only),
    //    the function stops here — return prevents writing to a null file handle.
    if (!FLogManagerModule::Get().OpenNewJSonFile(filepath)) return false;

    // ④ The file is now open. Write the XP_START event as the first entry.
    //    All subsequent WriteLog_* calls during this trial will append to this same file.
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::XP_START, gameTime, 8)) return false;   // 8 fields follow
    // ... Add*Data calls ...
    return true;
}
```

> **Why encode the timestamp in the file name?**
> Each call to `WriteLog_XPStart` creates a brand new file. If two trials used the same file name, the second would silently overwrite the first. The timestamp + participant ID + condition combination makes every file name unique, even if a participant repeats a trial within the same second.

> **What does `TEXT("%02d")` mean?**
> `%02d` is a formatting instruction: print the integer as a decimal number, using at least 2 digits, padding with a leading zero if needed. This ensures that months, days, hours, minutes and seconds are always 2 characters wide (e.g. `"06"` instead of `"6"`), which keeps file names consistently sortable in a file explorer.

**What happens in `WriteLog_XPEnd` — closing the file:**

```cpp
bool ULogManagerBPFunctionLibrary::WriteLog_XPEnd(float gameTime)
{
    // ① Write the XP_END event with no data fields (nbFields = 0).
    //   Its sole purpose is to act as a completion marker:
    //    if the file ends with XP_END, the trial finished normally.
    //    If the file ends with another event, the trial was interrupted.
    if (!FLogManagerModule::Get().BeginLogEntry(EEvent::XP_END, gameTime, 0)) return false;

    // ② Tells LogManager that the file is complete and should be closed. 
    //   There may be a brief delay while the last pending data is written; the file is then closed.
    //    After this call, the file is complete and no more entries can be added.
    //    The next trial will open a new file when WriteLog_XPStart is called again.
    if (!FLogManagerModule::Get().CloseJSonFile()) return false;
    return true;
}
```

> **Why is there a small delay before the file is closed?**
> For performance reasons, the plugin stores the log entries in large memory buffers on the game thread, and a dedicated writer thread converts them to JSON and writes them to disk. When you close a file, the last (partially filled) buffer is handed over to the writer thread immediately; it writes it and then closes the file. This last step may take a few fractions of a second.

### Stopping the logging system cleanly: the **Stop Logging** node

LogManager is designed to operate asynchronously and record logs as they occur. Even with a very high log load (5,000 log entries per frame i.e. 300,000 log lines per second at 60 FPS), LogManager does not suffer from a "backlog" issue (a significant delay when closing the application due to deferred writing of log lines). However, to ensure that the user does not become impatient if LogManager takes a few seconds to finish writing the current log file, an asynchronous Blueprint node is provided to display a loading indicator while the user waits.

* The logging core is **started automatically** for each game session (by `ULogManagerSubsystem`). The **Start Logging** node is optional: the core is also started when a log file is opened.
* **`Stop Logging`**: requests the shutdown of the logging system. Any pending data is written, the current file is terminated and closed, then the writer thread stops. The node has three output pins:
  * **`Pending`** fires repeatedly (every `PendingInterval` seconds, `0` = every frame) while the writer thread is still working: use it to display a spinner or a message asking the user to wait;
  * **`Completed`** fires once when everything has been written: you can then call `Quit Game` safely;
  * **`Failed`** fires if the shutdown request could not be issued.
* Call it at the end of the experiment (after `XP End`), from an object that stays alive until `Completed` fires (for instance the PlayerController or a persistent actor).

**Warnings:**
- Do **not** call `Stop Logging` from the `Event End Play`: the world is already being destroyed at that point, so the output pins never fire.
- Calling it is not mandatory: when the game session ends, `ULogManagerSubsystem` stops the logging core itself, blocking the game thread until all the data is written. The node only lets you display a progress message instead of freezing.
- After `Stop Logging`, opening a new log file (for example with `XP Start`) starts the logging core again.
- Abruptly killing the application (process killed, crash) may lose the data that has not been written yet. Wait for `Completed` before calling `Quit Game`. Note that LogManager is designed to write log data as it is generated, to minimize data loss in the event of an abrupt shutdown or crash.

---

## Step 6 — Call Your Functions from Blueprints

Once you have compiled the plugin (Build > Build in Visual Studio, or Compile in the UE5 editor), your new functions appear in any Blueprint graph under the **LOGLibrary** category.

**Typical Blueprint wiring for the pedestrian study:**

```
BeginPlay  ──►  Get Config File Infos  ──►  XP Start  (call once per trial)
                                              │
                        ┌─────────────────────┘
                        ▼
               Event Tick   ──►  Player Infos
                            ──►  NPC Infos
                            ──►  Eye Tracking
                        │
                        ▼
               Trial End trigger  ──►  XP End  (call once per trial)
                                  ──►  Create Config File  (to prepare next participant)

End of the experiment  ──►  Stop Logging
                              Pending    ──►  "Please wait..." message
                              Completed  ──►  Quit Game
```

> **Important:** `WriteLog_PlayerInfos`, `WriteLog_NpcInfos`, and `WriteLog_EyeTracking` are called at high frequency (every simulation step). Make sure your Blueprint calls them inside a rate-limited tick or a dedicated timer, not on the main `Event Tick` which runs at the full frame rate and would generate extremely large log files (unless that's the intention).

---

## Understanding the JSON Output

Each call to `WriteLog_*` appends one object to the JSON array in the current log file. Here is what the output looks like for the pedestrian study (indented and abridged for readability: the real files contain one compact entry per line, and the `PLAYER_INFOS` and `NPC_INFOS` entries are not shown):

```json
[
  {
    "event": "XP_START",
    "gameTime": 496.275024,
    "unixTimeSeconds": 1750000000,
    "unixTimeMilliseconds": 507,
    "frameCount": 157138,
    "data": {
      "PlayerId": "3055647633038352039",
      "CurrentSetting": "FootstepSound",
      "NpcSide": "RIGHT",
      "AmbientVolume": 50.0,
      "MinVolume": 19.18,
      "MaxVolume": 65.19,
      "PlayerMedianWalkSpeed": 96.29,
      "UmansTimeStep": 0.05
    }
  },
  {
    "event": "EYE_TRACKING",
    "gameTime": 499.597900,
    "unixTimeSeconds": 1750000003,
    "unixTimeMilliseconds": 830,
    "frameCount": 157238,
    "data": {
      "UmansStartTime": 499.531494,
      "SimulationStep": 0,
      "GazeOrigin": { "x": 168.58, "y": 167.91, "z": 149.20 },
      "GazeDirection": { "x": 0.697, "y": 0.706, "z": -0.118 },
      "FocusObject": "Floor",
      "FocusObjectSide": "RIGHT"
    }
  },
  {
    "event": "XP_END",
    "gameTime": 521.981995,
    "unixTimeSeconds": 1750000025,
    "unixTimeMilliseconds": 214,
    "frameCount": 158640,
    "data": {}
  }
]
```

The fields `event`, `gameTime`, `unixTimeSeconds`, `unixTimeMilliseconds`, and `frameCount` are written automatically by `BeginLogEntry()`. You only write what goes inside `"data"`.

---

## Common Mistakes and How to Avoid Them

| Mistake | Symptom | Fix |
|---|---|---|
| `nbFields` does not match the number of `Add*Data` calls | Corrupted or truncated JSON | Count carefully: each `AddComposedData` is 1 field, regardless of how many sub-fields follow |
| Calling `WriteLog_XPEnd` (or any other `WriteLog_*` function) without a prior `WriteLog_XPStart` | The entries are lost: the writer thread reports errors in the Output Log, while the function itself may still return `true` | Always open a file before writing to it |
| Renaming `EEvent` or `ESetting` | Compilation errors across the whole plugin | Only change the *values* inside the enum, never the enum name or type |
| Using `//` comments in the `.h` instead of `/** */` | Comments invisible in generated Doxygen documentation | Use `/** ... */` for all documentation comments |
| Removing an `EEvent` value still used by a function of the library (demo or `WriteLog_Perf_*`) | Compilation errors | Delete the functions that use it, in the `.h` and the `.cpp` |
| Using an `int64` (a Blueprint Integer64) for the participant ID | Pin type mismatch with `Get Config File Infos` / `XP Start`; wrong ID if converted through a float | Use a `String`: the ID is the decimal text of a 64-bit number |
| Calling `Stop Logging` from `Event End Play` | The `Pending` and `Completed` pins never fire | Call it before quitting, from an object that stays alive (the subsystem stops the logging core anyway) |
| Missing `Count` sentinel in `ESetting` | `CreateNewConfigFile` cycles incorrectly | Always keep `Count UMETA(Hidden)` as the last value of `ESetting` |

---

## Quick Reference: C++ Types vs Blueprint Types

| C++ type | Blueprint type | Use it for |
|---|---|---|
| `float` | Float | Positions, angles, velocities, volumes, timestamps |
| `int32` | Integer | Counters, step indices, small IDs |
| `int64` | Integer64 | Large counters (not participant IDs: use a `String`) |
| `bool` | Boolean | Binary states (is grabbed, is occluded, is visible) |
| `FString` | String | Text labels, enum names, participant IDs, free-text comments |
| `FVector` | Vector | 3D position, rotation, velocity |
| `FVector2D` | Vector2D | 2D direction, ground-plane position |
| `FName` | Name | Object identifiers (read-only labels) |
| `TMap<FString, FString>` | Map (String→String) | Survey question/answer pairs (questions are used as field names) |

---

*This tutorial was written for the LogManager Plugin — Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-or-later.*
