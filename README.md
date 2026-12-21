# Doorbell MQTT UniFi

![CI](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/workflows/ci.yml/badge.svg?branch=dev)
![Release](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/workflows/release.yml/badge.svg)
![Version](https://img.shields.io/github/v/release/ChrisHansenTech/doorbell-mqtt-unifi)
![License](https://img.shields.io/github/license/ChrisHansenTech/doorbell-mqtt-unifi)

**Doorbell MQTT UniFi** is a lightweight, C-based service that bridges
**UniFi Protect G4 Doorbell Pro** devices with **MQTT** and **Home Assistant**.

It enables fast, local-only control of custom animations, sounds, and profile assets — without cloud dependencies or manual SSH scripting.

Designed for reliability, speed, and clean Home Assistant integration.

![UniFi Protect G4 Doorbell Pro displaying a custom welcome animation alongside Home Assistant MQTT device controls and profile validation status](docs/images/doorbell-ha-demo.webp)

*Physical UniFi Protect G4 Doorbell Pro running a custom welcome animation alongside the discovered Home Assistant MQTT device and profile controls.*

> **Release Channels**
> - `:latest` → Stable release  
> - `:dev` → Development/nightly build (may contain bugs)

## Device Support

**Supported:**
- UniFi G4 Doorbell Pro

**Not Supported:**
- UniFi G4 Doorbell Lite (no screen)
- UniFi G6 Entry (no screen)
- UniFi G6 Entry Pro (touchscreen)

## Why Use It?

- Apply animation & sound changes in under 2 seconds (IPC mode)
- Optional global default assets with automatic profile fallback and a virtual `Default` Home Assistant preset
- Ad-hoc doorbell SFX
- Native Home Assistant MQTT Discovery integration
- Clean multi-doorbell support (one container per device)
- First-class **Home Assistant App** (HAOS / Supervised) and **Standalone Docker** deployments

No polling. No background agent on the doorbell. No cloud round trips.

## Supported Architectures

The container image is published as a multi-architecture image and
automatically pulls the correct platform for your system.

Supported container platforms:

- `linux/amd64`
- `linux/arm64`

Validated environments:

- Docker on `linux/amd64`
- Docker on `linux/arm64` (Raspberry Pi 4)
- Native build on Ubuntu under WSL2
- Native build on Raspberry Pi OS Lite 64-bit

The service is written in portable C and has been validated on both x86_64
and ARM64 systems.

## Apply Methods

The service supports two methods for applying animations and sounds.

### IPC (Recommended)

The IPC (Inter-process Communication) method:

* Uploads IPC payloads for `customAnimations` and `customSounds`
* Updates the doorbell’s in-memory configuration
* Does **not** restart doorbell processes

Typical update time: **< 2 seconds**

* New installations of **v0.2.0+ default to IPC**.
* Some advanced features require IPC.

### Legacy

The legacy method:

1. Downloads existing `.conf` files
2. Patches them
3. Uploads updates
4. Restarts relevant doorbell processes

Typical update time: **~30 seconds**

If upgrading from a version prior to v0.2.0 and the `unifi` section does not exist in `config.json`, the service defaults to `legacy` to preserve existing behavior.

You can override the method at any time:

```
UNIFI_APPLY_METHOD=IPC
```

## Multi‑Doorbell Support

Each container represents **one doorbell**.

To run multiple doorbells, deploy multiple containers with different instances:

```
MQTT_INSTANCE=front_door
MQTT_INSTANCE=back_door
```

The instance value controls:

- MQTT topic namespacing
- MQTT client ID
- Home Assistant discovery identifiers
- Entity unique IDs

### Human‑Readable Device Names

The service automatically formats the instance name for display in Home Assistant:

* Dashes (`-`) and underscores (`_`) become spaces
* The first letter of each word is capitalized

Example:

```
MQTT_INSTANCE=front_door
```

Displays as:

```
(Front Door)
```

⚠️ Changing `MQTT_INSTANCE` after initial setup will create a new device in Home Assistant because unique IDs are derived from it.

## Home Assistant Integration

The service publishes MQTT discovery payloads so Home Assistant automatically creates entities for control and status.

Entities include:

- **Controls:** **Asset download** button, **SFX presets** selector
- **Configuration:** **Presets** selector, **Custom directory** text input, **Reapply last profile** button, **Test config** button, **Validate profile** button
- **Sensors & Diagnostics:** **Last applied profile**, **Last asset download** timestamp, **Last error**, **Profile validation**, **Status**

<img src="docs/images/ha-mqtt-device.webp" alt="Home Assistant MQTT device page for UniFi Doorbell MQTT Service showing Asset download, SFX presets, Last applied profile, Custom directory, Presets, Reapply last profile, Test config, Validate profile, Last asset download, Last error, Profile validation, and Status entities" width="640" />

*Discovered Home Assistant MQTT device page showing profile controls, ad-hoc SFX selector, validation buttons, and diagnostic sensors.*

Automation is fully local via MQTT. See [docs/home-assistant.md](docs/home-assistant.md) for the complete entity reference and automation examples.

## Profile Validation

The service includes a profile validation system to confirm that the
configuration currently applied to the doorbell matches the expected
profile state.

This helps detect situations where:

-   Another instance of the service modified the doorbell
-   Manual configuration changes were applied
-   The doorbell restarted and lost its in-memory configuration
-   A profile failed to apply correctly

### How It Works

When a profile is applied, the service:

1.  Collects the full animation and sound configuration.
2.  Sorts the configuration deterministically.
3.  Computes a SHA-256 hash of the profile state.
4.  Saves the result to:

```sh
/config/state/last_applied.json
```

Example:

``` json
{
  "schemaVersion": 1,
  "profileName": "Test Config",
  "isPreset": false,
  "applyMethod": "ipc",
  "appliedAt": 1772924270,
  "hash": "c640634b28af478afd9a49abf3e5a8d4869ad0fd0c4e39c7559183d0a9a62b24"
}
```

### Validation Process

When the Validate Profile button is triggered from Home Assistant:

1.  The service reads the doorbell's current configuration via IPC.
2.  The configuration is normalized and hashed.
3.  The computed hash is compared against the stored hash.

Possible results:

  | Result      | Meaning |
  |-------------|---------|
  | match       | Doorbell configuration matches the expected profile |
  | mismatch    | Doorbell configuration differs from the expected profile |
  | unknown     | No previous state hash exists or validation cannot be performed |
  | unsupported | Apply method is configured as legacy, the feature only works with IPC |


### Home Assistant Entities

Button

-   Validate Profile\
    Triggers a validation check against the currently running doorbell
    configuration.

Button

-   Reapply last profile\
    Triggers the service to apply the profile saved in `last_applied.json` back to the doorbell

Sensors

-   Profile Validation\
    Reports match, mismatch, or unknown.

These diagnostic values help troubleshoot configuration drift

## Ad-Hoc Sound Effects (SFX)

In addition to profile-based ring sounds, the service supports ad-hoc sound effects (SFX).

This allows Home Assistant users to trigger custom sounds on the doorbell at any time, 
independently of UniFi Protect’s ring/visitor tone configuration.

### Features

- Uses the doorbell’s built-in `playSound.sh`
- Supports `.ogg` and `.wav`
- Global volume control (0–100)
- Preset-based dropdown (no raw JSON required)
- No Protect config changes
- No service restart required
- No doorbell process restart

Playback typically begins in under 1 second.

### How It Works

1. Select an SFX preset in Home Assistant.
2. The file is uploaded to:
   `/tmp/doorbell-mqtt-unifi/sfx/<unique_filename>`
3. The service executes:
   `playSound.sh /tmp/doorbell-mqtt-unifi/sfx/<unique_filename> -v <volume>`
4. The temporary file is removed after playback.
5. Status is published via MQTT.

SFX playback is mutex-protected to prevent concurrent executions.

## Installation

**Doorbell MQTT UniFi** supports two first-class deployment methods backed by the same C11 application codebase:

| Installation Method | Best For | Key Benefits |
| --- | --- | --- |
| **Home Assistant App** *(Recommended for HAOS / Supervised)* | Home Assistant OS and Home Assistant Supervised users | App Store installation, native configuration UI, automatic Mosquitto MQTT discovery, Studio Code Server / Samba file management, native logs, updates, and backup/restore |
| **Standalone Docker** | Docker / Docker Compose / Portainer, Home Assistant Container/Core, or multi-doorbell setups | Lightweight standalone container (`linux/amd64`, `linux/arm64`) with zero Home Assistant dependencies |

> **Warning — Do Not Run Duplicate Instances for the Same Doorbell:** Choose **either** the Home Assistant App **or** Standalone Docker for a given physical doorbell — do **not** run both simultaneously. Running two instances with the same `MQTT_INSTANCE` / `device_instance` and `MQTT_PREFIX` causes MQTT client ID disconnects and conflicting availability messages; even with different MQTT identifiers, two instances targeting the same physical doorbell will overwrite each other's active animations/sounds and trigger **Profile Validation** `mismatch` errors. Stop your standalone Docker container before starting the Home Assistant App when migrating.

### Option 1: Home Assistant App (HAOS / Supervised)

Install directly from the Home Assistant App Store using the official [ChrisHansenTech/ha-apps](https://github.com/ChrisHansenTech/ha-apps) repository:

[![Open your Home Assistant instance and show the add add-on repository dialog with a specific repository URL pre-filled.](https://my.home-assistant.io/badges/supervisor_add_addon_repository.svg)](https://my.home-assistant.io/redirect/supervisor_add_addon_repository/?repository_url=https%3A%2F%2Fgithub.com%2FChrisHansenTech%2Fha-apps)

1. Click the badge above (or add `https://github.com/ChrisHansenTech/ha-apps` under **Settings → Apps → App Store → ⋮ → Repositories**).
2. Install **Doorbell MQTT UniFi**, enter your doorbell IP/hostname and UniFi Protect Recovery Code in the **Configuration** tab, and start the App.
3. Automatic Mosquitto MQTT broker discovery, persistent storage (`/addon_configs/<slug>`), Samba/Studio Code Server file management, native logs, updates, and Home Assistant backup/restore work out of the box. On a fresh installation, a ready-to-use `Christmas` example profile and preset are seeded automatically (existing installations and user removals are preserved).
4. Create new profiles without writing JSON or converting assets manually by configuring animations/sounds in UniFi Protect, pressing **Download Assets** in Home Assistant, moving the downloaded folder under `profiles/`, and adding it in the native App Configuration UI.

<img src="docs/images/ha-app-config.webp" alt="Home Assistant App Configuration tab for Doorbell MQTT UniFi showing masked UniFi Protect Recovery Code, automatic MQTT broker discovery, IPC apply method, and default Christmas profile preset" width="420" />

*Native Home Assistant App Configuration UI with masked credentials, automatic Mosquitto discovery, and the pre-seeded Christmas preset.*

- **Step-by-step walkthrough:** [Home Assistant App Setup Guide](https://chrishansen.tech/posts/doorbell-mqtt-unifi-home-assistant-app-setup/)
- **Full reference:** [Home Assistant App Documentation (`DOCS.md`)](https://github.com/ChrisHansenTech/ha-apps/blob/main/doorbell-mqtt-unifi/DOCS.md) (and [docs/home-assistant-app.md](docs/home-assistant-app.md) for architecture, release automation, and contributor testing details).

### Option 2: Standalone Docker

Use standalone Docker if you run Home Assistant Container/Core, manage containers with Docker Compose/Portainer, or need **multiple doorbells** (one container per device).

On first startup, if `/config/config.json` does not exist, the container seeds a sample configuration file (with a `Christmas` preset) and copies the bundled `christmas` example profile into `/profiles/christmas/` (without overwriting any existing files or recreating deleted profiles on subsequent restarts).

Required environment variable:

- `UNIFI_PROTECT_RECOVERY_CODE`

Minimal example:

```bash
docker run -d \
  --name doorbell-mqtt-unifi \
  --restart unless-stopped \
  -e UNIFI_PROTECT_RECOVERY_CODE=your_recovery_code \
  -v /path/to/config:/config \
  -v /path/to/profiles:/profiles \
  -v /path/to/sounds:/sounds \
  ghcr.io/chrishansentech/doorbell-mqtt-unifi:latest
```

Restart the container after modifying `config.json`.

- **Step-by-step walkthrough:** [Full Standalone Docker Setup Guide](https://chrishansen.tech/posts/doorbell-mqtt-unifi-full-setup/)
- **Quick reference:** [docs/getting-started.md](docs/getting-started.md) and [docs/configuration.md](docs/configuration.md)

## UniFi Protect Recovery Code

### Why It Is Required

`doorbell-mqtt-unifi` connects directly to your UniFi Protect G4 Doorbell Pro over local **SSH/SCP** (TCP port `22`, default user `ubnt`) to upload animation/sound assets, apply IPC or legacy configuration updates, download active assets, validate profiles, and play ad-hoc sound effects. UniFi Protect uses your **Recovery Code** as the SSH password for the doorbell's `ubnt` account.

### Where to Find It

1. Open **UniFi Protect** and ensure SSH is enabled for your doorbell.
2. Navigate to **Settings → System → Advanced → Recovery Code** and copy the code.

### How to Configure It

- **Home Assistant App:** Paste the code into the masked **UniFi Protect Recovery Code** (`unifi_recovery_code`) field in the App's **Configuration** tab, click **Save**, and restart the App. Home Assistant stores it privately in `/data/options.json`, and the App wrapper passes it exclusively via the `UNIFI_PROTECT_RECOVERY_CODE` process environment variable — it is never written to `/data/config.json` or printed in logs (even at `log_level: debug`).
- **Standalone Docker / Native Linux:** Supply the code via the `UNIFI_PROTECT_RECOVERY_CODE` environment variable (for example, via Docker Compose env/secrets or an uncommitted `.env` file). In `config.json`, `ssh.password_env` specifies only the **environment variable name** (default `"UNIFI_PROTECT_RECOVERY_CODE"`), **never** the recovery code value itself.

> **Security Warning:** Your UniFi Protect Recovery Code is a sensitive authentication credential that grants local SSH access to UniFi Protect devices. Treat it as a password and **never** share it in screenshots, logs, GitHub issues, forum posts, or public configuration/compose files.

### Troubleshooting Authentication Failures

- **Home Assistant App fails to start with `Missing required setting 'unifi_recovery_code'`:** Populate **UniFi Protect Recovery Code** in the App **Configuration** tab, click **Save**, and start the App again.
- **Docker / Native log shows `Environment variable 'UNIFI_PROTECT_RECOVERY_CODE' is not set or empty`:** Confirm `UNIFI_PROTECT_RECOVERY_CODE` is passed to the container/process and that `ssh.password_env` in `config.json` contains the variable *name* (not the secret value), then restart the service.
- **Operation fails with `ERROR_SSH_CONNECTION_FAILED` (`3001`: `SSH authentication failed`) and logs show `Authentication failed for user 'ubnt'`:**
  1. Re-copy the Recovery Code from **UniFi Protect → Settings → System → Advanced → Recovery Code** and verify there are no stray leading or trailing spaces.
  2. Confirm SSH is enabled on the doorbell and `ssh.username` / `doorbell_username` is `ubnt` (unless intentionally customized).
  3. Save/update the setting, restart the App or container, and press **Test config** in Home Assistant to confirm authentication succeeds.
  4. *(If instead the operation times out after 10 seconds with `ERROR_SSH_CONNECTION_TIMEOUT` (`3003`), check network reachability and inter-VLAN firewall rules on TCP port `22`.)*

## Native Build

Although Docker is the recommended deployment method, the service can also be built and run directly on Linux.

Build tools:

- `build-essential`
- `pkg-config`

Libraries:

- `libssl-dev`
- `libssh2-1-dev`
- `libpaho-mqtt-dev`

Example for Debian, Ubuntu, or Raspberry Pi OS:

```bash
sudo apt update  
sudo apt install -y \  
  build-essential \  
  pkg-config \  
  libssl-dev \  
  libssh2-1-dev \  
  libpaho-mqtt-dev
```

Build and run:

```bash
git clone https://github.com/ChrisHansenTech/doorbell-mqtt-unifi.git  
cd doorbell-mqtt-unifi  
make  
./bin/doorbell-mqtt-unifi
```
### Runtime Paths

When running natively, the service expects the same default paths used by the Docker container.

Default values:

| Environment Variable          | Default               |
| ----------------------------- | --------------------- |
| `DOORBELL_CONFIG_PATH`        | `/config/config.json` |
| `DOORBELL_STATE_DIR`          | `/config/state`       |
| `DOORBELL_PROFILES_DIR`       | `/profiles`           |
| `DOORBELL_SOUNDS_DIR`         | `/sounds`             |

If these environment variables are not set, the service will use the defaults above.

When running outside Docker, you will typically want to override them.

Example:

```bash
export DOORBELL_CONFIG_PATH=./config/config.json  
export DOORBELL_STATE_DIR=./config/state  
export DOORBELL_PROFILES_DIR=./profiles  
export DOORBELL_SOUNDS_DIR=./sounds
```

You can also load them from a `.env` file:

```bash
set -a  
source .env  
set +a  
./doorbell-mqtt-unifi
```

## License

MIT License — see `LICENSE`.
