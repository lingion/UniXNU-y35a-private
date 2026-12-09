"""Contract: exp-31 vendor slices are bound into the fallback-v3 chain.

Locks the manifest wiring itself (design step 3, renumbered after the
exp-30 instrumentation patch took chain order 35):
  - minicrypto at order 36, HFS root at order 37, each exactly once in
    BOTH the native manifest and the source provenance, with the sha256
    of the checked-in patch bytes;
  - build.flags carries the two activation switches that the builder
    translates into -DXNU_NATIVE_MINICRYPTO=1 / -DXNU_NATIVE_HFS=1;
  - native_inputs pins the two upstream source commits, and the vendor
    scripts derive from exactly those pins (no second truth source);
  - the provenance hash closure still holds after the edit:
    manifest.source_provenance_sha256 == sha256(provenance file), both
    files in canonical two-space JSON.
"""
import hashlib
import importlib.util
import json
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"


def load_module(name: str, rel: str):
    spec = importlib.util.spec_from_file_location(name, ROOT / rel)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class VendorManifestBinding(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.manifest = json.loads(MANIFEST.read_text())
        cls.provenance = json.loads(
            (ROOT / cls.manifest["source_provenance"]).read_text())

    def entry(self, patches, path):
        matches = [p for p in patches if p.get("path") == path]
        self.assertEqual(len(matches), 1, f"{path} must appear exactly once")
        return matches[0]

    def test_minicrypto_bound_at_order_36_with_real_patch_sha(self):
        rel = "patches/xnu/native-y35a-minicrypto-v1.patch"
        digest = hashlib.sha256((ROOT / rel).read_bytes()).hexdigest()
        for patches in (self.manifest["patches"], self.provenance["patches"]):
            e = self.entry(patches, rel)
            self.assertEqual(e["order"], 36)
            self.assertEqual(e["target_tree"], "xnu-source")
            self.assertEqual(e["sha256"], digest)

    def test_hfs_bound_at_order_37_with_real_patch_sha(self):
        rel = "patches/xnu/native-y35a-hfs-root-v1.patch"
        digest = hashlib.sha256((ROOT / rel).read_bytes()).hexdigest()
        for patches in (self.manifest["patches"], self.provenance["patches"]):
            e = self.entry(patches, rel)
            self.assertEqual(e["order"], 37)
            self.assertEqual(e["target_tree"], "xnu-source")
            self.assertEqual(e["sha256"], digest)

    def test_patch_orders_are_contiguous_indices(self):
        for patches in (self.manifest["patches"], self.provenance["patches"]):
            for index, item in enumerate(patches):
                self.assertEqual(item["order"], index)

    def test_activation_flags_present_in_build_flags(self):
        flags = self.manifest["build"]["flags"]
        self.assertIn("--native-minicrypto", flags)
        self.assertIn("--native-hfs", flags)

    def test_source_pins_match_vendor_script_constants(self):
        mc = load_module("vendor_minicrypto", "scripts/ci/vendor_minicrypto.py")
        hfs = load_module("vendor_hfs_core", "scripts/ci/vendor_hfs_core.py")
        ni = self.manifest["native_inputs"]
        self.assertEqual(ni["minicrypto_source_commit"], mc.MINICRYPTO_SOURCE_COMMIT)
        self.assertEqual(ni["hfs_source_commit"], hfs.HFS_SOURCE_COMMIT)
        # provenance carries the same pins (validate_native_provenance
        # compares the mapped commit sets).
        nic = self.provenance["native_input_commits"]
        self.assertEqual(nic["minicrypto"], mc.MINICRYPTO_SOURCE_COMMIT)
        self.assertEqual(nic["hfs"], hfs.HFS_SOURCE_COMMIT)

    def test_provenance_hash_closure_holds(self):
        raw = (ROOT / self.manifest["source_provenance"]).read_bytes()
        self.assertEqual(
            self.manifest["source_provenance_sha256"],
            hashlib.sha256(raw).hexdigest())
        for path in (MANIFEST, ROOT / self.manifest["source_provenance"]):
            text = path.read_text()
            self.assertEqual(json.dumps(json.loads(text), indent=2) + "\n", text,
                             f"canonical two-space JSON required: {path}")


if __name__ == "__main__":
    unittest.main()