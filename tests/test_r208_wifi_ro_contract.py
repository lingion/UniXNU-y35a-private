#!/usr/bin/env python3
"""No mocks: regression checks for authentic XNU header dependencies."""
import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "wifi_validation", ROOT / "scripts/ci/validate_r208_wifi_ro.py")
VALIDATOR = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(VALIDATOR)


class HeaderProvenanceTests(unittest.TestCase):
    XNU = Path("/pinned-xnu")
    REAL = ("out.o: /pinned-xnu/iokit/IOKit/IOService.h "
            "/pinned-xnu/iokit/IOKit/IOUserClient.h "
            "/generated/mach/mach_host.h")

    def test_production_contract(self):
        records = VALIDATOR.source_contract(ROOT)
        self.assertEqual(len(records), 12)
        self.assertTrue({
            'drivers/wcnss/y35a_wcnss_dxe_pil_regs_v2_v144.h',
            'drivers/QcomWcnssWifi/y35a_wcnss_wifi_stage3_sm_v1.h',
            'drivers/QcomWcnssWifi/y35a_wcnss_mdt_parse_v1.h',
        }.issubset({record['path'] for record in records}))

    def test_real_headers_accepted(self):
        VALIDATOR.check_dependencies(self.REAL, self.XNU)

    def test_missing_real_user_client_refused(self):
        with self.assertRaisesRegex(RuntimeError, "IOUserClient"):
            VALIDATOR.check_dependencies(
                self.REAL.replace("/pinned-xnu/iokit/IOKit/IOUserClient.h", ""), self.XNU)

    def test_sdk_mach_fallback_refused(self):
        with self.assertRaisesRegex(RuntimeError, "SDK Mach"):
            VALIDATOR.check_dependencies(self.REAL +
                " /Xcode/SDKs/iPhoneOS16.4.sdk/usr/include/mach/mach_host.h", self.XNU)

    def test_sdk_iokit_refused(self):
        with self.assertRaisesRegex(RuntimeError, "IOKit"):
            VALIDATOR.check_dependencies(self.REAL +
                " /Xcode/SDKs/MacOSX13.3.sdk/System/Library/Frameworks/Kernel.framework/Headers/IOKit/IOService.h",
                self.XNU)

    def test_replacement_iokit_refused(self):
        with self.assertRaisesRegex(RuntimeError, "replacement"):
            VALIDATOR.check_dependencies(self.REAL + " /local/mock_iokit/IOKit/IOService.h", self.XNU)


class WcnssPersonalityPatchTests(unittest.TestCase):
    PATCH = ROOT / "patches/xnu/0014-qcom-wcnss-wifi-personality.patch"
    CONTEXT = (
        '    "     \'IOMatchCategory\' = KimitkCameraRoDevice;"\n'
        '    "     \'IOProbeScore\'    = 1000:32;"\n'
        '    "   },"\n'
        "#endif\n"
        '    "   {"\n'
        '    "     \'IOClass\'         = IOPanicPlatform;"\n'
    )

    def test_patch_declares_wcnss_personality(self):
        self.assertTrue(self.PATCH.is_file(), f"missing {self.PATCH}")
        text = self.PATCH.read_text()
        self.assertIn("#if defined(XNU_NATIVE_WCNSS_WIFI) && XNU_NATIVE_WCNSS_WIFI", text)
        self.assertIn("'IOClass'         = QcomWcnssRoDevice;", text)
        self.assertIn("'IOMatchCategory' = QcomWcnssRoDevice;", text)
        self.assertNotIn("IOPanicPlatformLegacy", text.split("--- a/iokit/KernelConfigTables.cpp", 1)[1])

    def test_patch_chains_after_camera_0015(self):
        """The hunk is anchored on the 0015 camera block, so it must apply after 0015."""
        if not self.PATCH.is_file():
            self.fail(f"missing {self.PATCH}")
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / "iokit/KernelConfigTables.cpp"
            target.parent.mkdir(parents=True)
            target.write_text(
                "".join(f"// pad line {i}\n" for i in range(1, 156)) + self.CONTEXT)
            ok = subprocess.run(["git", "apply", "--check", str(self.PATCH)],
                                cwd=tmp, capture_output=True, text=True)
            self.assertEqual(ok.returncode, 0, ok.stderr)
            # Negative control: without the 0015 camera block the hunk must not apply.
            target.write_text(
                "".join(f"// pad line {i}\n" for i in range(1, 156))
                + '    "     \'IOClass\'         = IOPanicPlatform;"\n')
            bad = subprocess.run(["git", "apply", "--check", str(self.PATCH)],
                                 cwd=tmp, capture_output=True, text=True)
            self.assertNotEqual(bad.returncode, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
