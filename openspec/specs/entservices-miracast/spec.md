# miracast-plugin Specification

## Overview

Specification of the Miracast sink plugins `org.rdk.MiracastService` and `org.rdk.MiracastPlayer`: their JSON-RPC methods, events, validation rules, state behavior and platform interactions (power, WiFi, firewall).

## Description

The Miracast implementation exposes two Thunder plugin interfaces, `IMiracastService` and `IMiracastPlayer`, with related lifecycle, connection, playback and notification behavior. This single capability describes both so API behavior is derived consistently from the generated interface documentation (`MiracastService.md`, `MiracastPlayer.md`), the interface headers in the `entservices-apis` repository and the concrete C++ implementations.

Where the implementation differs from the generated documentation, the implementation is described (for example, `stopRequest` accepts only reason codes 300 and 301, and `updatePlayerState` rejects PAUSED). These are recorded under Open Queries.

## Purpose

Defines the externally observable contract of the Miracast sink plugins: `org.rdk.MiracastService` (P2P discovery, connection arbitration, launch requests) and `org.rdk.MiracastPlayer` (RTSP session, GStreamer playback, player environment). It covers JSON-RPC methods, events, validation, state behavior and platform interactions (power, WiFi, firewall).

## Requirements

### Requirement: Plugin identity and activation
The system SHALL expose two Thunder plugins, `org.rdk.MiracastService` and `org.rdk.MiracastPlayer`, each requiring the `Platform` precondition. Each plugin SHALL fail to activate if its implementation cannot be created or configured.

#### Scenario: Both plugins activate
- **WHEN** the Thunder framework starts and the `Platform` precondition is met
- **THEN** both callsigns are available and their JSON-RPC methods are registered

#### Scenario: Missing P2P control interface
- **GIVEN** the device properties do not define `WIFI_P2P_CTRL_INTERFACE`
- **WHEN** `org.rdk.MiracastService` is activated
- **THEN** activation fails and no MiracastService methods are registered

#### Scenario: Player RTSP handler fails to initialise
- **WHEN** `org.rdk.MiracastPlayer` is activated and its RTSP handler cannot be created
- **THEN** activation fails with "MiracastPlayer plugin could not be initialised"

### Requirement: Uniform method result
Every method SHALL return `message` (string) and `success` (bool). Request-level failures, such as invalid parameters or an invalid state, SHALL be reported as `success: false` with a reason in `message`, not as a transport error.

#### Scenario: Business-rule failure
- **WHEN** a method is called with an invalid parameter or in a state that does not permit it
- **THEN** the JSON-RPC call completes normally with `success: false` and an explanatory `message`

### Requirement: Enable and disable discovery
`org.rdk.MiracastService.setEnable` SHALL start (`enabled: true`) or stop (`enabled: false`) Miracast sink discovery. `getEnable` SHALL return the current `enabled` value with `success: true`. The initial value after activation SHALL be disabled.

#### Scenario: Enable from disabled
- **GIVEN** discovery is disabled
- **WHEN** `setEnable` is called with `enabled: true`
- **THEN** discovery starts and the result is `success: true`

#### Scenario: Enable when already enabled
- **GIVEN** discovery is enabled
- **WHEN** `setEnable` is called with `enabled: true`
- **THEN** the result is `success: false` with message "WFD Discovery already enabled."

#### Scenario: Disable when already disabled
- **GIVEN** discovery is disabled
- **WHEN** `setEnable` is called with `enabled: false`
- **THEN** the result is `success: false` with message "WFD Discovery already disabled."

#### Scenario: Disable while the player is running
- **GIVEN** the player has been launched for a session
- **WHEN** `setEnable` is called with `enabled: false`
- **THEN** the result is `success: false` with message "Failed as MiracastPlayer already Launched" and discovery stays enabled

#### Scenario: Read enable state
- **WHEN** `getEnable` is called
- **THEN** the result contains `enabled` matching the last successful `setEnable` and `success: true`

### Requirement: Firewall ports follow enable state
While discovery is enabled, the system SHALL allow inbound RTSP (tcp 7236), UDP streaming (udp 1990) and P2P-interface DHCP (udp 67). The system SHALL remove these rules when discovery is disabled or the service is deactivated, without leaving duplicate rules.

#### Scenario: Ports opened on enable
- **WHEN** discovery is enabled
- **THEN** the three firewall rules are present

#### Scenario: Ports closed on disable
- **WHEN** discovery is disabled or the service is deactivated while enabled
- **THEN** none of the three rules remain

### Requirement: Friendly name advertisement
The service SHALL advertise the device friendly name obtained from the system services plugin as the Miracast sink name and SHALL update it when the system friendly name changes. If the name is unavailable at start-up, the service SHALL retry every 2 seconds until it is obtained.

#### Scenario: Friendly name changes
- **WHEN** the system friendly name changes to a non-empty value
- **THEN** the advertised Miracast name is updated

### Requirement: Connection request notification
When a source device requests a connection, the service SHALL emit `onClientConnectionRequest` with `mac` and `name`. If the request is not answered within 40 seconds, the service SHALL abandon it and restart session discovery.

#### Scenario: Incoming request
- **GIVEN** discovery is enabled
- **WHEN** a source device attempts to connect
- **THEN** `onClientConnectionRequest` is emitted with the source `mac` and `name`

#### Scenario: Request unanswered
- **WHEN** 40 seconds pass without a call to `acceptClientConnection`
- **THEN** the pending request is abandoned and discovery restarts

### Requirement: Accept or reject a connection
`acceptClientConnection` SHALL take `requestStatus` equal to `"Accept"` or `"Reject"` (case-sensitive). Any other value SHALL return `success: false` with message "Supported 'requestStatus' parameter values are Accept or Reject". A valid value SHALL be applied only while a connection request is pending.

#### Scenario: Accept pending request
- **GIVEN** a connection request is pending
- **WHEN** `acceptClientConnection` is called with `"Accept"`
- **THEN** the connection proceeds and the result is `success: true`

#### Scenario: Reject pending request
- **GIVEN** a connection request is pending
- **WHEN** `acceptClientConnection` is called with `"Reject"`
- **THEN** the source is rejected, discovery restarts and the result is `success: true`

#### Scenario: Invalid value
- **WHEN** `acceptClientConnection` is called with `"accept"` or any other value
- **THEN** the result is `success: false` and no connection state changes

#### Scenario: No pending request
- **GIVEN** no connection request is pending
- **WHEN** `acceptClientConnection` is called with `"Accept"`
- **THEN** the call has no effect on any connection

### Requirement: Stop an accepted connection
`stopClientConnection` SHALL abort a connection that was accepted but has not yet launched the player, and then restart session discovery. The supplied `mac` and `name` MUST both match the connecting source (current or newly requested). Otherwise the call SHALL fail.

#### Scenario: Matching source
- **GIVEN** a connection was accepted and the player is not yet launched
- **WHEN** `stopClientConnection` is called with the matching `mac` and `name`
- **THEN** the connection is aborted, discovery restarts and the result is `success: true`

#### Scenario: Mismatched source
- **GIVEN** a connection was accepted
- **WHEN** `stopClientConnection` is called with a different `mac` or `name`
- **THEN** the result is `success: false` with message "Invalid MAC and Name"

#### Scenario: Wrong state
- **GIVEN** no connection is in the accepted state, or the player is already launched
- **WHEN** `stopClientConnection` is called
- **THEN** the result is `success: false` with message "Invalid state to process stopClientConnection"

### Requirement: Connection error notification
If connecting to an accepted source fails, the service SHALL emit `onClientConnectionError` with `mac`, `name`, `error_code` and `reason`. The reason SHALL be one of SUCCESS (100), P2P_CONNECT_FAILURE (101), P2P_GROUP_NEGOTIATION_FAILURE (102), P2P_GROUP_FORMATION_FAILURE (103) or GENERIC_FAILURE (104). The event SHALL NOT be emitted for sources whose connection was not accepted.

#### Scenario: P2P connect failure
- **GIVEN** a connection was accepted
- **WHEN** the P2P connection to the source fails
- **THEN** `onClientConnectionError` is emitted with `error_code` 101 and `reason` "P2P_CONNECT_FAILURE"

### Requirement: Player launch request
Once an accepted connection is established, the service SHALL emit `onLaunchRequest` with `device_parameters` containing `source_dev_ip`, `source_dev_mac`, `source_dev_name` and `sink_dev_ip`. It SHALL then treat the player as launched.

#### Scenario: Launch after accept
- **GIVEN** a connection was accepted and the P2P link is up
- **WHEN** the source IP is known
- **THEN** `onLaunchRequest` is emitted exactly once for that session

#### Scenario: Direct launch before request is reported
- **GIVEN** the source connects directly without a prior connection request event
- **WHEN** the launch is triggered
- **THEN** `onClientConnectionRequest` is emitted first and `onLaunchRequest` follows only after `acceptClientConnection` is `"Accept"`

### Requirement: Player state feedback to the service
`updatePlayerState` SHALL accept `playerState` IDLE (0), INITIATED (1), INPROGRESS (2), PLAYING (3) or STOPPED (4) with `clientMac` and `reasonCode`. Any other state, including PAUSED, SHALL return `success: false` with message "Invalid Player State". On STOPPED with any reason other than NEW_SRC_DEV_CONNECT_REQ (208), the service SHALL restart discovery if it is enabled.

#### Scenario: Player stopped normally
- **GIVEN** discovery is enabled
- **WHEN** `updatePlayerState` is called with STOPPED and reason 201 or 202
- **THEN** the session ends, discovery restarts and the result is `success: true`

#### Scenario: Stopped for a new source
- **WHEN** `updatePlayerState` is called with STOPPED and reason 208
- **THEN** the current session is flushed so the new source can connect and discovery is not restarted by this call

#### Scenario: Invalid player state
- **WHEN** `updatePlayerState` is called with an undefined or unsupported state
- **THEN** the result is `success: false` with message "Invalid Player State"

### Requirement: P2P backend discovery control
`setP2PBackendDiscovery` SHALL turn P2P backend discovery on (`enabled: true`) or off (`enabled: false`) independently of `setEnable`. The call SHALL return `success: true`.

#### Scenario: Toggle backend discovery
- **WHEN** `setP2PBackendDiscovery` is called with `enabled: true`
- **THEN** the result is `success: true` and backend discovery is on

### Requirement: Start playback
`org.rdk.MiracastPlayer.playRequest` SHALL begin an RTSP session and playback from `device_parameters` (`source_dev_ip`, `source_dev_mac`, `source_dev_name`, `sink_dev_ip`) and `video_rectangle` (`X`, `Y`, `W`, `H`). The rectangle MUST have `W > 0` and `H > 0`; otherwise the call SHALL return `success: false` and start nothing.

#### Scenario: Valid play request
- **WHEN** `playRequest` is called with valid devices and a 1920x1080 rectangle
- **THEN** the result is `success: true` and the player starts the session

#### Scenario: Invalid rectangle
- **WHEN** `playRequest` is called with `W` or `H` of 0 or less
- **THEN** the result is `success: false` and no session is started

#### Scenario: Default rectangle
- **GIVEN** no rectangle has been set
- **WHEN** the player is activated
- **THEN** its default video rectangle is X 0, Y 0, W 1920, H 1080

### Requirement: Stop playback
`stopRequest` SHALL tear down the RTSP session, stop the GStreamer pipeline and reset the player. It MUST accept only application stop reason codes 300 (APP_REQ_FOR_EXIT) and 301 (APP_REQ_FOR_NEW_CONNECTION). Any other `reasonCode` SHALL return `success: false` with message "UNKNOWN STOP REASON CODE RECEIVED".

#### Scenario: Stop for exit
- **WHEN** `stopRequest` is called with `reasonCode` 300
- **THEN** a teardown is sent to the source and the result is `success: true`

#### Scenario: Stop for new connection
- **WHEN** `stopRequest` is called with `reasonCode` 301
- **THEN** the session is torn down so the new source can connect and the result is `success: true`

#### Scenario: Unsupported reason
- **WHEN** `stopRequest` is called with any other value, such as 203
- **THEN** the result is `success: false` with message "UNKNOWN STOP REASON CODE RECEIVED"

### Requirement: Update video rectangle
`setVideoRectangle` SHALL resize the playback surface using `X`, `Y`, `W` and `H`. It SHALL return `success: false` with message "Invalid Video Rectangle Coords" if `W <= 0`, `H <= 0`, or the rectangle equals the current one.

#### Scenario: Changed rectangle
- **GIVEN** the current rectangle is 0,0,1920,1080
- **WHEN** `setVideoRectangle` is called with 100,100,1280,720
- **THEN** the surface is updated and the result is `success: true`

#### Scenario: Unchanged or invalid rectangle
- **WHEN** `setVideoRectangle` is called with the current rectangle, or with `W` or `H` of 0 or less
- **THEN** the result is `success: false` with message "Invalid Video Rectangle Coords"

### Requirement: Player environment arguments
`setEnvArguments` SHALL apply a list of `argName`/`argValue` pairs to the player process environment. Names MUST be non-empty and contain only letters, digits or `_`. Values MUST NOT contain CR or LF. The list MUST include `WAYLAND_DISPLAY`. The whole list SHALL be validated before any entry is applied, and any failure SHALL leave no entries applied.

#### Scenario: Valid list
- **WHEN** `setEnvArguments` is called with `WAYLAND_DISPLAY=wayland-0` and `XDG_RUNTIME_DIR=/run`
- **THEN** both are applied and the result is `success: true`

#### Scenario: Invalid name
- **WHEN** an entry has a name containing a character other than letters, digits or `_`
- **THEN** the result is `success: false` with message "Invalid environment variable name" and nothing is applied

#### Scenario: Invalid value
- **WHEN** an entry value contains CR or LF
- **THEN** the result is `success: false` with message "Invalid environment variable value" and nothing is applied

#### Scenario: Missing Wayland display
- **WHEN** the list has no `WAYLAND_DISPLAY` entry
- **THEN** the result is `success: false` with message "Failed, Missing Wayland Display Name" and any applied entries are removed

### Requirement: Clear player environment
`unsetEnvArguments` SHALL remove every variable previously applied through `setEnvArguments` or `setWesterosEnvironment` and return `success: true`. The system SHALL also clear them when the player reaches STOPPED.

#### Scenario: Explicit unset
- **GIVEN** environment arguments were applied
- **WHEN** `unsetEnvArguments` is called
- **THEN** those variables are removed and the result is `success: true`

#### Scenario: Cleared on stop
- **GIVEN** environment arguments were applied
- **WHEN** the player reaches STOPPED
- **THEN** those variables are removed

### Requirement: Deprecated Westeros environment methods
`setWesterosEnvironment` and `unsetWesterosEnvironment` SHALL remain available and SHALL behave identically to `setEnvArguments` and `unsetEnvArguments`, including validation and results. They are deprecated in favour of the `*EnvArguments` methods.

#### Scenario: Deprecated set behaves like new set
- **WHEN** `setWesterosEnvironment` is called with a list that `setEnvArguments` would reject
- **THEN** it is rejected with the same `message` and `success: false`

### Requirement: Player state notification
The player SHALL emit `onStateChange` on each notified state change with `name`, `mac`, `state`, `reason_code` and `reason`. `state` SHALL be IDLE, INITIATED, INPROGRESS, PLAYING, STOPPED or PAUSED. `reason` SHALL be SUCCESS (200), APP_REQ_TO_STOP (201), SRC_DEV_REQ_TO_STOP (202), RTSP_FAILURE (203), RTSP_TIMEOUT (204), RTSP_NOT_SUPPORTED (205), GST_FAILURE (206), INTERNAL_FAILURE (207) or NEW_SRC_DEV_CONNECT_REQ (208).

#### Scenario: Session start
- **WHEN** `playRequest` succeeds and the source negotiates
- **THEN** `onStateChange` is emitted with INITIATED, then INPROGRESS, then PLAYING once the first video frame is rendered

#### Scenario: RTSP failure
- **WHEN** RTSP negotiation fails
- **THEN** `onStateChange` is emitted with STOPPED and reason RTSP_FAILURE (203)

#### Scenario: Application stop
- **WHEN** `stopRequest` completes a teardown
- **THEN** `onStateChange` is emitted with STOPPED

### Requirement: Multiple notification subscribers
Each plugin SHALL deliver each event to every registered subscriber. Registering the same subscriber twice SHALL NOT cause duplicate delivery. Unregistering a subscriber that is not registered SHALL be reported as an error.

#### Scenario: Duplicate registration
- **GIVEN** a subscriber is registered
- **WHEN** it registers again and an event occurs
- **THEN** it receives the event once

### Requirement: Deep sleep and power-off handling
Before the device enters deep sleep or OFF, the service SHALL stop any active player session, stop discovery and release WiFi subscriptions. It SHALL do so within a bounded time and SHALL ask the power manager for extra time if teardown is slow. Teardown SHALL be asynchronous and SHALL acknowledge completion to the power manager. On return to ON, STANDBY or LIGHT_SLEEP, the service SHALL restore the WiFi and friendly-name subscriptions. It SHALL restart discovery only if discovery was enabled.

#### Scenario: Enter deep sleep while casting
- **GIVEN** discovery is enabled and the player is running
- **WHEN** the power state changes to deep sleep
- **THEN** the player is stopped first, discovery is stopped, and the power manager is told teardown is complete

#### Scenario: Resume from deep sleep
- **GIVEN** discovery was enabled before deep sleep
- **WHEN** the power state returns to ON
- **THEN** discovery restarts

#### Scenario: Disabled before deep sleep
- **GIVEN** discovery was disabled before deep sleep
- **WHEN** the power state returns to ON
- **THEN** discovery stays disabled

#### Scenario: Enable during deep sleep
- **GIVEN** deep sleep is in progress
- **WHEN** `setEnable` is called with `enabled: true`
- **THEN** the enabled flag is recorded but discovery starts only when the device resumes

### Requirement: WiFi connection coordination
While discovery is enabled, the service SHALL pause discovery when the device WiFi state is CONNECTING and resume it when the state becomes CONNECTED or FAILED. If neither occurs within 30 seconds, it SHALL resume discovery anyway. WiFi state changes SHALL be ignored during deep sleep.

#### Scenario: WiFi connecting
- **GIVEN** discovery is enabled
- **WHEN** the WiFi state becomes CONNECTING
- **THEN** discovery pauses

#### Scenario: WiFi connect timeout
- **GIVEN** discovery was paused for WiFi connecting
- **WHEN** 30 seconds pass with no CONNECTED or FAILED state
- **THEN** discovery resumes

#### Scenario: Discovery disabled
- **GIVEN** discovery is disabled
- **WHEN** the WiFi state changes
- **THEN** discovery is not started

### Requirement: Clean deactivation
On deactivation, each plugin SHALL unregister its methods and subscriptions and stop its worker threads and timers. The service SHALL also close firewall rules if they were open. The player SHALL destroy its RTSP and GStreamer instances.

#### Scenario: Service deactivated while enabled
- **GIVEN** discovery is enabled
- **WHEN** `org.rdk.MiracastService` is deactivated
- **THEN** discovery stops, timers are cancelled and the firewall rules are removed

## Architecture / Design

- `org.rdk.MiracastService` is a JSON-RPC plugin shell that hosts a COM-RPC implementation. The implementation owns a P2P controller thread that drives Wi-Fi Direct discovery, negotiation, group formation and DHCP.
- `org.rdk.MiracastPlayer` is a JSON-RPC plugin shell that hosts a COM-RPC implementation. The implementation owns an RTSP message-handler thread and a GStreamer playback pipeline.
- The service tracks a connection state: IDLE, DISCOVERABLE, RESTARTING_SESSION, CONNECTING, CONNECTION_ACCEPTED, CONNECTION_REJECTED, CONNECTION_ERROR, PLAYER_LAUNCHED, APP_REQ_TO_ABORT_CONNECTION, DIRECT_LAUNCH_REQUESTED and DIRECT_LAUNCH_WITH_CONNECTING.
- The player reports its state to its subscribers through `onStateChange`. A resident application or widget relays that state to the service through `updatePlayerState`.
- The service integrates with the PowerManager plugin (pre-change handling for deep sleep), the system services plugin (friendly name) and the WiFi plugin (connection state).

Component to code mapping:

| Component | Code |
| :-- | :-- |
| Service plugin shell | `Miracast/MiracastService/MiracastService.h`, `Miracast/MiracastService/MiracastService.cpp` |
| Service implementation (API, power, WiFi, friendly name, firewall) | `Miracast/MiracastService/MiracastServiceImplementation.h`, `Miracast/MiracastService/MiracastServiceImplementation.cpp` |
| P2P controller thread (discovery, negotiation, DHCP) | `Miracast/MiracastService/MiracastController.h`, `Miracast/MiracastService/MiracastController.cpp` |
| P2P control interface | `Miracast/MiracastService/P2P/MiracastP2P.h`, `Miracast/MiracastService/P2P/MiracastP2P.cpp` |
| Firewall helper | `Miracast/MiracastService/miracast_firewall.sh` |
| Player plugin shell | `Miracast/MiracastPlayer/MiracastPlayer.h`, `Miracast/MiracastPlayer/MiracastPlayer.cpp` |
| Player implementation (API, environment, events) | `Miracast/MiracastPlayer/MiracastPlayerImplementation.h`, `Miracast/MiracastPlayer/MiracastPlayerImplementation.cpp` |
| RTSP message handler | `Miracast/MiracastPlayer/RTSP/MiracastRTSPMsg.h`, `Miracast/MiracastPlayer/RTSP/MiracastRTSPMsg.cpp` |
| GStreamer playback | `Miracast/MiracastPlayer/MiracastGstPlayer.h`, `Miracast/MiracastPlayer/Generic/MiracastGstPlayer.cpp` |
| Shared helpers (message queue, threads, command execution, logging) | `Miracast/common/MiracastCommon.h`, `Miracast/common/MiracastCommon.cpp`, `Miracast/common/MiracastLogger.h`, `Miracast/common/MiracastLogger.cpp` |

```
 Source device --P2P/RTSP--> MiracastService --onLaunchRequest--> App/Widget
                                   ^                                  |
                                   | updatePlayerState                | playRequest
                                   +----------------------------------+--> MiracastPlayer
                                                                           (RTSP + GStreamer)
```

## External Interfaces

- `org.rdk.MiracastService` methods: `setEnable`, `getEnable`, `acceptClientConnection`, `stopClientConnection`, `updatePlayerState`, `setP2PBackendDiscovery`.
- `org.rdk.MiracastService` events: `onClientConnectionRequest`, `onClientConnectionError`, `onLaunchRequest`.
- `org.rdk.MiracastPlayer` methods: `playRequest`, `stopRequest`, `setVideoRectangle`, `setEnvArguments`, `unsetEnvArguments`, `setWesterosEnvironment` (deprecated), `unsetWesterosEnvironment` (deprecated).
- `org.rdk.MiracastPlayer` event: `onStateChange`.
- Network: inbound tcp 7236 (RTSP), udp 1990 (streaming) and udp 67 (DHCP on the P2P interface).
- Device property: `WIFI_P2P_CTRL_INTERFACE` selects the P2P control interface.
- Parameters and results: every method returns `message` (string) and `success` (bool). Input parameters are `enabled` (bool), `requestStatus` (string), `clientMac` and `clientName` (strings), `playerState` (enum), `reasonCode` (int), `device_parameters` (object), `video_rectangle` (`X`, `Y`, `W`, `H` ints) and `envArgs` (list of `argName`/`argValue` strings).

Example request and response (request from `MiracastService.md`, response message from the `IMiracastService.h` example):

```json
{"jsonrpc": "2.0", "id": 0, "method": "org.rdk.MiracastService.acceptClientConnection", "params": {"requestStatus": "Accept"}}
{"jsonrpc": "2.0", "id": 0, "result": {"message": "Connection accepted", "success": true}}
```

Example event (from `MiracastPlayer.md`):

```json
{"jsonrpc": "2.0", "method": "org.rdk.MiracastPlayer.onStateChange", "params": {"name": "Miracast Source Device", "mac": "00:1A:2B:3C:4D:5E", "state": "PLAYING", "reason_code": "MIRACAST_CONNECTED", "reason": "SUCCESS"}}
```

## Performance

- Unanswered connection request: abandoned after 40 seconds.
- WiFi CONNECTING pause: discovery resumes after 30 seconds if no CONNECTED or FAILED state arrives.
- Friendly-name retry interval: 2 seconds.
- Deep-sleep teardown: 8 seconds are reserved from the power manager, extended in 2-second steps up to 30 seconds. The player stop wait is 3 seconds (3000 ms) and the P2P teardown wait is 4 seconds (4000 ms).
- Targets: a deep-sleep or power-off transition completes within the 30 second maximum delay. If teardown exceeds that limit, no further delay is requested.
- Results and validation: there are no automated performance tests or benchmarks for these timings. This is recorded under Open Queries.

## Security

- Firewall rules for the three Miracast ports are present only while discovery is enabled and are removed on disable or deactivation without leaving duplicates.
- Environment arguments are validated as a whole before any is applied. Names are restricted to letters, digits and `_`, and values must not contain CR or LF.
- `acceptClientConnection` accepts only the exact values `"Accept"` and `"Reject"`.

Threat analysis:

| Threat | Mitigation in the specified behavior |
| :-- | :-- |
| A malicious or malformed environment argument forges log lines or injects unexpected variables | Names are restricted to letters, digits and `_`, values must not contain CR or LF, and the whole list is rejected on the first invalid entry. |
| An untrusted peer reaches the sink over the network | The firewall allows tcp 7236 and udp 1990 only from 192.168.0.0/16 and udp 67 only on `p2p` interfaces, and only while discovery is enabled. |
| An unwanted source casts to the device | Each connection request is raised to the application, which must call `acceptClientConnection` with `"Accept"`. Unanswered requests expire after 40 seconds. |
| Shell injection through the firewall helper | The helper is started directly with fixed arguments (`enable` or `disable`), without a shell. |

Validation: the env-argument validators are exercised by `isValidEnvName` and `isValidEnvValue` cases in `Tests/L1Tests/tests/test_MiracastPlayer.cpp`. Firewall behavior is not covered by an automated test and is recorded under Open Queries.

## Versioning & Compatibility

- Both interface documents report module version 1.0.0.
- The plugin build defines the API version as major 2, minor 0, patch 0 for each plugin (`MIRACAST_SERVICE_API_VERSION_NUMBER_*` in `Miracast/MiracastService/CMakeLists.txt` and `MIRACAST_PLAYER_API_VERSION_NUMBER_*` in `Miracast/MiracastPlayer/CMakeLists.txt`). Changes are recorded in `Miracast/CHANGELOG.md`. The difference from the 1.0.0 in the interface documents is recorded under Open Queries.
- `setWesterosEnvironment` and `unsetWesterosEnvironment` are retained for backward compatibility and are deprecated in favour of `setEnvArguments` and `unsetEnvArguments`. They behave identically to the new methods.
- Migration path: callers of the deprecated Westeros methods migrate by calling `setEnvArguments` and `unsetEnvArguments` with the same arguments. No other migration is required.

## Conformance Testing & Validation

- L1 unit tests: `Tests/L1Tests/tests/test_MiracastService.cpp` and `Tests/L1Tests/tests/test_MiracastPlayer.cpp`. They cover method registration, player stop and failure events, environment argument handling and the P2P connection outcomes.
- Automation: the `L1-tests` workflow in `.github/workflows/L1-tests.yml` builds and runs the L1 tests in a CI pipeline on push and pull request, with and without coverage.
- Documentation: `Tests/README.md` describes how to run the L1 tests locally.
- Results: pass or fail results and coverage data are produced by each CI run.
- Each scenario in the Requirements section is written so it can be turned into a test case.

## Covered Code

- Miracast/MiracastService/MiracastService.h:
    - MiracastService
    - MiracastService::~MiracastService
    - MiracastService::Deactivated
- Miracast/MiracastService/MiracastService.cpp:
    - MiracastService::Initialize
    - MiracastService::Deinitialize
    - MiracastService::Information
    - MiracastService::Deactivated
- Miracast/MiracastService/MiracastServiceImplementation.h:
    - MiracastServiceImplementation
    - MiracastServiceImplementation::Dispatch
    - MiracastServiceImplementation::dispatchEvent
    - MiracastServiceImplementation::getCurrentServiceState
    - MiracastServiceImplementation::changeServiceState
    - MiracastServiceImplementation::envGetValue
    - MiracastServiceImplementation::getThunderPlugins
    - MiracastServiceImplementation::subscribeWiFiEvents
    - MiracastServiceImplementation::releaseWiFiPlugin
    - MiracastServiceImplementation::updateSystemFriendlyName
    - MiracastServiceImplementation::setEnableInternal
    - MiracastServiceImplementation::setFirewallPorts
    - MiracastServiceImplementation::InitializePowerManager
    - MiracastServiceImplementation::InitializePowerState
    - MiracastServiceImplementation::registerEventHandlers
    - MiracastServiceImplementation::onPowerModePreChange
    - MiracastServiceImplementation::requestPowerModeChangeDelay
    - MiracastServiceImplementation::startPowerDelayMonitor
    - MiracastServiceImplementation::stopPowerDelayMonitor
    - MiracastServiceImplementation::powerDelayMonitor
    - MiracastServiceImplementation::stopActivePlayerSession
    - MiracastServiceImplementation::onPlayerStopped
    - MiracastServiceImplementation::getPowerStateString
    - MiracastServiceImplementation::setPowerStateInternal
    - MiracastServiceImplementation::InitializeSystemServices
    - MiracastServiceImplementation::registerSystemEventHandlers
    - MiracastServiceImplementation::unregisterSystemEventHandlers
    - MiracastServiceImplementation::setWiFiStateInternal
    - MiracastServiceImplementation::onFriendlyNameUpdateHandler
    - MiracastServiceImplementation::onWIFIStateChangedHandler
    - MiracastServiceImplementation::monitor_friendly_name_timercallback
    - MiracastServiceImplementation::monitor_wifi_connection_state_timercallback
    - MiracastServiceImplementation::monitor_miracast_connection_timercallback
    - MiracastServiceImplementation::remove_wifi_connection_state_timer
    - MiracastServiceImplementation::remove_miracast_connection_timer
    - MiracastServiceImplementation::remove_friendly_name_timer
- Miracast/MiracastService/MiracastServiceImplementation.cpp:
    - MiracastServiceImplementation::Register
    - MiracastServiceImplementation::Unregister
    - MiracastServiceImplementation::Configure
    - MiracastServiceImplementation::SetEnabled
    - MiracastServiceImplementation::GetEnabled
    - MiracastServiceImplementation::AcceptClientConnection
    - MiracastServiceImplementation::StopClientConnection
    - MiracastServiceImplementation::UpdatePlayerState
    - MiracastServiceImplementation::SetP2PBackendDiscovery
    - MiracastServiceImplementation::onMiracastServiceClientConnectionRequest
    - MiracastServiceImplementation::onMiracastServiceClientConnectionError
    - MiracastServiceImplementation::onMiracastServiceLaunchRequest
    - MiracastServiceImplementation::onStateChange
    - MiracastServiceImplementation::setFirewallPorts
    - MiracastServiceImplementation::updateSystemFriendlyName
    - MiracastServiceImplementation::onFriendlyNameUpdateHandler
    - MiracastServiceImplementation::onPowerModePreChange
    - MiracastServiceImplementation::setPowerStateInternal
    - MiracastServiceImplementation::stopActivePlayerSession
    - MiracastServiceImplementation::setWiFiStateInternal
    - MiracastServiceImplementation::onWIFIStateChangedHandler
    - MiracastServiceImplementation::monitor_miracast_connection_timercallback
    - MiracastServiceImplementation::monitor_wifi_connection_state_timercallback
    - MiracastServiceImplementation::monitor_friendly_name_timercallback
- Miracast/MiracastService/MiracastController.h:
    - MiracastController
    - MiracastController::destroyInstance
    - MiracastController::create_ControllerFramework
    - MiracastController::destroy_ControllerFramework
    - MiracastController::Controller_Thread
    - MiracastController::send_thundermsg_to_controller_thread
    - MiracastController::event_handler
    - MiracastController::parse_p2p_event_data
    - MiracastController::convertP2PtoSessionActions
    - MiracastController::set_enable
    - MiracastController::setP2PBackendDiscovery
    - MiracastController::checkAndInitiateP2PBackendDiscovery
    - MiracastController::start_discoveryAsync
    - MiracastController::stop_discoveryAsync
    - MiracastController::stop_discoveryAndWait
    - MiracastController::restart_discoveryAsync
    - MiracastController::restart_session
    - MiracastController::restart_session_discovery
    - MiracastController::stop_session
    - MiracastController::flush_current_session
    - MiracastController::accept_client_connection
    - MiracastController::switch_launch_request_context
    - MiracastController::notify_ConnectionRequest
    - MiracastController::discover_devices
    - MiracastController::stop_discover_devices
    - MiracastController::connect_device
    - MiracastController::connect_Sink
    - MiracastController::cancel_negotiation
    - MiracastController::remove_P2PGroupInstance
    - MiracastController::set_WFDParameters
    - MiracastController::start_DHCPServer
    - MiracastController::start_DHCPClient
    - MiracastController::initiate_TCP
    - MiracastController::getifNameByIPv4
    - MiracastController::getConnectionStatusByARPING
    - MiracastController::remove_ARPEntry
    - MiracastController::create_DeviceCacheData
    - MiracastController::get_connection_status
    - MiracastController::get_connected_device_mac
    - MiracastController::get_device_name
    - MiracastController::get_localIp
    - MiracastController::set_localIp
    - MiracastController::get_wfd_streaming_port_number
    - MiracastController::set_FriendlyName
    - MiracastController::get_FriendlyName
    - MiracastController::set_SourcePeerIface
    - MiracastController::get_SourcePeerIface
    - MiracastController::set_WFDSourceMACAddress
    - MiracastController::get_WFDSourceMACAddress
    - MiracastController::reset_WFDSourceMACAddress
    - MiracastController::set_WFDSourceName
    - MiracastController::get_WFDSourceName
    - MiracastController::reset_WFDSourceName
    - MiracastController::set_NewSourceMACAddress
    - MiracastController::get_NewSourceMACAddress
    - MiracastController::reset_NewSourceMACAddress
    - MiracastController::set_NewSourceName
    - MiracastController::get_NewSourceName
    - MiracastController::reset_NewSourceName
    - MiracastController::~MiracastController
- Miracast/MiracastService/MiracastController.cpp:
    - ControllerThreadCallback
    - appendDhcpOutput
    - MiracastController::set_enable
    - MiracastController::accept_client_connection
    - MiracastController::restart_session_discovery
    - MiracastController::flush_current_session
    - MiracastController::switch_launch_request_context
    - MiracastController::start_discoveryAsync
    - MiracastController::stop_discoveryAsync
    - MiracastController::stop_discoveryAndWait
    - MiracastController::restart_discoveryAsync
    - MiracastController::set_FriendlyName
    - MiracastController::notify_ConnectionRequest
- Miracast/MiracastService/P2P/MiracastP2P.h:
    - MiracastP2P::Init
    - MiracastP2P::destroyInstance
    - MiracastP2P::~MiracastP2P
    - MiracastP2P::p2pInit
    - MiracastP2P::p2pUninit
    - MiracastP2P::p2pExecute
    - MiracastP2P::p2pWpaCtrlSendCmd
    - MiracastP2P::p2pCtrlMonitorThread
    - MiracastP2P::Release_P2PCtrlInterface
    - MiracastP2P::executeCommand
    - MiracastP2P::discover_devices
    - MiracastP2P::stop_discover_devices
    - MiracastP2P::connect_device
    - MiracastP2P::cancel_negotiation
    - MiracastP2P::remove_GroupInterface
    - MiracastP2P::set_WFDParameters
    - MiracastP2P::reset_WFDParameters
    - MiracastP2P::get_FriendlyName
    - MiracastP2P::set_FriendlyName
- Miracast/MiracastService/P2P/MiracastP2P.cpp:
    - p2p_monitor_thread
    - MiracastP2P::discover_devices
    - MiracastP2P::stop_discover_devices
    - MiracastP2P::connect_device
    - MiracastP2P::cancel_negotiation
    - MiracastP2P::set_FriendlyName
- Miracast/MiracastService/miracast_firewall.sh
- Miracast/MiracastPlayer/MiracastPlayer.h:
    - MiracastPlayer
    - MiracastPlayer::~MiracastPlayer
    - MiracastPlayer::Deactivated
- Miracast/MiracastPlayer/MiracastPlayer.cpp:
    - MiracastPlayer::Initialize
    - MiracastPlayer::Deinitialize
    - MiracastPlayer::Information
    - MiracastPlayer::Deactivated
- Miracast/MiracastPlayer/MiracastPlayerImplementation.h:
    - MiracastPlayerImplementation::Dispatch
    - MiracastPlayerImplementation::dispatchEvent
    - MiracastPlayerImplementation::unsetEnvArgumentsInternal
    - MiracastPlayerImplementation::stateDescription
- Miracast/MiracastPlayer/MiracastPlayerImplementation.cpp:
    - MiracastPlayerImplementation::Register
    - MiracastPlayerImplementation::Unregister
    - MiracastPlayerImplementation::Configure
    - MiracastPlayerImplementation::PlayRequest
    - MiracastPlayerImplementation::StopRequest
    - MiracastPlayerImplementation::SetVideoRectangle
    - MiracastPlayerImplementation::SetWesterosEnvironment
    - MiracastPlayerImplementation::UnsetWesterosEnvironment
    - MiracastPlayerImplementation::SetEnvArguments
    - MiracastPlayerImplementation::UnsetEnvArguments
    - MiracastPlayerImplementation::onStateChange
    - MiracastPlayerImplementation::unsetEnvArgumentsInternal
    - isValidEnvName
    - isValidEnvValue
- Miracast/MiracastPlayer/RTSP/MiracastRTSPMsg.h:
    - MiracastRTSPMsg::destroyInstance
    - MiracastRTSPMsg::~MiracastRTSPMsg
    - MiracastRTSPMsg::create_RTSPThread
    - MiracastRTSPMsg::RTSPMessageHandler_Thread
    - MiracastRTSPMsg::send_msgto_rtsp_msg_hdler_thread
    - MiracastRTSPMsg::set_state
    - MiracastRTSPMsg::get_state
    - MiracastRTSPMsg::store_srcsink_info
    - MiracastRTSPMsg::initiate_TCP
    - MiracastRTSPMsg::Release_SocketAndEpollDescriptor
    - MiracastRTSPMsg::send_rstp_msg
    - MiracastRTSPMsg::send_rtsp_reply_sink2src
    - MiracastRTSPMsg::rtsp_sink2src_request_msg_handling
    - MiracastRTSPMsg::generate_request_response_msg
    - MiracastRTSPMsg::generate_RequestSequenceNumber
    - MiracastRTSPMsg::get_RequestSequenceNumber
    - MiracastRTSPMsg::IsValidSequenceNumber
    - MiracastRTSPMsg::wait_data_timeout
    - MiracastRTSPMsg::receive_buffer_timedOut
    - MiracastRTSPMsg::get_wait_timeout
    - MiracastRTSPMsg::set_wait_timeout
    - MiracastRTSPMsg::get_parser_field_value
    - MiracastRTSPMsg::get_parser_field_n_value_by_name
    - MiracastRTSPMsg::parse_received_parser_field_value
    - MiracastRTSPMsg::validate_rtsp_options_request
    - MiracastRTSPMsg::validate_rtsp_getparameter_request
    - MiracastRTSPMsg::validate_rtsp_setparameter_request
    - MiracastRTSPMsg::validate_rtsp_generic_request_response
    - MiracastRTSPMsg::validate_rtsp_trigger_request_ack
    - MiracastRTSPMsg::validate_rtsp_trigger_method_request
    - MiracastRTSPMsg::validate_rtsp_receive_buffer_handling
    - MiracastRTSPMsg::validate_rtsp_post_m1_m7_xchange
    - MiracastRTSPMsg::validate_rtsp_m1_msg_m2_send_request
    - MiracastRTSPMsg::validate_rtsp_m2_request_ack
    - MiracastRTSPMsg::validate_rtsp_m3_response_back
    - MiracastRTSPMsg::validate_rtsp_m4_response_back
    - MiracastRTSPMsg::validate_rtsp_m5_msg_m6_send_request
    - MiracastRTSPMsg::validate_rtsp_m6_ack_m7_send_request
    - MiracastRTSPMsg::validateGetParameterContentLength
    - MiracastRTSPMsg::start_streaming
    - MiracastRTSPMsg::stop_streaming
    - MiracastRTSPMsg::updateVideoRectangle
    - MiracastRTSPMsg::IsWFDUnicastSupported
    - MiracastRTSPMsg::set_WFDVideoFormat
    - MiracastRTSPMsg::set_WFDAudioCodecs
    - MiracastRTSPMsg::set_WFDClientRTPPorts
    - MiracastRTSPMsg::set_WFDUIBCCapability
    - MiracastRTSPMsg::set_WFDContentProtection
    - MiracastRTSPMsg::set_WFDSecScreenSharing
    - MiracastRTSPMsg::set_WFDPortraitDisplay
    - MiracastRTSPMsg::set_WFDSecRotation
    - MiracastRTSPMsg::set_WFDSecHWRotation
    - MiracastRTSPMsg::set_WFDSecFrameRate
    - MiracastRTSPMsg::set_WFDPresentationURL
    - MiracastRTSPMsg::set_WFDTransportProfile
    - MiracastRTSPMsg::set_WFDStreamingPortNumber
    - MiracastRTSPMsg::set_WFDEnableDisableUnicast
    - MiracastRTSPMsg::set_WFDSessionNumber
    - MiracastRTSPMsg::set_WFDDisplayEDID
    - MiracastRTSPMsg::set_WFDConnectorType
    - MiracastRTSPMsg::set_WFDRequestResponseTimeout
- Miracast/MiracastPlayer/RTSP/MiracastRTSPMsg.cpp:
    - parseRtspInteger
    - parseRtspSize
    - RTSPMsgHandlerCallback
    - MiracastRTSPMsg::get_parser_field_value
    - MiracastRTSPMsg::set_state
    - MiracastRTSPMsg::stop_streaming
    - MiracastRTSPMsg::updateVideoRectangle
    - MiracastRTSPMsg::RTSPMessageHandler_Thread
    - MiracastRTSPMsg::send_msgto_rtsp_msg_hdler_thread
- Miracast/MiracastPlayer/MiracastGstPlayer.h:
    - MiracastGstPlayer::destroyInstance
    - MiracastGstPlayer::~MiracastGstPlayer
    - MiracastGstPlayer::launch
    - MiracastGstPlayer::stop
    - MiracastGstPlayer::pause
    - MiracastGstPlayer::resume
    - MiracastGstPlayer::seekTo
    - MiracastGstPlayer::getDuration
    - MiracastGstPlayer::getCurrentPosition
    - MiracastGstPlayer::getPlayerstate
    - MiracastGstPlayer::get_player_statistics
    - MiracastGstPlayer::setVideoRectangle
    - MiracastGstPlayer::updateVideoSinkRectangle
    - MiracastGstPlayer::createPipeline
    - MiracastGstPlayer::changePipelineState
    - MiracastGstPlayer::print_pipeline_state
    - MiracastGstPlayer::notifyPlaybackState
    - MiracastGstPlayer::onFirstVideoFrameCallback
    - MiracastGstPlayer::appendPipelineBusMessage
    - MiracastGstPlayer::playbinPipelineBusMessage
    - MiracastGstPlayer::appendPipelineNewSampleHandler
    - MiracastGstPlayer::gstBufferReleaseCallback
    - MiracastGstPlayer::gst_bin_need_data
    - MiracastGstPlayer::gst_bin_enough_data
    - MiracastGstPlayer::source_setup
    - MiracastGstPlayer::update_rtsp_capability_completion_status
- Miracast/MiracastPlayer/Generic/MiracastGstPlayer.cpp:
    - MiracastGstPlayer::launch
    - MiracastGstPlayer::stop
    - MiracastGstPlayer::setVideoRectangle
    - MiracastGstPlayer::notifyPlaybackState
- Miracast/common/MiracastCommon.h:
    - MiracastCommon::parse_opt_flag
    - MiracastCommon::execute_SystemCommand
    - MiracastCommon::execute_PopenCommand
    - MiracastThread::start
    - MiracastThread::send_message
    - MiracastThread::receive_message
    - MessageQueue::sendData
    - MessageQueue::ReceiveData
    - MessageQueue::detachQueue
- Miracast/common/MiracastCommon.cpp:
    - appendMiracastCommandOutput
- Miracast/common/MiracastLogger.h:
    - MIRACAST::logger_init
    - MIRACAST::logger_deinit
    - MIRACAST::set_loglevel
- Miracast/MiracastService/MiracastService.config, Miracast/MiracastService/MiracastService.conf.in, Miracast/MiracastPlayer/MiracastPlayer.config, Miracast/MiracastPlayer/MiracastPlayer.conf.in:
    - plugin callsign, precondition and root configuration
- Tests/L1Tests/tests/test_MiracastService.cpp:
    - appendDhcpOutput
    - appendMiracastCommandOutput
- Tests/L1Tests/tests/test_MiracastPlayer.cpp:
    - isValidEnvName
    - isValidEnvValue
    - parseRtspInteger
    - parseRtspSize

---

## Open Queries

- `stopRequest` implementation accepts only reason codes 300 and 301, but the interface header example uses 203. Should the interface documentation or the implementation change?
- `IMiracastPlayer::State` includes PAUSED, but `IMiracastService::PlayerState` does not, so `updatePlayerState` rejects PAUSED. Is this intended?
- `MiracastService.md` shows the `onLaunchRequest` example payload without the `device_parameters` wrapper, which differs from the interface header. Which is authoritative?
- `MiracastService.md` shows a response example for `acceptClientConnection` that returns "Backend discovery status updated", which looks copied from `setP2PBackendDiscovery`.
- `setP2PBackendDiscovery` always returns `success: true`, even if the controller is unavailable. Should it report failure in that case?
- `acceptClientConnection` returns `success: true` for a valid value even when no request is pending and nothing changes. Should it report failure instead?
- The interface headers live in the separate `entservices-apis` repository. Which version of them does this spec track?
- The interface documents report version 1.0.0, while the plugin builds define API version 2.0.0. Which should the spec treat as authoritative?
- No automated performance tests exist for the 40s, 30s, 2s and deep-sleep timings. Should targets be measured in CI?
- No automated test covers `miracast_firewall.sh` or the firewall rules opened and closed by `setEnable`.
- The coverage script counts local variables such as `lock`, `lck`, `lk`, `ss` and `fs` and test event objects as methods. They are intentionally not listed under Covered Code.

## References

- MiracastService.md
- MiracastPlayer.md
- `IMiracastService.h` and `IMiracastPlayer.h` in the `entservices-apis` repository (`apis/MiracastService`, `apis/MiracastPlayer`)
- openspec/changes/entservices-miracast-plugin-spec/proposal.md
- .github/skills/openspec-templater/spec_template.md

## Change History

- [2026-12-22] - openspec-templater - Restructured to match spec template.
