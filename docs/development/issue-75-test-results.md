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
  - **Official `v0.3.1` release (`133f5f8`):** GitHub Actions `Release` run [`49154902812`](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/runs/49154902812) (`release` + `ha-release`) completed with `success`. Anonymous GHCR pulls returned `HTTP 200` for:
    - `ghcr.io/chrishansentech/doorbell-mqtt-unifi:0.3.1` (`linux/amd64` `sha256:3147ca97e36317d874c80c96de2f11389409ff463e619ade5598c4baa96f968d`, `linux/arm64` `sha256:75c5c64fb7f1cda6b1d759ef0fffebdb273e4800ac36b18e83bbbc7423a06fbd`)
    - `ghcr.io/chrishansentech/doorbell-mqtt-unifi:latest` (identical digests to `0.3.1`)
    - `ghcr.io/chrishansentech/doorbell-mqtt-unifi-ha:0.3.1` (`linux/amd64` `sha256:a914157700f51f441f42c9d029e607d8033e43e67abf89a16b7b708ce961bdee`, `linux/arm64` `sha256:efc382652e5a7596571c0e6be598cdc31b733b2da9045eef1ee4cb50b1f59c84`; `io.hass.version: "0.3.1"`, `org.opencontainers.image.base.name: "ghcr.io/chrishansentech/doorbell-mqtt-unifi:0.3.1"`)
  - **Stable `ha-apps` `main` (`9cfb78d`) & release sync automation:** `Validate Apps` ([`49155543679`](https://github.com/ChrisHansenTech/ha-apps/actions/runs/49155543679)) and idempotent `Sync App Release` ([`49155633795`](https://github.com/ChrisHansenTech/ha-apps/actions/runs/49155633795)) both completed with `success`.

### 1.9 User-Performed Manual Integration Testing (`0.3.1-rc.1` → `0.3.1-rc.2` & Standalone Docker)
- **Executor:** Repository maintainer (live Home Assistant OS lab, physical UniFi Protect G4 Doorbell Pro, and standalone Docker host — *recorded as user-performed manual integration tests; not independently executed by the coding agent*).
- **Result:** PASS across all 24 validated scenarios:
  1. Home Assistant App repository registration (`https://github.com/ChrisHansenTech/ha-apps#testing`)
  2. Installation of the `0.3.1-rc.1` App
  3. Application initialization and startup
  4. Native Home Assistant configuration interface
  5. Automatic MQTT broker configuration
  6. Real-world 10-second SSH connection timeout caused by inter-VLAN firewall restrictions silently dropping TCP traffic
  7. Successful SSH connectivity after correcting the firewall configuration
  8. MQTT device and entity discovery
  9. Reuse of existing MQTT devices and entities previously created by the standalone Docker deployment
  10. **Download Assets** functionality
  11. Persistent profile and asset storage
  12. Moving downloaded assets into `profiles/christmas` using Home Assistant **Studio Code Server**
  13. Adding a profile through the native Home Assistant App configuration interface
  14. Native Home Assistant configuration save and App restart prompt
  15. Successful profile application following a physical doorbell restart initiated through UniFi Protect
  16. **Profile Validation**
  17. **Reapplication of the last applied profile**
  18. **Ad-hoc SFX playback**
  19. Native Home Assistant App logging
  20. Native Home Assistant update notification
  21. Successful upgrade from `0.3.1-rc.1` to `0.3.1-rc.2`
  22. Continued functionality following the upgrade
  23. Home Assistant App **Backup and Restore**
  24. Regression testing of the regular standalone development Docker container following the merge into `dev`

---

## 2. Tests Executed and Failed

- **None (0 failures).**

---

## 3. Tests That Could Not Be Executed Locally

- **Local Docker image build and container execution (`docker build` / `docker run`):**
  - **Reason:** No local Docker daemon socket (`/var/run/docker.sock`) is mounted in this WSL sandbox environment.
  - **Mitigation:** All runtime wrapper logic, Supervisor HTTP discovery, secret handling, persistent directory initialization, file preservation, and real `doorbell-mqtt-unifi` binary execution/shutdown were verified natively via `make test-ha`. Multi-arch Docker image builds (`linux/amd64`, `linux/arm64`) and GHCR manifest inspection are automated in `.github/workflows/ha-image.yml`.

---

## 4. Remaining Manual Verification (Post-v0.3.1 Release)

- Installing the official stable `0.3.1` Home Assistant App from `https://github.com/ChrisHansenTech/ha-apps` (non-testing `main` branch) in the production Home Assistant deployment
- Migrating the lab Home Assistant instance from `#testing` to the stable repository (`https://github.com/ChrisHansenTech/ha-apps`)
- *(Optional)* Live manual external MQTT broker + TLS/mTLS test in Home Assistant OS (verified offline via `make test-ha`)

---

## 5. Issue #75 Acceptance Criteria Status

| Acceptance Criterion | Status | Evidence |
| --- | --- | --- |
| Public `ChrisHansenTech/ha-apps` repository created | **Done** | https://github.com/ChrisHansenTech/ha-apps |
| Home Assistant recognizes repository as valid App repository | **Done** | User-performed lab validation + `scripts/validate_apps.py` |
| Doorbell MQTT UniFi installable through Home Assistant | **Done** | User-performed lab validation (`0.3.1-rc.1` → `0.3.1-rc.2`); final stable `0.3.1` install pending user confirmation |
| Native Home Assistant configuration interface | **Done** | `config.yaml` + `translations/en.yaml` + user-performed lab validation |
| Automatic and manual MQTT configuration supported | **Done** | Auto validated in lab + offline; manual & TLS/mTLS validated offline (`make test-ha`) |
| Existing MQTT entities discovered and reused correctly | **Done** | User-performed lab validation confirming entity/device reuse from standalone Docker |
| Existing profile and SFX functionality supported | **Done** | User-performed lab validation (Download Assets, Studio Code Server, apply after doorbell reboot, Validate Profile, Reapply, Ad-hoc SFX) |
| User profiles and sounds persist across restarts and upgrades | **Done** | User-performed lab validation (`0.3.1-rc.1` → `0.3.1-rc.2`) + `make test-ha` |
| Persistent storage and backup behavior documented and validated | **Done** | User-performed Backup & Restore validation + `DOCS.md` / `docs/home-assistant-app.md` |
| Home Assistant `/media` read-only access configured | **Done** | `map: [{type: media, read_only: true}]` |
| Automated build and release workflows established | **Done** | `release.yml`, `ha-image.yml`, `sync-release.yml`, `validate.yml` |
| Existing standalone Docker deployments remain compatible | **Done** | User-performed standalone `dev` Docker regression + untouched `Dockerfile`/`docker-entrypoint.sh` |
| Installation, migration, and troubleshooting documentation complete | **Done** | `README.md`, `docs/home-assistant-app.md`, `ha-apps/README.md`, `ha-apps/doorbell-mqtt-unifi/DOCS.md` |
| Automated tests and regression tests pass | **Done** | `make lint`, `make test` (203/203), `make test-san`, `make coverage` (87.9%/100.0%/76.7%), `make release`, `make test-ha` (8/8), `scripts/validate_apps.py` |
| Manual Home Assistant integration test plan available | **Done** | `docs/ha-app-testing.md` |
