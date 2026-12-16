#!/usr/bin/env python3
"""Offline automated test suite for the Home Assistant App wrapper (ha/run.sh).

Exercises:
- Configuration translation (/data/options.json -> /data/config.json + env vars)
- Persistent storage initialization and existing file preservation
- Home Assistant Supervisor MQTT service discovery (via local mock HTTP server)
- Manual MQTT configuration and auto/manual precedence
- TLS default system CA fallback and custom CA/mTLS options
- Missing/invalid option handling and actionable error diagnostics
- Secret isolation (never written to disk or printed in logs, even at DEBUG)
- End-to-end execution of the real compiled doorbell-mqtt-unifi binary with SIGTERM shutdown
"""

from __future__ import annotations

import http.server
import json
import os
import shutil
import signal
import socketserver
import stat
import subprocess
import tempfile
import threading
import time
import unittest
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
HA_RUN_SH = REPO_ROOT / "ha" / "run.sh"
DEFAULT_APP_BIN = Path(os.environ.get("DOORBELL_TEST_BIN", str(REPO_ROOT / "bin" / "doorbell-mqtt-unifi")))


class MockSupervisorState:
    def __init__(self) -> None:
        self.expected_token = "test-supervisor-token-999"
        self.status_code = 200
        self.payload: dict[str, Any] = {
            "result": "ok",
            "data": {
                "host": "core-mosquitto",
                "port": 1883,
                "ssl": False,
                "username": "ha_mqtt_user",
                "password": "super-secret-mqtt-password-123",
            },
        }
        self.raw_body: str | None = None
        self.requests_seen: list[tuple[str, str | None]] = []


class MockSupervisorServer:
    """Lightweight local HTTP server emulating http://supervisor/services/mqtt."""

    def __init__(self, state: MockSupervisorState) -> None:
        self.state = state

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self_h) -> None:  # noqa: N802
                auth = self_h.headers.get("Authorization")
                state.requests_seen.append((self_h.path, auth))

                if self_h.path != "/services/mqtt":
                    self_h.send_response(404)
                    self_h.end_headers()
                    return

                if state.status_code == 200 and auth != f"Bearer {state.expected_token}":
                    self_h.send_response(403)
                    self_h.end_headers()
                    self_h.wfile.write(b'{"result":"error","message":"Unauthorized"}')
                    return

                self_h.send_response(state.status_code)
                self_h.send_header("Content-Type", "application/json")
                self_h.end_headers()
                if state.raw_body is not None:
                    self_h.wfile.write(state.raw_body.encode("utf-8"))
                else:
                    self_h.wfile.write(json.dumps(state.payload).encode("utf-8"))

            def log_message(self_h, format: str, *args: Any) -> None:  # noqa: A002
                pass

        self.httpd = socketserver.TCPServer(("127.0.0.1", 0), Handler)
        self.port = self.httpd.server_address[1]
        self.url = f"http://127.0.0.1:{self.port}"
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)

    def __enter__(self) -> "MockSupervisorServer":
        self.thread.start()
        return self

    def __exit__(self, *args: Any) -> None:
        self.httpd.shutdown()
        self.httpd.server_close()
        self.thread.join(timeout=2)


class TestHAWrapper(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = Path(tempfile.mkdtemp(prefix="dmu-ha-test-"))
        self.data_dir = self.tmp / "data"
        self.config_dir = self.tmp / "config"
        self.media_dir = self.tmp / "media"
        self.runtime_tmp = self.tmp / "runtime-tmp"
        self.defaults_dir = self.tmp / "defaults"
        self.data_dir.mkdir(parents=True)
        self.config_dir.mkdir(parents=True)
        self.media_dir.mkdir(parents=True)
        self.runtime_tmp.mkdir(parents=True)
        shutil.copytree(REPO_ROOT / "profiles" / "christmas", self.defaults_dir / "profiles" / "christmas")

        # Create a fake CA bundle file for offline TLS tests
        self.fake_ca = self.tmp / "ca-certificates.crt"
        self.fake_ca.write_text("-----BEGIN CERTIFICATE-----\nFAKE\n-----END CERTIFICATE-----\n", encoding="utf-8")

        # Create a stub app binary that dumps selected env vars to a capture file
        self.env_capture = self.tmp / "captured_env.json"
        self.stub_bin = self.tmp / "stub-app"
        self.stub_bin.write_text(
            "#!/usr/bin/env python3\n"
            "import json, os, sys\n"
            "keys = [\n"
            "  'DOORBELL_CONFIG_PATH', 'DOORBELL_PROFILES_DIR', 'DOORBELL_SOUNDS_DIR',\n"
            "  'DOORBELL_STATE_DIR', 'UNIFI_PROTECT_RECOVERY_CODE', 'MQTT_PASSWORD',\n"
            "  'MQTT_KEYPASS', 'MQTT_CLIENT_ID', 'LOG_LEVEL', 'MQTT_HOST', 'SSH_HOST'\n"
            "]\n"
            "out = {k: os.environ.get(k) for k in keys}\n"
            f"with open({str(self.env_capture)!r}, 'w', encoding='utf-8') as f:\n"
            "    json.dump(out, f)\n"
            "sys.exit(0)\n",
            encoding="utf-8",
        )
        self.stub_bin.chmod(0o755)

    def tearDown(self) -> None:
        shutil.rmtree(self.tmp, ignore_errors=True)

    def write_options(self, options: dict[str, Any] | str) -> Path:
        path = self.data_dir / "options.json"
        if isinstance(options, str):
            path.write_text(options, encoding="utf-8")
        else:
            path.write_text(json.dumps(options), encoding="utf-8")
        return path

    def base_options(self, **overrides: Any) -> dict[str, Any]:
        opts: dict[str, Any] = {
            "doorbell_host": "192.168.1.50",
            "unifi_recovery_code": "recovery-secret-xyz-987",
            "mqtt_auto_discover": True,
            "device_instance": "default",
            "apply_method": "ipc",
            "log_level": "info",
            "presets": [],
            "sfx_default_volume": 100,
            "sfx_presets": [],
            "default_assets": {
                "enabled": False,
                "directory": "default-assets",
                "welcome_enabled": False,
                "welcome_file": "",
                "welcome_count": 1,
                "welcome_duration_ms": 3000,
                "welcome_loop": False,
                "ring_button_enabled": False,
                "ring_button_file": "",
                "ring_button_repeat_times": 1,
                "ring_button_volume": 100,
            },
        }
        opts.update(overrides)
        return opts

    def run_wrapper(
        self,
        *,
        supervisor_url: str | None = None,
        supervisor_token: str | None = "test-supervisor-token-999",
        app_bin: Path | None = None,
        extra_env: dict[str, str] | None = None,
    ) -> subprocess.CompletedProcess[str]:
        env = os.environ.copy()
        env.update(
            {
                "HA_OPTIONS_PATH": str(self.data_dir / "options.json"),
                "HA_DATA_DIR": str(self.data_dir),
                "HA_CONFIG_DIR": str(self.config_dir),
                "HA_MEDIA_DIR": str(self.media_dir),
                "HA_TMP_DIR": str(self.runtime_tmp),
                "HA_DEFAULTS_DIR": str(self.defaults_dir),
                "HA_SYSTEM_CA_FILE": str(self.fake_ca),
                "HA_APP_BIN": str(app_bin or self.stub_bin),
            }
        )
        if supervisor_url is not None:
            env["HA_SUPERVISOR_URL"] = supervisor_url
        if supervisor_token is not None:
            env["SUPERVISOR_TOKEN"] = supervisor_token
        else:
            env.pop("SUPERVISOR_TOKEN", None)
        if extra_env:
            env.update(extra_env)

        return subprocess.run(
            [str(HA_RUN_SH)],
            env=env,
            cwd=str(REPO_ROOT),
            capture_output=True,
            text=True,
            timeout=15,
            check=False,
        )

    def read_generated_config(self) -> dict[str, Any]:
        cfg_path = self.data_dir / "config.json"
        self.assertTrue(cfg_path.is_file(), "Generated /data/config.json should exist")
        mode = stat.S_IMODE(cfg_path.stat().st_mode)
        self.assertEqual(mode, 0o600, f"Expected 0600 permissions on config.json, got {oct(mode)}")
        return json.loads(cfg_path.read_text(encoding="utf-8"))

    def read_captured_env(self) -> dict[str, Any]:
        self.assertTrue(self.env_capture.is_file())
        return json.loads(self.env_capture.read_text(encoding="utf-8"))

    def test_auto_discovery_and_secret_isolation(self) -> None:
        state = MockSupervisorState()
        self.write_options(
            self.base_options(
                log_level="debug",
                device_instance="front_door",
                mqtt_prefix="customprefix",
                mqtt_client_id="custom-client-1",
                mqtt_qos=2,
                mqtt_keepalive=45,
                mqtt_clean_session=False,
                mqtt_retained_online=False,
                doorbell_port=2222,
                doorbell_username="admin",
                apply_method="legacy",
                presets=[
                    {"name": "Christmas", "directory": "christmas"},
                    {"name": "Halloween", "directory": "halloween"},
                ],
                sfx_default_volume=80,
                sfx_presets=[
                    {"name": "Chime", "file": "chime.ogg"},
                    {"name": "Dog Bark", "file": "bark.wav", "volume": 65},
                ],
                default_assets={
                    "enabled": True,
                    "directory": "default-assets",
                    "welcome_enabled": True,
                    "welcome_file": "welcome.png",
                    "welcome_count": 12,
                    "welcome_duration_ms": 2400,
                    "welcome_loop": True,
                    "ring_button_enabled": True,
                    "ring_button_file": "ring.ogg",
                    "ring_button_repeat_times": 2,
                    "ring_button_volume": 85,
                },
            )
        )

        with MockSupervisorServer(state) as srv:
            res = self.run_wrapper(
                supervisor_url=srv.url,
                extra_env={"MQTT_HOST": "stale-host", "SSH_HOST": "stale-ssh"},
            )

        self.assertEqual(res.returncode, 0, msg=f"stderr:\n{res.stderr}")
        self.assertEqual(len(state.requests_seen), 1)
        self.assertEqual(state.requests_seen[0], ("/services/mqtt", f"Bearer {state.expected_token}"))

        # Persistent directories created
        self.assertTrue((self.config_dir / "profiles").is_dir())
        self.assertTrue((self.config_dir / "sounds").is_dir())
        self.assertTrue((self.config_dir / "state").is_dir())
        self.assertFalse((self.config_dir / "config.json").exists())

        cfg = self.read_generated_config()
        self.assertEqual(cfg["mqtt"]["host"], "core-mosquitto")
        self.assertEqual(cfg["mqtt"]["port"], 1883)
        self.assertEqual(cfg["mqtt"]["username"], "ha_mqtt_user")
        self.assertEqual(cfg["mqtt"]["password"], "")  # Never written to disk
        self.assertEqual(cfg["mqtt"]["keypass"], "")
        self.assertEqual(cfg["mqtt"]["prefix"], "customprefix")
        self.assertEqual(cfg["mqtt"]["instance"], "front_door")
        self.assertEqual(cfg["mqtt"]["qos"], 2)
        self.assertEqual(cfg["mqtt"]["keepalive"], 45)
        self.assertEqual(cfg["mqtt"]["clean_session"], 0)
        self.assertEqual(cfg["mqtt"]["retained_online"], 0)
        self.assertEqual(cfg["mqtt"]["tls_enabled"], 0)

        self.assertEqual(cfg["ssh"]["host"], "192.168.1.50")
        self.assertEqual(cfg["ssh"]["port"], 2222)
        self.assertEqual(cfg["ssh"]["username"], "admin")
        self.assertEqual(cfg["ssh"]["password_env"], "UNIFI_PROTECT_RECOVERY_CODE")
        self.assertEqual(cfg["unifi"]["apply_method"], "legacy")

        self.assertEqual(len(cfg["presets"]), 2)
        self.assertEqual(cfg["presets"][0], {"name": "Christmas", "directory": "christmas"})
        self.assertEqual(cfg["sfx"]["defaultVolume"], 80)
        self.assertEqual(cfg["sfx"]["presets"][0], {"name": "Chime", "file": "chime.ogg"})
        self.assertEqual(cfg["sfx"]["presets"][1], {"name": "Dog Bark", "file": "bark.wav", "volume": 65})

        self.assertTrue(cfg["defaultAssets"]["enabled"])
        self.assertEqual(cfg["defaultAssets"]["directory"], str(self.config_dir / "profiles" / "default-assets"))
        self.assertEqual(cfg["defaultAssets"]["welcome"]["durationMs"], 2400)
        self.assertTrue(cfg["defaultAssets"]["welcome"]["loop"])
        self.assertEqual(cfg["defaultAssets"]["ringButton"]["repeatTimes"], 2)
        self.assertEqual(cfg["defaultAssets"]["ringButton"]["volume"], 85)

        # Verify secrets are passed ONLY via env vars and stale env vars were cleared
        captured = self.read_captured_env()
        self.assertEqual(captured["UNIFI_PROTECT_RECOVERY_CODE"], "recovery-secret-xyz-987")
        self.assertEqual(captured["MQTT_PASSWORD"], "super-secret-mqtt-password-123")
        self.assertEqual(captured["MQTT_CLIENT_ID"], "custom-client-1")
        self.assertEqual(captured["LOG_LEVEL"], "DEBUG")
        self.assertIsNone(captured["MQTT_HOST"])
        self.assertIsNone(captured["SSH_HOST"])
        self.assertEqual(captured["DOORBELL_CONFIG_PATH"], str(self.data_dir / "config.json"))
        self.assertEqual(captured["DOORBELL_PROFILES_DIR"], str(self.config_dir / "profiles"))
        self.assertEqual(captured["DOORBELL_SOUNDS_DIR"], str(self.config_dir / "sounds"))
        self.assertEqual(captured["DOORBELL_STATE_DIR"], str(self.config_dir / "state"))

        # Verify NO secret appears anywhere in generated config.json or logs (even at DEBUG)
        raw_cfg = (self.data_dir / "config.json").read_text(encoding="utf-8")
        combined_logs = res.stdout + res.stderr
        for secret in (
            "recovery-secret-xyz-987",
            "super-secret-mqtt-password-123",
            state.expected_token,
        ):
            self.assertNotIn(secret, raw_cfg)
            self.assertNotIn(secret, combined_logs)

    def test_auto_discovery_tls_defaults_to_system_ca_bundle(self) -> None:
        state = MockSupervisorState()
        state.payload["data"]["ssl"] = True
        state.payload["data"]["port"] = 8883
        self.write_options(self.base_options())

        with MockSupervisorServer(state) as srv:
            res = self.run_wrapper(supervisor_url=srv.url)

        self.assertEqual(res.returncode, 0, msg=res.stderr)
        cfg = self.read_generated_config()
        self.assertEqual(cfg["mqtt"]["tls_enabled"], 1)
        self.assertEqual(cfg["mqtt"]["port"], 8883)
        self.assertEqual(cfg["mqtt"]["cafile"], str(self.fake_ca))
        self.assertIn("defaulting to system CA bundle", res.stderr)

    def test_manual_mqtt_configuration_skips_supervisor(self) -> None:
        state = MockSupervisorState()
        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="192.168.1.10",
                mqtt_port=8883,
                mqtt_username="manual_user",
                mqtt_password="manual-secret-password",
                mqtt_tls_enabled=True,
                mqtt_cafile="/ssl/ca.crt",
                mqtt_certfile="/ssl/client.crt",
                mqtt_keyfile="/ssl/client.key",
                mqtt_keypass="client-key-passphrase",
            )
        )

        with MockSupervisorServer(state) as srv:
            res = self.run_wrapper(supervisor_url=srv.url, supervisor_token=None)

        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertEqual(len(state.requests_seen), 0)

        cfg = self.read_generated_config()
        self.assertEqual(cfg["mqtt"]["host"], "192.168.1.10")
        self.assertEqual(cfg["mqtt"]["port"], 8883)
        self.assertEqual(cfg["mqtt"]["username"], "manual_user")
        self.assertEqual(cfg["mqtt"]["password"], "")
        self.assertEqual(cfg["mqtt"]["tls_enabled"], 1)
        self.assertEqual(cfg["mqtt"]["cafile"], "/ssl/ca.crt")
        self.assertEqual(cfg["mqtt"]["certfile"], "/ssl/client.crt")
        self.assertEqual(cfg["mqtt"]["keyfile"], "/ssl/client.key")
        self.assertEqual(cfg["mqtt"]["keypass"], "")

        captured = self.read_captured_env()
        self.assertEqual(captured["MQTT_PASSWORD"], "manual-secret-password")
        self.assertEqual(captured["MQTT_KEYPASS"], "client-key-passphrase")

        combined_logs = res.stdout + res.stderr
        self.assertNotIn("manual-secret-password", combined_logs)
        self.assertNotIn("client-key-passphrase", combined_logs)

    def test_manual_mqtt_host_overrides_auto_discover_with_warning(self) -> None:
        state = MockSupervisorState()
        self.write_options(
            self.base_options(
                mqtt_auto_discover=True,
                mqtt_host="10.0.0.5",
                mqtt_port=1884,
            )
        )

        with MockSupervisorServer(state) as srv:
            res = self.run_wrapper(supervisor_url=srv.url)

        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertEqual(len(state.requests_seen), 0)
        self.assertIn("Both mqtt_auto_discover and a manual mqtt_host are configured", res.stderr)
        cfg = self.read_generated_config()
        self.assertEqual(cfg["mqtt"]["host"], "10.0.0.5")
        self.assertEqual(cfg["mqtt"]["port"], 1884)

    def test_existing_user_files_preserved_across_restarts_and_upgrades(self) -> None:
        profiles_christmas = self.config_dir / "profiles" / "christmas"
        sounds_dir = self.config_dir / "sounds"
        state_dir = self.config_dir / "state"
        profiles_christmas.mkdir(parents=True)
        sounds_dir.mkdir(parents=True)
        state_dir.mkdir(parents=True)

        profile_file = profiles_christmas / "profile.json"
        sound_file = sounds_dir / "custom.ogg"
        state_file = state_dir / "last_applied.json"

        profile_file.write_text('{"schemaVersion":1,"custom":"user-data"}\n', encoding="utf-8")
        sound_file.write_bytes(b"OggS-user-audio-bytes")
        state_file.write_text('{"schemaVersion":1,"profileName":"Christmas"}\n', encoding="utf-8")

        self.write_options(self.base_options(mqtt_auto_discover=False, mqtt_host="127.0.0.1"))
        res1 = self.run_wrapper()
        self.assertEqual(res1.returncode, 0, msg=res1.stderr)

        # Simulate upgrade with updated options
        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="127.0.0.1",
                presets=[{"name": "Christmas", "directory": "christmas"}],
            )
        )
        res2 = self.run_wrapper()
        self.assertEqual(res2.returncode, 0, msg=res2.stderr)

        # User files must remain byte-for-byte identical
        self.assertEqual(profile_file.read_text(encoding="utf-8"), '{"schemaVersion":1,"custom":"user-data"}\n')
        self.assertEqual(sound_file.read_bytes(), b"OggS-user-audio-bytes")
        self.assertEqual(state_file.read_text(encoding="utf-8"), '{"schemaVersion":1,"profileName":"Christmas"}\n')

    def test_first_install_seeds_christmas_profile_and_preserves_deletions_on_restart(self) -> None:
        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="127.0.0.1",
                presets=[{"name": "Christmas", "directory": "christmas"}],
            )
        )
        res1 = self.run_wrapper()
        self.assertEqual(res1.returncode, 0, msg=res1.stderr)
        self.assertIn("Seeded default 'christmas' profile", res1.stderr)

        seeded_dir = self.config_dir / "profiles" / "christmas"
        src_dir = REPO_ROOT / "profiles" / "christmas"
        for filename in ("profile.json", "christmas.png", "christmas.ogg"):
            self.assertTrue((seeded_dir / filename).is_file(), f"Missing seeded file {filename}")
            self.assertEqual((seeded_dir / filename).read_bytes(), (src_dir / filename).read_bytes())

        cfg1 = self.read_generated_config()
        self.assertEqual(cfg1["presets"], [{"name": "Christmas", "directory": "christmas"}])

        # User deletes seeded profile and removes preset; restart/upgrade must preserve both removals
        shutil.rmtree(seeded_dir)
        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="127.0.0.1",
                presets=[],
            )
        )
        res2 = self.run_wrapper()
        self.assertEqual(res2.returncode, 0, msg=res2.stderr)
        self.assertFalse(seeded_dir.exists(), "Deleted christmas profile must not be recreated on restart")
        cfg2 = self.read_generated_config()
        self.assertEqual(cfg2["presets"], [])

    def test_first_install_seeds_christmas_even_when_preset_removed_before_first_start(self) -> None:
        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="127.0.0.1",
                presets=[],
            )
        )
        res = self.run_wrapper()
        self.assertEqual(res.returncode, 0, msg=res.stderr)

        seeded_dir = self.config_dir / "profiles" / "christmas"
        self.assertTrue((seeded_dir / "profile.json").is_file())
        self.assertTrue((seeded_dir / "christmas.png").is_file())
        self.assertTrue((seeded_dir / "christmas.ogg").is_file())

        cfg = self.read_generated_config()
        self.assertEqual(cfg["presets"], [], "Removed preset must not be restored in generated config")

    def test_interrupted_first_initialization_recovers_cleanly(self) -> None:
        # 1. Failed pre-config start (missing doorbell_host) must not seed or create config.json
        self.write_options(self.base_options(doorbell_host="", mqtt_auto_discover=False, mqtt_host="127.0.0.1"))
        res_fail = self.run_wrapper()
        self.assertNotEqual(res_fail.returncode, 0)
        self.assertFalse((self.data_dir / "config.json").exists())
        self.assertFalse((self.config_dir / "profiles" / "christmas").exists())

        # 2. Simulate interrupted copy leaving stale staging artifacts without config.json or christmas/
        stale_profile_tmp = self.config_dir / "profiles" / ".christmas.tmp.99999"
        stale_profile_tmp.mkdir(parents=True)
        (stale_profile_tmp / "partial.png").write_bytes(b"partial")
        stale_cfg_tmp = self.data_dir / "config.json.tmp.99999"
        stale_cfg_tmp.write_text("{truncated", encoding="utf-8")

        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="127.0.0.1",
                presets=[{"name": "Christmas", "directory": "christmas"}],
            )
        )
        res_recover = self.run_wrapper()
        self.assertEqual(res_recover.returncode, 0, msg=res_recover.stderr)
        self.assertFalse(stale_profile_tmp.exists(), "Stale profile staging dir should be cleaned up")
        self.assertFalse(stale_cfg_tmp.exists(), "Stale config temp file should be cleaned up")
        self.assertTrue((self.config_dir / "profiles" / "christmas" / "profile.json").is_file())
        self.assertTrue((self.data_dir / "config.json").is_file())

        # 3. Simulate interruption after christmas/ was placed but before config.json existed
        (self.data_dir / "config.json").unlink()
        custom_marker = self.config_dir / "profiles" / "christmas" / "profile.json"
        custom_marker.write_text('{"schemaVersion":1,"preserved":true}\n', encoding="utf-8")

        res_partial = self.run_wrapper()
        self.assertEqual(res_partial.returncode, 0, msg=res_partial.stderr)
        self.assertEqual(custom_marker.read_text(encoding="utf-8"), '{"schemaVersion":1,"preserved":true}\n')
        self.assertTrue((self.data_dir / "config.json").is_file())

    def test_first_install_skips_seeding_gracefully_when_defaults_absent(self) -> None:
        empty_defaults = self.tmp / "empty-defaults"
        empty_defaults.mkdir()
        self.write_options(self.base_options(mqtt_auto_discover=False, mqtt_host="127.0.0.1"))
        res = self.run_wrapper(extra_env={"HA_DEFAULTS_DIR": str(empty_defaults)})
        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertFalse((self.config_dir / "profiles" / "christmas").exists())
        self.assertTrue((self.data_dir / "config.json").is_file())

    def test_failed_christmas_seed_does_not_create_config_and_recovers(self) -> None:
        if os.geteuid() == 0:
            self.skipTest("chmod read-only test requires non-root user")

        profiles_dir = self.config_dir / "profiles"
        profiles_dir.mkdir(parents=True, exist_ok=True)
        os.chmod(profiles_dir, stat.S_IRUSR | stat.S_IXUSR)
        try:
            self.write_options(
                self.base_options(
                    mqtt_auto_discover=False,
                    mqtt_host="127.0.0.1",
                    presets=[{"name": "Christmas", "directory": "christmas"}],
                )
            )
            res_fail = self.run_wrapper()
            self.assertNotEqual(res_fail.returncode, 0)
            self.assertFalse((self.data_dir / "config.json").exists())
            self.assertEqual(list(self.data_dir.glob("config.json.tmp.*")), [])
        finally:
            os.chmod(profiles_dir, 0o755)

        res_ok = self.run_wrapper()
        self.assertEqual(res_ok.returncode, 0, msg=res_ok.stderr)
        self.assertTrue((profiles_dir / "christmas" / "profile.json").is_file())
        self.assertTrue((self.data_dir / "config.json").is_file())

    def test_supervisor_discovery_error_cases(self) -> None:
        self.write_options(self.base_options())

        # Missing SUPERVISOR_TOKEN
        res = self.run_wrapper(supervisor_url="http://127.0.0.1:1", supervisor_token=None)
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("SUPERVISOR_TOKEN", res.stderr)

        # HTTP 404 (Mosquitto not installed/running)
        state = MockSupervisorState()
        state.status_code = 404
        with MockSupervisorServer(state) as srv:
            res = self.run_wrapper(supervisor_url=srv.url)
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("HTTP 404", res.stderr)

        # HTTP 403 (denied)
        state = MockSupervisorState()
        state.status_code = 403
        with MockSupervisorServer(state) as srv:
            res = self.run_wrapper(supervisor_url=srv.url)
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("HTTP 403", res.stderr)

        # Invalid JSON payload from Supervisor
        state = MockSupervisorState()
        state.raw_body = "not-json"
        with MockSupervisorServer(state) as srv:
            res = self.run_wrapper(supervisor_url=srv.url)
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("invalid MQTT service payload", res.stderr)

    def test_missing_and_invalid_options_fail_fast(self) -> None:
        # Missing options.json
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("not found", res.stderr)

        # Malformed JSON
        self.write_options("{not-valid-json")
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("not a valid JSON object", res.stderr)

        # Missing doorbell_host
        self.write_options(self.base_options(doorbell_host="   ", mqtt_auto_discover=False, mqtt_host="127.0.0.1"))
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("doorbell_host", res.stderr)

        # Missing recovery code
        self.write_options(self.base_options(unifi_recovery_code="", mqtt_auto_discover=False, mqtt_host="127.0.0.1"))
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("unifi_recovery_code", res.stderr)

        # Manual MQTT mode without mqtt_host
        self.write_options(self.base_options(mqtt_auto_discover=False))
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("mqtt_host is empty", res.stderr)

        # MQTT host > 39 chars (v0.3.0 C buffer limit)
        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="a" * 40,
            )
        )
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("39-character limit", res.stderr)

        # Invalid apply_method
        self.write_options(self.base_options(mqtt_auto_discover=False, mqtt_host="127.0.0.1", apply_method="unknown"))
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("apply_method", res.stderr)

        # Path traversal in relative default_assets.directory
        self.write_options(
            self.base_options(
                mqtt_auto_discover=False,
                mqtt_host="127.0.0.1",
                default_assets={"enabled": True, "directory": "../outside"},
            )
        )
        res = self.run_wrapper()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("cannot contain '..'", res.stderr)

    def test_real_binary_startup_and_sigterm_graceful_shutdown(self) -> None:
        if not DEFAULT_APP_BIN.is_file():
            self.skipTest(f"Compiled binary not found at {DEFAULT_APP_BIN}")

        state = MockSupervisorState()
        # Use unreachable local port so MQTT connect fails fast without touching any live broker
        state.payload["data"]["host"] = "127.0.0.1"
        state.payload["data"]["port"] = 1
        state.payload["data"]["password"] = "real-bin-mqtt-secret"

        self.write_options(
            self.base_options(
                doorbell_host="192.0.2.10",
                unifi_recovery_code="real-bin-recovery-secret",
                device_instance="ha_smoke",
                log_level="debug",
                presets=[{"name": "Christmas", "directory": "christmas"}],
                sfx_presets=[{"name": "Hello", "file": "hello.ogg", "volume": 75}],
            )
        )

        with MockSupervisorServer(state) as srv:
            env = os.environ.copy()
            env.update(
                {
                    "HA_OPTIONS_PATH": str(self.data_dir / "options.json"),
                    "HA_DATA_DIR": str(self.data_dir),
                    "HA_CONFIG_DIR": str(self.config_dir),
                    "HA_MEDIA_DIR": str(self.media_dir),
                    "HA_TMP_DIR": str(self.runtime_tmp),
                    "HA_DEFAULTS_DIR": str(self.defaults_dir),
                    "HA_SYSTEM_CA_FILE": str(self.fake_ca),
                    "HA_SUPERVISOR_URL": srv.url,
                    "SUPERVISOR_TOKEN": state.expected_token,
                    "HA_APP_BIN": str(DEFAULT_APP_BIN),
                }
            )
            proc = subprocess.Popen(
                [str(HA_RUN_SH)],
                env=env,
                cwd=str(REPO_ROOT),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            try:
                # Wait for wrapper initialization (config.json installed) before allowing binary startup
                deadline = time.monotonic() + 5.0
                cfg_path = self.data_dir / "config.json"
                while time.monotonic() < deadline and not cfg_path.is_file():
                    if proc.poll() is not None:
                        break
                    time.sleep(0.05)
                self.assertTrue(cfg_path.is_file(), "Wrapper did not finish generating config.json in time")
                time.sleep(0.3)
                self.assertIsNone(proc.poll(), "Service exited prematurely during startup")
                proc.send_signal(signal.SIGTERM)
                stdout, stderr = proc.communicate(timeout=10)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait(timeout=5)

        self.assertEqual(proc.returncode, 0, msg=f"stderr:\n{stderr}")
        self.assertIn("Configuration loaded successfully", stderr)
        self.assertIn("Profile repository initialized", stderr)
        self.assertIn("Service stopped cleanly.", stderr)
        # Verify secrets never leaked into wrapper OR C binary DEBUG logs
        combined = stdout + stderr
        self.assertNotIn("real-bin-recovery-secret", combined)
        self.assertNotIn("real-bin-mqtt-secret", combined)
        self.assertNotIn(state.expected_token, combined)


if __name__ == "__main__":
    unittest.main(verbosity=2)
