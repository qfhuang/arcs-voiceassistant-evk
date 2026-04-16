# Smart Door Lock Local RTSP Preview Design

**Date:** 2026-04-02

**Status:** Approved

## Goal

Add a local RTSP preview flow for the smart door lock app. Pressing `K2` starts a 30-second RGB camera preview session that can be viewed from a PC with `VLC` or `ffplay`. The feature is for local validation only and does not include cloud upload, browser playback, or audio.

## Scope

### In Scope

- Use `K2` as the trigger key for a local RTSP preview session.
- Start one preview session per trigger and stop automatically after 30 seconds.
- Allow pressing `K2` again to stop the session early.
- Stream video as `MJPEG over RTSP`.
- Reuse the existing `micro-rtsp-c` sample structure where practical.
- Reconfigure the camera to `YUV422` during RTSP preview.
- Disable LCD preview while RTSP preview is active.
- Print the RTSP URL to the serial log for local testing.

### Out of Scope

- Cloud upload and relay.
- Browser playback.
- Audio capture and transport.
- Running RTSP preview and LCD preview at the same time.
- Optimizing for production bitrate, authentication, or remote access.

## Constraints And Assumptions

- The board does not currently support H.264 encoding, so RTMP and browser-native live playback are not part of the first phase.
- RTSP local validation will use standard desktop clients such as `ffplay` or `VLC`.
- The existing camera path currently uses `RGB565` by default for LCD preview.
- The existing JPEG path in `arcs-sdk/samples/network/micro-rtsp-c/av_stream/src/jpeg_encoder_ext.c` does not show direct `RGB565` handling, but it does support `YUV422`.
- The camera stack supports switching pixel format through `lisa_camera_set_pixformat(...)`.
- During RTSP preview, camera ownership is exclusive to the RTSP path.

## Recommended Approach

Use a dedicated RTSP preview session mode:

1. `K2` starts a session.
2. The camera is switched to `YUV422`.
3. A worker task captures camera frames, encodes them to JPEG, and feeds `micro-rtsp-c`.
4. The session stops after 30 seconds, on manual stop, or on fatal runtime error.
5. LCD preview remains unavailable during the session.

This approach is preferred because it matches the user interaction requirement, avoids an extra `RGB565 -> JPEG` conversion path, and stays close to the existing `micro-rtsp-c` sample implementation.

## Alternatives Considered

### Option A: Keep Camera In RGB565 And Convert Before JPEG

- Pros: preserves the current LCD-oriented camera format.
- Cons: adds a format conversion stage, raises CPU and memory pressure, and moves away from the existing sample's stronger path.

### Option B: Keep RTSP Service Always Running

- Pros: simpler server lifecycle and stable endpoint.
- Cons: weaker match to the "K2 trigger + timeout end" requirement and keeps resources active when not needed.

### Option C: Switch Camera To YUV422 Only For RTSP Sessions

- Pros: aligns with JPEG encoder capabilities, reduces conversion work, and keeps the rest of the product behavior unchanged.
- Cons: requires explicit camera mode switching and session-level resource management.

**Chosen:** Option C.

## Architecture

### Input Layer

`apps/smart-door-lock/service_button.c`

- Map `K2` single click to "start or stop RTSP preview session".
- If the stream manager is idle, request session start.
- If the stream manager is already streaming, request early stop.

### Session Manager

`src/category/smart_door_lock/cloud_stream_mgr.c`

- Continue using this module as the high-level stream session manager for now.
- Manage states:
  - `IDLE`
  - `STARTING`
  - `STREAMING`
  - `STOPPING`
  - `ERROR`
- Own the session timeout logic.
- Expose start/stop entry points used by the button service and core logic.

### RTSP Backend

New board-specific RTSP backend, for example:

- `apps/smart-door-lock/cloud_stream_rtsp.c`
- `apps/smart-door-lock/cloud_stream_rtsp.h`

Responsibilities:

- Initialize and stop the `micro-rtsp-c` server.
- Own JPEG encoder context and RTSP streamer/session objects.
- Manage the frame worker task.
- Publish the RTSP URL to logs after network is ready.

### Camera Path

`apps/smart-door-lock/camera_ops_lisa.c`

- Add explicit camera pixel-format switching support for RTSP sessions.
- Enter RTSP mode with `LISA_CAMERA_PIXFMT_YUV422`.
- Restore the normal mode after RTSP stop if needed by later product flows.

### Core Integration

`src/category/smart_door_lock/door_lock_core.c`

- Coordinate RTSP start/stop requests with other door-lock services.
- Ensure LCD preview is not active during RTSP mode.
- Keep logs concise and session-oriented rather than per-frame noisy.

## Data Flow

1. User presses `K2`.
2. Button service posts a "start RTSP preview" event.
3. Stream manager checks state and transitions from `IDLE` to `STARTING`.
4. LCD preview path is stopped or blocked.
5. Camera is configured to `YUV422`.
6. Camera starts capturing.
7. JPEG encoder initializes with `YUV422` input settings.
8. RTSP server starts on a fixed local URI such as `rtsp://<board_ip>:8554/mjpeg/1`.
9. Worker task loops:
   - capture one frame
   - encode frame to JPEG
   - send JPEG frame through `rtsp_streamer_stream_frame(...)`
10. Session ends on timeout, manual stop, or fatal error.
11. Worker task exits, RTSP server stops, camera stops, and state returns to `IDLE`.

## Session Parameters

Recommended first-pass defaults:

- Resolution: `320x240`
- Frame rate target: `5 fps`
- Timeout: `30 s`
- RTSP URI: `rtsp://<board_ip>:8554/mjpeg/1`
- Client transport for validation: RTSP over TCP

These settings reduce memory and bandwidth pressure while the full capture/encode/stream loop is being validated.

## Error Handling

### Start Failures

- Camera init/start failure: log error and return to `IDLE`.
- JPEG encoder init failure: stop camera and return to `IDLE`.
- RTSP server init/start failure: release JPEG resources, stop camera, return to `IDLE`.

### Runtime Failures

- Consecutive frame capture failures beyond a threshold: enter `ERROR`, then stop session.
- JPEG encode failure: enter `ERROR`, then stop session.
- RTSP send failure: count transient failures; stop session only if the failure persists.

### Client Presence

- No active RTSP client is not treated as an error.
- The session may still run for the full 30 seconds so the trigger behavior remains deterministic.

## Logging

Prefer session-level logs:

- session requested
- session started
- camera format switched to `YUV422`
- RTSP URL ready
- periodic stats every few seconds
- timeout stop
- manual stop
- error reason
- cleanup complete

Avoid per-frame info logs in the steady-state path.

## Verification Plan

### Build Verification

Use the existing build command:

```bash
./build.sh -S ./apps/smart-door-lock -DBUILD_REMOTE=y -DCONFIG_APLICATION_PACK_IMAGES=y -C
```

### Device Validation

1. Boot the board and connect Wi-Fi.
2. Confirm the board IP is printed.
3. Press `K2`.
4. Confirm logs show RTSP session start and the RTSP URL.
5. On a PC in the same LAN, run:

```bash
ffplay -rtsp_transport tcp rtsp://<board_ip>:8554/mjpeg/1 -fflags nobuffer -flags low_delay
```

6. Confirm the stream starts within a few seconds.
7. Confirm the stream stops automatically at 30 seconds.
8. Confirm pressing `K2` during streaming stops the session early.
9. Confirm LCD preview is unavailable during RTSP mode.

## Open Notes

- If JPEG hardware encoding later proves to handle `RGB565` directly, the design can be revisited, but that is not the first implementation target.
- If later requirements include browser playback or remote access, a separate relay or protocol conversion layer should be added rather than changing the local validation path first.
