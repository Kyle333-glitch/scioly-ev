"""Pre-upload 1200-bps touch for the Arduino Nano R4.

Why this exists (H0 finding F-1)
--------------------------------
`pio run -t upload` alone cannot put this board into its bootloader.
PlatformIO's `renesas-ra` builder wires its `BeforeUpload` step - the one that
performs a `use_1200bps_touch` - only into the `sam-ba` branch; the `dfu` branch
runs `dfu-util` with nothing before it. The Arduino core does implement the touch
(`cores/arduino/usb/SerialUSB.cpp`: `CheckSerialReset()` -> `goBootloader()` when
the line coding is 1200 bps and DTR is low), so a host-issued touch works: it was
used for seven of the eight uploads in the first hardware session.

This script is that touch, attached to the `upload` target, so the documented
`pio run -t upload` / `pio run -e bench -t upload` is a complete instruction on
this machine.

Why it is registered as a `post:` extra script (`platformio.ini`)
-----------------------------------------------------------------
`env.AddPreAction("upload", ...)` only reaches the upload alias if the alias
already exists: SCons resolves the name through its alias namespace and, when it
finds nothing, falls back to creating a *filesystem* node of the same name and
attaches the action there. From a `pre:` extra script the platform's builder has
not created the alias yet, so the action attaches to that stand-in node and never
runs - silently, which is the worst way for a safety-relevant convenience to
fail. Measured, not assumed: a standalone SCons probe with the same ordering
(`pre:` ordering -> the returned node is an `Entry` and the pre-action never ran;
`post:` ordering -> an `Alias`, and it ran). `_attach()` below re-checks the node
type at load time so a future change to that ordering or to SCons cannot disable
the touch without saying so.

What it does
------------
1. Checks `dfu-util -l` before asking for any serial port. If the board is
   already in its DFU bootloader (`Found DFU`), it reports that and leaves the
   absent application-mode serial port alone.
2. On Linux, uses the USB VID/PID and dfu-util output to tell apart access
   permission failures, an already-present bootloader, and application mode.
   lsusb visibility is not proof that the process may open the USB device. It
   prints actionable guidance; it never changes permissions itself.
3. Otherwise finds the board's application-mode serial port from its USB
   VID/PID (or an explicit `$UPLOAD_PORT`) without calling PlatformIO's fatal
   `AutodetectUploadPort()` helper (which prints the udev-rules warning and can
   exit asking for an upload port when a board is already in bootloader mode).
4. Opens the application-mode port at 1200 bps with DTR and RTS low and closes
   it. That is the touch the core watches for; the port then disappears as the
   board resets into its bootloader.
5. Waits for `dfu-util -l` to report a DFU-capable device, so the upload that
   follows starts against a device that is actually there.

What it deliberately does not do
--------------------------------
* It does not fail the upload itself. If no DFU device appears it prints what
  was seen and lets `dfu-util` give the authoritative error, because a device
  that appears a moment after this timeout is still worth uploading to.
* It does not bypass USB permissions, school-managed ChromeOS restrictions, or
  install udev rules. It only reports what to check.
* It does not attempt the Windows F-3 recovery (a board left as `Unknown USB
  Device (Device Descriptor Request Failed)`): a physical USB power cycle
  recovered that board; no software path did.
* It is not attached to `env:native` (host tests, no board) and does nothing
  unless `$UPLOAD_PROTOCOL` is `dfu`, so a `sam-ba` upload keeps using the
  platform's own touch.
"""

import os
import subprocess
import sys
import time
from pathlib import Path

try:
    Import("env")  # noqa: F821 - provided by PlatformIO's SCons environment
except NameError:
    env = None

# How long to wait for the bootloader to enumerate after a touch, and how many
# times to touch. One touch is normally enough; a second attempt costs a second
# and covers a port that was still being torn down when the first one ran.
TOUCH_ATTEMPTS = 2
DFU_WAIT_TIMEOUT_S = 10.0
DFU_POLL_INTERVAL_S = 0.25

APPLICATION_USB_ID = (0x2341, 0x0074)
BOOTLOADER_USB_ID = (0x2341, 0x0374)

DFU_STATUS_BOOTLOADER = "bootloader"
DFU_STATUS_RUNTIME = "runtime"
DFU_STATUS_ACCESS = "access"
DFU_STATUS_INCOMPATIBLE = "incompatible"
DFU_STATUS_MISSING = "missing"
DFU_STATUS_UNAVAILABLE = "unavailable"
DFU_STATUS_ERROR = "error"

ACCESS_PATTERNS = (
    "libusb_error_access",
    "permission denied",
    "access denied",
    "cannot open dfu device",
    "error opening dfu device",
    "could not open dfu device",
)


def find_dfu_util(package_dir, windows=None):
    """Return the dfu-util path inside the PlatformIO package, if present."""
    if not package_dir:
        return None
    if windows is None:
        windows = os.name == "nt"
    root = Path(package_dir)
    names = (
        ("dfu-util.exe", "dfu-util")
        if windows
        else ("dfu-util", "dfu-util.exe")
    )
    for name in names:
        for candidate in (root / name, root / "bin" / name):
            if candidate.is_file():
                return candidate
    return None


def classify_dfu_listing(output, error="", returncode=0):
    """Classify `dfu-util -l` output/error without touching any device."""
    combined = (output or "") + "\n" + (error or "")
    lowered = combined.lower()
    if "found dfu" in lowered:
        return DFU_STATUS_BOOTLOADER, combined.strip()
    if any(pattern in lowered for pattern in ACCESS_PATTERNS):
        return DFU_STATUS_ACCESS, combined.strip()
    if "found runtime" in lowered:
        return DFU_STATUS_RUNTIME, combined.strip()
    if "exec format error" in lowered or "cannot execute binary file" in lowered:
        return DFU_STATUS_INCOMPATIBLE, combined.strip()
    if returncode not in (0, None) and "no dfu capable usb device available" not in lowered:
        return DFU_STATUS_ERROR, combined.strip()
    return DFU_STATUS_UNAVAILABLE, combined.strip()


def linux_usb_id_presence(sysfs_root="/sys/bus/usb/devices"):
    """Return whether Nano R4 application/bootloader USB IDs are in Linux sysfs.

    sysfs attribute files are readable even when the process lacks permission
    to open the USB device node, which is why lsusb can show a device that
    dfu-util cannot open.
    """
    presence = {"application": False, "bootloader": False}
    root = Path(sysfs_root)
    if not root.is_dir():
        return presence
    try:
        entries = list(root.iterdir())
    except OSError:
        return presence
    for entry in entries:
        try:
            vendor = (entry / "idVendor").read_text().strip().lower()
            product = (entry / "idProduct").read_text().strip().lower()
        except OSError:
            continue
        try:
            identifier = (int(vendor, 16), int(product, 16))
        except ValueError:
            continue
        if identifier == APPLICATION_USB_ID:
            presence["application"] = True
        elif identifier == BOOTLOADER_USB_ID:
            presence["bootloader"] = True
    return presence


def find_serial_port_for_hwids(hwids, ports):
    """Return the first serial device matching the board's declared USB IDs."""
    wanted = set()
    for hwid in hwids or []:
        try:
            if isinstance(hwid, (list, tuple)) and len(hwid) >= 2:
                vendor = int(hwid[0], 0) if isinstance(hwid[0], str) else int(hwid[0])
                product = int(hwid[1], 0) if isinstance(hwid[1], str) else int(hwid[1])
                wanted.add((vendor, product))
        except (TypeError, ValueError):
            continue
    if not wanted:
        return ""
    matches = []
    for port in ports or []:
        if getattr(port, "vid", None) is None or getattr(port, "pid", None) is None:
            continue
        if (port.vid, port.pid) in wanted:
            matches.append(getattr(port, "device", ""))
    matches = sorted(match for match in matches if match)
    return matches[0] if matches else ""


def _is_pattern_port(port):
    return bool(port) and bool(set("*?[]") & set(port))


def _platform_dir():
    try:
        return env.PioPlatform().get_package_dir("tool-dfuutil-arduino")  # noqa: F821
    except Exception:
        return None


def _dfu_util():
    """The dfu-util the platform's own uploader will use."""
    return find_dfu_util(_platform_dir())


def probe_dfu(dfu_util=None):
    """Run `dfu-util -l` and classify the result without raising."""
    executable = dfu_util if dfu_util is not None else _dfu_util()
    if executable is None:
        return DFU_STATUS_MISSING, "tool-dfuutil-arduino package or dfu-util not found"
    if os.name != "nt" and not os.access(str(executable), os.X_OK):
        return DFU_STATUS_INCOMPATIBLE, "%s is not executable" % executable
    try:
        completed = subprocess.run(
            [str(executable), "-l"],
            capture_output=True,
            text=True,
            timeout=30.0,
        )
    except PermissionError as exc:
        return DFU_STATUS_ACCESS, str(exc)
    except OSError as exc:
        if getattr(exc, "errno", None) == 8 or "Exec format" in str(exc):
            return DFU_STATUS_INCOMPATIBLE, str(exc)
        return DFU_STATUS_ERROR, str(exc)
    except Exception as exc:  # a missing or non-runnable tool is not this hook's failure
        return DFU_STATUS_ERROR, str(exc)
    return classify_dfu_listing(completed.stdout, completed.stderr, completed.returncode)


def _dfu_device_present():
    """True when `dfu-util -l` reports a DFU-capable (bootloader) device."""
    status, _detail = probe_dfu()
    return status == DFU_STATUS_BOOTLOADER


def _configured_port():
    """Application-mode serial port, without PlatformIO's fatal autodetect."""
    explicit = env.subst("$UPLOAD_PORT").strip()  # noqa: F821
    if explicit and "://" in explicit:
        return explicit
    if explicit and not _is_pattern_port(explicit):
        return explicit

    try:
        import serial.tools.list_ports
    except ImportError:
        return ""
    try:
        ports = list(serial.tools.list_ports.comports())
    except Exception:
        return ""
    if explicit and _is_pattern_port(explicit):
        from fnmatch import fnmatch

        matches = sorted(
            port.device for port in ports if fnmatch(port.device, explicit)
        )
        return matches[0] if matches else ""

    hwids = []
    try:
        if "BOARD" in env:  # noqa: F821
            hwids = env.BoardConfig().get("build.hwids", [])  # noqa: F821
    except Exception:
        hwids = []
    return find_serial_port_for_hwids(hwids, ports)


def _access_guidance(usb_presence=None, detail=""):
    on_linux = sys.platform.startswith("linux")
    usb_note = ""
    if usb_presence:
        if usb_presence.get("bootloader"):
            usb_note = (
                " Linux sysfs reports the Nano R4 DFU bootloader (2341:0374) is "
                "present, so the board is already in bootloader mode; no "
                "application serial port exists to touch."
            )
        elif usb_presence.get("application"):
            usb_note = " Linux sysfs reports the Nano R4 application device (2341:0074) is present."
    if on_linux:
        text = (
            "nano_touch: USB access denied or the DFU device could not be opened.%s\n"
            "  lsusb showing the board is NOT proof that this user may open it. "
            "Check the official PlatformIO 99-platformio-udev.rules installation "
            "(see docs/chromebook.md) and reconnect USB. Do not use blanket chmod "
            "or bypass ChromeOS/managed-device policies." % usb_note
        )
    else:
        text = (
            "nano_touch: DFU device could not be opened.%s\n"
            "  If a 2341:0374 device is listed but dfu-util cannot use it, the "
            "bootloader driver may be missing (finding F-2): install Arduino's "
            "signed renesas.inf package under the installed framework." % usb_note
        )
    if detail:
        text += "\n  dfu-util/error: %s" % " ".join(detail.split())[:400]
    print(text)


def _incompatible_guidance(executable, detail):
    print(
        "nano_touch: the PlatformIO dfu-util at %s cannot run on this host (%s).\n"
        "  Reinstall the matching PlatformIO uploader package for this host "
        "(`pio pkg install -g -p tool-dfuutil-arduino`), or check the package "
        "with scripts/setup-chromebook.sh diagnostics."
        % (executable, " ".join(detail.split())[:200])
    )


def _missing_guidance():
    print(
        "nano_touch: the PlatformIO uploader package tool-dfuutil-arduino "
        "(or its dfu-util executable) was not found. Run `pio pkg install -g -p "
        "tool-dfuutil-arduino` or `pio run -t upload` once so PlatformIO installs "
        "its uploader package."
    )


def _touch(port):
    """The 1200-bps touch itself. A port that vanishes here is the point."""
    try:
        import serial
    except ImportError:
        # pyserial ships with PlatformIO's own Python (`python -c "import serial"`
        # in the penv works, per the H0 tool transcript), so this means this script
        # is not running under that interpreter - not that the board is at fault.
        print(
            "nano_touch: pyserial is not importable from this environment, so the "
            "1200-bps touch cannot be issued and the upload below will most likely "
            "fail to find a device. Touch the port manually (or upload once from "
            "the Arduino IDE, which performs the touch itself), or run the upload "
            "with PlatformIO's own Python: `python -m platformio run -t upload`."
        )
        return False

    try:
        handle = serial.Serial(port, 1200)
    except Exception as exc:
        if isinstance(exc, PermissionError) or "permission denied" in str(exc).lower():
            print(
                "nano_touch: permission denied opening %s for the 1200-bps touch (%s). "
                "Check serial-port permissions / the official PlatformIO udev rules "
                "(docs/chromebook.md)." % (port, exc)
            )
            return False
        # Expected during teardown: the CDC port goes away while the board
        # resets. Reported because a *different* failure (another program
        # holding the port, or a missing tty) looks like this too.
        print("nano_touch: could not open %s for the 1200-bps touch: %s" % (port, exc))
        return False

    try:
        handle.dtr = False
        handle.rts = False
        time.sleep(0.2)
        handle.close()
    except Exception as exc:
        print("nano_touch: %s closed during the touch: %s" % (port, exc))
    return True


def _wait_for_bootloader():
    deadline = time.monotonic() + DFU_WAIT_TIMEOUT_S
    while time.monotonic() < deadline:
        status, _detail = probe_dfu()
        if status == DFU_STATUS_BOOTLOADER:
            return DFU_STATUS_BOOTLOADER
        if status == DFU_STATUS_ACCESS:
            return DFU_STATUS_ACCESS
        time.sleep(DFU_POLL_INTERVAL_S)
    return DFU_STATUS_UNAVAILABLE


def before_upload(target, source, env):  # noqa: ARG001 - SCons action signature
    """The pre-action on the `upload` target. Never raises: `dfu-util` is the judge."""
    if env.subst("$UPLOAD_PROTOCOL") != "dfu":
        return

    dfu_util = _dfu_util()
    status, detail = probe_dfu(dfu_util)
    usb_presence = (
        linux_usb_id_presence() if sys.platform.startswith("linux") else None
    )

    if status == DFU_STATUS_BOOTLOADER:
        print("nano_touch: bootloader already present; no touch needed")
        return
    if status == DFU_STATUS_MISSING:
        _missing_guidance()
        return
    if status == DFU_STATUS_INCOMPATIBLE:
        _incompatible_guidance(dfu_util or "?", detail)
        return
    if status == DFU_STATUS_ACCESS:
        _access_guidance(usb_presence, detail)
        return
    if usb_presence and usb_presence.get("bootloader"):
        print(
            "nano_touch: Linux reports a 2341:0374 Nano R4 bootloader device, "
            "but dfu-util did not list it as a DFU download target (%s). No "
            "application-mode serial port exists in bootloader mode, so no "
            "1200-bps touch is attempted." % (detail or "no output")
        )
        _access_guidance(usb_presence, detail)
        return

    port = _configured_port()
    if not port:
        if usb_presence and usb_presence.get("application"):
            print(
                "nano_touch: the Nano R4 application-mode USB device (2341:0074) "
                "is present, but no readable application serial port was found. "
                "On Linux check serial permissions / udev rules; on ChromeOS "
                "check that the USB device is passed through to the Linux "
                "container. No 1200-bps touch can be issued until the serial port "
                "is available."
            )
        else:
            print(
                "nano_touch: no application-mode serial port found to touch (no "
                "$UPLOAD_PORT and nothing matched the board's USB IDs). If the "
                "board is already in its bootloader this is expected; otherwise "
                "check the cable, the port, that the device is passed to Linux, "
                "and that no other program holds it."
            )
        return

    for attempt in range(1, TOUCH_ATTEMPTS + 1):
        print(
            "nano_touch: touching %s at 1200 bps (attempt %d/%d)"
            % (port, attempt, TOUCH_ATTEMPTS)
        )
        if not _touch(port):
            return
        wait_status = _wait_for_bootloader()
        if wait_status == DFU_STATUS_BOOTLOADER:
            print("nano_touch: bootloader present; uploading")
            return
        if wait_status == DFU_STATUS_ACCESS:
            _access_guidance(linux_usb_id_presence() if sys.platform.startswith("linux") else None)
            return

    print(
        "nano_touch: no DFU device appeared after %d touch attempt(s); continuing "
        "anyway so dfu-util reports the authoritative error.\n"
        "  If no VID_2341 device is present at all, the board may be in the state "
        "the first hardware session could not recover from by software (finding "
        "F-3): 'Unknown USB Device (Device Descriptor Request Failed)', "
        "USB\\VID_0000&PID_0002\\..., no COM port, dfu-util -l listing nothing. "
        "A physical USB power cycle recovered that board; no software path did.\n"
        "  If a VID_2341&PID_0374 device is present but dfu-util cannot use it, the "
        "device is not accessible to this user (Linux udev rules/permissions) or "
        "the bootloader driver is missing (Windows, finding F-2: run the signed "
        "driver package under the installed framework, renesas.inf / dpinst)."
        % TOUCH_ATTEMPTS
    )


def _attach():
    """Registers the pre-action, and says so loudly if it did not land."""
    # The second argument is only the label the upload prints; without it SCons
    # prints the function's own repr, which reads like an error to an operator.
    action = env.Action(before_upload, "Touch the port for the bootloader")  # noqa: F821
    nodes = env.AddPreAction("upload", action)  # noqa: F821
    # The node type is the check that matters: an `Alias` is the upload target
    # the platform declared, and a plain `Entry` is the stand-in node described
    # above, whose pre-action is never executed.
    if nodes and os.environ.get("NANO_TOUCH_REPORT"):
        print("nano_touch: attached the touch to a %s target" % type(nodes[0]).__name__)
    if not nodes or type(nodes[0]).__name__ != "Alias":
        print(
            "nano_touch: WARNING - the 1200-bps touch could not be attached to the "
            "upload target (got %s for 'upload'). The touch will NOT run, so the "
            "upload may fail with 'No DFU capable USB device available'. This "
            "script must be a `post:` extra script, so that the upload target "
            "already exists when it runs."
            % ([type(node).__name__ for node in nodes] or "no node",)
        )
        return


if env is not None:
    _attach()
