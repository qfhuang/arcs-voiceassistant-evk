# Scan Server Point-Read Mode Design

This document is superseded by `docs/superpowers/specs/2026-04-13-scan-cutline-callback-design.md`.

The implementation no longer uses a dedicated point-read mode. Instead, `scan_server`
derives the behavior from whether a cutline callback is registered:

- callback registered: return cutline images and skip OCR/TTS/translation
- callback cleared: restore the normal scan flow

Keep this file only as a redirect to the current design.
