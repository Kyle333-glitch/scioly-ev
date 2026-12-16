import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import nano_upload_touch as touch  # noqa: E402


class FakeEnv:
    def __init__(self, protocol="dfu"):
        self.protocol = protocol
        self.options = {}

    def subst(self, value):
        if value == "$UPLOAD_PROTOCOL":
            return self.protocol
        if value == "$UPLOAD_PORT":
            return self.options.get("upload_port", "")
        return value

    def __contains__(self, key):
        return key == "BOARD" and "board" in self.options

    def BoardConfig(self):
        return self.options["board"]


class FakePort:
    def __init__(self, device, vid, pid):
        self.device = device
        self.vid = vid
        self.pid = pid


class NanoUploadTouchTests(unittest.TestCase):
    def test_find_dfu_util_windows_and_linux_layouts(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            self.assertIsNone(touch.find_dfu_util(None))
            self.assertIsNone(touch.find_dfu_util(root, windows=False))
            (root / "dfu-util").write_text("", encoding="utf-8")
            self.assertEqual(touch.find_dfu_util(root, windows=False), root / "dfu-util")
            (root / "dfu-util.exe").write_text("", encoding="utf-8")
            self.assertEqual(touch.find_dfu_util(root, windows=True), root / "dfu-util.exe")
            (root / "dfu-util").unlink()
            other = root / "other"
            other.mkdir()
            (other / "bin").mkdir()
            (other / "bin" / "dfu-util").write_text("", encoding="utf-8")
            self.assertEqual(touch.find_dfu_util(other, windows=False), other / "bin" / "dfu-util")

    def test_classify_dfu_listing(self):
        status, _ = touch.classify_dfu_listing(
            "Found DFU: [2341:0374] ver=0100, devnum=5", returncode=0
        )
        self.assertEqual(status, touch.DFU_STATUS_BOOTLOADER)
        status, _ = touch.classify_dfu_listing(
            "Found Runtime: [2341:0074] ver=0100", returncode=0
        )
        self.assertEqual(status, touch.DFU_STATUS_RUNTIME)
        status, _ = touch.classify_dfu_listing(
            "", "dfu-util: Cannot open DFU device 2341:0374: LIBUSB_ERROR_ACCESS", 1
        )
        self.assertEqual(status, touch.DFU_STATUS_ACCESS)
        status, _ = touch.classify_dfu_listing(
            "", "dfu-util: Cannot open DFU device 2341:0374: Permission denied", 1
        )
        self.assertEqual(status, touch.DFU_STATUS_ACCESS)
        status, _ = touch.classify_dfu_listing("", "Exec format error", 1)
        self.assertEqual(status, touch.DFU_STATUS_INCOMPATIBLE)
        status, _ = touch.classify_dfu_listing(
            "dfu-util 0.11\n", "", returncode=0
        )
        self.assertEqual(status, touch.DFU_STATUS_UNAVAILABLE)

    def test_linux_usb_id_presence(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            dev = root / "1-1"
            dev.mkdir()
            (dev / "idVendor").write_text("2341\n", encoding="utf-8")
            (dev / "idProduct").write_text("0374\n", encoding="utf-8")
            self.assertEqual(
                touch.linux_usb_id_presence(root),
                {"application": False, "bootloader": True},
            )
            (dev / "idProduct").write_text("0074\n", encoding="utf-8")
            self.assertEqual(
                touch.linux_usb_id_presence(root),
                {"application": True, "bootloader": False},
            )
            self.assertEqual(
                touch.linux_usb_id_presence(root / "missing"),
                {"application": False, "bootloader": False},
            )

    def test_find_serial_port_for_hwids(self):
        ports = [
            FakePort("/dev/ttyS0", None, None),
            FakePort("/dev/ttyACM1", 0x2341, 0x0074),
            FakePort("/dev/ttyACM0", 0x2341, 0x0074),
            FakePort("/dev/ttyUSB0", 0x1234, 0x5678),
        ]
        hwids = [["0x2341", "0x0074"], ["0x2341", "0x0374"]]
        self.assertEqual(
            touch.find_serial_port_for_hwids(hwids, ports), "/dev/ttyACM0"
        )
        self.assertEqual(touch.find_serial_port_for_hwids([], ports), "")

    def _run_before_upload(self, env, probe_status, probe_detail="", sysfs=None, port=""):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), \
            mock.patch.object(touch, "_dfu_util", return_value=Path("/fake/dfu-util")), \
            mock.patch.object(touch, "probe_dfu", return_value=(probe_status, probe_detail)), \
            mock.patch.object(touch, "linux_usb_id_presence", return_value=sysfs or {"application": False, "bootloader": False}), \
            mock.patch.object(touch, "_configured_port", return_value=port) as configured, \
            mock.patch.object(touch, "_touch", return_value=True) as touched, \
            mock.patch.object(touch, "_wait_for_bootloader", return_value=touch.DFU_STATUS_BOOTLOADER) as waited, \
            mock.patch.object(touch.sys, "platform", "linux"):
            touch.before_upload(None, None, env)
        return output.getvalue(), configured, touched, waited

    def test_bootloader_already_present_skips_serial_touch(self):
        text, configured, touched, waited = self._run_before_upload(
            FakeEnv(), touch.DFU_STATUS_BOOTLOADER
        )
        self.assertIn("bootloader already present; no touch needed", text)
        configured.assert_not_called()
        touched.assert_not_called()
        waited.assert_not_called()

    def test_permission_error_with_bootloader_usb_id_does_not_touch_serial(self):
        text, configured, touched, _ = self._run_before_upload(
            FakeEnv(),
            touch.DFU_STATUS_ACCESS,
            "LIBUSB_ERROR_ACCESS",
            {"application": False, "bootloader": True},
        )
        self.assertIn("already in bootloader mode", text)
        self.assertIn("lsusb showing the board is NOT proof", text)
        configured.assert_not_called()
        touched.assert_not_called()

    def test_sysfs_bootloader_without_dfu_listing_does_not_touch_serial(self):
        text, configured, touched, _ = self._run_before_upload(
            FakeEnv(),
            touch.DFU_STATUS_UNAVAILABLE,
            sysfs={"application": False, "bootloader": True},
        )
        self.assertIn("no 1200-bps touch is attempted", text)
        configured.assert_not_called()
        touched.assert_not_called()

    def test_runtime_mode_touches_serial_port_and_uploads(self):
        text, configured, touched, waited = self._run_before_upload(
            FakeEnv(),
            touch.DFU_STATUS_RUNTIME,
            sysfs={"application": True, "bootloader": False},
            port="/dev/ttyACM0",
        )
        self.assertIn("touching /dev/ttyACM0 at 1200 bps", text)
        self.assertIn("bootloader present; uploading", text)
        configured.assert_called_once()
        touched.assert_called_once_with("/dev/ttyACM0")
        waited.assert_called_once()

    def test_application_mode_without_serial_port_gives_guidance(self):
        text, configured, touched, _ = self._run_before_upload(
            FakeEnv(),
            touch.DFU_STATUS_RUNTIME,
            sysfs={"application": True, "bootloader": False},
            port="",
        )
        self.assertIn("no readable application serial port", text)
        self.assertIn("passed through to the Linux container", text)
        configured.assert_called_once()
        touched.assert_not_called()

    def test_non_dfu_protocol_does_nothing(self):
        text, configured, touched, _ = self._run_before_upload(
            FakeEnv(protocol="sam-ba"), touch.DFU_STATUS_BOOTLOADER
        )
        self.assertEqual(text, "")
        configured.assert_not_called()
        touched.assert_not_called()

    def test_missing_and_incompatible_guides(self):
        text, configured, touched, _ = self._run_before_upload(
            FakeEnv(), touch.DFU_STATUS_MISSING
        )
        self.assertIn("tool-dfuutil-arduino", text)
        configured.assert_not_called()
        touched.assert_not_called()
        text, configured, touched, _ = self._run_before_upload(
            FakeEnv(), touch.DFU_STATUS_INCOMPATIBLE, "Exec format error"
        )
        self.assertIn("cannot run on this host", text)
        configured.assert_not_called()
        touched.assert_not_called()


if __name__ == "__main__":
    unittest.main()
