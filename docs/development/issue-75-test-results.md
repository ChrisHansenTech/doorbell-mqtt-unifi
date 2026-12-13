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

### 1.8 Release Candidate Multi-Arch Container Build & Public GHCR Verification (`0.3.1-rc.1`)
- **Result:** PASS
  - GitHub Actions run [`49144974900`](https://github.com/ChrisHansenTech/doorbell-mqtt-unifi/actions/runs/49144974900) (`ha-rc/0.3.1-rc.1`) executed `make lint`, `make test-ha`, base image verification (`ghcr.io/chrishansentech/doorbell-mqtt-unifi:0.3.0`), multi-arch Docker Buildx build (`linux/amd64`, `linux/arm64`), push, and GHCR manifest verification — completed with `success`.
  - Unauthenticated anonymous pull against `https://ghcr.io/v2/chrishansentech/doorbell-mqtt-unifi-ha/manifests/0.3.1-rc.1` returned `HTTP 200` (`application/vnd.oci.image.index.v1+json`) containing:
    - `linux/amd64` (`sha256:50f7dba5e5f532c2e95e96ef15746ddcb84dc929e2411cdeed7e12af82242e29`)
    - `linux/arm64` (`sha256:4aac6ba4742ec0e7ff91555875563d1efb45ebed8f203c906607f03fc7e80cf5`)

---

## 2. Tests Executed and Failed

- **None (0 failures).**

---

## 3. Tests That Could Not Be Executed Locally

- **Local Docker image build and container execution (`docker build` / `docker run`):**
  - **Reason:** No local Docker daemon socket (`/var/run/docker.sock`) is mounted in this WSL sandbox environment.
  - **Mitigation:** All runtime wrapper logic, Supervisor HTTP discovery, secret handling, persistent directory initialization, file preservation, and real `doorbell-mqtt-unifi` binary execution/shutdown were verified natively via `make test-ha`. Multi-arch Docker image builds (`linux/amd64`, `linux/arm64`) and GHCR manifest inspection are automated in `.github/workflows/ha-image.yml`.

---

## 4. Tests Requiring a Live Home Assistant Environment (Manual)

Documented in [docs/ha-app-testing.md](../ha-app-testing.md) (Category A & C, Scenarios 1–6 and 12–17):
- Adding `ChrisHansenTech/ha-apps` in Home Assistant App Store and installing `Doorbell MQTT UniFi`
- Supervisor Configuration UI rendering, masked password fields, and `translations/en.yaml` display
- Live Mosquitto broker discovery via Home Assistant Supervisor
- Persistent `/addon_configs/<slug>` access via Samba / Studio Code Server / File Editor / SSH
- App restart, Home Assistant restart, App upgrade, Backup & Restore, standalone Docker migration, and standalone Docker container regression

---

## 5. Tests Requiring a Physical UniFi G4 Doorbell Pro (Manual)

Documented in [docs/ha-app-testing.md](../ha-app-testing.md) (Category B, Scenarios 7–11) and [docs/hardware-testing.md](../hardware-testing.md):
- Live SSH authentication with `UNIFI_PROTECT_RECOVERY_CODE` (`Test Config` button)
- Live IPC and Legacy profile upload/application
- Profile validation (`Validate Profile`) and `Reapply Last Profile`
- Live `Asset Download` from the doorbell
- Audible ad-hoc SFX playback via `playSound.sh`
