# Manual Home Assistant App Integration Test Plan

This guide provides the end-to-end manual validation procedure for verifying the **Doorbell MQTT UniFi** Home Assistant App in a real **Home Assistant OS / Supervised** environment with a physical **UniFi Protect G4 Doorbell Pro**.

Use this plan alongside [docs/hardware-testing.md](hardware-testing.md) and [TESTING.md](../TESTING.md).

---

## Verification Boundary Matrix

| Validation Layer | Automated Offline? | Requires Docker? | Requires Live HAOS? | Requires Physical Doorbell? |
| --- | --- | --- | --- | --- |
| C unit, integration, smoke, sanitizer & coverage tests (`make test`, `make test-san`, `make coverage`) | Yes | No | No | No |
| HA config translation, mock Supervisor MQTT discovery, secret isolation & binary startup (`make test-ha`) | Yes | No | No | No |
| `ha-apps` manifest, schema, translation & asset validation (`scripts/validate_apps.py`) | Yes | No | No | No |
| Local container image build & standalone compatibility smoke checks | No | Yes | No | No |
| Home Assistant App Store, Supervisor UI, real Mosquitto discovery, Samba/file access, backups & upgrades | No | No | **Yes** | No |
| Doorbell SSH, IPC/Legacy profile apply, profile validation, Asset Download & audible SFX playback | No | No | **Yes** | **Yes** |

---

## Prerequisites

1. **Published image**: `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.0` pushed to GHCR and marked **Public** (both `amd64` and `arm64`).
2. **Merged/accessible App repository**: `https://github.com/ChrisHansenTech/ha-apps` with `repository.yaml` and `doorbell-mqtt-unifi/` on `main` (or test branch during staging).
3. **Home Assistant OS / Supervised** instance with:
   - Official **Mosquitto broker** App installed and running (plus **MQTT** integration enabled).
   - File management App (**Samba Share**, **Studio Code Server**, or **Advanced SSH & Web Terminal**) with `addon_configs` access.
4. **Physical UniFi Protect G4 Doorbell Pro** reachable from Home Assistant on TCP port `22`, with SSH enabled and a valid UniFi Protect Recovery Code.
5. **Safety**: Back up the doorbell's current profile first (via **Asset Download** or keep a known-good preset ready) and use a dedicated `device_instance` (e.g. `ha_test`) if testing alongside a production standalone Docker instance.

---

## Test Scenarios

### Category A — Repository, Installation, Configuration & MQTT (Requires Live HAOS)

| # | Scenario | Steps | Expected Result |
| --- | --- | --- | --- |
| 1 | **Add repository & fresh App install** | Click the My Home Assistant badge (or add `https://github.com/ChrisHansenTech/ha-apps` under **Settings → Apps → App Store → Repositories**), refresh, locate **Doorbell MQTT UniFi**, inspect icon/logo/description/Documentation tab, and click **Install**. | Repository loads without Supervisor schema errors; `icon.png`, `logo.png`, `README.md`, and `DOCS.md` render cleanly; Supervisor pulls `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.0` for the host architecture and installs cleanly. |
| 2 | **Missing / invalid configuration handling** | Before entering `doorbell_host` or `unifi_recovery_code`, click **Start** and inspect the **Log** tab. | App fails fast with a clear, actionable `[ERROR]` message naming the missing setting (`doorbell_host` / `unifi_recovery_code`); no crash loop stack traces; no secrets printed. |
| 3 | **First startup & storage initialization** | Enter valid `doorbell_host`, `unifi_recovery_code` (verify field is masked), keep `mqtt_auto_discover: true`, click **Save**, and **Start**. Inspect **Log** tab and `/addon_configs/<slug>/`. | Wrapper logs Supervisor MQTT discovery (`host='core-mosquitto'`), initializes `/addon_configs/<slug>/{profiles,sounds,state}`, generates `/data/config.json` (not in `/addon_configs`), and starts `doorbell-mqtt-unifi`. Neither recovery code nor MQTT password appears in logs (verify again with `log_level: debug`). |
| 4 | **Automatic MQTT broker discovery** | With Mosquitto App running and `mqtt_auto_discover: true` (and `mqtt_host` empty), verify **Log** tab and **Settings → Devices & Services → MQTT**. | App connects to `core-mosquitto` using Supervisor-provided credentials without manual MQTT input; device **UniFi Doorbell MQTT Service** and all entities appear automatically via MQTT discovery. |
| 5 | **Manual MQTT broker configuration** | Set `mqtt_auto_discover: false`, enter manual `mqtt_host`, `mqtt_port`, `mqtt_username`, `mqtt_password` (and optionally TLS + `mqtt_cafile`), save, and restart App. Also test disabling `mqtt_auto_discover` with empty `mqtt_host`. | Manual mode connects cleanly to the configured broker without querying Supervisor; empty `mqtt_host` fails fast with a clear error message. |
| 6 | **Persistent file management access** | Using **Samba Share** (or **Studio Code Server** / **SSH**), upload a valid test profile folder to `/addon_configs/<slug>/profiles/<name>/` and a `.ogg`/`.wav` file to `/addon_configs/<slug>/sounds/`. Add matching `presets` and `sfx_presets` in Configuration, save, and restart. | Files are readable and writable without permission errors; after restart, the new preset and SFX preset appear in the Home Assistant dropdown entities. |

### Category B — Doorbell Connectivity & Core Feature Parity (Requires Live HAOS + Physical G4 Doorbell Pro)

| # | Scenario | Steps | Expected Result |
| --- | --- | --- | --- |
| 7 | **Doorbell SSH connectivity (`Test Config`)** | Press the **Test Config** button entity in Home Assistant. | App authenticates over SSH using `unifi_recovery_code`, uploads `/app/test-profile`, applies it in <2s (IPC mode), sets **Last error** code to `0`, and returns **Status** to `idle`. Doorbell displays test animation/sound. |
| 8 | **Profile application (Presets & Custom Directory)** | Select a configured preset in **Presets**, then test applying an unconfigured folder via **Custom Directory**. Also verify `default_assets` (optional) by enabling it and selecting `Default`. | Doorbell updates animation and ring sound; **Last applied profile** updates; `/addon_configs/<slug>/state/last_applied.json` is written; **Last error** clears to `0`. |
| 9 | **Profile validation & reapply** | Press **Validate Profile** after a successful IPC apply, then press **Reapply Last Profile** and re-validate. | **Profile Validation** sensor reports `match`; **Reapply Last Profile** re-uploads the stored profile and updates state cleanly. |
| 10 | **Asset Download** | Press **Download Assets** in Home Assistant. | Captured assets and generated `profile.json` appear in `/addon_configs/<slug>/profiles/downloads/<YYYYMMDD_HHMMSS>/`; **Last Asset Download** timestamp and attributes update. |
| 11 | **Ad-hoc SFX playback** | Select a configured preset in **SFX Presets** (and test with default volume + per-preset volume override). | Doorbell plays the audio file immediately (<1s) without altering active profile; **SFX Presets** resets to `none`; **Status** returns to `idle`; **Last error** clears to `0`. |

### Category C — Lifecycle, Persistence, Upgrades, Backups & Migration (Requires Live HAOS)

| # | Scenario | Steps | Expected Result |
| --- | --- | --- | --- |
| 12 | **App restart & graceful shutdown** | Click **Restart** (or **Stop** then **Start**) while watching the **Log** tab. | Binary receives `SIGTERM`, logs `Service stopped cleanly.`, publishes offline/LWT status, restarts cleanly, preserves all files in `profiles/`, `sounds/`, and `state/`, and restores **Last applied profile** without auto-uploading to the doorbell. |
| 13 | **Home Assistant restart** | Restart Home Assistant Core (and separately reboot the HAOS host). | App starts automatically (`boot: auto`), reconnects to MQTT after Mosquitto starts, and all entities return to `online`/`available`. |
| 14 | **App upgrade & file preservation** | When updating to a newer tag (e.g. `0.3.0` → `0.3.1` or test bump), click **Update** in Home Assistant. | Supervisor displays `CHANGELOG.md`, pulls the new versioned image, retains all Configuration UI options (`/data/options.json`), and preserves user profiles, sounds, and `last_applied.json` untouched. |
| 15 | **Backup and restore** | Create a partial backup of **Doorbell MQTT UniFi** under **Settings → System → Backups**. Modify/delete a test profile and change a config option, then restore the backup. | Both App configuration options and `/addon_configs/<slug>/{profiles,sounds,state}` are restored intact. |
| 16 | **Migration from standalone Docker** | Stop an existing standalone Docker instance, copy `/profiles`, `/sounds`, and `/config/state/last_applied.json` into `/addon_configs/<slug>/`, configure the App with identical `device_instance` and `mqtt_prefix`, and start the App. | Existing Home Assistant device and entities come back online under the same entity IDs without duplicates; existing automations continue working unchanged. |
| 17 | **Standalone Docker regression check** | Run the standalone `ghcr.io/chrishansentech/doorbell-mqtt-unifi:<version>` container on a Docker host with `/config`, `/profiles`, `/sounds`, `PUID`/`PGID`, and `UNIFI_PROTECT_RECOVERY_CODE`. | Standalone Docker starts, initializes `/config/config.json`, drops privileges via `gosu`, connects to MQTT, and shuts down cleanly without any Home Assistant configuration or dependencies. |

---

## Sign-Off Checklist

- [ ] Category A scenarios (1–6) verified in live Home Assistant OS
- [ ] Category B scenarios (7–11) verified against physical UniFi G4 Doorbell Pro
- [ ] Category C scenarios (12–17) verified for lifecycle, persistence, backup/restore, migration, and standalone regression
- [ ] Logs inspected at `log_level: debug` confirming zero secret exposure
