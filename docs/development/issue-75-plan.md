# Implementation Plan — Issue #75: Home Assistant App Installation Support

This document records the approved implementation plan for [GitHub Issue #75](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/issues/75).

## 1. Architecture Summary

- **Single authoritative codebase**: `ChrisHansenTech/doorbell-mqtt-unifi` retains all C11 application source code, unit/integration/smoke tests, standalone Docker packaging (`Dockerfile`, `docker-entrypoint.sh`), Home Assistant App runtime packaging (`ha/Dockerfile`, `ha/run.sh`, `ha/lib/translate_config.sh`), HA wrapper tests (`tests/ha/`), and build/release workflows.
- **Dedicated distribution repository**: `ChrisHansenTech/ha-apps` (public, multi-app capable) holds only Home Assistant App Store metadata (`repository.yaml`, `doorbell-mqtt-unifi/config.yaml`, `translations/en.yaml`, `README.md`, `DOCS.md`, `CHANGELOG.md`, `icon.png`, `logo.png`), schema validation CI, and release-sync automation.
- **Zero C source code modifications for `v0.3.0`**: All required runtime paths (`DOORBELL_CONFIG_PATH`, `DOORBELL_PROFILES_DIR`, `DOORBELL_SOUNDS_DIR`, `DOORBELL_STATE_DIR`), env var overrides, `LOG_LEVEL`, and `SIGTERM` handling already exist in `v0.3.0`.
- **Thin multi-stage HA container image (`ha/Dockerfile`)**:
  - Copies `/app/doorbell-mqtt-unifi` and `/app/test-profile/` directly from `ghcr.io/chrishansentech/doorbell-mqtt-unifi:${APP_VERSION}` onto `debian:bookworm-slim` with `libssl3`, `libssh2-1`, `libpaho-mqtt1.3`, `ca-certificates`, `curl`, and `jq`.
  - Publishes versioned multi-arch (`linux/amd64`, `linux/arm64`) images to `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:<version>` without modifying standalone Docker or inheriting standalone `VOLUME ["/profiles", "/sounds"]` declarations.
  - Enables initial `0.3.0` App publication directly from existing stable `v0.3.0` without cutting a new C application feature release.

## 2. Configuration, Storage, and MQTT Design

- **Single source of truth**: Home Assistant Configuration UI (`/data/options.json`) is authoritative. On every startup, `ha/run.sh` atomically writes `/data/config.json` (mode `0600`) containing zero secrets and exports `UNIFI_PROTECT_RECOVERY_CODE`, `MQTT_PASSWORD`, `MQTT_KEYPASS`, `MQTT_CLIENT_ID`, and `LOG_LEVEL` via environment variables.
- **Storage layout** (`map` in `config.yaml`):
  - `app_config` (`read_only: false`) → `/config` (`/config/profiles`, `/config/sounds`, `/config/state`, optional `/config/certs`), backed up automatically by Home Assistant.
  - `media` (`read_only: true`) → `/media` (foundation for future dynamic audio / TTS enhancements).
  - `ssl` (`read_only: true`) → `/ssl` (optional MQTT TLS certificates).
  - Private `/data` → `options.json` and generated `config.json`, backed up automatically by Home Assistant.
- **MQTT service discovery**: Declares `hassio_api: true` and `services: ["mqtt:want"]`. Queries `GET http://supervisor/services/mqtt` with `Authorization: Bearer ${SUPERVISOR_TOKEN}` when `mqtt_auto_discover: true` and `mqtt_host` is empty; supports full manual MQTT override and automatic fallback to `/etc/ssl/certs/ca-certificates.crt` when TLS is enabled without a custom `mqtt_cafile`.
- **Lifecycle**: Uses Supervisor's default `init: true` (`tini`) and `exec /app/doorbell-mqtt-unifi` for clean `SIGTERM` shutdown without S6-overlay overhead.

## 3. Release Automation & Security

- **Target official release:** `v0.3.1` (patch release introducing Home Assistant App installation support with zero new C application features; dynamic SFX remains out of scope for `v0.4.0`).
- **CI**: `doorbell-mqtt-unifi` CI runs `make lint` (including `sh -n` on `ha/` scripts), `make test`, `make test-ha`, `make coverage`, `make release`, and `make test-san`; `ha-apps` CI runs `scripts/validate_apps.py`.
- **Release pipeline**:
  - `.github/workflows/ha-image.yml` (callable from `release.yml` and independently via `workflow_dispatch`) validates base image manifests, builds/pushes `doorbell-mqtt-unifi-ha:<version>`, verifies both `linux/amd64` and `linux/arm64` manifests on GHCR, and dispatches `doorbell-mqtt-unifi-release` to `ChrisHansenTech/ha-apps` using a least-privilege fine-grained PAT (`HA_APPS_DISPATCH_TOKEN` scoped strictly to `ChrisHansenTech/ha-apps` with `Contents: Read and write`).
  - `ChrisHansenTech/ha-apps/.github/workflows/sync-release.yml` re-verifies the published GHCR manifest, updates `config.yaml` and `CHANGELOG.md`, runs `scripts/validate_apps.py`, and opens a Pull Request against `main` for maintainer review.
  - A dedicated `testing` branch in `ChrisHansenTech/ha-apps` (`https://github.com/ChrisHansenTech/ha-apps#testing`) isolates release candidate testing from the stable `main` branch.
- **Out of scope**: Dynamic local/URL audio playback, FFmpeg transcoding, native TTS, LLM Vision, web/Ingress UI, media player entity, and multi-doorbell single-instance management.
