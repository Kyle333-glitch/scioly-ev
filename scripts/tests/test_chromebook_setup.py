import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]


def write_executable(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")
    path.chmod(0o755)


class ShellTestBase(unittest.TestCase):
    def setUp(self):
        self.bash = shutil.which("bash")
        if not self.bash:
            self.skipTest("bash is required for Chromebook setup/wrapper tests")
        self.temp = Path(tempfile.mkdtemp(prefix="ev-chromebook-test-"))
        self.repo = self.temp / "EV checkout"
        (self.repo / "scripts").mkdir(parents=True)
        for name in (
            "setup-chromebook.sh",
            "pio-wrapper.sh",
            "ev_local_config.py",
            "ev_shell_config.py",
        ):
            source = REPO_ROOT / "scripts" / name
            destination = self.repo / "scripts" / name
            shutil.copy(source, destination)
            destination.chmod(0o755)
        shutil.copy(REPO_ROOT / "platformio.ini", self.repo / "platformio.ini")

        self.home = self.temp / "home"
        self.home.mkdir()
        self.fakebin = self.temp / "fakebin"
        self.fakebin.mkdir()

        write_executable(
            self.fakebin / "uname",
            "#!/usr/bin/env bash\n"
            "case \"${1:-}\" in\n"
            "  -s) echo Linux ;;\n"
            "  -m) echo aarch64 ;;\n"
            "  *) echo Linux ;;\n"
            "esac\n",
        )
        write_executable(
            self.fakebin / "gcc",
            "#!/usr/bin/env bash\necho 'gcc (Debian 14.2.0-1) 14.2.0'\n",
        )
        write_executable(
            self.fakebin / "g++",
            "#!/usr/bin/env bash\necho 'g++ (Debian 14.2.0-1) 14.2.0'\n",
        )

        # Python available without venv activation through the existing venv.
        self.python = sys.executable
        python_wrapper = (
            "#!/bin/sh\n"
            "exec \"%s\" \"$@\"\n" % Path(self.python).as_posix()
        )
        write_executable(self.home / "ev-venv" / "bin" / "python", python_wrapper)
        self.real_pio_log = self.temp / "real-pio.log"
        self.real_pio = self.home / "ev-venv" / "bin" / "pio"
        real_pio_script = (
            "#!/usr/bin/env bash\n"
            "if [ \"${1:-}\" = \"--version\" ]; then\n"
            "  echo 'PlatformIO Core, version 6.2.0'\n"
            "  exit 0\n"
            "fi\n"
            "stdin_data=\"$(cat)\"\n"
            "printf '%s\\n' \"$*\" >> @LOG@\n"
            "printf 'real-pio-argc=%s\\n' \"$#\"\n"
            "for arg in \"$@\"; do printf 'real-pio-arg=<%s>\\n' \"$arg\"; done\n"
            "printf 'real-pio-env=<%s>\\n' \"${TEST_ENV_VALUE:-}\"\n"
            "printf 'real-pio-stdin=<%s>\\n' \"$stdin_data\"\n"
            "printf 'real-pio-stderr\\n' >&2\n"
            "exit \"${FAKE_PIO_EXIT:-0}\"\n"
        ).replace("@LOG@", '"' + self.real_pio_log.as_posix() + '"')
        write_executable(self.real_pio, real_pio_script)

        # Arduino ARM64-hosted compiler fixture at the expected path.
        self.compiler = (
            self.home
            / ".arduino15"
            / "packages"
            / "arduino"
            / "tools"
            / "arm-none-eabi-gcc"
            / "7-2017q4"
        )
        libgcc = self.compiler / "lib" / "gcc" / "arm-none-eabi" / "7.2.1" / "libgcc.a"
        libgcc.parent.mkdir(parents=True)
        libgcc.write_text("", encoding="utf-8")
        write_executable(
            self.compiler / "bin" / "arm-none-eabi-gcc",
            "#!/usr/bin/env bash\n"
            "case \"${1:-}\" in\n"
            "  --version) echo 'arm-none-eabi-gcc (GNU Tools for Arm Embedded Processors 7-2017-q4-major) 7.2.1 20170930' ;;\n"
            "  -dumpmachine) echo arm-none-eabi ;;\n"
            "  -print-libgcc-file-name) echo '%s' ;;\n"
            "  *) exit 1 ;;\n"
            "esac\n" % libgcc.as_posix(),
        )
        write_executable(
            self.compiler / "bin" / "arm-none-eabi-g++",
            "#!/usr/bin/env bash\necho 'arm-none-eabi-g++ (GNU Tools for Arm Embedded Processors) 7.2.1'\n",
        )
        (self.compiler / "arm-none-eabi").mkdir()
        write_executable(self.compiler / "arm-none-eabi" / "marker", "#!/bin/sh\n")

        self.env = dict(os.environ)
        self.env["HOME"] = str(self.home)
        self.env["PATH"] = str(self.fakebin) + os.pathsep + os.environ.get("PATH", "")
        self.env.pop("EV_ARDUINO_TOOLCHAIN", None)
        self.env.pop("EV_PIO_TOOLCHAIN_DIR", None)
        self.env.pop("EV_PIO_REAL", None)
        self.env.pop("EV_LOCAL_CONFIG_HOST", None)
        self.env.pop("EV_PYTHON", None)

    def tearDown(self):
        shutil.rmtree(self.temp, ignore_errors=True)

    def run_bash(self, args, cwd=None, env=None, stdin=None):
        return subprocess.run(
            [self.bash] + args,
            cwd=str(cwd or self.repo),
            env=env or self.env,
            input=stdin,
            capture_output=True,
            text=True,
            timeout=120,
        )

    def run_setup(self, *args):
        return self.run_bash(
            [str(self.repo / "scripts" / "setup-chromebook.sh")] + list(args)
        )

    def snapshot(self):
        result = {}
        for path in sorted(self.home.rglob("*")):
            if path.is_file() and not path.is_symlink():
                result[str(path.relative_to(self.home))] = hashlib.sha256(
                    path.read_bytes()
                ).hexdigest()
            elif path.is_symlink():
                result[str(path.relative_to(self.home))] = "link:" + os.readlink(path)
        return result


class SetupTests(ShellTestBase):
    def test_setup_syntax(self):
        result = self.run_bash(["-n", str(self.repo / "scripts" / "setup-chromebook.sh")])
        self.assertEqual(result.returncode, 0, result.stderr)
        result = self.run_bash(["-n", str(self.repo / "scripts" / "pio-wrapper.sh")])
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_setup_is_idempotent_and_reports_non_arm_host(self):
        result = self.run_setup()
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("Chromebook compatibility layer is configured", result.stdout)
        self.assertTrue((self.home / ".local" / "bin" / "pio").is_file())
        self.assertTrue((self.home / ".local" / "bin" / "platformio").is_file())
        self.assertIn("ev-pio-wrapper-shim", (self.home / ".local" / "bin" / "pio").read_text(encoding="utf-8"))
        self.assertTrue((self.home / "ev-pio-toolchain" / "package.json").is_file())
        metadata = json.loads((self.home / "ev-pio-toolchain" / "package.json").read_text(encoding="utf-8"))
        self.assertEqual(metadata, {"name": "toolchain-gccarmnoneeabi", "version": "1.70201.0"})
        self.assertTrue((self.repo / "platformio.local.ini").is_file())

        bashrc = (self.home / ".bashrc").read_text(encoding="utf-8")
        profile = (self.home / ".profile").read_text(encoding="utf-8")
        self.assertEqual(bashrc.count("# >>> scioly-ev Chromebook compatibility >>>"), 1)
        self.assertEqual(profile.count("# >>> scioly-ev Chromebook compatibility >>>"), 1)

        first = self.snapshot()
        result2 = self.run_setup()
        self.assertEqual(result2.returncode, 0, result2.stderr + result2.stdout)
        self.assertIn("already up to date", result2.stdout)
        self.assertEqual(self.snapshot(), first)
        self.assertFalse(list((self.home / ".ev-chromebook-backup").glob("*")) if (self.home / ".ev-chromebook-backup").exists() else [])

    def test_setup_rejects_non_linux_or_non_arm64(self):
        env = dict(self.env)
        env["PATH"] = str(self.temp / "wrong-arch") + os.pathsep + env["PATH"]
        write_executable(
            self.temp / "wrong-arch" / "uname",
            "#!/usr/bin/env bash\ncase \"${1:-}\" in -s) echo Linux;; -m) echo x86_64;; esac\n",
        )
        result = self.run_bash(
            [str(self.repo / "scripts" / "setup-chromebook.sh")], env=env
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Linux ARM64", result.stderr)

        env = dict(self.env)
        env["PATH"] = str(self.temp / "wrong-os") + os.pathsep + env["PATH"]
        write_executable(
            self.temp / "wrong-os" / "uname",
            "#!/usr/bin/env bash\ncase \"${1:-}\" in -s) echo MINGW64_NT;; -m) echo x86_64;; esac\n",
        )
        result = self.run_bash(
            [str(self.repo / "scripts" / "setup-chromebook.sh")], env=env
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Linux ARM64", result.stderr)

    def test_setup_reports_missing_prerequisites(self):
        env = dict(self.env)
        env["EV_ARDUINO_TOOLCHAIN"] = str(self.temp / "does-not-exist")
        result = self.run_bash(
            [str(self.repo / "scripts" / "setup-chromebook.sh")], env=env
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Arduino", result.stderr)

        env = dict(self.env)
        # Keep basic shell utilities, hide the venv python by pointing HOME
        # elsewhere, and shadow python/python3 with non-working stubs.
        empty_home = self.temp / "empty-home"
        empty_home.mkdir()
        env["HOME"] = str(empty_home)
        write_executable(self.fakebin / "python3", "#!/bin/sh\nexit 127\n")
        write_executable(self.fakebin / "python", "#!/bin/sh\nexit 127\n")
        result = self.run_bash(
            [str(self.repo / "scripts" / "setup-chromebook.sh")], env=env
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Python", result.stderr)

    def test_migration_archives_legacy_workaround_and_preserves_unrelated_lines(self):
        bashrc = self.home / ".bashrc"
        profile = self.home / ".profile"
        bashrc.write_text(
            "# keep this prompt line\n"
            "export MY_SETTING=yes\n"
            "pio() {\n"
            "    if [[ \"$PWD\" == \"$HOME/EV\"* ]]; then\n"
            "        command pio -c \"$HOME/ev-chromebook.ini\" \"$@\"\n"
            "    else\n"
            "        command pio \"$@\"\n"
            "    fi\n"
            "}\n"
            "alias ll='ls -la'\n",
            encoding="utf-8",
        )
        profile.write_text("# profile keep\nexport PATH=\"$HOME/bin:$PATH\"\n", encoding="utf-8")
        legacy = self.home / "ev-chromebook.ini"
        legacy.write_text("[env:nano_r4]\nplatform_packages = old\n", encoding="utf-8")
        bash_aliases = self.home / ".bash_aliases"
        bash_aliases.write_text(
            "alias pio='command pio -c ~/ev-chromebook.ini'\nalias gs='git status'\n",
            encoding="utf-8",
        )

        result = self.run_setup()
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("Archived legacy ~/ev-chromebook.ini", result.stdout)
        self.assertFalse(legacy.exists())
        backups = list((self.home / ".ev-chromebook-backup").iterdir())
        self.assertEqual(len(backups), 1)
        backup_dir = backups[0]
        self.assertTrue((backup_dir / "ev-chromebook.ini").is_file())
        self.assertTrue((backup_dir / ".bashrc").is_file())

        new_bashrc = bashrc.read_text(encoding="utf-8")
        self.assertIn("# keep this prompt line", new_bashrc)
        self.assertIn("export MY_SETTING=yes", new_bashrc)
        self.assertIn("alias ll='ls -la'", new_bashrc)
        self.assertNotIn("ev-chromebook.ini", new_bashrc)
        self.assertEqual(new_bashrc.count("# >>> scioly-ev Chromebook compatibility >>>"), 1)
        new_profile = profile.read_text(encoding="utf-8")
        self.assertIn("# profile keep", new_profile)
        self.assertIn('export PATH="$HOME/bin:$PATH"', new_profile)
        self.assertEqual(new_profile.count("# >>> scioly-ev Chromebook compatibility >>>"), 1)
        new_aliases = bash_aliases.read_text(encoding="utf-8")
        self.assertNotIn("ev-chromebook.ini", new_aliases)
        self.assertIn("alias gs='git status'", new_aliases)

        first = self.snapshot()
        result2 = self.run_setup()
        self.assertEqual(result2.returncode, 0, result2.stderr + result2.stdout)
        self.assertEqual(self.snapshot(), first)
        self.assertEqual(new_bashrc.count("# >>> scioly-ev Chromebook compatibility >>>"), 1)

    def test_old_full_copy_compiler_directory_is_reused_without_duplication(self):
        old_pkg = self.home / "ev-pio-toolchain"
        (old_pkg / "bin").mkdir(parents=True)
        shutil.copy(self.compiler / "bin" / "arm-none-eabi-gcc", old_pkg / "bin" / "arm-none-eabi-gcc")
        shutil.copy(self.compiler / "bin" / "arm-none-eabi-g++", old_pkg / "bin" / "arm-none-eabi-g++")
        (old_pkg / "lib").mkdir()
        (old_pkg / "lib" / "libgcc.a").write_text("", encoding="utf-8")
        # The fixture compiler script points at libgcc under its own lib path;
        # copy that library into the old package path too.
        libgcc = old_pkg / "lib" / "gcc" / "arm-none-eabi" / "7.2.1" / "libgcc.a"
        libgcc.parent.mkdir(parents=True)
        libgcc.write_text("", encoding="utf-8")
        (old_pkg / "send_original_marker").write_text("keep", encoding="utf-8")

        result = self.run_setup()
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("Reusing existing compiler package directory", result.stdout)
        self.assertTrue((old_pkg / "send_original_marker").is_file())
        self.assertFalse((old_pkg / ".ev-chromebook-package").exists())
        self.assertEqual(
            json.loads((old_pkg / "package.json").read_text(encoding="utf-8")),
            {"name": "toolchain-gccarmnoneeabi", "version": "1.70201.0"},
        )

    def test_uninstall_removes_layer_and_is_idempotent(self):
        bashrc = self.home / ".bashrc"
        bashrc.write_text("export KEEP=1\n", encoding="utf-8")
        self.assertEqual(self.run_setup().returncode, 0)
        self.assertTrue((self.home / ".local" / "bin" / "pio").exists())
        self.assertTrue((self.repo / "platformio.local.ini").exists())

        result = self.run_setup("--uninstall")
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("Removed the Chromebook compatibility layer", result.stdout)
        self.assertFalse((self.home / ".local" / "bin" / "pio").exists())
        self.assertFalse((self.home / ".local" / "bin" / "platformio").exists())
        self.assertFalse((self.repo / "platformio.local.ini").exists())
        self.assertEqual(bashrc.read_text(encoding="utf-8"), "export KEEP=1\n")
        self.assertFalse((self.home / ".profile").read_text(encoding="utf-8").find("scioly-ev") >= 0)
        self.assertTrue((self.home / "ev-pio-toolchain").exists())

        result2 = self.run_setup("--uninstall")
        self.assertEqual(result2.returncode, 0, result2.stderr + result2.stdout)
        self.assertIn("already uninstalled", result2.stdout)


class WrapperTests(ShellTestBase):
    def setUp(self):
        super().setUp()
        # Keep wrapper tests independent of the setup flow: install the shims
        # directly using the setup script, which also exercises that integration.
        result = self.run_setup()
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.wrapper_env = dict(self.env)
        self.wrapper_env["PATH"] = str(self.home / ".local" / "bin") + os.pathsep + self.env["PATH"]

    def test_wrapper_preserves_arguments_environment_stdin_stdout_stderr_and_exit_code(self):
        env = dict(self.wrapper_env)
        env["TEST_ENV_VALUE"] = "keep me"
        env["FAKE_PIO_EXIT"] = "37"
        result = self.run_bash(
            ["-c", "printf 'input-line\\n' | pio alpha 'two words' --flag=3; printf 'shell-status=%s\\n' \"$?\""],
            env=env,
        )
        self.assertIn("shell-status=37", result.stdout)
        self.assertIn("real-pio-argc=3", result.stdout)
        self.assertIn("real-pio-arg=<alpha>", result.stdout)
        self.assertIn("real-pio-arg=<two words>", result.stdout)
        self.assertIn("real-pio-arg=<--flag=3>", result.stdout)
        self.assertIn("real-pio-env=<keep me>", result.stdout)
        self.assertIn("real-pio-stdin=<input-line>", result.stdout)
        self.assertIn("real-pio-stderr", result.stderr)
        logged = self.real_pio_log.read_text(encoding="utf-8").strip().splitlines()
        self.assertIn("alpha two words --flag=3", logged)

    def test_noninteractive_and_login_shells_resolve_wrapper_without_venv_activation(self):
        # Noninteractive shell inherits PATH containing ~/.local/bin.
        env = dict(self.wrapper_env)
        env.pop("VIRTUAL_ENV", None)
        result = self.run_bash(
            ["-c", "command -v pio; pio --version"],
            env=env,
        )
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn(".local/bin/pio", result.stdout.replace("\\", "/"))
        self.assertIn("PlatformIO Core, version 6.2.0", result.stdout)

        # Login shell builds PATH from ~/.profile managed block.
        login_env = dict(self.env)
        login_env["PATH"] = str(self.fakebin) + os.pathsep + "/usr/bin:/bin"
        result = self.run_bash(
            ["-lc", "command -v pio; pio --version"],
            env=login_env,
        )
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn(".local/bin/pio", result.stdout.replace("\\", "/"))
        self.assertIn("PlatformIO Core, version 6.2.0", result.stdout)

        # Interactive shell builds PATH from ~/.bashrc managed block.
        interactive_env = dict(self.env)
        interactive_env["PATH"] = str(self.fakebin) + os.pathsep + "/usr/bin:/bin"
        result = self.run_bash(
            ["-ic", "command -v pio"],
            env=interactive_env,
        )
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn(".local/bin/pio", result.stdout.replace("\\", "/"))

    def test_wrapper_refreshes_config_and_fails_closed_on_bad_canonical_change(self):
        overlay = self.repo / "platformio.local.ini"
        self.assertTrue(overlay.exists())
        overlay.unlink()
        env = dict(self.wrapper_env)
        env["EV_LOCAL_CONFIG_HOST"] = "linux-aarch64"
        result = self.run_bash(["-c", "pio --version"], env=env)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertTrue(overlay.exists())

        # Simulate a future canonical change that invalidates the override.
        canonical = self.repo / "platformio.ini"
        canonical.write_text(
            canonical.read_text(encoding="utf-8").replace(
                "renesas-ra@1.9.0", "renesas-ra@9.9.9"
            ),
            encoding="utf-8",
        )
        self.real_pio_log.write_text("", encoding="utf-8")
        result = self.run_bash(["-c", "pio --version"], env=env)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("refresh failed", result.stderr)
        self.assertEqual(self.real_pio_log.read_text(encoding="utf-8").strip(), "")

    def test_wrapper_avoids_recursion_and_reports_missing_real_pio(self):
        env = dict(self.env)
        bash_dir = os.path.dirname(self.bash)
        env["PATH"] = str(self.home / ".local" / "bin") + os.pathsep + bash_dir
        env["HOME"] = str(self.temp / "no-pio-home")
        env["EV_PIO_SKIP_CONFIG_REFRESH"] = "1"
        (self.temp / "no-pio-home").mkdir()
        result = self.run_bash(["-c", "pio --version"], env=env, cwd=self.repo)
        self.assertEqual(result.returncode, 127)
        self.assertIn("real PlatformIO executable not found", result.stderr)

        # With a real pio later in PATH (the HOME candidate here), the wrapper
        # skips its own shim and runs the real executable (no recursion).
        env = dict(self.wrapper_env)
        env["PATH"] = (
            str(self.home / ".local" / "bin")
            + os.pathsep
            + os.path.dirname(self.bash)
            + os.pathsep
            + str(self.fakebin)
        )
        result = self.run_bash(["-c", "pio --version"], env=env)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)


if __name__ == "__main__":
    unittest.main()
