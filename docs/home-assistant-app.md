# Home Assistant App Guide

**Doorbell MQTT UniFi** is available as a native **Home Assistant App** (formerly known as an Add-on) via the [`ChrisHansenTech/ha-apps`](https://github.com/ChrisHansenTech/ha-apps) repository.

[![Open your Home Assistant instance and show the add add-on repository dialog with a specific repository URL pre-filled.](https://my.home-assistant.io/badges/supervisor_add_addon_repository.svg)](https://my.home-assistant.io/redirect/supervisor_add_addon_repository/?repository_url=https%3A%2F%2Fgithub.com%2FChrisHansenTech%2Fha-apps)

---

## Supported Home Assistant Installation Types

| Installation Type | Supported? | Recommended Method |
| --- | --- | --- |
| **Home Assistant OS (HAOS)** | Yes | Home Assistant App (`ChrisHansenTech/ha-apps`) |
| **Home Assistant Supervised** | Yes | Home Assistant App (`ChrisHansenTech/ha-apps`) |
| **Home Assistant Container** | No Supervisor App Store | Standalone Docker (`ghcr.io/chrishansentech/doorbell-mqtt-unifi`) |
| **Home Assistant Core** | No Supervisor App Store | Standalone Docker or Native Linux Build |

Supported CPU architectures: `amd64` and `aarch64`.

---

## Architecture & Repository Separation

- **`ChrisHansenTech/doorbell-mqtt-unifi`** *(this repository)*: Authoritative C11 application source code, automated tests, standalone Docker image (`Dockerfile`), Home Assistant App runtime image (`ha/Dockerfile` + `ha/run.sh` + `ha/lib/translate_config.sh`), and CI/release workflows.
- **`ChrisHansenTech/ha-apps`**: Home Assistant App Store distribution repository (`repository.yaml`, `doorbell-mqtt-unifi/config.yaml`, `translations/en.yaml`, `DOCS.md`, `CHANGELOG.md`, `icon.png`, `logo.png`, and release-sync workflow).

The Home Assistant App container (`ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:<version>`) copies the exact compiled `/app/doorbell-mqtt-unifi` binary and `/app/test-profile` from the versioned standalone container image (`ghcr.io/chrishansentech/doorbell-mqtt-unifi:<version>`) onto `debian:bookworm-slim` with `curl` and `jq`. Standalone Docker images remain completely free of Home Assistant dependencies.

---

## Installation & Configuration

1. Click the **Add Repository** badge above, or in Home Assistant navigate to **Settings → Apps → App Store → ⋮ → Repositories** and add `https://github.com/ChrisHansenTech/ha-apps`.
2. Refresh the App Store, open **Doorbell MQTT UniFi**, and click **Install**.
3. Open the **Configuration** tab and configure at minimum:
   - **Doorbell Host (`doorbell_host`)**: IP address or hostname of your UniFi Protect G4 Doorbell Pro.
   - **UniFi Protect Recovery Code (`unifi_recovery_code`)**: SSH recovery code from UniFi Protect (**Settings → System → Advanced → Recovery Code**).
4. Leave **Automatic MQTT Broker Discovery (`mqtt_auto_discover`)** enabled if using the Home Assistant Mosquitto broker App, or disable it and configure manual broker settings under **Show unused optional configuration options**.
5. Save your configuration, start the App, and verify the device appears under **Settings → Devices & Services → MQTT**.
6. Press **Test Config** in Home Assistant to confirm SSH connectivity and asset upload to the doorbell.

### Configuration Source of Truth & Secret Handling

- Home Assistant's **Configuration** tab (`/data/options.json`) is the **single source of truth**.
- On startup, `/ha/run.sh` generates `/data/config.json` (mode `0600`) inside private Supervisor storage without writing secrets to disk.
- `unifi_recovery_code`, `mqtt_password`, and `mqtt_keypass` use masked `password` fields, are passed strictly via process environment variables (`UNIFI_PROTECT_RECOVERY_CODE`, `MQTT_PASSWORD`, `MQTT_KEYPASS`), and are never logged — even at `log_level: debug`.

---

## Persistent Storage & File Management

The App maps Home Assistant's `app_config` directory (`/addon_configs/<repo_prefix>_doorbell_mqtt_unifi` on the host) to `/config` inside the container:

| Container Path | Host Location | Environment Variable | Purpose |
| --- | --- | --- | --- |
| `/config/profiles` | `/addon_configs/<slug>/profiles` | `DOORBELL_PROFILES_DIR` | User profiles (`<profile>/profile.json`, `.png`, `.ogg`/`.wav`), `downloads/`, and optional `default-assets/` |
| `/config/sounds` | `/addon_configs/<slug>/sounds` | `DOORBELL_SOUNDS_DIR` | Ad-hoc SFX `.ogg`/`.wav` files |
| `/config/state` | `/addon_configs/<slug>/state` | `DOORBELL_STATE_DIR` | Persistent state (`last_applied.json`) |
| `/data/config.json` | Private Supervisor `/data` | `DOORBELL_CONFIG_PATH` | Generated non-secret runtime configuration (`0600`) |
| `/media` | Host `/media` (read-only) | *(foundation only)* | Prepared for future dynamic audio / TTS enhancements (playback out of scope for v0.3.0) |
| `/ssl` | Host `/ssl` (read-only) | *(optional TLS)* | Optional CA/client certificates for MQTT TLS/mTLS |

Startup creates missing directories under `/config/` and **never overwrites** existing user profiles, sounds, or `last_applied.json`. Files can be managed using **Samba Share** (with `addon_configs` enabled), **Studio Code Server**, **File Editor**, or **Advanced SSH & Web Terminal**.

---

## Recommended Profile Creation Workflow

The simplest way to build profiles does **not** require manually creating `profile.json` files, converting animation/audio assets, or running Docker commands:

1. Configure your desired welcome animation and ring sound using the official **UniFi Protect** application.
2. Press the **Download Assets** entity on the Doorbell MQTT UniFi device in Home Assistant.
3. Access the downloaded profile under `/addon_configs/<slug>/profiles/downloads/<YYYYMMDD_HHMMSS>/` using **Samba Share**, **Studio Code Server**, or another compatible Home Assistant file management App.
4. Move and rename that downloaded directory into your desired location under `profiles/` (for example, `profiles/christmas`).
5. Open the Doorbell MQTT UniFi **Configuration** tab in Home Assistant and add the profile's display name and directory name under **Profile Presets**.
6. Click **Save** and restart the App when prompted.
7. Select the new profile using the discovered Home Assistant **Presets** MQTT entity.

---

## Doorbell SSH, Firewall & Troubleshooting

- **SSH & Recovery Code**: Enable SSH on your UniFi G4 Doorbell Pro and retrieve the Recovery Code from **UniFi Protect → Settings → System → Advanced → Recovery Code**.
- **Inter-VLAN Firewall Rules**: Ensure Home Assistant can reach the doorbell on **TCP port 22**. If an inter-VLAN firewall silently drops packets, operations time out after **10 seconds** and report `ERROR_SSH_CONNECTION_TIMEOUT` (`3003`).
- **Native Logs**: Inspect the App's **Log** tab in Home Assistant (temporarily set `log_level: debug` if diagnosing connectivity or translation issues; credentials and recovery codes are never printed to logs).
- **Native Updates & Backups**: Updates arrive through Home Assistant's normal App Store update flow without modifying your configuration or files under `/addon_configs/<slug>`. Both `/data` options and `/addon_configs/<slug>` profiles, sounds, and state are included automatically in Home Assistant backups and restores.

---

## Migrating from Standalone Docker

1. Record your existing `MQTT_INSTANCE` (default `default`), `MQTT_PREFIX` (default `chrishansentech`), `UNIFI_APPLY_METHOD`, `presets`, `sfx`, and `defaultAssets` settings.
2. Stop the standalone Docker container to prevent client ID / availability conflicts.
3. Install the Home Assistant App and start it once so `/addon_configs/<slug>/` is initialized.
4. Copy your files:
   - `/profiles/*` → `/addon_configs/<slug>/profiles/`
   - `/sounds/*` → `/addon_configs/<slug>/sounds/`
   - `/config/state/last_applied.json` → `/addon_configs/<slug>/state/last_applied.json`
   - *(Optional)* `/config/certs/*` → `/addon_configs/<slug>/certs/`
5. Configure the App using the **exact same `device_instance` and `mqtt_prefix`** (and connected to the same MQTT broker) so Home Assistant automatically reuses your existing MQTT device, entity IDs, history, dashboards, and automations without duplication or breaking changes.
6. If `defaultAssets` was enabled with `directory: "/profiles/default-assets"`, set `default_assets.directory` to `"default-assets"` (resolves to `/config/profiles/default-assets`).
7. Start the App and verify entities reconnect cleanly before removing the old Docker container.

> **Multi-doorbell note:** Home Assistant Apps run one instance per installed App. Users managing multiple doorbells should continue using standalone Docker (one container per doorbell with distinct `MQTT_INSTANCE` values).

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

### Initial Release Without a New Application Feature Version

To publish the initial Home Assistant App image for the existing stable `v0.3.0` release without cutting a new C application version:

1. In `ChrisHansenTech/doorbell-mqtt-unifi`, go to **Actions → Home Assistant App Image → Run workflow**.
2. Set `app_version: 0.3.0`, leave `ha_version` empty, and run the workflow.
3. Verify `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.0` is published and set to **Public** under GitHub Packages.

### Required Manual GitHub Settings & Secrets (Least Privilege)

| Repository | Setting / Secret | Required Scope | Purpose |
| --- | --- | --- | --- |
| GitHub Packages (`doorbell-mqtt-unifi-ha`) | Package visibility = **Public** | Read-only public pull | Allows Home Assistant Supervisor to pull the image without authentication |
| `ChrisHansenTech/doorbell-mqtt-unifi` | Actions Secret `HA_APPS_DISPATCH_TOKEN` | Fine-grained PAT scoped **only** to `ChrisHansenTech/ha-apps` with **Contents: Read and write** | Triggers `repository_dispatch` in `ha-apps` after GHCR manifest verification |
| `ChrisHansenTech/ha-apps` | Default workflow `GITHUB_TOKEN` permissions | `contents: write`, `pull-requests: write` (declared in `sync-release.yml`) | Allows `sync-release.yml` to open release-bump pull requests against `main` |

---

## Testing

- **Automated offline tests**: Run `make test-ha` (see [TESTING.md](../TESTING.md)).
- **Manual Home Assistant & hardware validation**: Follow [docs/ha-app-testing.md](ha-app-testing.md).
