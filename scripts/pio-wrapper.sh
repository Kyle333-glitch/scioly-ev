#!/usr/bin/env bash
# Repository-managed pio/platformio command wrapper for the Chromebook ARM64
# compatibility layer.
#
# It refreshes platformio.local.ini from the current canonical platformio.ini,
# then execs the real PlatformIO executable with the original arguments,
# environment, standard streams, terminal, and exit status. It is installed
# as a symlink in ~/.local/bin by scripts/setup-chromebook.sh.

set -u

SELF_PATH="$(readlink -f -- "${BASH_SOURCE[0]}")"
REPO_ROOT="$(cd -- "$(dirname -- "$SELF_PATH")/.." && pwd)"

find_project_root() {
    local dir="$PWD"
    while [ -n "$dir" ] && [ "$dir" != "/" ]; do
        if [ -f "$dir/platformio.ini" ] && [ -f "$dir/scripts/ev_local_config.py" ]; then
            printf '%s\n' "$dir"
            return 0
        fi
        local parent
        parent="$(dirname -- "$dir")"
        if [ "$parent" = "$dir" ]; then
            break
        fi
        dir="$parent"
    done
    if [ -f "$REPO_ROOT/platformio.ini" ] && [ -f "$REPO_ROOT/scripts/ev_local_config.py" ]; then
        printf '%s\n' "$REPO_ROOT"
        return 0
    fi
    return 1
}

find_python() {
    if [ -n "${EV_PYTHON:-}" ] && [ -x "${EV_PYTHON}" ]; then
        printf '%s\n' "${EV_PYTHON}"
        return 0
    fi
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

is_wrapper_path() {
    local candidate="$1"
    if [ "$candidate" = "$SELF_PATH" ]; then
        return 0
    fi
    if [ -L "$candidate" ]; then
        local resolved
        resolved="$(readlink -f -- "$candidate" 2>/dev/null || true)"
        if [ -n "$resolved" ] && [ "$resolved" = "$SELF_PATH" ]; then
            return 0
        fi
    fi
    if [ -f "$candidate" ] && grep -q "ev-pio-wrapper-shim" "$candidate" 2>/dev/null; then
        return 0
    fi
    return 1
}

find_real_pio() {
    local candidate
    if [ -n "${EV_PIO_REAL:-}" ] && [ -x "${EV_PIO_REAL}" ]; then
        if ! is_wrapper_path "${EV_PIO_REAL}"; then
            printf '%s\n' "${EV_PIO_REAL}"
            return 0
        fi
    fi
    for candidate in \
        "$HOME/ev-venv/bin/pio" \
        "$HOME/.platformio/penv/bin/pio" \
        "$HOME/.platformio/penv/bin/platformio" \
        "$HOME/.platformio/penv/Scripts/pio.exe" \
        "$HOME/.platformio/penv/Scripts/platformio.exe"; do
        if [ -x "$candidate" ] && ! is_wrapper_path "$candidate"; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done

    local old_ifs="$IFS"
    IFS=':'
    local entry name
    for entry in $PATH; do
        [ -n "$entry" ] || continue
        for name in pio platformio; do
            candidate="$entry/$name"
            if [ -x "$candidate" ] && ! is_wrapper_path "$candidate"; then
                IFS="$old_ifs"
                printf '%s\n' "$candidate"
                return 0
            fi
        done
    done
    IFS="$old_ifs"
    return 1
}

PROJECT_ROOT="$(find_project_root 2>/dev/null || true)"
if [ -n "$PROJECT_ROOT" ] && [ "${EV_PIO_SKIP_CONFIG_REFRESH:-0}" != "1" ]; then
    PYTHON_BIN="$(find_python || true)"
    if [ -z "$PYTHON_BIN" ]; then
        printf '%s\n' "pio wrapper: no Python interpreter found to refresh platformio.local.ini. Run scripts/setup-chromebook.sh or set EV_PYTHON." >&2
        exit 127
    fi
    if ! "$PYTHON_BIN" "$PROJECT_ROOT/scripts/ev_local_config.py" --root "$PROJECT_ROOT" --quiet; then
        printf '%s\n' "pio wrapper: platformio.local.ini refresh failed; not running PlatformIO." >&2
        exit 1
    fi
fi

REAL_PIO="$(find_real_pio || true)"
if [ -z "$REAL_PIO" ]; then
    printf '%s\n' "pio wrapper: real PlatformIO executable not found. Set EV_PIO_REAL, or run scripts/setup-chromebook.sh after installing PlatformIO." >&2
    exit 127
fi

exec "$REAL_PIO" "$@"
