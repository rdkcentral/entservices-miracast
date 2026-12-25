# Proposal

## Why

The Miracast implementation exposes two Thunder plugin interfaces, MiracastService and MiracastPlayer, with related lifecycle, connection, playback, and notification behavior. A repository-level capability specification is needed so API behavior is derived consistently from both the generated interface documentation and the concrete C++ implementations.

## What Changes

- Add one Miracast plugin capability covering service discovery, connection decisions, player lifecycle, environment configuration, and lifecycle notifications.
- Document the MiracastService JSON-RPC methods and events implemented by `org.rdk.MiracastService`.
- Document the MiracastPlayer JSON-RPC methods and event implemented by `org.rdk.MiracastPlayer`.
- Capture validation, state transition, power/deep-sleep, and P2P integration behavior needed to interpret the public APIs.

## Capabilities

### New Capabilities
- `miracast-plugin`: Service discovery and connection management, Miracast playback control, environment setup, state synchronization, and notifications across the MiracastService and MiracastPlayer Thunder plugins.

### Modified Capabilities
- None.

## Impact

- Public Thunder JSON-RPC APIs in `org.rdk.MiracastService` and `org.rdk.MiracastPlayer`.
- COM-RPC implementations and notification interfaces declared in `IMiracastService` and `IMiracastPlayer`.
- P2P discovery/controller behavior, GStreamer/RTSP playback, Westeros/Wayland environment, power management, system services, and firewall state.
