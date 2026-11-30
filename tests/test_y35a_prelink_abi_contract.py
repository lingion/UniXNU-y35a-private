from __future__ import annotations

import hashlib
import json
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-prelink-abi-v1.patch"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-fallback-v3.json"


class Y35APrelinkAbiContractTests(unittest.TestCase):
    def test_prelink_abi_is_bound_to_the_ordered_source_patch(self):
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads(PROVENANCE.read_text())
        expected = {
            "version": 1,
            "symbols": [
                "_kalloc_sparse_prelink_index_version",
                "_native_prelink_security_init_version",
            ],
            "patch": "patches/xnu/native-y35a-prelink-abi-v1.patch",
            "patch_sha256": hashlib.sha256(PATCH.read_bytes()).hexdigest(),
            "status": "source-bound-native-gate",
        }
        self.assertEqual(manifest["prelink_abi"], expected)
        self.assertEqual(provenance["prelink_abi"], expected)
        entries = [item for item in manifest["patches"] if item["path"] == expected["patch"]]
        self.assertEqual(entries, [{
            "order": 5,
            "path": expected["patch"],
            "sha256": expected["patch_sha256"],
            "target_tree": "xnu-source",
        }])

    def test_patch_exports_both_version_words_and_keeps_them_live(self):
        patch = PATCH.read_text()
        self.assertIn('__attribute__((used, visibility("default")))', patch)
        self.assertIn("const volatile uint32_t kalloc_sparse_prelink_index_version = 1;", patch)
        self.assertIn("const volatile uint32_t native_prelink_security_init_version = 1;", patch)


if __name__ == "__main__":
    unittest.main()
