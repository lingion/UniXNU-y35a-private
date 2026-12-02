from __future__ import annotations

import importlib.util
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-data-mount-v1.patch"
SPEC = importlib.util.spec_from_file_location(
    "verify_r208_fallback_v3_source",
    ROOT / "scripts/ci/verify_r208_fallback_v3_source.py",
)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


def resolver_text_from_patch() -> str:
    patch_lines = PATCH.read_text().splitlines()
    start = next(
        index for index, line in enumerate(patch_lines)
        if line.startswith('+extern "C" int')
    )
    end = next(
        index for index in range(start, len(patch_lines))
        if patch_lines[index] == "+#endif"
    )
    return "\n".join(line[1:] for line in patch_lines[start:end + 1])


class DataResolverSourceContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.resolver = resolver_text_from_patch()

    def assert_resolver_rejected(self, source: str, expected: str):
        with self.assertRaisesRegex(SystemExit, expected):
            MODULE.check_data_resolver_source(source)

    def test_patch_resolver_satisfies_contract(self):
        MODULE.check_data_resolver_source(self.resolver)

    def test_missing_whole_property_check_is_rejected(self):
        source = self.resolver.replace('volume->getProperty("Whole")', "", 1)
        self.assert_resolver_rejected(source, r"volume->getProperty\(\"Whole\"\)")

    def test_removed_volume_whole_comparison_is_rejected(self):
        source = self.resolver.replace("volumeWhole != kOSBooleanFalse", "", 1)
        self.assert_resolver_rejected(source, r"volumeWhole != kOSBooleanFalse")

    def test_uuid_is_not_compared_to_parameter_is_rejected(self):
        source = self.resolver.replace(
            "strcmp(volumeUUID->getCStringNoCopy(), uuid) != 0", "", 1)
        self.assert_resolver_rejected(source, r"strcmp\(volumeUUID->getCStringNoCopy\(\), uuid\) != 0")

    def test_missing_parent_chain_walk_is_rejected(self):
        source = self.resolver.replace("parent->getParentEntry(gIOServicePlane)", "", 1)
        self.assert_resolver_rejected(source, r"parent->getParentEntry\(gIOServicePlane\)")

    def test_missing_found_whole_media_guard_is_rejected(self):
        source = self.resolver.replace("foundWholeMedia", "missingWholeMedia")
        self.assert_resolver_rejected(source, "foundWholeMedia")

    def test_non_apfs_content_is_rejected(self):
        source = self.resolver.replace('"Apple_APFS"', '"Apple_HFS"', 1)
        self.assert_resolver_rejected(source, r'"Apple_APFS"')

    def test_iomedia_header_dependency_is_rejected(self):
        source = self.resolver + "\n#include <IOKit/storage/IOMedia.h>\n"
        self.assert_resolver_rejected(source, r"IOKit/storage/IOMedia\.h")

    def test_iomedia_dynamic_cast_is_rejected(self):
        source = self.resolver + "\nOSDynamicCast(IOMedia, media);\n"
        self.assert_resolver_rejected(source, r"OSDynamicCast\(IOMedia")

    def test_is_whole_call_is_rejected(self):
        source = self.resolver + "\nmedia->isWhole();\n"
        self.assert_resolver_rejected(source, r"->isWhole\(\)")


if __name__ == "__main__":
    unittest.main()
