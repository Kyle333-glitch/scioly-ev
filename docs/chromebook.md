# Chromebook (ChromeOS Crostini) development environment

This guide covers the Linux ARM64 development environment used on the school
Chromebook: ChromeOS Crostini, Debian 13 ARM64, PlatformIO Core 6.2.0, native
GCC/G++ 14.2, Arduino CLI 1.6.0, and the Arduino Renesas UNO core 1.6.0.

Windows development is unchanged. `platformio.ini` is the single canonical
configuration. On Linux ARM64 a generated, gitignored `platformio.local.ini`
adds only the host-specific overrides through PlatformIO's official
`extra_configs` option. PlatformIO ignores an `extra_configs` pattern that
matches no file, so Windows needs no local file and no extra setup.

## What the compatibility layer does

`scripts/setup-chromebook.sh` validates the environment and sets up:

- `~/ev-pio-toolchain`: a local PlatformIO package named
  `toolchain-gccarmnoneeabi` at version `1.70201.0`. A fresh setup creates a
  small wrapper directory whose entries link to the Arduino ARM64-hosted
  compiler at
  `~/.arduino15/packages/arduino/tools/arm-none-eabi-gcc/7-2017q4/`. It does
  not copy the compiler. An existing compatible compiler directory from the
  old workaround is reused in place.
- `platformio.local.ini`: generated from the canonical `platformio.ini`.
  It overrides `platform_packages` for the embedded Nano R4 environments with
  `toolchain-gccarmnoneeabi @ symlink://~/ev-pio-toolchain`, and removes the
  Windows-only MinGW package and `scripts/native_toolchain.py` from the Linux
  `env:native` configuration. All other settings (filters, flags, extra
  scripts, calibration source, etc.) are inherited from `platformio.ini`.
- `~/.local/bin/pio` and `~/.local/bin/platformio`: small command shims that
  refresh `platformio.local.ini` from the current canonical configuration and
  then `exec` the real PlatformIO executable with the original arguments,
  environment, streams, terminal, and exit status. They do not use shell
  functions or aliases, so interactive shells, VS Code, OpenCode, and
  noninteractive coding-agent subprocesses use the same path. The shims avoid
  recursive invocation by skipping themselves when locating real PlatformIO.
- An idempotent marked `PATH` block in `~/.bashrc` and `~/.profile` (and
  `~/.bash_profile` if present). It adds `~/.local/bin` once and never
  duplicates entries.
- Legacy migration: a `pio` shell function or alias that references
  `~/ev-chromebook.ini` is removed from shell startup files, and the old
  `~/ev-chromebook.ini` is archived under `~/.ev-chromebook-backup/`. Unrelated
  shell lines are preserved.

No network download happens in setup. It reuses the installed PlatformIO,
compiler, and native toolchain, and prints an actionable error if something is
missing. The wrapper does not upload automatically.

## Fresh installation

Prerequisites are Debian 13 ARM64 with:

- `git`, `python3`, `python3-venv`, and the native build toolchain
  (`gcc`/`g++`, installed by `build-essential`);
- PlatformIO Core 6.2.0 in `~/ev-venv`;
- Arduino CLI 1.6.0 and the Arduino Renesas UNO core 1.6.0, which provides
  `~/.arduino15/packages/arduino/tools/arm-none-eabi-gcc/7-2017q4/`.

One way to create the prerequisites (skip any step already present):

```
sudo apt-get update
sudo apt-get install -y git python3 python3-venv python3-pip build-essential
git clone https://github.com/Kyle333-glitch/scioly-ev.git ~/EV
python3 -m venv ~/ev-venv
~/ev-venv/bin/python -m pip install --upgrade pip
~/ev-venv/bin/python -m pip install platformio==6.2.0
arduino-cli core install arduino:renesas_uno@1.6.0
```

Then install the repository compatibility layer:

```
cd ~/EV
bash scripts/setup-chromebook.sh
exec bash -l
```

No manual virtual environment activation is needed after setup. The wrapper
finds `~/ev-venv/bin/pio` and `platformio.local.ini` is read by PlatformIO
itself, including when VS Code uses its own PlatformIO integration.

## Migration from the existing workaround

The old setup used `~/ev-chromebook.ini`, a `pio` Bash function, and a copied
`~/ev-pio-toolchain`. Run these one-time commands from the updated checkout:

```
cd ~/EV
git pull --ff-only
bash scripts/setup-chromebook.sh
exec bash -l
```

Setup archives the old `~/ev-chromebook.ini` and modified shell startup files
under `~/.ev-chromebook-backup/<timestamp>/`. It removes the old function or
alias so it cannot shadow the wrapper, reuses a working `~/ev-pio-toolchain` in
place, generates `platformio.local.ini`, and installs the new command shims.
Restart VS Code or open a new terminal after setup if it was already running.

## Everyday commands

From the repository root, ordinary commands work without setup arguments:

```
pio run                                      # default: nano_r4-competition
pio run -e nano_r4
pio run -e nano_r4-competition
pio run -e bench
pio run -e bench-watchdog
pio run -e standalone-diag
pio run -e distance-test
pio test -e native
```

Upload commands are software-only actions until the board is on the bench.
Do not connect the motor supply or operate the vehicle for a build or upload
check. Follow the existing bring-up protocols and safety gates.

If a compatibility-layer check is needed:

```
command -v pio                              # should show ~/.local/bin/pio
pio --version
pio project config | grep -E 'platform_packages|extra_scripts'
```

## Git synchronization

Use a fast-forward pull:

```
git pull --ff-only
```

The canonical `platformio.ini` is the only file to edit. On each `pio`
invocation the wrapper regenerates `platformio.local.ini` from that file, so
future changes to flags, scripts, environments, or pins are incorporated
automatically. If a canonical change breaks a transformation assumption (for
example, a new platform pin or a changed `env:nano_r4` platform), the generator
fails explicitly with the reason and the wrapper does not run PlatformIO.
`platformio.local.ini` is in `.gitignore`; never commit it.

If the wrapper is bypassed (for example, the PlatformIO extension invokes its
own executable directly), the existing local overlay still applies the
host-specific overrides. Run `bash scripts/setup-chromebook.sh` after pulling a
commit that changes pinned PlatformIO versions.

## USB and DFU behavior

The Nano R4 has two USB modes:

- Application mode: USB ID `2341:0074`, normally a CDC serial port such as
  `/dev/ttyACM0` or `COMx`.
- DFU bootloader mode: USB ID `2341:0374`, no application serial port.

`scripts/nano_upload_touch.py` is a pre-upload action on the `upload` target.
PlatformIO's `renesas-ra` builder only wires the 1200-bps touch into the
`sam-ba` branch, not the `dfu` branch, so the hook performs it for
`pio run -t upload`. It first runs `dfu-util -l`:

- If a DFU download target is already present (`2341:0374` in bootloader
  mode), it reports that the bootloader is already present and does not look
  for or touch a serial port.
- If `dfu-util` reports an access/permission failure, the hook prints specific
  guidance and lets `dfu-util` give the authoritative upload error. It never
  changes permissions itself. Linux `lsusb` showing the board is not proof
  that the current user can open the USB device; the hook also checks sysfs
  USB IDs to distinguish bootloader mode from application mode.
- Otherwise it finds the application-mode serial port by the board's VID/PID
  (or `$UPLOAD_PORT`) without PlatformIO's fatal autodetect path, issues the
  1200-bps touch, and waits for `dfu-util -l` to report the bootloader.
  Close `pio device monitor` before uploading; another program holding the
  serial port prevents the touch.
- A missing or host-incompatible `dfu-util` binary is reported explicitly.
  PlatformIO registry package `tool-dfuutil-arduino` 1.11.0 includes a
  `linux_aarch64` build; verify the installed binary with the commands below.

Useful diagnostics on the Chromebook:

```
lsusb | grep -i 2341 || true
find ~/.platformio/packages -maxdepth 2 -name 'dfu-util*' -print
~/.platformio/packages/tool-dfuutil-arduino/dfu-util -l || true
pio pkg list -g --only-tools | grep -i dfu || true
```

If the uploader package is missing, install the pinned compatible package:

```
~/ev-venv/bin/pio pkg install -g -p tool-dfuutil-arduino@1.11.0
```

USB permissions on ChromeOS/Linux are a host-policy question. If the official
PlatformIO udev rules are missing, PlatformIO prints a warning. Where the
device is managed by the user and policy permits, install the official rules
from the installed PlatformIO package (do not use blanket `chmod 666` or relax
ChromeOS/school-managed restrictions):

```
RULES="$(~/ev-venv/bin/python -c 'from platformio.fs import get_platformio_udev_rules_path; print(get_platformio_udev_rules_path())')"
sudo install -m 0644 "$RULES" /etc/udev/rules.d/99-platformio-udev.rules
sudo udevadm control --reload-rules
sudo udevadm trigger
```

Reconnect USB after changing rules. On ChromeOS, also confirm the USB device is
passed through to the Linux container; a device visible in `lsusb` may still
lack a `/dev/ttyACM*` node or permission to open the USB interface. If
managed-device policy blocks this, ask the administrator; the repository does
not try to bypass it.

Uploading must be done only with the board isolated on the bench: motor supply
off and disconnected, wheels off the floor. The upload hook is software
infrastructure, not authorization to operate the vehicle.

## Troubleshooting

- **`pio: command not found`**: setup has not been run or this shell started
  before the `PATH` block existed. Run `bash scripts/setup-chromebook.sh` and
  start a new login shell (`exec bash -l`). In noninteractive subprocesses,
  inherit `PATH` from the shell or set `PATH="$HOME/.local/bin:$PATH"`.
- **Wrapper says it cannot find real PlatformIO**: set `EV_PIO_REAL` to the
  absolute path of the real executable (for example
  `~/ev-venv/bin/pio`), or reinstall PlatformIO 6.2.0 in `~/ev-venv`.
- **Native tests cannot find `gcc`/`g++`**: install `build-essential`, then
  rerun setup. The Linux overlay removes the Windows MinGW package and
  `native_toolchain.py`; native tests use the installed system compiler.
- **Arduino compiler missing**: the setup error names the expected path. Install
  the Arduino Renesas UNO core 1.6.0 with Arduino CLI or point
  `EV_ARDUINO_TOOLCHAIN` at an existing compatible `7-2017q4` directory.
- **Canonical configuration changed and generation fails**: the error names the
  changed assumption (platform pin, `extra_configs`, required sections, or
  local package metadata). Update `scripts/ev_local_config.py` and its tests
  together with the pin change.
- **`pio project config` shows the wrong toolchain**: check that
  `platformio.local.ini` exists, run `bash scripts/setup-chromebook.sh`, and
  inspect `pio project config` for `toolchain-gccarmnoneeabi @ symlink://` in
  each embedded environment and no `toolchain-gccmingw32` or
  `native_toolchain.py` in `env:native`.
- **Upload fails after the bootloader is visible in `lsusb`**: run
  `dfu-util -l` directly. `LIBUSB_ERROR_ACCESS`/permission errors mean USB
  permissions, not a missing board. The hook prints the same distinction. Do
  not fall back to blanket permission changes or to a manual serial touch while
  the board is in bootloader mode (there is no application serial port then).

## Recovery and uninstallation

- **Refresh/recover**: rerun `bash scripts/setup-chromebook.sh`. It is
  idempotent, recreates a missing or stale `platformio.local.ini`, repairs
  wrapper shims, and leaves unrelated shell configuration untouched.
- **Generated overlay only**: delete `platformio.local.ini` (it is ignored by
  Git); the next wrapper invocation or setup run recreates it from
  `platformio.ini`.
- **Uninstall the compatibility layer**:

  ```
  cd ~/EV
  bash scripts/setup-chromebook.sh --uninstall
  ```

  This removes `~/.local/bin/pio` and `~/.local/bin/platformio` shims, the
  managed `PATH` block from shell startup files, and the generated
  `platformio.local.ini`. It leaves `~/ev-pio-toolchain` and backups under
  `~/.ev-chromebook-backup/` alone. Delete `~/ev-pio-toolchain` yourself only
  if it is a symlink wrapper you no longer need; do not delete a compiler
  directory that Arduino CLI owns. Restore any shell file from
  `~/.ev-chromebook-backup/<timestamp>/` if you want the pre-setup file back.
- **Cached PlatformIO packages**: normal PlatformIO commands such as
  `pio pkg list` still work. A PlatformIO cache clean does not remove
  `platformio.local.ini` or the compiler wrapper package.

## Which dependencies are pinned and why

- `platform = renesas-ra@1.9.0` is pinned in `platformio.ini`. Its manifest
  declares `framework-arduinorenesas-uno ~1.6.0` (including the prebuilt FSP
  library) and `toolchain-gccarmnoneeabi ~1.70201.0`. Pinning the platform pins
  these build inputs for reproducible firmware.
- `toolchain-gccarmnoneeabi` 1.70201.0 has no `linux_aarch64` registry package.
  The supported ARM64 workaround is the compatible Arduino CLI
  arm-none-eabi compiler `7-2017q4`, exposed to PlatformIO through the local
  `symlink://` package with matching `package.json` metadata. The generator
  refuses to proceed if the canonical platform pin or local package metadata no
  longer matches.
- Native host tests use the installed Linux GCC/G++ 14.2 (`gcc`/`g++`) and the
  system dynamic runtime. On Windows, `platformio.ini` still selects the
  PlatformIO-managed MinGW toolchain, and `scripts/native_toolchain.py` only
  applies static-link flags on Windows.
- PlatformIO Core 6.2.0, Arduino CLI 1.6.0, and Arduino Renesas UNO core 1.6.0
  are the validated environment versions. PlatformIO 6.x is required by the
  pinned platform.

## Qualification status

Keep these three claims separate:

1. **Software qualification**: host tests, configuration generation, setup and
   wrapper checks, and all six embedded firmware builds are software evidence.
   Passing them does not prove any hardware behavior.
2. **Isolated-board USB qualification**: upload, boot, serial greeting, and
   DFU behavior must be observed on the physical Nano R4 with the motor supply
   off/disconnected and wheels unloaded, following `docs/bringup/`. ARM64
   behavior is not claimed until it is actually run on the Chromebook.
3. **Physical vehicle readiness**: not authorized by this guide. The repository
   still records the unresolved electrical deployment block following previous
   Nano R4 overheating failures. Do not connect the motor supply for USB tests
   and do not operate the vehicle until the existing safety gates and bring-up
   evidence are satisfied. Every hardware row in `VERIFIED_STATE.md` remains
   UNVERIFIED; no calibration value is changed by this compatibility layer.
