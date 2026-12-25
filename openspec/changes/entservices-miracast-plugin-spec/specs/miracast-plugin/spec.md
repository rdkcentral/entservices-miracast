# Spec Delta

## Purpose

Defines the externally observable contract of the Miracast sink plugins: `org.rdk.MiracastService` (P2P discovery, connection arbitration, launch requests) and `org.rdk.MiracastPlayer` (RTSP session, GStreamer playback, player environment). It covers JSON-RPC methods, events, validation, state behavior and platform interactions (power, WiFi, firewall).

## ADDED Requirements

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
