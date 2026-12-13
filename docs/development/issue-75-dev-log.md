# Development Log — Issue #75: Home Assistant App Installation Support

**Issue:** [ChrisHansenTech/doorbell-mqtt-unifi#75](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/issues/75)  
**Repositories:**
- `ChrisHansenTech/doorbell-mqtt-unifi` (branch `issue/75-home-assistant-app-support`)
- `ChrisHansenTech/ha-apps` (branch `feat/doorbell-mqtt-unifi-app`)

---

## 1. Architectural Decisions & Rationale

### 1.1 Thin Multi-Stage Home Assistant Runtime Image (`ha/Dockerfile`)
- **Decision:** Introduce a dedicated multi-stage `ha/Dockerfile` (`ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:<version>`) that copies `/app/doorbell-mqtt-unifi` and `/app/test-profile/` directly from the published standalone image `ghcr.io/chrishansentech/doorbell-mqtt-unifi:${APP_VERSION}` onto `debian:bookworm-slim` with `libssl3`, `libssh2-1`, `libpaho-mqtt1.3`, `ca-certificates`, `curl`, and `jq`.
- **Rationale:**
  1. Reuses the exact compiled `v0.3.0` binary bit-for-bit without cutting a new C feature release (`v0.4.0`).
  2. Keeps standalone `Dockerfile` and `docker-entrypoint.sh` 100% untouched — zero Home Assistant dependencies (`curl`, `jq`, Supervisor logic) in standalone deployments.
  3. Avoids inheriting `VOLUME ["/config", "/profiles", "/sounds"]` from standalone `Dockerfile`, which would otherwise create dangling anonymous Docker volumes for `/profiles` and `/sounds` inside Home Assistant.
  4. Avoids `PUID=10001` ownership conflicts with Home Assistant's `/addon_configs/<slug>` share (Samba, Studio Code Server, File Editor, Supervisor backups).

### 1.2 Zero C Source Code Changes for `v0.3.0`
- **Decision:** Keep `src/*.c` and `include/*.h` completely unmodified.
- **Rationale:** `src/main.c` already honors `DOORBELL_CONFIG_PATH`, `DOORBELL_STATE_DIR`, `DOORBELL_PROFILES_DIR`, `DOORBELL_SOUNDS_DIR`, `src/logger.c` honors `LOG_LEVEL`, `src/config.c` supports env var overrides for secrets (`MQTT_PASSWORD`, `MQTT_KEYPASS`, `UNIFI_PROTECT_RECOVERY_CODE`), and `src/main.c` handles `SIGINT`/`SIGTERM` cleanly.

### 1.3 Single Source of Truth & Secret Isolation
- **Decision:** Home Assistant Configuration UI (`/data/options.json`) is the sole source of truth in App mode. `ha/run.sh` atomically regenerates `/data/config.json` (mode `0600`) on startup with empty strings for `mqtt.password` and `mqtt.keypass`, passing all secrets (`UNIFI_PROTECT_RECOVERY_CODE`, `MQTT_PASSWORD`, `MQTT_KEYPASS`) exclusively via process environment variables.
- **Rationale:** Eliminates drift between UI options and hand-edited `config.json` files, prevents credentials from ever being exposed over `/addon_configs` shares, and prevents secret leaks in logs even at `log_level: debug`.

### 1.4 Supervisor `app_config`, `media:ro`, `ssl:ro`, and `init: true`
- **Decision:** Use current 2026 Home Assistant Supervisor `map` entries (`app_config` read/write, `media` read-only, `ssl` read-only), `hassio_api: true`, `services: ["mqtt:want"]`, and `init: true` (Docker `tini` + `exec /app/doorbell-mqtt-unifi`, without S6-overlay/Bashio).
- **Rationale:** Avoids 2026 Supervisor deprecation warnings (`addon_config` → `app_config`), keeps container lightweight and minimal, enables TLS custom CAs from `/ssl/`, prepares read-only `/media` access for future dynamic audio issues, and guarantees clean `SIGTERM` forwarding.

### 1.5 Least-Privilege Cross-Repository Release Sync via Pull Request
- **Decision:** `doorbell-mqtt-unifi/.github/workflows/ha-image.yml` verifies both `linux/amd64` and `linux/arm64` manifests on GHCR before dispatching `doorbell-mqtt-unifi-release` to `ChrisHansenTech/ha-apps` using a fine-grained PAT (`HA_APPS_DISPATCH_TOKEN` scoped exclusively to `ha-apps` with `Contents: Read and write`). `ha-apps/.github/workflows/sync-release.yml` re-verifies the GHCR manifest, updates `config.yaml` + `CHANGELOG.md`, runs `scripts/validate_apps.py`, and opens a Pull Request against `main`.
- **Rationale:** Prevents Home Assistant App Store metadata from ever pointing to missing container images and gives the maintainer a review gate before updates roll out to users.

---

## 2. Findings in the Existing Codebase

During analysis, two existing C-level behaviors were identified that affected the HA wrapper design:

1. **`src/config.c:141` (`char host[40]`):** `config_load_mqtt()` uses a 40-byte stack buffer for `mqtt.host` (max 39 characters), unlike `config_ssh_t.host` (`256` bytes). Standard Supervisor hostnames (`core-mosquitto`, 14 chars) and IP addresses fit easily, while long FQDNs (>39 chars) would fail config load. To avoid unnecessary C changes for `v0.3.0`, `ha/lib/translate_config.sh` validates `mqtt_host` length (`<= 39`) with a clear diagnostic message and documents the limit. *(Candidate for a minor future C fix: widen to `char host[256]`.)*
2. **`src/mqtt.c:82` (TLS requires `cafile`):** When `mqtt.tls_enabled` is `1`, `mqtt_connect_internal()` returns `-1` if `mqtt.cafile` is empty (`MQTT_SSL=1 but MQTT_CAFILE not set`). When Supervisor MQTT discovery advertises `ssl: true` (or the user enables `mqtt_tls_enabled`) without specifying `mqtt_cafile`, `ha/lib/translate_config.sh` automatically defaults `cafile` to `/etc/ssl/certs/ca-certificates.crt` and logs guidance on using `/ssl/` or `/config/certs/` for custom CAs.
3. **`src/command.c:292` (`./test-profile`):** The **Test Config** button resolves `./test-profile` relative to the working directory. `ha/Dockerfile` preserves `WORKDIR /app` and copies `/app/test-profile/` from the base image so **Test Config** works identically.

---

## 3. Summary of Changes by Repository

### `ChrisHansenTech/doorbell-mqtt-unifi` (`issue/75-home-assistant-app-support`)
- Added `ha/Dockerfile`, `ha/lib/translate_config.sh`, `ha/run.sh`.
- Added offline automated test suite `tests/ha/test_ha_wrapper.py` (8 comprehensive test cases covering mock Supervisor HTTP discovery, manual MQTT, TLS CA fallback, secret isolation, file preservation, fail-fast validation, and real binary `SIGTERM` lifecycle).
- Updated `Makefile` (`lint` checks `ha/` scripts; added `test-ha` target and included it in `check`).
- Added `.github/workflows/ha-image.yml` and updated `.github/workflows/ci.yml` and `.github/workflows/release.yml`.
- Updated `README.md` (added Home Assistant App installation section & My Home Assistant badge) and `TESTING.md`.
- Added `docs/home-assistant-app.md`, `docs/ha-app-testing.md`, and `docs/development/issue-75-{plan,dev-log,test-results}.md`.

### `ChrisHansenTech/ha-apps` (`feat/doorbell-mqtt-unifi-app`)
- Created public repository `ChrisHansenTech/ha-apps` (MIT License) cloned alongside `doorbell-mqtt-unifi`.
- Added `repository.yaml`, root `README.md` (with My Home Assistant badge and multi-app table).
- Added `doorbell-mqtt-unifi/`: `config.yaml`, `translations/en.yaml`, `README.md`, `DOCS.md`, `CHANGELOG.md`, `icon.png` (256×256), and `logo.png` (500×200).
- Added `scripts/validate_apps.py`, `.github/workflows/validate.yml`, and `.github/workflows/sync-release.yml`.

---

## 4. Issues Encountered & Resolutions

- **Image generation format/aspect ratio:** Generated icons were JPEG (`1:1` and `16:9`); converted/cropped cleanly via Pillow to lossless optimized PNGs (`256x256` `icon.png` and `500x200` `logo.png`) and verified visually plus via `scripts/validate_apps.py`.
- **Local Docker daemon unavailable in sandboxed WSL environment:** `/var/run/docker.sock` is not mounted in this environment, so `docker build` / `docker run` container smoke tests could not be executed locally here. All wrapper logic, Supervisor HTTP interactions, secret isolation, persistent storage initialization, file preservation, and real `bin/doorbell-mqtt-unifi` execution/shutdown were instead verified directly via `make test-ha`; container builds and multi-arch manifest checks are automated in `.github/workflows/ha-image.yml` and documented in `docs/ha-app-testing.md`.
- **Untracked local user directory `profiles/test/`:** Observed in working tree before edits; left completely untouched and excluded from git staging.

---

## 5. Deviations from Issue #75 Assumptions

- **`app_config` instead of legacy `addon_config`:** Issue #75 showed `/config/` storage without prescribing a specific map keyword; per current 2026 Home Assistant Supervisor documentation, `type: app_config` (`read_only: false`) was selected to avoid Supervisor deprecation warnings.
- **No `config.json` in `/config/`:** Instead of storing a generated `config.json` in user-visible `/config/`, `/data/config.json` (`0600`, zero secrets) is generated in private Supervisor `/data` storage so `/config/` contains exclusively user-managed `profiles/`, `sounds/`, `state/`, and optional `certs/`.
- **Dedicated `ha/Dockerfile` image (`doorbell-mqtt-unifi-ha`):** Rather than bloating standalone `Dockerfile` with `curl`/`jq` or inheriting `VOLUME ["/profiles", "/sounds"]`, a thin multi-stage image reuses the compiled `v0.3.0` binary cleanly.

---

## 6. Remaining Limitations & Manual Actions Required

1. **Docker container build & runtime smoke check** on a Docker host (or via GitHub Actions `ha-image.yml`) was not executed locally due to no local Docker daemon socket.
2. **Live Home Assistant OS + physical UniFi G4 Doorbell Pro tests** (`docs/ha-app-testing.md`) must be executed manually after merging PRs and publishing `doorbell-mqtt-unifi-ha:0.3.0`.
3. **Manual GitHub configuration required:**
   - Ensure `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha` package visibility is **Public** *(confirmed public on GHCR as of `0.3.1-rc.1`!)*.
   - Create fine-grained PAT (`ChrisHansenTech/ha-apps` → `Contents: Read and write`) and store as `HA_APPS_DISPATCH_TOKEN` secret in `ChrisHansenTech/doorbell-mqtt-unifi`.
   - Review & merge the PRs in both repositories, then trigger `Actions → Home Assistant App Image` (`app_version: 0.3.0`) to publish the initial `0.3.0` App image.

---

## 7. Release Candidate Preparation (`0.3.1-rc.1`)

- **Publishing method selected:** Branch-specific GitHub Actions workflow (`.github/workflows/ha-rc-publish.yml`) on an isolated branch `ha-rc/0.3.1-rc.1` branched from `issue/75-home-assistant-app-support`.
  - **Rationale:** Local Docker Buildx was unavailable (Docker Desktop not running; no `/var/run/docker.sock`; `gh` CLI token lacks `write:packages`), and GitHub Actions cannot `workflow_dispatch` `.github/workflows/ha-image.yml` until it exists on the default branch (`dev`). Running a `push`-triggered RC workflow on `ha-rc/0.3.1-rc.1` reused `./.github/workflows/ha-image.yml` directly (live-validating `ha-image.yml` and `ha/Dockerfile` pre-merge), enforced `-rc.` naming and non-overwrite GHCR checks, and kept PR #76 clean.
- **Published image verified:** `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.1-rc.1` (GitHub Actions run `49144974900`, wrapping `ghcr.io/chrishansentech/doorbell-mqtt-unifi:0.3.0`), confirmed publicly accessible via unauthenticated GHCR pull (`HTTP 200`) for both `linux/amd64` and `linux/arm64`.
- **Testing App repository branch:** Created `testing` branch in `ChrisHansenTech/ha-apps` from `feat/doorbell-mqtt-unifi-app` referencing `0.3.1-rc.1` (`https://github.com/ChrisHansenTech/ha-apps#testing`) and validated with `scripts/validate_apps.py`.
- **Restrictions upheld:** PR #76 and PR #1 remain open and unmerged; no GitHub Release created; standalone `doorbell-mqtt-unifi` images and `:latest` untouched; stable `ha-apps` `main` and PR #1 branches untouched; Issue #75 remains open.

---

## 8. Lab Validation & Release Preparation (`0.3.1-rc.2`)

### 8.1 User-Performed Manual Integration Validation (`0.3.1-rc.1` → `0.3.1-rc.2`)
The repository maintainer executed end-to-end manual integration testing in a live Home Assistant lab environment with a physical UniFi Protect G4 Doorbell Pro and a standalone Docker environment, validating all 24 scenarios below:
- Home Assistant App repository registration (`https://github.com/ChrisHansenTech/ha-apps#testing`) and installation of `0.3.1-rc.1`.
- Application initialization, startup, and native Home Assistant App logging.
- Native Home Assistant configuration interface, automatic MQTT broker configuration, save, and restart prompt.
- Real-world 10-second SSH connection timeout caused by inter-VLAN firewall rules silently dropping TCP traffic, followed by successful SSH connectivity once the firewall rule was corrected.
- MQTT device and entity discovery, including reuse of existing MQTT devices and entities previously created by the standalone Docker deployment.
- **Download Assets** functionality, persistent profile/asset storage, moving downloaded assets into `profiles/christmas` using **Home Assistant Studio Code Server**, adding the profile via the native App configuration UI, and successful profile application following a physical doorbell restart initiated through UniFi Protect.
- **Profile Validation**, **Reapply Last Profile**, and **Ad-hoc SFX playback**.
- Native Home Assistant update notification, successful upgrade from `0.3.1-rc.1` to `0.3.1-rc.2`, and continued operation following the upgrade.
- Home Assistant App **Backup and Restore**.
- Regression testing of the regular standalone development Docker container following the PR #76 merge into `dev`.

### 8.2 Integration & Pre-Release Milestones
- **PR #76 merged into `dev`** (squash commit `5fc03e5`); `CI` (`49150763240`) and `Dev Image` (`49150763263`) both passed.
- **Standalone development images verified on GHCR:** `ghcr.io/chrishansentech/doorbell-mqtt-unifi:dev` and `:sha-5fc03e5` publicly pullable (`HTTP 200`) for `linux/amd64` and `linux/arm64`; `:latest` verified untouched.
- **Second release candidate published (`0.3.1-rc.2`):** Dispatched `.github/workflows/ha-image.yml` natively from `dev` (`49150822277`, `app_version=0.3.0`, `ha_version=0.3.1-rc.2`, `sync_ha_apps=false`), publishing publicly accessible multi-arch `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.1-rc.2`.
- **`ChrisHansenTech/ha-apps#testing` updated:** Bumped to `0.3.1-rc.2` (`771ed80`) with changelog notes and validated via `scripts/validate_apps.py` to test Home Assistant's native App update flow (`0.3.1-rc.1` → `0.3.1-rc.2`).
- **`ChrisHansenTech/ha-apps` PR #1 prepared for `v0.3.1`:** Updated `feat/doorbell-mqtt-unifi-app` (`955e299`) to `version: "0.3.1"`, updated `CHANGELOG.md`/`DOCS.md`/`translations/en.yaml`, verified `Validate Apps` CI green, and kept PR #1 unmerged with an explicit merge hold until official `v0.3.1` publishes `doorbell-mqtt-unifi-ha:0.3.1`.

### 8.3 Release Automation Publication Order Review
Audited `.github/workflows/release.yml`, `.github/workflows/ha-image.yml`, and `ChrisHansenTech/ha-apps/.github/workflows/sync-release.yml`:
1. Tag `v0.3.1` on `main` triggers `release.yml` → `release` job runs tests, publishes `doorbell-mqtt-unifi:0.3.1` + `:latest` (multi-arch), and creates GitHub Release `v0.3.1` (making the release URL valid before downstream changelog generation).
2. `ha-release` job (`needs: release`) calls `ha-image.yml` → runs `make lint` + `make test-ha`, verifies `doorbell-mqtt-unifi:0.3.1` multi-arch manifest on GHCR, builds & pushes `doorbell-mqtt-unifi-ha:0.3.1` (`linux/amd64`, `linux/arm64`), and verifies the pushed HA manifest on GHCR.
3. **For initial `v0.3.1` release:** Once `doorbell-mqtt-unifi-ha:0.3.1` is verified on GHCR, merge `ChrisHansenTech/ha-apps` PR #1 into `main` (note: `repository_dispatch` is a no-op until `sync-release.yml` exists on `ha-apps` `main`).
4. **For subsequent releases (`v0.3.2+`):** `ha-image.yml` dispatches `doorbell-mqtt-unifi-release` to `ChrisHansenTech/ha-apps` (using `HA_APPS_DISPATCH_TOKEN`), and `sync-release.yml` re-verifies the GHCR multi-arch manifest before opening a version-bump PR against `main`.

This ordering guarantees Home Assistant App metadata can never reference an unavailable container image.

---

## 9. Official `v0.3.1` Release Execution & Verification

- **PRs merged:**
  - `ChrisHansenTech/doorbell-mqtt-unifi` PR #76 (`issue/75-home-assistant-app-support` → `dev`, `5fc03e5`)
  - `ChrisHansenTech/doorbell-mqtt-unifi` PR #77 (`docs/issue-75-v0.3.1-release-docs` → `dev`, `cfe2359`)
  - `ChrisHansenTech/doorbell-mqtt-unifi` PR #78 (`Release v0.3.1`: `dev` → `main`, `133f5f8`)
  - `ChrisHansenTech/ha-apps` PR #1 (`feat/doorbell-mqtt-unifi-app` → `main`, `9cfb78d`, merged only after `doorbell-mqtt-unifi-ha:0.3.1` was verified public on GHCR)
- **Official release workflow (`v0.3.1` tag on `133f5f8`):**
  - GitHub Actions run [`49154902812`](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/runs/49154902812) completed with `success` (`release` job `151210042359` + `ha-release` job `151210823426`).
  - GitHub Release live at https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/releases/tag/v0.3.1.
- **Published multi-arch container images (verified publicly pullable via unauthenticated GHCR `HTTP 200`):**
  - `ghcr.io/chrishansentech/doorbell-mqtt-unifi:0.3.1` (`linux/amd64` `sha256:3147ca97...`, `linux/arm64` `sha256:75c5c64f...`)
  - `ghcr.io/chrishansentech/doorbell-mqtt-unifi:latest` (identical digests to `0.3.1`)
  - `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.1` (`linux/amd64` `sha256:a9141577...`, `linux/arm64` `sha256:efc38265...`; `io.hass.version: "0.3.1"`, `org.opencontainers.image.base.name: "ghcr.io/chrishansentech/doorbell-mqtt-unifi:0.3.1"`)
- **Cross-repository release automation verified:**
  - Confirmed `HA_APPS_DISPATCH_TOKEN` secret configured in `doorbell-mqtt-unifi` and `Dispatch release sync to ChrisHansenTech/ha-apps` succeeded in `ha-release` (`151210823426`).
  - Confirmed `Validate Apps` passed on `ChrisHansenTech/ha-apps` `main` (run [`49155543679`](https://github.com/ChrisHansenTech/ha-apps/actions/runs/49155543679)).
  - Confirmed `Sync App Release` (`sync-release.yml`, run [`49155633795`](https://github.com/ChrisHansenTech/ha-apps/actions/runs/49155633795)) passed end-to-end (verified GHCR multi-arch manifest for `0.3.1`, ran `scripts/validate_apps.py`, and exited cleanly with no duplicate PR since `main` is already at `0.3.1`).
  - Confirmed `ChrisHansenTech/ha-apps` `testing` branch (`771ed80`) preserved for future RC testing.
- **Issue #75:** Updated with completion summary comment and kept **OPEN** pending final maintainer production installation verification.
