import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import ev_local_config as cfg  # noqa: E402


def make_package(root, manifest=None, with_compiler=True):
    package = Path(root) / "ev-pio-toolchain"
    package.mkdir(parents=True, exist_ok=True)
    if manifest is None:
        manifest = {
            "name": "toolchain-gccarmnoneeabi",
            "version": "1.70201.0",
        }
    (package / "package.json").write_text(json.dumps(manifest), encoding="utf-8")
    if with_compiler:
        binary = package / "bin"
        binary.mkdir(exist_ok=True)
        (binary / "arm-none-eabi-gcc").write_text("", encoding="utf-8")
        (binary / "arm-none-eabi-g++").write_text("", encoding="utf-8")
    return package


def find_real_pio():
    candidates = [
        Path.home() / ".platformio" / "penv" / "Scripts" / "pio.exe",
        Path.home() / ".platformio" / "penv" / "bin" / "pio",
        Path.home() / "ev-venv" / "bin" / "pio",
        shutil.which("pio"),
    ]
    for candidate in candidates:
        if candidate and Path(candidate).is_file():
            return str(candidate)
    return None


def parse_project_config(text):
    sections = {}
    current = None
    last_key = None
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped:
            continue
        if line and not line[0].isspace() and stripped.endswith(":") is False:
            if set(stripped) == {"-"}:
                continue
            if stripped.startswith("env:") or stripped in ("platformio", "common"):
                current = stripped
                sections.setdefault(current, {})
                last_key = None
                continue
        if current is None:
            continue
        if "=" in line and not line.lstrip().startswith("="):
            key, value = line.split("=", 1)
            key = key.strip()
            if key:
                sections[current][key] = value.strip()
                last_key = key
                continue
        if last_key and line[:1].isspace():
            existing = sections[current].get(last_key, "")
            sections[current][last_key] = (existing + " " + stripped).strip()
    return sections


class LocalConfigTests(unittest.TestCase):
    def setUp(self):
        self.temp = Path(tempfile.mkdtemp(prefix="ev-local-config-"))
        self.root = self.temp / "repo"
        self.root.mkdir()
        shutil.copy(REPO_ROOT / "platformio.ini", self.root / "platformio.ini")
        self.package = make_package(self.temp)
        self.pio = find_real_pio()

    def tearDown(self):
        shutil.rmtree(self.temp, ignore_errors=True)

    def canonical_text(self):
        return (self.root / "platformio.ini").read_text(encoding="utf-8")

    def write_canonical(self, text):
        (self.root / "platformio.ini").write_text(text, encoding="utf-8")

    def run_project_config(self):
        if not self.pio:
            self.skipTest("PlatformIO is not available for config integration check")
        result = subprocess.run(
            [self.pio, "project", "config"],
            cwd=str(self.root),
            capture_output=True,
            text=True,
            timeout=60,
        )
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        return parse_project_config(result.stdout)

    def test_generates_minimal_overlay_with_inherited_canonical_settings(self):
        output, changed = cfg.generate_overlay(
            self.root, self.package, host="linux-aarch64"
        )
        self.assertTrue(changed)
        self.assertEqual(output, self.root / "platformio.local.ini")
        text = output.read_text(encoding="utf-8")
        self.assertIn("toolchain-gccarmnoneeabi @ symlink://", text)
        self.assertNotIn("build_src_filter", text)
        self.assertNotIn("build_flags", text)
        self.assertNotIn("toolchain-gccmingw32", text)
        self.assertNotIn("native_toolchain.py", text)

        # Idempotent: same inputs produce no rewrite and identical content.
        before_mtime = output.stat().st_mtime_ns
        output2, changed2 = cfg.generate_overlay(
            self.root, self.package, host="linux-aarch64"
        )
        self.assertFalse(changed2)
        self.assertEqual(output2, output)
        self.assertEqual(output.stat().st_mtime_ns, before_mtime)
        self.assertEqual(output.read_text(encoding="utf-8"), text)

        sections = self.run_project_config()
        self.assertEqual(sections["platformio"]["default_envs"], "nano_r4-competition")
        embedded = [
            "nano_r4",
            "nano_r4-competition",
            "bench",
            "bench-watchdog",
            "standalone-diag",
            "distance-test",
        ]
        for env in embedded:
            values = sections["env:" + env]
            self.assertIn("toolchain-gccarmnoneeabi @ symlink://", values["platform_packages"])
            self.assertIn("nano_upload_touch.py", values["extra_scripts"])
            self.assertIn("ev_build_identity.py", values["extra_scripts"])
            self.assertTrue(values.get("build_src_filter"), env)
            self.assertRegex(values["platform"], r"^renesas-ra@1\.9\.0$")
        native = sections["env:native"]
        self.assertEqual(native.get("platform_packages", ""), "")
        self.assertEqual(native.get("extra_scripts", ""), "")
        self.assertIn("-std=gnu++11", native["build_flags"])
        self.assertNotIn("toolchain-gccmingw32", str(sections))
        self.assertNotIn("native_toolchain.py", str(sections))

    def test_windows_style_canonical_without_overlay_keeps_windows_settings(self):
        # Without platformio.local.ini (the normal Windows state), PlatformIO
        # declares the managed MinGW toolchain and helper. Presence of the
        # optional extra_configs entry itself must not change anything.
        sections = self.run_project_config()
        self.assertIn("toolchain-gccmingw32", sections["env:native"]["platform_packages"])
        self.assertIn("native_toolchain.py", sections["env:native"]["extra_scripts"])
        self.assertNotIn("platform_packages", sections["env:nano_r4"])

    def test_non_arm_host_is_noop(self):
        if cfg.is_linux_arm64():
            self.skipTest("this test checks the non-ARM no-op path")
        output, changed = cfg.generate_overlay(self.root, self.package, host="auto")
        self.assertIsNone(output)
        self.assertFalse(changed)
        self.assertFalse((self.root / "platformio.local.ini").exists())

    def test_arbitrary_checkout_path_with_spaces(self):
        spaced = self.temp / "checkout with spaces" / "EV repo"
        spaced.mkdir(parents=True)
        shutil.copy(self.root / "platformio.ini", spaced / "platformio.ini")
        output, changed = cfg.generate_overlay(
            spaced, self.package, host="linux-aarch64"
        )
        self.assertTrue(changed)
        self.assertEqual(output, spaced / "platformio.local.ini")
        text = output.read_text(encoding="utf-8")
        self.assertIn(str(self.package.resolve()).replace("\\", "/"), text)
        self.assertNotIn("~/EV", text)
        # PlatformIO itself computes the configuration from the spaced path.
        if self.pio:
            result = subprocess.run(
                [self.pio, "project", "config"],
                cwd=str(spaced),
                capture_output=True,
                text=True,
                timeout=60,
            )
            self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
            self.assertIn("platformio.local.ini", result.stdout)

    def test_future_canonical_changes_are_inherited(self):
        text = self.canonical_text()
        text = text.replace(
            "build_flags = -DEV_FIRMWARE_VARIANT=0\r\n",
            "build_flags = -DEV_FIRMWARE_VARIANT=0 -DEV_FUTURE_CHANGE=1\r\n",
            1,
        )
        if "-DEV_FUTURE_CHANGE=1" not in text:
            text = text.replace(
                "build_flags = -DEV_FIRMWARE_VARIANT=0\n",
                "build_flags = -DEV_FIRMWARE_VARIANT=0 -DEV_FUTURE_CHANGE=1\n",
                1,
            )
        text += (
            "\n[env:future-env]\n"
            "extends = env:nano_r4\n"
            "build_flags = -DEV_FUTURE_ENV=1\n"
        )
        self.write_canonical(text)
        cfg.generate_overlay(self.root, self.package, host="linux-aarch64")
        sections = self.run_project_config()
        self.assertIn("-DEV_FUTURE_CHANGE=1", sections["env:nano_r4"]["build_flags"])
        self.assertIn("toolchain-gccarmnoneeabi @ symlink://", sections["env:future-env"]["platform_packages"])
        self.assertIn("-DEV_FUTURE_ENV=1", sections["env:future-env"]["build_flags"])

    def test_future_platform_packages_are_preserved_and_not_duplicated(self):
        text = self.canonical_text()
        text += (
            "\n[env:future-with-packages]\n"
            "extends = env:nano_r4\n"
            "platform_packages =\n"
            "  extra-package @ 1.0.0\n"
            "  platformio/toolchain-gccarmnoneeabi @ 1.70201.0\n"
        )
        text += (
            "\n[env:future-child]\n"
            "extends = env:future-with-packages\n"
            "build_flags = -DFUTURE_CHILD=1\n"
        )
        self.write_canonical(text)
        output, _ = cfg.generate_overlay(self.root, self.package, host="linux-aarch64")
        overlay = output.read_text(encoding="utf-8")
        self.assertIn("extra-package @ 1.0.0", overlay)
        self.assertEqual(overlay.count("toolchain-gccarmnoneeabi @ symlink://"), 2)

        sections = self.run_project_config()
        self.assertEqual(
            sections["env:nano_r4"]["platform_packages"].count("toolchain-gccarmnoneeabi"),
            1,
        )
        self.assertIn("toolchain-gccarmnoneeabi @ symlink://", sections["env:nano_r4"]["platform_packages"])
        self.assertIn("extra-package @ 1.0.0", sections["env:future-with-packages"]["platform_packages"])
        self.assertIn("toolchain-gccarmnoneeabi @ symlink://", sections["env:future-with-packages"]["platform_packages"])
        self.assertEqual(
            sections["env:future-with-packages"]["platform_packages"].count("toolchain-gccarmnoneeabi"),
            1,
        )
        self.assertIn("extra-package @ 1.0.0", sections["env:future-child"]["platform_packages"])
        self.assertIn("toolchain-gccarmnoneeabi @ symlink://", sections["env:future-child"]["platform_packages"])
        self.assertIn("-DFUTURE_CHILD=1", sections["env:future-child"]["build_flags"])

    def test_fails_explicitly_when_assumptions_change(self):
        original = self.canonical_text()

        self.write_canonical(original.replace("extra_configs = platformio.local.ini", "extra_configs = other.ini"))
        with self.assertRaisesRegex(cfg.ConfigError, "extra_configs"):
            cfg.generate_overlay(self.root, self.package, host="linux-aarch64")

        self.write_canonical(original.replace("renesas-ra@1.9.0", "renesas-ra@1.10.0"))
        with self.assertRaisesRegex(cfg.ConfigError, "platform changed"):
            cfg.generate_overlay(self.root, self.package, host="linux-aarch64")

        self.write_canonical(original.replace("platform = native", "platform = something-else"))
        with self.assertRaisesRegex(cfg.ConfigError, "native"):
            cfg.generate_overlay(self.root, self.package, host="linux-aarch64")

        self.write_canonical(original + "\n[env:loop]\nextends = env:loop\n")
        with self.assertRaisesRegex(cfg.ConfigError, "cycle"):
            cfg.generate_overlay(self.root, self.package, host="linux-aarch64")

        self.write_canonical(original)
        bad_manifest = make_package(self.temp / "bad", manifest={"name": "wrong", "version": "0"})
        with self.assertRaisesRegex(cfg.ConfigError, "metadata"):
            cfg.generate_overlay(self.root, bad_manifest, host="linux-aarch64")

        missing_binary = make_package(self.temp / "empty", with_compiler=False)
        with self.assertRaisesRegex(cfg.ConfigError, "arm-none-eabi-gcc"):
            cfg.generate_overlay(self.root, missing_binary, host="linux-aarch64")

        with self.assertRaisesRegex(cfg.ConfigError, "does not exist"):
            cfg.generate_overlay(self.root, self.temp / "missing", host="linux-aarch64")


if __name__ == "__main__":
    unittest.main()
