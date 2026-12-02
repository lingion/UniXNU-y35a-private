from __future__ import annotations

import importlib.util
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-data-mount-v2.patch"
SPEC = importlib.util.spec_from_file_location(
    "verify_r208_fallback_v3_source",
    ROOT / "scripts/ci/verify_r208_fallback_v3_source.py",
)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


def resolver_text_from_patch() -> str:
    lines = PATCH.read_text().splitlines()
    start = next(index for index, line in enumerate(lines)
                 if line.startswith('+native_y35a_resolve_apfs_volume'))
    start = next(index for index in range(start, -1, -1)
                 if lines[index].startswith('+extern "C" int'))
    opening = next(index for index in range(start, len(lines)) if lines[index] == '+{')
    depth = 0
    end = None
    for index in range(opening, len(lines)):
        line = lines[index]
        if not line.startswith('+'):
            continue
        source = line[1:]
        depth += source.count('{')
        depth -= source.count('}')
        if depth == 0:
            end = index
            break
    if end is None:
        raise AssertionError("v2 resolver function body is not closed in patch")
    return "\n".join(line[1:] for line in lines[start:end + 1])


class DataResolverSourceContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.resolver = resolver_text_from_patch()

    def assert_resolver_rejected(self, source: str, expected: str):
        with self.assertRaisesRegex(SystemExit, expected):
            MODULE.check_data_resolver_source(source)

    def test_v2_patch_resolver_satisfies_contract(self):
        MODULE.check_data_resolver_source(self.resolver)

    def test_missing_iomedia_match_is_rejected(self):
        source = self.resolver.replace('IOService::serviceMatching("IOMedia")', "", 1)
        self.assert_resolver_rejected(source, r"serviceMatching\(\"IOMedia\"\)")

    def test_missing_uuid_property_match_is_rejected(self):
        source = self.resolver.replace(
            'matching->setObject(gIOPropertyMatchKey, properties)', "", 1)
        self.assert_resolver_rejected(source, r"gIOPropertyMatchKey, properties")

    def test_missing_matching_retain_is_rejected(self):
        source = self.resolver.replace("matching->retain();", "", 1)
        self.assert_resolver_rejected(source, "matching->retain")

    def test_missing_iomedia_meta_cast_is_rejected(self):
        source = self.resolver.replace('volume->metaCast("IOMedia")', "", 1)
        self.assert_resolver_rejected(source, r"metaCast\(\"IOMedia\"\)")

    def test_missing_exact_uuid_comparison_is_rejected(self):
        source = self.resolver.replace(
            'strcmp(volumeUUID->getCStringNoCopy(), uuid) != 0', "", 1)
        self.assert_resolver_rejected(source, r"strcmp\(volumeUUID->getCStringNoCopy\(\), uuid\) != 0")

    def test_missing_nonwhole_volume_guard_is_rejected(self):
        source = self.resolver.replace("volumeWhole != kOSBooleanFalse", "", 1)
        self.assert_resolver_rejected(source, r"volumeWhole != kOSBooleanFalse")

    def test_missing_apfs_content_guard_is_rejected(self):
        source = self.resolver.replace('"Apple_APFS"', '"Apple_HFS"', 1)
        self.assert_resolver_rejected(source, r'"Apple_APFS"')

    def test_missing_bounded_whole_media_walk_is_rejected(self):
        source = self.resolver.replace(
            "parent->getParentEntry(gIOServicePlane)", "", 1)
        self.assert_resolver_rejected(source, r"getParentEntry\(gIOServicePlane\)")

    def test_missing_whole_media_true_guard_is_rejected(self):
        source = self.resolver.replace("== kOSBooleanTrue", "== kOSBooleanFalse", 1)
        self.assert_resolver_rejected(source, r"== kOSBooleanTrue")

    def test_missing_bsd_minor_read_is_rejected(self):
        source = self.resolver.replace(
            'volume->getProperty(kIOBSDMinorKey)', 'volume->getProperty("MissingMinor")', 1)
        self.assert_resolver_rejected(source, "kIOBSDMinorKey")

    def test_negative_path_length_guard_is_rejected(self):
        source = self.resolver.replace("pathLength < 0", "pathLength < -1", 1)
        self.assert_resolver_rejected(source, r"pathLength < 0")

    def test_bsd_path_buffer_bound_is_rejected(self):
        source = self.resolver.replace(
            '(size_t)pathLength >= sizeof(bsdPath)', '(size_t)pathLength >= 0', 1)
        self.assert_resolver_rejected(source, r"pathLength >= sizeof\(bsdPath\)")

    def test_device_path_bound_is_rejected(self):
        source = self.resolver.replace(
            '(size_t)pathLength >= devicePathSize', '(size_t)pathLength >= 0', 1)
        self.assert_resolver_rejected(source, r"pathLength >= devicePathSize")

    def test_missing_nonzero_device_guard_is_rejected(self):
        source = self.resolver.replace("if (devMajor == 0 && devMinor == 0)", "if (false)", 1)
        self.assert_resolver_rejected(source, r"devMajor == 0 && devMinor == 0")

    def test_missing_makedev_nodev_guard_is_rejected(self):
        source = self.resolver.replace("if (selected == NODEV)", "if (false)", 1)
        self.assert_resolver_rejected(source, r"selected == NODEV")

    def test_v1_iouuid_matching_protocol_is_rejected_inside_resolver(self):
        source = self.resolver.replace(
            "return 1;\n}", "IOUUIDMatching();\n\treturn 1;\n}", 1)
        self.assert_resolver_rejected(source, "IOUUIDMatching")

    def test_v1_boot_uuid_publish_protocol_is_rejected_inside_resolver(self):
        source = self.resolver.replace(
            "return 1;\n}", 'publishResource("boot-uuid", nullptr);\n\treturn 1;\n}', 1)
        self.assert_resolver_rejected(source, r"publishResource\(\"boot-uuid\"")

    def test_v1_service_property_dereference_is_rejected_inside_resolver(self):
        source = self.resolver.replace(
            "return 1;\n}", 'service->getProperty("boot-uuid-media");\n\treturn 1;\n}', 1)
        self.assert_resolver_rejected(source, r"getProperty\(\"boot-uuid-media\"\)")


if __name__ == "__main__":
    unittest.main()
