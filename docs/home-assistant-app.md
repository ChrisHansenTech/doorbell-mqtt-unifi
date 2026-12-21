# Home Assistant App Guide

**Doorbell MQTT UniFi** is available as a native **Home Assistant App** (formerly known as an Add-on) for **Home Assistant OS (HAOS)** and **Home Assistant Supervised** (`amd64` and `aarch64`) via the [`ChrisHansenTech/ha-apps`](https://github.com/ChrisHansenTech/ha-apps) repository.

[![Open your Home Assistant instance and show the add add-on repository dialog with a specific repository URL pre-filled.](https://my.home-assistant.io/badges/supervisor_add_addon_repository.svg)](https://my.home-assistant.io/redirect/supervisor_add_addon_repository/?repository_url=https%3A%2F%2Fgithub.com%2FChrisHansenTech%2Fha-apps)

> **Authoritative User Guide:** For complete end-user instructions — including installation, configuration options, automatic/manual MQTT setup, persistent file management, profile creation, ad-hoc SFX setup, standalone Docker migration, backups, updates, and troubleshooting — see the authoritative **[Doorbell MQTT UniFi Home Assistant App Documentation (`DOCS.md`)](https://github.com/ChrisHansenTech/ha-apps/blob/main/doorbell-mqtt-unifi/DOCS.md)** (also displayed directly in the App's **Documentation** tab inside Home Assistant) or follow the step-by-step **[Home Assistant App Setup Guide](https://chrishansen.tech/posts/doorbell-mqtt-unifi-home-assistant-app-setup/)**.
>
> For **Home Assistant Container** or **Home Assistant Core** installations (which do not include the Supervisor App Store), or for **multi-doorbell** deployments, use the [Standalone Docker installation](../README.md#option-2-standalone-docker).

This document preserves technical architecture, runtime path mappings, release automation, and contributor testing details for maintainers working in `ChrisHansenTech/doorbell-mqtt-unifi`.

---

## Architecture & Repository Separation

- **`ChrisHansenTech/doorbell-mqtt-unifi`** *(this repository)*: Authoritative C11 application source code, automated tests, standalone Docker image (`Dockerfile`), Home Assistant App runtime image (`ha/Dockerfile` + `ha/run.sh` + `ha/lib/translate_config.sh`), and CI/release workflows.
- **`ChrisHansenTech/ha-apps`**: Home Assistant App Store distribution repository (`repository.yaml`, `doorbell-mqtt-unifi/config.yaml`, `translations/en.yaml`, `README.md`, `DOCS.md`, `CHANGELOG.md`, `icon.png`, `logo.png`, schema validation, and release/testing sync workflows).

The Home Assistant App container (`ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:<version>`) copies the exact compiled `/app/doorbell-mqtt-unifi` binary, `/app/test-profile`, and default assets from the versioned standalone container image (`ghcr.io/chrishansentech/doorbell-mqtt-unifi:<version>`) onto `debian:bookworm-slim` with `curl` and `jq`. Standalone Docker images remain completely free of Home Assistant dependencies.

### Runtime Configuration, Secret Isolation & Storage Mapping

- Home Assistant's **Configuration** tab (`/data/options.json`) is the single source of truth for App settings.
- On startup, `/ha/run.sh` translates `/data/options.json` into `/data/config.json` (mode `0600`) inside private Supervisor storage without writing secrets to disk.
- `unifi_recovery_code`, `mqtt_password`, and `mqtt_keypass` use masked `password` fields, are passed strictly via process environment variables (`UNIFI_PROTECT_RECOVERY_CODE`, `MQTT_PASSWORD`, `MQTT_KEYPASS`), and are never logged — even at `log_level: debug`.

| Container Path | Host Location | Environment Variable | Purpose |
| --- | --- | --- | --- |
| `/config/profiles` | `/addon_configs/<slug>/profiles` | `DOORBELL_PROFILES_DIR` | User profiles (`<profile>/profile.json`, `.png`, `.ogg`/`.wav`), `downloads/`, and optional `default-assets/` |
| `/config/sounds` | `/addon_configs/<slug>/sounds` | `DOORBELL_SOUNDS_DIR` | Ad-hoc SFX `.ogg`/`.wav` files |
| `/config/state` | `/addon_configs/<slug>/state` | `DOORBELL_STATE_DIR` | Persistent state (`last_applied.json`) |
| `/data/config.json` | Private Supervisor `/data` | `DOORBELL_CONFIG_PATH` | Generated non-secret runtime configuration (`0600`) |
| `/media` | Host `/media` (read-only) | *(foundation only)* | Prepared for future dynamic audio / TTS enhancements |
| `/ssl` | Host `/ssl` (read-only) | *(optional TLS)* | Optional CA/client certificates for MQTT TLS/mTLS |

---

## Release Management & Required GitHub Configuration

### Automated Release Flow

1. Tagging `vX.Y.Z` in `ChrisHansenTech/doorbell-mqtt-unifi` triggers `.github/workflows/release.yml`, which runs tests and publishes multi-arch `ghcr.io/chrishansentech/doorbell-mqtt-unifi:X.Y.Z` (and `:latest`).
2. The chained `ha-release` job calls `.github/workflows/ha-image.yml`, which:
   - Runs `make lint` and `make test-ha`.
   - Verifies the base multi-arch image manifest exists on GHCR.
   - Builds and pushes multi-arch `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:X.Y.Z`.
   - Verifies both `linux/amd64` and `linux/arm64` manifests exist on GHCR.
   - Dispatches `repository_dispatch` (`doorbell-mqtt-unifi-release`) to `ChrisHansenTech/ha-apps`.
3. `ChrisHansenTech/ha-apps/.github/workflows/sync-release.yml` re-verifies the published GHCR manifest, updates `doorbell-mqtt-unifi/config.yaml` and `CHANGELOG.md`, runs `scripts/validate_apps.py`, and opens a pull request against `main`.
4. Once the release pull request is merged into `main`, `ChrisHansenTech/ha-apps/.github/workflows/sync-testing.yml` evaluates SemVer precedence via `scripts/check_testing_sync.py` and opens a non-destructive merge pull request targeting `testing` if `testing` is behind `main` (skipping automatically when `testing` is already ahead on a newer release candidate).

### Publishing an App Image Without a New Application Feature Version

To publish a Home Assistant App image wrapping an existing standalone release (for example, an RC tag or wrapper-only update):

1. In `ChrisHansenTech/doorbell-mqtt-unifi`, go to **Actions → Home Assistant App Image → Run workflow**.
2. Set `app_version` to the published standalone image tag, set `ha_version` to the desired immutable App image tag (or leave empty to match `app_version`), set `sync_ha_apps` as appropriate (`false` for RC builds), and run the workflow.
3. Verify `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:<ha_version>` is published and **Public** under GitHub Packages.

### Required Manual GitHub Settings & Secrets (Least Privilege)

| Repository | Setting / Secret | Required Scope | Purpose |
| --- | --- | --- | --- |
| GitHub Packages (`doorbell-mqtt-unifi-ha`) | Package visibility = **Public** | Read-only public pull | Allows Home Assistant Supervisor to pull the image without authentication |
| `ChrisHansenTech/doorbell-mqtt-unifi` | Actions Secret `HA_APPS_DISPATCH_TOKEN` | Fine-grained PAT scoped **only** to `ChrisHansenTech/ha-apps` with **Contents: Read and write** | Triggers `repository_dispatch` in `ha-apps` after GHCR manifest verification |
| `ChrisHansenTech/ha-apps` | Default workflow `GITHUB_TOKEN` permissions | `contents: write`, `pull-requests: write` (declared in `sync-release.yml` and `sync-testing.yml`) | Allows sync workflows to open release-bump and `testing`-sync pull requests |

---

## Testing

- **Automated offline tests**: Run `make test-ha` (see [TESTING.md](../TESTING.md)).
- **Manual Home Assistant & hardware validation**: Follow [docs/ha-app-testing.md](ha-app-testing.md).
