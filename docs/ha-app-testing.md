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

1. **Published release candidate image**: `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:<X.Y.Z-rc.N>` pushed to GHCR with both `linux/amd64` and `linux/arm64` manifests and package visibility set to **Public**.
2. **Testing App repository branch**: `https://github.com/ChrisHansenTech/ha-apps#testing` updated to the target release candidate version (`<X.Y.Z-rc.N>`).
3. **Home Assistant OS / Supervised** instance with:
   - Official **Mosquitto broker** App installed and running (plus **MQTT** integration enabled).
   - File management App (**Samba Share**, **Studio Code Server**, or **Advanced SSH & Web Terminal**) with `addon_configs` access.
4. **Physical UniFi Protect G4 Doorbell Pro** reachable from Home Assistant on TCP port `22`, with SSH enabled and a valid UniFi Protect Recovery Code.
5. **Safety**: Back up the doorbell's current profile first (via **Asset Download** or keep a known-good preset ready) and use a dedicated `device_instance` (e.g. `ha_test`) if testing alongside a production standalone Docker or stable Home Assistant App instance.

---

## Release Candidate Installation Procedure (`#testing` Branch)

Install release candidates from the dedicated `testing` branch of `ChrisHansenTech/ha-apps` without affecting users subscribed to the stable `main` branch:

### Option A — Manual Repository Add (Recommended for RC Testing)

1. In Home Assistant, navigate to **Settings → Apps → App Store**.
2. Click the three-dots menu (`⋮`) in the top-right corner and select **Repositories**.
3. Paste the exact testing branch URL:
   ```text
   https://github.com/ChrisHansenTech/ha-apps#testing
   ```
4. Click **Add**, close the dialog, and refresh the App Store (**⋮ → Check for updates**).
5. Locate **ChrisHansenTech Home Assistant Apps** → **Doorbell MQTT UniFi**, confirm the version matches the target release candidate (`<X.Y.Z-rc.N>`), inspect the icon, logo, and **Documentation** tab, and click **Install**.

### Option B — One-Click My Home Assistant Link

Open:
`https://my.home-assistant.io/redirect/supervisor_add_addon_repository/?repository_url=https%3A%2F%2Fgithub.com%2FChrisHansenTech%2Fha-apps%23testing`

> **After Stable Release:** Once the corresponding stable release is merged to `main` in `ChrisHansenTech/ha-apps`, the version-gated `sync-testing.yml` workflow opens a non-destructive merge PR to advance `testing` to the stable release (provided `testing` is not already ahead on a newer RC), allowing `#testing` users to receive the stable release via normal App Store updates. To switch a Home Assistant instance from `#testing` back to the stable `main` repository instead, follow the channel-switching instructions in [ChrisHansenTech/ha-apps `README.md`](https://github.com/ChrisHansenTech/ha-apps#switching-from-testing-to-stable-main) (remembering that `#testing` and `main` have distinct Supervisor repository slugs and `/addon_configs/<slug>` directories).

---

## Test Scenarios

### Category A — Repository, Installation, Configuration & MQTT (Requires Live HAOS)

| # | Scenario | Steps | Expected Result |
| --- | --- | --- | --- |
| 1 | **Add `#testing` repository & fresh RC install** | Add `https://github.com/ChrisHansenTech/ha-apps#testing` under **Settings → Apps → App Store → ⋮ → Repositories**, refresh, locate **Doorbell MQTT UniFi**, inspect icon/logo/description/Documentation tab, confirm the target RC version (`<X.Y.Z-rc.N>`), and click **Install**. | Repository loads without Supervisor schema errors; `icon.png`, `logo.png`, `README.md`, and `DOCS.md` render cleanly; Supervisor pulls `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:<X.Y.Z-rc.N>` for the host architecture and installs cleanly. |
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
| 14 | **App upgrade & file preservation (RC → next RC / stable)** | Publish a subsequent release candidate (e.g. `0.3.2-rc.2`) or merge the post-release `main` → `testing` sync PR (`0.3.2`), click **Check for updates** in Home Assistant App Store, review the displayed changelog, and click **Update**. | Supervisor detects the update (`0.3.2-rc.1` → `0.3.2-rc.2` or `0.3.2`), displays the `CHANGELOG.md` entry, pulls the new versioned multi-arch image, retains all Configuration UI options (`/data/options.json`), and preserves user profiles, sounds, and `last_applied.json` untouched. |
| 15 | **Backup and restore** | Create a partial backup of **Doorbell MQTT UniFi** under **Settings → System → Backups**. Modify/delete a test profile and change a config option, then restore the backup. | Both App configuration options and `/addon_configs/<slug>/{profiles,sounds,state}` are restored intact. |
| 16 | **Migration from standalone Docker** | Stop an existing standalone Docker instance, copy `/profiles`, `/sounds`, and `/config/state/last_applied.json` into `/addon_configs/<slug>/`, configure the App with identical `device_instance` and `mqtt_prefix`, and start the App. | Existing Home Assistant device and entities come back online under the same entity IDs without duplicates; existing automations continue working unchanged. |
| 17 | **Standalone Docker regression check** | Run the standalone `ghcr.io/chrishansentech/doorbell-mqtt-unifi:<version>` container on a Docker host with `/config`, `/profiles`, `/sounds`, `PUID`/`PGID`, and `UNIFI_PROTECT_RECOVERY_CODE`. | Standalone Docker starts, initializes `/config/config.json`, drops privileges via `gosu`, connects to MQTT, and shuts down cleanly without any Home Assistant configuration or dependencies. |

---

## Publishing and Testing Release Candidates (`X.Y.Z-rc.N`)

Follow this procedure to test iterative fixes and verify Home Assistant's normal App update mechanism without modifying stable releases:

### Step 1 — Publish a Multi-Arch RC Image (`ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:X.Y.Z-rc.N`)

1. Ensure the target base application image (`ghcr.io/chrishansentech/doorbell-mqtt-unifi:<app_version>`) exists on GHCR with both `linux/amd64` and `linux/arm64` manifests.
2. In `ChrisHansenTech/doorbell-mqtt-unifi`, open **Actions → Home Assistant App Image → Run workflow**.
3. Set `app_version` (e.g. `0.3.2` or `dev`), set `ha_version` to a unique immutable RC tag (e.g. `0.3.2-rc.1` — never reuse an existing tag), keep `sync_ha_apps: false`, and click **Run workflow**.
4. Confirm the workflow passes `make lint` and `make test-ha`, pushes both `linux/amd64` and `linux/arm64` manifests, and verifies the published manifest on GHCR.

### Step 2 — Update the `testing` Branch in `ChrisHansenTech/ha-apps`

1. Switch to the `testing` branch in `ha-apps`:
   ```bash
   git -C ../ha-apps checkout testing
   ```
2. Update `doorbell-mqtt-unifi/config.yaml` (`version: "<X.Y.Z-rc.N>"`) and prepend a `## <X.Y.Z-rc.N>` section to `doorbell-mqtt-unifi/CHANGELOG.md` (never modifying `main`).
3. Validate the repository locally:
   ```bash
   python3 ../ha-apps/scripts/validate_apps.py
   ```
4. Commit and push to `origin testing`:
   ```bash
   git -C ../ha-apps add doorbell-mqtt-unifi/config.yaml doorbell-mqtt-unifi/CHANGELOG.md
   git -C ../ha-apps commit -m "chore(doorbell-mqtt-unifi): bump testing RC to <X.Y.Z-rc.N>"
   git -C ../ha-apps push origin testing
   ```

### Step 3 — Test Normal App Upgrade & Post-Release Sync in Home Assistant

1. In Home Assistant, go to **Settings → Apps → App Store → ⋮ → Check for updates** (or reload the Supervisor store).
2. Open **Doorbell MQTT UniFi** — Home Assistant displays the available update along with the `CHANGELOG.md` notes.
3. Click **Update** (with backup enabled if also validating pre-update backups).
4. After restart, confirm:
   - The **Info** tab shows the updated version.
   - All **Configuration** tab options remain intact.
   - All files under `/addon_configs/<slug>/{profiles,sounds,state}` remain intact.
   - MQTT entities return online cleanly without duplicates.
5. After the stable release is merged into `main` in `ChrisHansenTech/ha-apps`, verify the automated `sync-testing.yml` workflow opens a merge PR targeting `testing` (or skips safely if `testing` is already ahead on a newer RC), merge it with a regular merge commit, and verify `#testing` users receive the stable update.

---

## Sign-Off Checklist

- [ ] Category A scenarios (1–6) verified in live Home Assistant OS
- [ ] Category B scenarios (7–11) verified against physical UniFi G4 Doorbell Pro
- [ ] Category C scenarios (12–17) verified for lifecycle, persistence, backup/restore, migration, and standalone regression
- [ ] Logs inspected at `log_level: debug` confirming zero secret exposure
