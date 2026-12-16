import sys
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import ev_shell_config as shell_config  # noqa: E402


class ShellConfigTests(unittest.TestCase):
    def test_install_preserves_unrelated_lines_and_is_idempotent(self):
        original = (
            "# my prompt\n"
            "export FOO=1\n"
            "alias ll='ls -la'\n"
        )
        first = shell_config.install_block(original)
        self.assertIn("export FOO=1", first)
        self.assertIn("alias ll='ls -la'", first)
        self.assertEqual(first.count(shell_config.START_MARKER), 1)
        self.assertIn("$HOME/.local/bin", first)
        second = shell_config.install_block(first)
        self.assertEqual(second, first)
        third = shell_config.install_block(second)
        self.assertEqual(third, first)

    def test_uninstall_removes_only_managed_block(self):
        original = "export FOO=1\nalias ll=ls\n"
        installed = shell_config.install_block(original)
        uninstalled = shell_config.uninstall_block(installed)
        self.assertEqual(uninstalled, original)
        self.assertEqual(shell_config.uninstall_block(uninstalled), uninstalled)

    def test_legacy_multiline_function_and_alias_are_removed(self):
        original = (
            "export KEEP=1\n"
            "pio() {\n"
            "    if [[ \"$PWD\" == \"$HOME/EV\"* ]]; then\n"
            "        command pio -c \"$HOME/ev-chromebook.ini\" \"$@\"\n"
            "    else\n"
            "        command pio \"$@\"\n"
            "    fi\n"
            "}\n"
            "alias pio='command pio -c ~/ev-chromebook.ini'\n"
            "export ALSO_KEEP=2\n"
        )
        installed = shell_config.install_block(original)
        self.assertNotIn("ev-chromebook.ini", installed)
        self.assertNotIn("command pio -c", installed)
        self.assertIn("export KEEP=1", installed)
        self.assertIn("export ALSO_KEEP=2", installed)
        self.assertEqual(installed.count(shell_config.START_MARKER), 1)
        self.assertEqual(shell_config.install_block(installed), installed)

    def test_unrelated_pio_function_is_preserved(self):
        original = (
            "pio() {\n"
            "    echo custom\n"
            "}\n"
        )
        installed = shell_config.install_block(original)
        self.assertIn("pio() {", installed)
        self.assertIn("echo custom", installed)
        self.assertEqual(shell_config.install_block(installed), installed)

    def test_single_line_legacy_function_is_removed(self):
        original = (
            "export KEEP=1\n"
            "pio() { command pio -c \"$HOME/ev-chromebook.ini\" \"$@\"; }\n"
            "export KEEP2=1\n"
        )
        migrated = shell_config.migrate(original)
        self.assertNotIn("ev-chromebook.ini", migrated)
        self.assertIn("export KEEP=1", migrated)
        self.assertIn("export KEEP2=1", migrated)


if __name__ == "__main__":
    unittest.main()
