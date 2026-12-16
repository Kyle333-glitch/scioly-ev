#!/usr/bin/env bash
# Idempotent setup for the Linux ARM64 (ChromeOS Crostini) compatibility layer.
#
# - Validates Linux ARM64, Python, PlatformIO Core 6.x, native GCC/G++, and the
#   Arduino ARM64-hosted arm-none-eabi compiler.
# - Creates or reuses ~/ev-pio-toolchain with the PlatformIO package metadata
#   for toolchain-gccarmnoneeabi 1.70201.0. New setups link to the Arduino
#   compiler instead of copying it; an existing compatible compiler directory
#   from the old workaround is reused in place.
# - Generates platformio.local.ini from the canonical platformio.ini.
# - Installs ~/.local/bin/pio and platformio wrapper commands and an idempotent
#   PATH block in shell startup files.
# - Removes the legacy pio shell function/alias that referenced
#   ~/ev-chromebook.ini and archives the old file under ~/.ev-chromebook-backup/.
#
# Usage:
#   bash scripts/setup-chromebook.sh
#   bash scripts/setup-chromebook.sh --uninstall

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "$SCRIPT_DIR/.." && pwd)"
WRAPPER_SOURCE="$REPO_ROOT/scripts/pio-wrapper.sh"
SHELL_FILTER="$REPO_ROOT/scripts/ev_shell_config.py"
LOCAL_CONFIG="$REPO_ROOT/platformio.local.ini"

TOOLCHAIN_PKG_DEFAULT="$HOME/ev-pio-toolchain"
ARDUINO_COMPILER_DEFAULT="$HOME/.arduino15/packages/arduino/tools/arm-none-eabi-gcc/7-2017q4"
TOOLCHAIN_VERSION="1.70201.0"
TOOLCHAIN_NAME="toolchain-gccarmnoneeabi"

MODE="install"
TIMESTAMP="$(date +%Y%m%d-%H%M%S 2>/dev/null || date)"
BACKUP_DIR=""
ANY_CHANGE=0

say() {
    printf '%s\n' "$*"
}

warn() {
    printf '%s\n' "setup-chromebook: warning: $*" >&2
}

die() {
    printf '%s\n' "setup-chromebook: error: $*" >&2
    exit 1
}

usage() {
    cat <<'EOF'
Usage: bash scripts/setup-chromebook.sh [--uninstall] [--help]

Without options, validates this Linux ARM64 Chromebook environment and
installs or refreshes the repository-managed PlatformIO compatibility layer.

--uninstall  Remove the wrapper commands, managed shell PATH blocks and the
             generated platformio.local.ini. Backups and ~/ev-pio-toolchain
             are left in place.
--help       Show this help.
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --uninstall)
            MODE="uninstall"
            shift
            ;;
        --help|-h)
            usage
            exit 0
            ;;
        *)
            usage >&2
            die "unknown argument: $1"
            ;;
    esac
done

[ -n "${HOME:-}" ] || die "HOME is not set"

ensure_backup_dir() {
    if [ -z "$BACKUP_DIR" ]; then
        local base="$HOME/.ev-chromebook-backup/$TIMESTAMP"
        local candidate="$base"
        local suffix=1
        while [ -e "$candidate" ]; do
            candidate="${base}-${suffix}"
            suffix=$((suffix + 1))
        done
        mkdir -p "$candidate"
        BACKUP_DIR="$candidate"
    fi
}

backup_copy() {
    local source="$1"
    ensure_backup_dir
    local destination="$BACKUP_DIR/$(basename -- "$source")"
    local suffix=1
    while [ -e "$destination" ]; do
        destination="$BACKUP_DIR/$(basename -- "$source").${suffix}"
        suffix=$((suffix + 1))
    done
    cp -p -- "$source" "$destination"
}

backup_move() {
    local source="$1"
    ensure_backup_dir
    local destination="$BACKUP_DIR/$(basename -- "$source")"
    local suffix=1
    while [ -e "$destination" ]; do
        destination="$BACKUP_DIR/$(basename -- "$source").${suffix}"
        suffix=$((suffix + 1))
    done
    mv -- "$source" "$destination"
}

find_python() {
    local candidate
    for candidate in \
        "$HOME/ev-venv/bin/python" \
        "$HOME/.platformio/penv/bin/python" \
        "$HOME/.platformio/penv/Scripts/python.exe"; do
        if [ -x "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    local name
    for name in python3 python; do
        candidate="$(command -v "$name" 2>/dev/null || true)"
        if [ -n "$candidate" ] && [ -x "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 1
}

PYTHON_BIN="$(find_python || true)"

transform_shell_file() {
    local file="$1"
    local mode="$2"
    [ -n "$PYTHON_BIN" ] || die "Python 3 is required to edit shell configuration."
    local tmp
    tmp="$(mktemp "${TMPDIR:-/tmp}/ev-shell-config.XXXXXX")"
    if [ -f "$file" ]; then
        if ! "$PYTHON_BIN" "$SHELL_FILTER" "$mode" < "$file" > "$tmp"; then
            rm -f -- "$tmp"
            die "failed to transform $file"
        fi
    else
        if ! "$PYTHON_BIN" "$SHELL_FILTER" "$mode" < /dev/null > "$tmp"; then
            rm -f -- "$tmp"
            die "failed to create $file"
        fi
    fi

    if [ -f "$file" ] && cmp -s -- "$file" "$tmp"; then
        rm -f -- "$tmp"
        return 1
    fi
    if [ -f "$file" ]; then
        backup_copy "$file"
    fi
    mkdir -p -- "$(dirname -- "$file")"
    cat -- "$tmp" > "$file"
    rm -f -- "$tmp"
    return 0
}

remove_wrapper_shim() {
    local name="$1"
    local target="$HOME/.local/bin/$name"
    local resolved_target resolved_source
    resolved_source="$(readlink -f -- "$WRAPPER_SOURCE" 2>/dev/null || true)"
    if [ -L "$target" ]; then
        resolved_target="$(readlink -f -- "$target" 2>/dev/null || true)"
        if [ -n "$resolved_target" ] && [ "$resolved_target" = "$resolved_source" ]; then
            rm -f -- "$target"
            ANY_CHANGE=1
            return 0
        fi
    fi
    if [ -f "$target" ] && grep -q "ev-pio-wrapper-shim" "$target" 2>/dev/null; then
        if [ -n "$resolved_source" ]; then
            if grep -Fq -- "$WRAPPER_SOURCE" "$target" 2>/dev/null || \
               grep -Fq -- "$(printf '%q' "$WRAPPER_SOURCE")" "$target" 2>/dev/null; then
                rm -f -- "$target"
                ANY_CHANGE=1
                return 0
            fi
        fi
    fi
    return 1
}

install_wrapper_shim() {
    local name="$1"
    local target="$HOME/.local/bin/$name"
    local tmp
    tmp="$(mktemp "${TMPDIR:-/tmp}/ev-pio-shim.XXXXXX")"
    {
        printf '%s\n' '#!/usr/bin/env bash'
        printf '%s\n' '# ev-pio-wrapper-shim: generated by scripts/setup-chromebook.sh'
        printf 'exec %q "$@"\n' "$WRAPPER_SOURCE"
    } > "$tmp"

    if [ -f "$target" ] && [ ! -L "$target" ] && cmp -s -- "$target" "$tmp"; then
        rm -f -- "$tmp"
        return 0
    fi
    if [ -e "$target" ] || [ -L "$target" ]; then
        backup_move "$target"
    fi
    mkdir -p -- "$HOME/.local/bin"
    cat -- "$tmp" > "$target"
    chmod 0755 -- "$target"
    rm -f -- "$tmp"
    ANY_CHANGE=1
    return 0
}

uninstall_layer() {
    local name
    for name in pio platformio; do
        remove_wrapper_shim "$name" || true
    done

    local file
    for file in "$HOME/.bashrc" "$HOME/.profile" "$HOME/.bash_profile" "$HOME/.bash_aliases"; do
        if [ -f "$file" ]; then
            if transform_shell_file "$file" uninstall; then
                ANY_CHANGE=1
            fi
        fi
    done

    if [ -f "$LOCAL_CONFIG" ] && head -n 1 "$LOCAL_CONFIG" | grep -q "Generated by scripts/ev_local_config.py"; then
        rm -f -- "$LOCAL_CONFIG"
        ANY_CHANGE=1
    fi

    if [ "$ANY_CHANGE" -eq 1 ]; then
        say "Removed the Chromebook compatibility layer from shell startup files, ~/.local/bin, and platformio.local.ini."
    else
        say "Chromebook compatibility layer is already uninstalled."
    fi
    say "Left untouched: ~/ev-pio-toolchain, existing compiler packages, and ~/.ev-chromebook-backup/."
    if [ -n "$BACKUP_DIR" ]; then
        say "Shell-configuration backups from this run: $BACKUP_DIR"
    fi
    return 0
}

if [ "$MODE" = "uninstall" ]; then
    uninstall_layer
    exit 0
fi

# ---------------------------------------------------------------------------
# Environment validation (install / migration)
# ---------------------------------------------------------------------------

OS_NAME="$(uname -s)"
ARCH_NAME="$(uname -m)"
case "$OS_NAME" in
    Linux*) ;;
    *)
        die "this setup supports Linux ARM64 (ChromeOS Crostini) only; detected OS '$OS_NAME'. Windows uses platformio.ini with no extra setup."
        ;;
esac
case "$ARCH_NAME" in
    aarch64|arm64) ;;
    *)
        die "this setup supports Linux ARM64 (ChromeOS Crostini) only; detected architecture '$ARCH_NAME'."
        ;;
esac

if [ -r /etc/os-release ]; then
    # Print the distribution for diagnostics; do not fail on a Debian derivative.
    . /etc/os-release || true
    if [ "${ID:-}" != "debian" ]; then
        warn "validated Linux ARM64, but /etc/os-release reports '${PRETTY_NAME:-${ID:-unknown}}' rather than Debian."
    fi
fi

[ -n "$PYTHON_BIN" ] || die "Python 3 was not found. Install python3 or create ~/ev-venv with PlatformIO."
if ! "$PYTHON_BIN" -c 'import sys; raise SystemExit(0 if sys.version_info >= (3, 8) else 1)'; then
    die "Python 3.8 or newer is required; found $("$PYTHON_BIN" --version 2>&1 || true) at $PYTHON_BIN."
fi

find_real_pio() {
    local candidate
    local wrapper_resolved
    wrapper_resolved="$(readlink -f -- "$WRAPPER_SOURCE" 2>/dev/null || true)"
    for candidate in \
        "$HOME/ev-venv/bin/pio" \
        "$HOME/.platformio/penv/bin/pio" \
        "$HOME/.platformio/penv/bin/platformio"; do
        if [ -x "$candidate" ]; then
            local resolved
            resolved="$(readlink -f -- "$candidate" 2>/dev/null || true)"
            if [ -z "$resolved" ] || [ "$resolved" != "$wrapper_resolved" ]; then
                printf '%s\n' "$candidate"
                return 0
            fi
        fi
    done

    local old_ifs="$IFS"
    IFS=':'
    local entry name
    for entry in $PATH; do
        [ -n "$entry" ] || continue
        for name in pio platformio; do
            candidate="$entry/$name"
            if [ -x "$candidate" ]; then
                local resolved
                resolved="$(readlink -f -- "$candidate" 2>/dev/null || true)"
                if [ -z "$resolved" ] || [ "$resolved" != "$wrapper_resolved" ]; then
                    IFS="$old_ifs"
                    printf '%s\n' "$candidate"
                    return 0
                fi
            fi
        done
    done
    IFS="$old_ifs"
    return 1
}

REAL_PIO="$(find_real_pio || true)"
[ -n "$REAL_PIO" ] || die "PlatformIO Core was not found. Create ~/ev-venv and install PlatformIO 6.2.0: python3 -m venv ~/ev-venv && ~/ev-venv/bin/pip install platformio==6.2.0"

PIO_VERSION="$("$REAL_PIO" --version 2>&1 || true)"
case "$PIO_VERSION" in
    *"PlatformIO Core, version 6."*) ;;
    *)
        die "PlatformIO Core 6.x is required (the pinned renesas-ra@1.9.0 platform targets PlatformIO ^6). Found: ${PIO_VERSION:-no version output} at $REAL_PIO"
        ;;
esac

[ -x "$(command -v gcc 2>/dev/null || true)" ] || die "native gcc was not found. Install the build toolchain (for Debian: sudo apt-get install build-essential)."
[ -x "$(command -v g++ 2>/dev/null || true)" ] || die "native g++ was not found. Install the build toolchain (for Debian: sudo apt-get install build-essential)."
GCC_VERSION="$(gcc --version 2>&1 | head -n 1 || true)"
GXX_VERSION="$(g++ --version 2>&1 | head -n 1 || true)"
[ -n "$GCC_VERSION" ] || die "native gcc exists but could not be executed."
[ -n "$GXX_VERSION" ] || die "native g++ exists but could not be executed."

ARDUINO_COMPILER="${EV_ARDUINO_TOOLCHAIN:-$ARDUINO_COMPILER_DEFAULT}"
validate_compiler_dir() {
    local dir="$1"
    local gcc_bin="$dir/bin/arm-none-eabi-gcc"
    local gxx_bin="$dir/bin/arm-none-eabi-g++"
    if [ ! -x "$gcc_bin" ] || [ ! -x "$gxx_bin" ]; then
        return 1
    fi
    local version machine libgcc
    version="$("$gcc_bin" --version 2>&1)" || return 1
    machine="$("$gcc_bin" -dumpmachine 2>&1)" || return 1
    case "$machine" in
        arm-none-eabi*) ;;
        *) return 1 ;;
    esac
    libgcc="$("$gcc_bin" -print-libgcc-file-name 2>/dev/null || true)"
    if [ -z "$libgcc" ] || [ ! -f "$libgcc" ]; then
        return 1
    fi
    "$gxx_bin" --version >/dev/null 2>&1 || return 1
    COMPILER_VERSION_LINE="$(printf '%s\n' "$version" | head -n 1)"
    return 0
}

if ! validate_compiler_dir "$ARDUINO_COMPILER"; then
    die "no compatible Arduino ARM64-hosted compiler found at $ARDUINO_COMPILER (expected executable bin/arm-none-eabi-gcc and bin/arm-none-eabi-g++, working -dumpmachine=arm-none-eabi, and libgcc). Install the Arduino Renesas UNO core 1.6.0 with arduino-cli, or set EV_ARDUINO_TOOLCHAIN to an existing 7-2017q4 compiler directory."
fi
say "Found Arduino compiler: $ARDUINO_COMPILER"
say "  $COMPILER_VERSION_LINE"

TOOLCHAIN_PKG="${EV_PIO_TOOLCHAIN_DIR:-$TOOLCHAIN_PKG_DEFAULT}"
TOOLCHAIN_SOURCE_MARKER="$TOOLCHAIN_PKG/.ev-chromebook-package"
write_package_metadata() {
    local dir="$1"
    local tmp="$dir/.package.json.tmp.$$"
    cat > "$tmp" <<EOF
{"name":"$TOOLCHAIN_NAME","version":"$TOOLCHAIN_VERSION"}
EOF
    mv -f -- "$tmp" "$dir/package.json"
}

desired_manifest="{\"name\":\"$TOOLCHAIN_NAME\",\"version\":\"$TOOLCHAIN_VERSION\"}"
need_populate=0

if [ -e "$TOOLCHAIN_PKG" ] || [ -L "$TOOLCHAIN_PKG" ]; then
    if [ -d "$TOOLCHAIN_PKG" ] && validate_compiler_dir "$TOOLCHAIN_PKG"; then
        if [ -f "$TOOLCHAIN_SOURCE_MARKER" ]; then
            say "Reusing managed compiler package directory: $TOOLCHAIN_PKG"
            recorded_source="$(cat "$TOOLCHAIN_SOURCE_MARKER" 2>/dev/null || true)"
            if [ "$recorded_source" != "$ARDUINO_COMPILER" ]; then
                # Managed wrapper: refresh symlinks if the source compiler moved.
                for entry in "$TOOLCHAIN_PKG"/*; do
                    if [ -L "$entry" ]; then
                        rm -f -- "$entry"
                    fi
                done
                shopt -s dotglob nullglob
                for entry in "$ARDUINO_COMPILER"/*; do
                    name="$(basename -- "$entry")"
                    case "$name" in
                        package.json|.piopm|.ev-chromebook-package) continue ;;
                    esac
                    ln -sfn -- "$entry" "$TOOLCHAIN_PKG/$name"
                done
                shopt -u dotglob nullglob
                printf '%s\n' "$ARDUINO_COMPILER" > "$TOOLCHAIN_SOURCE_MARKER"
                ANY_CHANGE=1
            fi
        else
            # Existing full copy from the old workaround: reuse it in place.
            say "Reusing existing compiler package directory: $TOOLCHAIN_PKG"
        fi
    else
        warn "existing $TOOLCHAIN_PKG is not a working compiler package; moving it to backup and linking to $ARDUINO_COMPILER"
        backup_move "$TOOLCHAIN_PKG"
        mkdir -p -- "$TOOLCHAIN_PKG"
        need_populate=1
    fi
else
    mkdir -p -- "$TOOLCHAIN_PKG"
    need_populate=1
fi

if [ "$need_populate" -eq 1 ]; then
    shopt -s dotglob nullglob
    for entry in "$ARDUINO_COMPILER"/*; do
        name="$(basename -- "$entry")"
        case "$name" in
            package.json|.piopm|.ev-chromebook-package) continue ;;
        esac
        ln -sfn -- "$entry" "$TOOLCHAIN_PKG/$name"
    done
    shopt -u dotglob nullglob
    printf '%s\n' "$ARDUINO_COMPILER" > "$TOOLCHAIN_SOURCE_MARKER"
    write_package_metadata "$TOOLCHAIN_PKG"
    ANY_CHANGE=1
fi

# The metadata is the package manifest PlatformIO reads for symlink:// packages.
existing_manifest="$(cat "$TOOLCHAIN_PKG/package.json" 2>/dev/null || true)"
if [ "$existing_manifest" != "$desired_manifest" ]; then
    write_package_metadata "$TOOLCHAIN_PKG"
    ANY_CHANGE=1
fi

if ! validate_compiler_dir "$TOOLCHAIN_PKG"; then
    die "compiler package validation failed at $TOOLCHAIN_PKG after setup"
fi

if ! "$PYTHON_BIN" "$REPO_ROOT/scripts/ev_local_config.py" --root "$REPO_ROOT" --host linux-aarch64 --toolchain-dir "$TOOLCHAIN_PKG" --quiet; then
    die "could not generate platformio.local.ini from the canonical platformio.ini"
fi
if [ -f "$LOCAL_CONFIG" ]; then
    say "Prepared local PlatformIO overlay: $LOCAL_CONFIG"
fi

# ---------------------------------------------------------------------------
# Command integration and shell configuration
# ---------------------------------------------------------------------------

install_wrapper_shim "pio" || true
install_wrapper_shim "platformio" || true

for file in "$HOME/.bashrc" "$HOME/.profile"; do
    if transform_shell_file "$file" install; then
        ANY_CHANGE=1
    fi
done
if [ -f "$HOME/.bash_profile" ]; then
    if transform_shell_file "$HOME/.bash_profile" install; then
        ANY_CHANGE=1
    fi
fi
if [ -f "$HOME/.bash_aliases" ]; then
    if transform_shell_file "$HOME/.bash_aliases" migrate; then
        ANY_CHANGE=1
    fi
fi

# Archive the old drift-prone config only after the legacy function/alias was
# removed from shell startup files.
if [ -f "$HOME/ev-chromebook.ini" ]; then
    backup_move "$HOME/ev-chromebook.ini"
    ANY_CHANGE=1
    say "Archived legacy ~/ev-chromebook.ini under $BACKUP_DIR/"
fi

say "PlatformIO: $PIO_VERSION ($REAL_PIO)"
say "Native compiler: $GCC_VERSION"
say "Compiler package: $TOOLCHAIN_PKG"
say "Wrapper commands: ~/.local/bin/pio, ~/.local/bin/platformio"
if [ "$ANY_CHANGE" -eq 1 ]; then
    say "Chromebook compatibility layer is configured. Open a new login shell (or restart VS Code) so PATH includes ~/.local/bin."
else
    say "Chromebook compatibility layer was already up to date; no changes were made."
fi
if [ -n "$BACKUP_DIR" ]; then
    say "Backups written to: $BACKUP_DIR"
fi
say "Next checks: command -v pio; pio run; pio test -e native"
