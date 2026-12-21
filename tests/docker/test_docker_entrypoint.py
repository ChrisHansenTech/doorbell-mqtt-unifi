#!/usr/bin/env python3
"""Offline automated tests for standalone Docker first-run seeding in docker-entrypoint.sh."""

from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import unittest

REPO_ROOT = Path(__file__).resolve().parents[2]
ENTRYPOINT = REPO_ROOT / "docker-entrypoint.sh"


class TestDockerEntrypointSeeding(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = Path(tempfile.mkdtemp(prefix="dmu-docker-entry-test-"))
        self.defaults_dir = self.tmp / "defaults"
        self.config_dir = self.tmp / "config"
        self.profiles_dir = self.tmp / "profiles"

        self.defaults_dir.mkdir(parents=True)
        self.config_dir.mkdir(parents=True)
        self.profiles_dir.mkdir(parents=True)

        shutil.copy2(REPO_ROOT / "config.example.json", self.defaults_dir / "config.json")
        shutil.copytree(REPO_ROOT / "profiles" / "christmas", self.defaults_dir / "profiles" / "christmas")

    def tearDown(self) -> None:
        # Ensure any read-only directories created by failure tests are writable before cleanup
        for root, dirs, _ in os.walk(self.tmp):
            os.chmod(root, 0o755)
            for d in dirs:
                os.chmod(Path(root) / d, 0o755)
        shutil.rmtree(self.tmp, ignore_errors=True)

    def run_seed(self) -> subprocess.CompletedProcess[str]:
        env = os.environ.copy()
        env["DOORBELL_ENTRYPOINT_LIB_ONLY"] = "1"
        cmd = (
            f'. "{ENTRYPOINT}" && '
            f'seed_first_run_defaults "{self.defaults_dir}" '
            f'"{self.config_dir / "config.json"}" "{self.profiles_dir}"'
        )
        return subprocess.run(
            ["sh", "-eu", "-c", cmd],
            env=env,
            capture_output=True,
            text=True,
            check=False,
        )

    def test_fresh_install_seeds_config_and_christmas_profile(self) -> None:
        res = self.run_seed()
        self.assertEqual(res.returncode, 0, msg=res.stderr)

        cfg_path = self.config_dir / "config.json"
        self.assertTrue(cfg_path.is_file())
        cfg = json.loads(cfg_path.read_text(encoding="utf-8"))
        self.assertEqual(cfg["presets"], [{"name": "Christmas", "directory": "christmas"}])

        seeded = self.profiles_dir / "christmas"
        src = REPO_ROOT / "profiles" / "christmas"
        for filename in ("profile.json", "christmas.png", "christmas.ogg"):
            self.assertTrue((seeded / filename).is_file(), f"Missing seeded file {filename}")
            self.assertEqual((seeded / filename).read_bytes(), (src / filename).read_bytes())

    def test_fresh_install_preserves_preexisting_christmas_profile(self) -> None:
        existing = self.profiles_dir / "christmas"
        existing.mkdir(parents=True)
        custom_profile = existing / "profile.json"
        custom_profile.write_text('{"schemaVersion":1,"custom":true}\n', encoding="utf-8")

        res = self.run_seed()
        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertEqual(custom_profile.read_text(encoding="utf-8"), '{"schemaVersion":1,"custom":true}\n')
        self.assertFalse((existing / "christmas.png").exists())
        self.assertTrue((self.config_dir / "config.json").is_file())

    def test_restart_does_not_recreate_deleted_christmas_or_overwrite_config(self) -> None:
        res1 = self.run_seed()
        self.assertEqual(res1.returncode, 0, msg=res1.stderr)

        # User deletes christmas profile and edits config.json
        shutil.rmtree(self.profiles_dir / "christmas")
        cfg_path = self.config_dir / "config.json"
        cfg_path.write_text('{"presets":[],"custom":1}\n', encoding="utf-8")

        res2 = self.run_seed()
        self.assertEqual(res2.returncode, 0, msg=res2.stderr)
        self.assertFalse((self.profiles_dir / "christmas").exists())
        self.assertEqual(cfg_path.read_text(encoding="utf-8"), '{"presets":[],"custom":1}\n')

    def test_interrupted_first_run_recovers_from_stale_temp_files(self) -> None:
        stale_profile = self.profiles_dir / ".christmas.tmp.12345"
        stale_profile.mkdir(parents=True)
        (stale_profile / "half.png").write_bytes(b"half")
        stale_cfg = self.config_dir / ".config.json.tmp.12345"
        stale_cfg.write_text("{half", encoding="utf-8")

        res = self.run_seed()
        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertFalse(stale_profile.exists())
        self.assertFalse(stale_cfg.exists())
        self.assertTrue((self.profiles_dir / "christmas" / "profile.json").is_file())
        self.assertTrue((self.config_dir / "config.json").is_file())

    def test_interrupted_after_christmas_seeded_preserves_assets_and_installs_config(self) -> None:
        # First run completes
        self.assertEqual(self.run_seed().returncode, 0)
        # Simulate crash before config.json was finalized and customize profile marker
        (self.config_dir / "config.json").unlink()
        marker = self.profiles_dir / "christmas" / "profile.json"
        marker.write_text('{"schemaVersion":1,"alreadySeeded":true}\n', encoding="utf-8")

        res = self.run_seed()
        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertEqual(marker.read_text(encoding="utf-8"), '{"schemaVersion":1,"alreadySeeded":true}\n')
        self.assertTrue((self.config_dir / "config.json").is_file())

    def test_failed_christmas_copy_aborts_before_creating_config_json(self) -> None:
        if os.geteuid() == 0:
            self.skipTest("chmod read-only test requires non-root user")

        os.chmod(self.profiles_dir, stat.S_IRUSR | stat.S_IXUSR)
        res_fail = self.run_seed()
        self.assertNotEqual(res_fail.returncode, 0)
        self.assertFalse((self.config_dir / "config.json").exists())

        # Restore write permission and confirm retry completes initialization cleanly
        os.chmod(self.profiles_dir, 0o755)
        res_ok = self.run_seed()
        self.assertEqual(res_ok.returncode, 0, msg=res_ok.stderr)
        self.assertTrue((self.profiles_dir / "christmas" / "profile.json").is_file())
        self.assertTrue((self.config_dir / "config.json").is_file())


if __name__ == "__main__":
    unittest.main(verbosity=2)
