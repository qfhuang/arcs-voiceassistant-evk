# Scan Server Point-Read Mode Plan

This plan is superseded by `docs/superpowers/specs/2026-04-13-scan-cutline-callback-design.md`
and the corresponding implementation in `src/server/scan_server/scan_server.c`.

The shipped approach removes the explicit point-read mode and uses cutline callback
registration as the single source of truth:

- `scan_server_set_cutline_cb(cb, user_data)` enables cutline callback flow
- `scan_server_set_cutline_cb(NULL, NULL)` restores the normal scan flow
- `scan_server` skips OCR/TTS/translation when a callback is active

Keep this file only as a redirect to the current design and implementation.
