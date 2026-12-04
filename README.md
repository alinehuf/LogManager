# LogManager plugin for Unreal Engine 5.6

Copyright (C) 2026 [Your Name] - SPDX-License-Identifier: GPL-3.0-or-later
See the  [LICENSE](LICENSE) file in the repository root.

## ❓ Plugin Overview

**LogManager** is a plugin that enables asynchronous logging during a simulation in Unreal Engine in the form of JSON files. The goal is to provide a tool for researchers who want to log a large amount of data during an experiment without slowing down Unreal's frame rate.

The plugin is cross-platform but has only been extensively tested on Windows and Android (Meta Quest 3, Vive Focus). Please share your experience on other platforms with the developers (to confirm that it works or to report any issues). 
The provided sample project demonstrates how to use the plugin in an experiment deployed either on a Windows PC or in a Meta Quest 3 VR headset. 

The core of the plugin is an Unreal module written in C++. The module offers a set of generic functions and is intentionally very flexible to allow you to adapt it to your needs. A function library allows you to develop your own custom functions (starting an XP, saving information, ending an XP) based on the needs of your experiment. 

## ⚙️ How a Logging Session Works

* The logging core (memory buffers + writer thread) is started **automatically** for each game session by `ULogManagerSubsystem`, and stopped automatically when the session ends (end of the game, or end of the Play In Editor session). Nothing has to be added to your project for this. The **Start Logging** node exists but is optional: the core is also started when a log file is opened.
* The **Stop Logging** node (asynchronous) lets you stop the logging system explicitly, typically at the end of the experiment and before quitting the application. Its `Pending` pin fires regularly while the last data is being written (to display a "please wait" message), then `Completed` fires and the application can quit safely. Do not call it from `Event End Play`: the world is already being destroyed at that point and the output pins will never fire. If you do not use it, `ULogManagerSubsystem` stops the logging core when the session ends, blocking the game thread until all the data is written.
* **Limitations**: LogManager is designed for single-player experiments (not for multiplayer), and its logging functions must be called from one thread at a time (the game thread). Field names (keys) should be plain text identifiers.

## 🚀 Getting Started

The LogManagerDemo project is a **demonstration** of how to use LogManager.
Open the Unreal project by clicking on the .uproject file. The system will prompt you to compile the plugins (LogManager and the MetaXR plugin for Meta Quest 3) as well as the project's source code: accept, and the project will launch. 
If you don't have a Meta Quest 3, you can test the project in the Unreal Editor on PC or by packaging the project for Windows (Platforms>Windows>Package Project). 
The project is based on the Unreal 5.6 VR Template and all modifications are in the `Content/PerformanceTest`, `Content/LogTestBlueprints/` and `Content/VRTemplate/Blueprint/` directories. See below for details on the changes.
The main Unreal map set in the project is `Content/PerformanceTest/VRTemplateMap_PerformanceTest`. A menu then allows you to run the demo scene (`Go to XP Demo Map`) or to run performance tests, either with `LogManager` or with `UE_LOG` for comparison.

## 🧩 Customization

To adapt the demo experiment implemented in `VRTemplateMap`, you must follow several steps:
* Click on the .uproject file and select **Generate Visual Studio Project Files**
* In the Unreal Editor, double-click on `Plugins/LogManager C++ Classes/LogManager/Public/LogManagerBPFunctionLibrary`
  * It will open the C++ blueprint library that you must edit to adapt the logs to your needs.
  * Use [doxygen documentation](Docs/html/index.html) for a technical documentation.
  * If you are a C++ beginner, follow the [Tutorial: Adapting the plugin](TUTORIAL_AdaptingThePlugin.md) to know how to modify the plugin, add new log events and blueprint nodes.
* In the Unreal Editor, create your own XP, adapt the log interface and the widgets to your need and plug them to the blueprint functions you have created.

## 🎮 LogManagerDemo : Async Logging Example – Unreal Engine 5.6

This project demonstrates how to use the **LogManager plugin** to perform **asynchronous JSON logging** in a virtual reality (VR) experiment built with Unreal Engine 5.6.
The following provides a simple overview of the Unreal project structure. For more details on the Blueprint nodes used to log information and how to customize them (as well as the corresponding logged events), see the [doxygen documentation](Docs/html/index.html) and the [Tutorial: Adapting the plugin](TUTORIAL_AdaptingThePlugin.md).

### Example overview

This example simulates a simple experimental setup where a user navigates inside a **U-shaped corridor** under different conditions. The goal is to showcase how to:

* Log user interactions asynchronously
* Structure experimental data in JSON format
* Combine behavioral data with questionnaire responses

### Important Notes

* This project is a **demonstration**, not a production-ready experiment
* Logging logic is centralized in GameMode for clarity
* The example shows how to combine:
  * Interaction data
  * Questionnaire data

### Experimental Setup

The user can move inside a U-shaped environment. Three experimental conditions are simulated:

* **No Table**
* **Table on the Left**
* **Table on the Right**

```
         No Table:             Table On The Left:        Table On The Right:     
┏━━━━━━━━━━━━━━━━━━━━━━━┓  ┏━━━━━━━━━━━━━━━━━━━━━━━┓  ┏━━━━━━━━━━━━━━━━━━━━━━━┓
┃       ┏━━━━━━━┓       ┃  ┃       ┏━━━━━━━┓       ┃  ┃       ┏━━━━━━━┓       ┃
┃       ┃ CUBES ┃       ┃  ┃       ┃ CUBES ┃       ┃  ┃       ┃ CUBES ┃       ┃
┃       ┗━━━━━━━┛       ┃  ┃       ┗━━━━━━━┛       ┃  ┃       ┗━━━━━━━┛       ┃
┃                       ┃  ┃                       ┃  ┃                       ┃
┃       ┏━━━━━━━┓       ┃  ┃       ┏━━━━━━━┓       ┃  ┃       ┏━━━━━━━┓       ┃
┃       ┃       ┃       ┃  ┃ █████ ┃       ┃       ┃  ┃       ┃       ┃ █████ ┃
┃       ┃       ┃       ┃  ┃       ┃       ┃       ┃  ┃       ┃       ┃       ┃
┣───────┫       ┣───────┫  ┣───────┫       ┣───────┫  ┣───────┫       ┣───────┫
┃   ▲   ┃       ┃   ▼   ┃  ┃   ▲   ┃       ┃   ▼   ┃  ┃   ▲   ┃       ┃   ▼   ┃
┃ START ┃       ┃ARRIVAL┃  ┃ START ┃       ┃ARRIVAL┃  ┃ START ┃       ┃ARRIVAL┃
┗━━━━━━━┛       ┗━━━━━━━┛  ┗━━━━━━━┛       ┗━━━━━━━┛  ┗━━━━━━━┛       ┗━━━━━━━┛
```

At the center of the corridor, the user can interact with **8 cubes** placed on a table.
Different invisible boxes (`BP_BoxCollision`) are placed to check the path chosen by the user. 

### User Flow

1. The user creates an **anonymous ID**
2. An experimental condition is assigned
3. A **start questionnaire** is displayed
4. The user performs the task
5. A **final questionnaire** is displayed

### Logged Events

The following events are recorded during an XP run:

* `START_SURVEY` → initial questionnaire (stored separately).
* `XP_START` → experiment start (creation of a new log file)
* `BOX_EVENT` → box collision entry/exit
* `CUBE_INTERACTION` → interaction with cubes
* `FINAL_SURVEY` → final questionnaire (stored in current log)
* `XP_STOP` → experiment end (closing of the current log)

The performance tests available from the menu write their own events (`PERF_START`, `PERF_TEST`, `PERF_STOP`) in a separate file, `LogManager_performance_test.json`.

In a classic XP, the start survey can be used to collect demographic information only once per user and the final survey can be used to collect feedback from the user after each run of the XP. 

### Log Files Location

Logs are stored in:

* **Windows**

```
<ProjectName>/Saved/PersistentDownloadDir/LOGS
```

* **Android**

```
/sdcard/Android/data/<PackageName>/files/LOGS
```

### Unreal Project Structure & Modifications

This project is based on the Unreal Engine 5.6 VR Template with several modifications.

#### Logging Interface
* File: `Content/LogTestBlueprints/I_CanLog`
* Provides access to logging events without casting to GameMode (where these events are located).
* Benefits:
  * Cleaner architecture
  * Easy removal of logging logic

#### GameMode (Core Logging Logic)
* File: `Content/VRTemplate/Blueprint/VRGameMode`
* The GameMode centralizes all logging calls.
* **BeginPlay**
  * Register references to scene elements (walls, UI, tables, zones)
  * Detect VR headset: If absent → switch to first-person mode (PC testing)
* **CreateConfigFile**
  * Creates a `config.json` file with User ID and XP Setting (Allows session resume)
* **GetConfigInfos** (function of the I_CanLog interface)
  * Reads existing `config.json` file
  * Enables "Continue" option in menu
* **SendStartSurvey**
  * Logs initial questionnaire (`START_SURVEY`) in a separate file `YYYY-MM-DD_HHhMMmSS_idXXXXXXXX_StartSurvey.json`
  * Calls StartXP
* **StartXP**
  * Initializes the map based on XP Setting
  * Creates log file  `YYYY-MM-DD_HHhMMmSS_idXXXXXXXX_setting.json`
  * Adds `XP_START` event
* **CubeInteraction**
  * Logs cube interaction (`CUBE_INTERACTION`)
* **BoxEvent**
  * Logs zone triggers (`BOX_EVENT`)
* **ShowFinalSurvey**
  * Displays final questionnaire
* **SendFinalSurvey**
  * Logs final questionnaire (`FINAL_SURVEY`)
  * Stops experiment
* **StopXP**
  * Logs `XP_STOP`
  * Closes file
  * Resets player position
* **QuitXP**
  * Calls the **Stop Logging** node and waits for its `Completed` pin (a message is displayed while `Pending` fires), then quits the application

#### VR Player Implementations
* File: `Content/VRTemplate/Blueprint/VRPawn`
* Adds:
  * Left/right click interactions (ClickLeft/ClickRight input actions)
  * Reset position function (`ResetToPlayerStart` custom event)
  * Niagara laser pointers for UI interaction (`PointerLeftNiagaraSystem`/`PointerRightNiagaraSystem` components)

#### First Person Player (PC fallback)

* File: `Content/LogTestBlueprints/BP_FirstPersonPlayer`
* Keyboard movement (AZERTY: ZQSD)
* Mouse interaction (Left Click):
  * Grab objects
  * Interact with UI
* ⚠️ Text input is NOT implemented (use On Screen Widget if needed)

#### Grabbable Cube
* File: `Content/VRTemplate/Blueprint/Grabbable_SmallCube`
* Logs Grab/Drop event with location & timing

#### Box Collision
* File: `Content/LogTestBlueprints/BP_BoxCollision`
* Logs player presence (begin/end overlap)

#### Arrival Zone
* File: `Content/LogTestBlueprints/BP_ArrivalZone`
* Triggers final questionnaire

### Table
* File: `Content/LogTestBlueprints/BP_Table`
* Visibility depends on experimental condition

### Wall
* File: `Content/LogTestBlueprints/BP_Wall`
* Used to isolate user during menus/forms
* Can be shown/hidden dynamically

### UI System

* World Containers used to display widgets in 3D space.
  * File: `Content/LogTestBlueprints/BP_WorldMenu`
  * File: `Content/LogTestBlueprints/BP_WorldStartForm`
  * File: `Content/LogTestBlueprints/BP_WorldFinalForm`

* Widgets
  * File: `Content/LogTestBlueprints/WG_Menu`
    * Create new user
    * Continue experiment
    * Quit application
  * Example questionnaire:
    * Likert scale
    * Binary answers
    * Free text
    * File: `Content/LogTestBlueprints/WG_StartForm`
      * User initial information
    * File: `Content/LogTestBlueprints/WG_FinalForm`
      * Post-experiment feedback

## 📄 Log File Format (JSON)

Each log file contains a list of events:

```json
[{"event":"EVENT_NAME","gameTime":3.834658,"unixTimeSeconds":1773917869,"unixTimeMilliseconds":139,"frameCount":347665,"data":{...}},
 {"event":"OTHER_EVENT","gameTime":5.840221,"unixTimeSeconds":1773917871,"unixTimeMilliseconds":142,"frameCount":347785,"data":{...}},
 ...]
```

* `event` → event name
* `gameTime` → Unreal time (seconds)
* `unixTimeSeconds` + `unixTimeMilliseconds` → system time
* `frameCount` → frame index
* `data` → custom payload depending on the event

### Supported Data Types

* Integer (`int32`, `uint32`, `int64`, `uint64`)
* Float
* String (values are JSON-escaped, so they can safely contain quotes, backslashes or line breaks)
* Boolean
* Structured data (dictionary)
* Unstructured data (list of values)

> **Identifiers**: some JSON readers (e.g. JavaScript, spreadsheets) cannot represent integers above 2^53 exactly. The participant ID is a 64-bit value, so it is stored as a **string** (`"PlayerId":"3055647633038352039"`). Do the same for any large identifier you log.

### Examples
config.json (config file)
```json
[{"PlayerId":"3055647633038352039","Setting":"TableRight"}]
```

2026-03-23_17h31m56s_id3055647633038352039_startSurvey.json (Start Survey)
```json
[{"event":"START_SURVEY","gameTime":8.059052,"unixTimeSeconds":1774287116,"unixTimeMilliseconds":177,"frameCount":745,"data":{"Evaluation":3,"Usefulness":true,"Comment":"Great, I just have to move in the scene with teleportation and to manipulate cubes to generate some events in the log. "}}]
```

2026-03-23_17h31m56s_id3055647633038352039_TableRight.json (XP log file)
```json
[{"event":"XP_START","gameTime":8.059052,"unixTimeSeconds":1774287116,"unixTimeMilliseconds":177,"frameCount":745,"data":{"PlayerId":"3055647633038352039","CurrentSetting":"TableRight","StartLocation":{"x":-298.478210,"y":-296.387146,"z":90.212494}}},
{"event":"BOX_EVENT","gameTime":9.942400,"unixTimeSeconds":1774287118,"unixTimeMilliseconds":58,"frameCount":858,"data":{"Number":8,"Location":{"x":600.000000,"y":-380.000000,"z":120.000000},"Inside":true}},
{"event":"BOX_EVENT","gameTime":10.175735,"unixTimeSeconds":1774287118,"unixTimeMilliseconds":291,"frameCount":872,"data":{"Number":8,"Location":{"x":600.000000,"y":-380.000000,"z":120.000000},"Inside":false}},
{"event":"BOX_EVENT","gameTime":11.125744,"unixTimeSeconds":1774287119,"unixTimeMilliseconds":241,"frameCount":929,"data":{"Number":1,"Location":{"x":1300.000000,"y":0.000000,"z":120.000000},"Inside":true}},
{"event":"CUBE_INTERACTION","gameTime":12.409088,"unixTimeSeconds":1774287120,"unixTimeMilliseconds":525,"frameCount":1006,"data":{"IsGrabbed":true,"Timer":0.500005,"Distance":62,"Name":"cube4"}},
{"event":"CUBE_INTERACTION","gameTime":12.475755,"unixTimeSeconds":1774287120,"unixTimeMilliseconds":593,"frameCount":1010,"data":{"IsGrabbed":false,"Timer":0.566672,"Distance":65,"Name":"cube4"}},
{"event":"BOX_EVENT","gameTime":14.675820,"unixTimeSeconds":1774287122,"unixTimeMilliseconds":791,"frameCount":1142,"data":{"Number":1,"Location":{"x":1300.000000,"y":0.000000,"z":120.000000},"Inside":false}},
{"event":"BOX_EVENT","gameTime":14.992490,"unixTimeSeconds":1774287123,"unixTimeMilliseconds":108,"frameCount":1161,"data":{"Number":4,"Location":{"x":970.000000,"y":90.000000,"z":120.000000},"Inside":true}},
{"event":"BOX_EVENT","gameTime":15.225825,"unixTimeSeconds":1774287123,"unixTimeMilliseconds":341,"frameCount":1175,"data":{"Number":4,"Location":{"x":970.000000,"y":90.000000,"z":120.000000},"Inside":false}},
{"event":"FINAL_SURVEY","gameTime":26.309431,"unixTimeSeconds":1774287134,"unixTimeMilliseconds":425,"frameCount":1840,"data":{"Answers":{"How many cubes have you manipulated?":"1","Have you thoroughly explored the area?":"false","Do you know where the generated log file is?":"Yes! I can find the log file in the Saved\PersistentDownloadDir\LOGS directory!"}}},
{"event":"XP_STOP","gameTime":26.309431,"unixTimeSeconds":1774287134,"unixTimeMilliseconds":425,"frameCount":1840,"data":{}}]
```

## 📄 License

Copyright (C) 2026 [Your Name]

LogManager is free software released under the
**GNU General Public License v3.0** (GPL-3.0-only).
The full license text is available in the [LICENSE](LICENSE) file.

In short:
- You may use, study, modify, and redistribute this code.
- Any project that includes or modifies it must be distributed under
  the GPL v3, with its source code available.
- You must preserve the original copyright notices and author attribution.

Additional terms apply: see [NOTICE](NOTICE).

## Credits

Based on LogManager by [Your Name], https://github.com/[you]/[repo]

## 🧠 Academic Use

This software is primarily intended for:

* Academic research
* Experimental applications
* Educational purposes

## ⚠️ Disclaimer

This software is provided *"as is"*, without warranty of any kind.

## Planned future developments

* Advanced graphic user interface to facilitate use for non-developers. 
