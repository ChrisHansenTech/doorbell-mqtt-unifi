# Test Results — Issue #75: Home Assistant App Installation Support

**Date:** 2026-12-13  
**Branches Validated:**
- `ChrisHansenTech/doorbell-mqtt-unifi`: `issue/75-home-assistant-app-support`
- `ChrisHansenTech/ha-apps`: `feat/doorbell-mqtt-unifi-app`

---

## 1. Tests Executed and Passed

### 1.1 Static Analysis & Linting (`make lint`)
- **Result:** PASS
- Verified POSIX shell syntax (`sh -n`) on `docker-entrypoint.sh`, `ha/run.sh`, and `ha/lib/translate_config.sh`.
- Verified strict C11 compilation (`-std=c11 -Wall -Wextra -Werror -Wpedantic -Wformat=2 -Wundef`) across all 26 first-party `src/*.c` files with zero warnings.
- Verified `cppcheck --enable=warning,performance,portability --error-exitcode=1 --std=c11` across all 26 first-party `src/*.c` files with zero errors.

### 1.2 Automated C11 Test Suite (`make test`)
- **Result:** PASS — **203 tests, 0 failures, 0 ignored** across 18 suites (16 unit suites, 1 integration suite, 1 startup smoke suite):
  - `bin/test_command`: 24/24 passed
  - `bin/test_config`: 28/28 passed
  - `bin/test_errors`: 6/6 passed
  - `bin/test_ha`: 10/10 passed
  - `bin/test_logger_banner`: 4/4 passed
  - `bin/test_migration`: 3/3 passed
  - `bin/test_mqtt`: 9/9 passed
  - `bin/test_mqtt_router`: 5/5 passed
  - `bin/test_ssh`: 14/14 passed
  - `bin/test_ssh_commands`: 7/7 passed
  - `bin/test_state`: 8/8 passed
  - `bin/test_unifi_profile`: 13/13 passed
  - `bin/test_unifi_profiles_repo`: 14/14 passed
  - `bin/test_unifi_remote`: 20/20 passed
  - `bin/test_utils`: 18/18 passed
  - `bin/test_utils_json`: 9/9 passed
  - `bin/test_integration_workflows`: 7/7 passed
  - `bin/test_smoke_startup`: 4/4 passed

### 1.3 Sanitizer Validation (`make test-san`)
- **Result:** PASS — All 203 C tests passed under AddressSanitizer (`detect_leaks=1`), LeakSanitizer, and UndefinedBehaviorSanitizer (`halt_on_error=1`) with zero leaks or UB errors. Cleanly removed `build-san/` and `bin-san/` afterward.

### 1.4 Code Coverage (`make coverage`)
- **Result:** PASS — Zero regressions (no `src/*.c` files modified):
  - **Line coverage:** `3437 / 3911` (**87.9%**)
  - **Function coverage:** `224 / 224` (**100.0%**)
  - **Branch coverage:** `2168 / 2826` (**76.7%**)
- Cleanly removed `coverage/`, `build-cov/`, and `bin-cov/` via `make coverage-clean`.

### 1.5 Strict Release Build (`make clean && make release`)
- **Result:** PASS — `bin/doorbell-mqtt-unifi` compiled cleanly under `-std=c11 -Wall -Wextra -Werror -Wpedantic -O2 -DNDEBUG` and verified via `nm` to contain zero `gcov` instrumentation symbols.

### 1.6 Home Assistant App Wrapper & Config Translation Suite (`make test-ha`)
- **Result:** PASS — **8/8 tests passed** (`tests/ha/test_ha_wrapper.py`):
  1. `test_auto_discovery_and_secret_isolation` — Mock Supervisor `/services/mqtt` discovery, full config translation (`presets`, `sfx_presets`, `default_assets`, MQTT/SSH options, `LOG_LEVEL`), `0600` `/data/config.json` permissions, stale env var clearing, and zero secret exposure in files or `DEBUG` logs.
  2. `test_auto_discovery_tls_defaults_to_system_ca_bundle` — Supervisor `ssl: true` automatically populates default system CA bundle when `mqtt_cafile` is omitted.
  3. `test_manual_mqtt_configuration_skips_supervisor` — Manual MQTT + TLS/mTLS bypasses Supervisor API cleanly without leaking `mqtt_password` or `mqtt_keypass`.
  4. `test_manual_mqtt_host_overrides_auto_discover_with_warning` — Explicit manual `mqtt_host` takes precedence with a clear warning when `mqtt_auto_discover: true`.
  5. `test_existing_user_files_preserved_across_restarts_and_upgrades` — Confirms existing user profiles, sounds, and `last_applied.json` remain byte-for-byte untouched across repeated startups and option changes.
  6. `test_supervisor_discovery_error_cases` — Verifies actionable errors for missing `SUPERVISOR_TOKEN`, HTTP `404`, HTTP `403`, and malformed Supervisor payloads.
  7. `test_missing_and_invalid_options_fail_fast` — Verifies fail-fast diagnostics for missing `options.json`, invalid JSON, empty `doorbell_host`, empty `unifi_recovery_code`, manual mode without `mqtt_host`, `mqtt_host` > 39 characters, invalid `apply_method`, and `..` path traversal in `default_assets.directory`.
  8. `test_real_binary_startup_and_sigterm_graceful_shutdown` — Executes `ha/run.sh` end-to-end against the real compiled `bin/doorbell-mqtt-unifi` binary with mock Supervisor discovery, confirms config load + profile repo init + clean `SIGTERM` exit `0`, and confirms zero secret leakage across both wrapper and C binary `DEBUG` logs.

### 1.7 `ha-apps` Repository & Workflow Validation
- **Result:** PASS
  - `python3 /home/chris/code/ha-apps/scripts/validate_apps.py` passed on both `feat/doorbell-mqtt-unifi-app` (`0.3.0`) and `testing` (`0.3.1-rc.1`) branches (`repository.yaml`, `doorbell-mqtt-unifi/config.yaml`, `translations/en.yaml`, schema/options/translations alignment, semver, non-`:latest` image reference, `CHANGELOG.md` heading, and `icon.png` 256×256 / `logo.png` 500×200 PNG verification).
  - YAML syntax verified via `yaml.safe_load` for all workflow files across both repositories (`ci.yml`, `release.yml`, `ha-image.yml`, `ha-rc-publish.yml`, `validate.yml`, `sync-release.yml`).

### 1.8 Release Candidate & Dev Image Multi-Arch Verification
- **Result:** PASS
  - **`0.3.1-rc.1` (branch RC workflow):** GitHub Actions run [`49144974900`](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/runs/49144974900) (`ha-rc/0.3.1-rc.1`) succeeded; anonymous GHCR pull returned `HTTP 200` with `linux/amd64` (`sha256:50f7dba5...`) and `linux/arm64` (`sha256:4aac6ba4...`).
  - **Merged `dev` standalone images (`5fc03e5`):** GitHub Actions `CI` ([`49150763240`](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/runs/49150763240)) and `Dev Image` ([`49150763263`](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/runs/49150763263)) succeeded; anonymous GHCR pulls for both `:dev` and `:sha-5fc03e5` returned `HTTP 200` with `linux/amd64` (`sha256:f33852dc...`) and `linux/arm64` (`sha256:93bbffce...`). Confirmed `:latest` remained untouched (`v0.3.0`).
  - **`0.3.1-rc.2` (production `ha-image.yml` `workflow_dispatch` on `dev`):** GitHub Actions run [`49150822277`](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/runs/49150822277) succeeded; anonymous GHCR pull for `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.1-rc.2` returned `HTTP 200` with `linux/amd64` (`sha256:87a9a3fe...`) and `linux/arm64` (`sha256:1a71abd7...`).

### 1.9 Live Home Assistant Lab & Physical Doorbell Validation (`0.3.1-rc.1`)
- **Result:** PASS (executed by maintainer in live Home Assistant OS lab with physical UniFi Protect G4 Doorbell Pro):
  - Home Assistant App repository registration (`https://github.com/ChrisHansenTech/ha-apps#testing`) and installation
  - Native Home Assistant configuration interface (save & App restart)
  - Application startup and native Home Assistant App logging
  - Real-world SSH connection timeout handling under inter-VLAN firewall restrictions
  - Successful SSH connectivity to the physical UniFi G4 Doorbell Pro
  - **Download Assets** functionality
  - Profile file management through **Studio Code Server**
  - Adding a profile preset via the native Home Assistant configuration UI
  - MQTT device discovery and entity interaction
  - Successful profile application following a physical doorbell restart

---

## 2. Tests Executed and Failed

- **None (0 failures).**

---

## 3. Tests That Could Not Be Executed Locally

- **Local Docker image build and container execution (`docker build` / `docker run`):**
  - **Reason:** No local Docker daemon socket (`/var/run/docker.sock`) is mounted in this WSL sandbox environment.
  - **Mitigation:** All runtime wrapper logic, Supervisor HTTP discovery, secret handling, persistent directory initialization, file preservation, and real `doorbell-mqtt-unifi` binary execution/shutdown were verified natively via `make test-ha`. Multi-arch Docker image builds (`linux/amd64`, `linux/arm64`) and GHCR manifest inspection are automated in `.github/workflows/ha-image.yml`.

---

## 4. Remaining Manual Tests Requiring Live Home Assistant / Docker / Hardware

Documented in [docs/ha-app-testing.md](../ha-app-testing.md) (not yet executed in lab/production):
- Native Home Assistant App update flow (`0.3.1-rc.1` → `0.3.1-rc.2` via `#testing`) and persistence verification
- Manual external MQTT broker configuration (and TLS/mTLS if applicable)
- Ad-hoc SFX preset playback on the physical doorbell
- Profile Validation (`Validate Profile`), `Reapply Last Profile`, and optional `Default` fallback assets
- Home Assistant Core / host reboot recovery
- Home Assistant Backup and Restore
- Standalone Docker `dev` container regression (`ghcr.io/chrishansentech/doorbell-mqtt-unifi:dev` / `:sha-5fc03e5`)
- Production Home Assistant migration / deployment validation prior to authorizing official `v0.3.1` release
