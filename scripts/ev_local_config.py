#!/usr/bin/env python3
"""Generate the machine-local PlatformIO overlay for Linux ARM64 Chromebooks.

The canonical configuration is `platformio.ini`. PlatformIO's official
`extra_configs` option loads `platformio.local.ini` after the canonical file
when it exists, and silently ignores that pattern when the file is absent.
Windows therefore needs no local file and no setup.

On an ARM64 Linux host this script derives only the host-specific overrides:

* `env:nano_r4` and any embedded environment that declares its own
  `platform_packages` use the local Arduino ARM64-hosted compiler package
  through `symlink://`. Other canonical packages are preserved.
* `env:native` drops the Windows-only managed MinGW package and the
  Windows-only native toolchain helper script. The installed Linux GCC/G++
  compiler is used instead. Other canonical packages and scripts are preserved.

Every other canonical setting is inherited unchanged by PlatformIO, so future
edits to `platformio.ini` take effect without copying the full file. The script
fails with a clear error if the canonical structure no longer matches the
assumptions above or if the local compiler package is missing/incompatible.
"""

import argparse
import configparser
import json
import os
import platform as host_platform
import re
import sys
import tempfile
from pathlib import Path

LOCAL_CONFIG_NAME = "platformio.local.ini"
EXPECTED_PLATFORM = "renesas-ra@1.9.0"
EMBEDDED_BASE_ENV = "nano_r4"
NATIVE_ENV = "native"
TOOLCHAIN_PACKAGE = "toolchain-gccarmnoneeabi"
TOOLCHAIN_VERSION = "1.70201.0"
REMOVED_NATIVE_PACKAGES = ("toolchain-gccmingw32",)
WINDOWS_NATIVE_SCRIPT_RE = re.compile(
    r"^(?:pre|post):(?:\./)?scripts/native_toolchain\.py$"
)
INLINE_COMMENT_RE = re.compile(r"\s+;.*$")


class ConfigError(Exception):
    """A canonical-configuration or environment assumption is not satisfied."""


def is_linux_arm64():
    machine = host_platform.machine().lower()
    return sys.platform.startswith("linux") and machine in ("aarch64", "arm64")


def detect_host():
    if is_linux_arm64():
        return "linux-aarch64"
    return "unsupported"


def _read_ini(path):
    parser = configparser.ConfigParser(
        interpolation=None,
        strict=False,
        inline_comment_prefixes=("#", ";"),
    )
    try:
        with open(path, "r", encoding="utf-8-sig") as handle:
            parser.read_file(handle)
    except (OSError, configparser.Error) as exc:
        raise ConfigError("cannot read %s: %s" % (path, exc)) from exc
    return parser


def _parse_multi_values(value):
    """Match PlatformIO's comma/newline list parsing closely enough for our fields."""
    if not value:
        return []
    if not isinstance(value, str):
        value = str(value)
    items = value.split("\n") if "\n" in value else value.split(", ")
    result = []
    for raw in items:
        item = raw.strip()
        if not item or item.startswith((";", "#")):
            continue
        if ";" in item:
            item = INLINE_COMMENT_RE.sub("", item).strip()
        if item:
            result.append(item)
    return result


def _section_for_env(env):
    return "env:%s" % env


def _extends_for_section(parser, section):
    if not parser.has_section(section) or not parser.has_option(section, "extends"):
        return []
    return _parse_multi_values(parser.get(section, "extends", raw=True))


def _lineage_sections(parser, env, stack=None):
    """Return sections in PlatformIO's option search order for an env."""
    stack = [] if stack is None else stack
    root_section = _section_for_env(env)
    if root_section in stack:
        raise ConfigError("environment extends cycle includes %s" % root_section)
    stack = stack + [root_section]

    order = []

    def visit(section):
        if section in order:
            return
        order.append(section)
        for parent in reversed(_extends_for_section(parser, section)):
            if parent in stack:
                raise ConfigError("environment extends cycle includes %s" % parent)
            visit(parent)

    visit(root_section)
    if "env" not in order:
        order.append("env")
    return order


def _effective_option(parser, env, option):
    for section in _lineage_sections(parser, env):
        if parser.has_section(section) and parser.has_option(section, option):
            return parser.get(section, option, raw=True)
    return None


def _effective_platform(parser, env):
    value = _effective_option(parser, env, "platform")
    if value is None:
        return None
    value = value.strip()
    if "${" in value:
        raise ConfigError(
            "env:%s platform uses an interpolation that this compatibility "
            "layer cannot validate: %s" % (env, value)
        )
    return value


def _package_key(entry):
    """Return the package name from a PlatformIO package specification."""
    head = re.split(r"\s*[@=]\s*", entry.strip(), maxsplit=1)[0].strip()
    return head.rsplit("/", 1)[-1]


def _validate_list_entries(entries, where):
    for entry in entries:
        if "${" in entry:
            raise ConfigError(
                "%s contains an interpolation that this compatibility layer "
                "cannot preserve safely: %s" % (where, entry)
            )


def _validate_toolchain_package(toolchain_dir):
    package_dir = Path(toolchain_dir)
    manifest_path = package_dir / "package.json"
    if not package_dir.is_dir():
        raise ConfigError(
            "local compiler package directory does not exist: %s "
            "(run scripts/setup-chromebook.sh)" % package_dir
        )
    if not manifest_path.is_file():
        raise ConfigError(
            "local compiler package has no package.json: %s "
            "(run scripts/setup-chromebook.sh)" % manifest_path
        )
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise ConfigError(
            "local compiler package manifest is unreadable: %s (%s)"
            % (manifest_path, exc)
        ) from exc
    name = manifest.get("name")
    version = manifest.get("version")
    if name != TOOLCHAIN_PACKAGE or version != TOOLCHAIN_VERSION:
        raise ConfigError(
            "local compiler package metadata must be name=%s version=%s, "
            "found name=%r version=%r in %s"
            % (TOOLCHAIN_PACKAGE, TOOLCHAIN_VERSION, name, version, manifest_path)
        )
    for executable in ("arm-none-eabi-gcc", "arm-none-eabi-g++"):
        candidate = package_dir / "bin" / executable
        if not candidate.is_file():
            raise ConfigError(
                "local compiler package is missing bin/%s: %s "
                "(run scripts/setup-chromebook.sh)" % (executable, package_dir)
            )


def _toolchain_spec(toolchain_dir):
    absolute = os.path.abspath(os.path.expanduser(str(toolchain_dir)))
    uri = "symlink://" + absolute.replace("\\", "/")
    return "%s @ %s" % (TOOLCHAIN_PACKAGE, uri)


def _format_option(name, values):
    if not values:
        return "%s =\n" % name
    if len(values) == 1:
        return "%s = %s\n" % (name, values[0])
    return "%s =\n" % name + "".join("  %s\n" % value for value in values)


def build_overlay(parser, toolchain_dir):
    """Return the overlay INI text derived from the parsed canonical config."""
    _validate_toolchain_package(toolchain_dir)

    if not parser.has_section("platformio"):
        raise ConfigError("canonical platformio.ini has no [platformio] section")
    extra_configs = _parse_multi_values(
        parser.get("platformio", "extra_configs", raw=True, fallback="")
    )
    if LOCAL_CONFIG_NAME not in extra_configs:
        raise ConfigError(
            "[platformio] extra_configs in platformio.ini must include %s "
            "so PlatformIO loads the generated overlay" % LOCAL_CONFIG_NAME
        )

    envs = [
        section[len("env:") :]
        for section in parser.sections()
        if section.startswith("env:")
    ]
    if EMBEDDED_BASE_ENV not in envs:
        raise ConfigError(
            "canonical platformio.ini has no [env:%s] section" % EMBEDDED_BASE_ENV
        )
    if NATIVE_ENV not in envs:
        raise ConfigError(
            "canonical platformio.ini has no [env:%s] section" % NATIVE_ENV
        )

    base_platform = _effective_platform(parser, EMBEDDED_BASE_ENV)
    if base_platform != EXPECTED_PLATFORM:
        raise ConfigError(
            "env:%s platform changed from %s to %r; verify the ARM64 compiler "
            "override before updating scripts/ev_local_config.py"
            % (EMBEDDED_BASE_ENV, EXPECTED_PLATFORM, base_platform)
        )
    native_platform = _effective_platform(parser, NATIVE_ENV)
    if native_platform != "native":
        raise ConfigError(
            "env:%s platform changed from 'native' to %r"
            % (NATIVE_ENV, native_platform)
        )

    toolchain_spec = _toolchain_spec(toolchain_dir)
    lines = [
        "; Generated by scripts/ev_local_config.py from platformio.ini for linux-aarch64.",
        "; Do not edit by hand. scripts/setup-chromebook.sh and the pio wrapper",
        "; regenerate this file from the canonical platformio.ini.",
        "",
    ]

    emitted_sections = set()

    def emit_embedded_env(env):
        if env in emitted_sections:
            return
        emitted_sections.add(env)
        entries = _parse_multi_values(
            _effective_option(parser, env, "platform_packages") or ""
        )
        _validate_list_entries(entries, "env:%s platform_packages" % env)
        preserved = [
            entry for entry in entries if _package_key(entry) != TOOLCHAIN_PACKAGE
        ]
        values = preserved + [toolchain_spec]
        lines.append("[%s]" % _section_for_env(env))
        lines.append(_format_option("platform_packages", values).rstrip("\n"))
        lines.append("")

    emit_embedded_env(EMBEDDED_BASE_ENV)

    for env in envs:
        if env in (EMBEDDED_BASE_ENV, NATIVE_ENV):
            continue
        platform_value = _effective_platform(parser, env)
        if platform_value != EXPECTED_PLATFORM:
            continue
        section = _section_for_env(env)
        if parser.has_section(section) and parser.has_option(
            section, "platform_packages"
        ):
            emit_embedded_env(env)

    native_packages = _parse_multi_values(
        _effective_option(parser, NATIVE_ENV, "platform_packages") or ""
    )
    _validate_list_entries(native_packages, "env:native platform_packages")
    filtered_packages = [
        entry
        for entry in native_packages
        if _package_key(entry) not in REMOVED_NATIVE_PACKAGES
    ]
    native_scripts = _parse_multi_values(
        _effective_option(parser, NATIVE_ENV, "extra_scripts") or ""
    )
    _validate_list_entries(native_scripts, "env:native extra_scripts")
    filtered_scripts = [
        entry
        for entry in native_scripts
        if not WINDOWS_NATIVE_SCRIPT_RE.match(entry.strip().replace("\\", "/"))
    ]
    lines.append("[%s]" % _section_for_env(NATIVE_ENV))
    lines.append(_format_option("platform_packages", filtered_packages).rstrip("\n"))
    lines.append(_format_option("extra_scripts", filtered_scripts).rstrip("\n"))
    lines.append("")

    return "\n".join(lines).rstrip("\n") + "\n"


def write_if_changed(path, content):
    path = Path(path)
    try:
        existing = path.read_text(encoding="utf-8")
    except OSError:
        existing = None
    if existing == content:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temp_name = tempfile.mkstemp(
        prefix=".%s." % path.name, dir=str(path.parent)
    )
    try:
        with os.fdopen(descriptor, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(content)
        os.replace(temp_name, str(path))
    except Exception:
        try:
            os.unlink(temp_name)
        except OSError:
            pass
        raise
    return True


def generate_overlay(root, toolchain_dir, host="auto", output=None):
    """Generate an overlay; return (output_path, changed) or (None, False)."""
    root = Path(root).resolve()
    canonical_path = root / "platformio.ini"
    if not canonical_path.is_file():
        raise ConfigError("canonical platformio.ini not found: %s" % canonical_path)

    if host == "auto":
        if not is_linux_arm64():
            return None, False
        host = "linux-aarch64"
    elif host != "linux-aarch64":
        raise ConfigError(
            "unsupported compatibility-layer host %r (only linux-aarch64 is supported)"
            % host
        )

    parser = _read_ini(canonical_path)
    content = build_overlay(parser, toolchain_dir)
    output_path = Path(output) if output else root / LOCAL_CONFIG_NAME
    if not output_path.is_absolute():
        output_path = root / output_path
    changed = write_if_changed(output_path, content)
    return output_path, changed


def _default_root():
    return Path(__file__).resolve().parent.parent


def _default_toolchain_dir():
    home = os.environ.get("HOME") or os.path.expanduser("~")
    return os.environ.get(
        "EV_PIO_TOOLCHAIN_DIR",
        os.path.join(home, "ev-pio-toolchain"),
    )


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Generate the Linux ARM64 PlatformIO local overlay from platformio.ini"
    )
    parser.add_argument(
        "--root",
        default=str(_default_root()),
        help="repository root containing platformio.ini (default: this checkout)",
    )
    parser.add_argument(
        "--output",
        default=None,
        help="output path (default: <root>/platformio.local.ini)",
    )
    parser.add_argument(
        "--host",
        default=os.environ.get("EV_LOCAL_CONFIG_HOST", "auto"),
        help="target host profile (auto or linux-aarch64; default: auto)",
    )
    parser.add_argument(
        "--toolchain-dir",
        default=_default_toolchain_dir(),
        help="local compiler package directory (default: ~/ev-pio-toolchain)",
    )
    parser.add_argument(
        "--quiet", action="store_true", help="only report errors"
    )
    args = parser.parse_args(argv)

    try:
        output, changed = generate_overlay(
            args.root, args.toolchain_dir, host=args.host, output=args.output
        )
    except ConfigError as exc:
        print("ev_local_config: error: %s" % exc, file=sys.stderr)
        return 1

    if output is None:
        if not args.quiet:
            print(
                "ev_local_config: host is not Linux ARM64; no local overlay generated"
            )
        return 0
    if changed and not args.quiet:
        print("ev_local_config: wrote %s" % output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
