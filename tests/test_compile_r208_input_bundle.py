"""Contract: the InputBundle producer emits what build-xnu-4903-native.py accepts."""
from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def load(name: str, rel: str):
    spec = importlib.util.spec_from_file_location(name, ROOT / rel)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


PRODUCER = load("compile_r208_input_bundle", "scripts/ci/compile_r208_input_bundle.py")
CONSUMER = load("build_xnu_4903_native_input", "scripts/build-xnu-4903-native.py")
WORKFLOW = ROOT / ".github/workflows/r208-input-validation.yml"
FROZEN = ROOT / ".github/workflows/r208-tf-validation.yml"


def fake_archive(directory: Path) -> Path:
    archive = directory / "libQcomInput.a"
    archive.write_bytes(b"!<arch>\n")
    return archive


class InputBundleProducerContract(unittest.TestCase):
    def test_constants_match_consumer(self):
        self.assertEqual(list(PRODUCER.COMPONENTS), CONSUMER.INPUT_DRIVER_COMPONENTS)
        self.assertEqual(PRODUCER.ROLE, CONSUMER.INPUT_DRIVER_ROLE)
        self.assertEqual(PRODUCER.REQUIRED_SYMBOLS, sorted(CONSUMER.INPUT_DRIVER_REQUIRED_SYMBOLS))
        self.assertEqual(PRODUCER.XNU_COMMIT, CONSUMER.XNU_COMMIT)

    def test_source_closure_complete_and_hashed(self):
        records = PRODUCER.source_closure(ROOT)
        self.assertEqual({r["component"] for r in records}, set(PRODUCER.COMPONENTS))
        for record in records:
            self.assertEqual(record["sha256"], PRODUCER.sha256(ROOT / record["path"]))

    def test_source_closure_fails_closed(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaisesRegex(SystemExit, "closure incomplete"):
                PRODUCER.source_closure(Path(d))

    def test_package_output_passes_consumer_validator(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "out"
            archive = fake_archive(Path(d))
            rc = PRODUCER.main(["package", "--repo-root", str(ROOT), "--archive", str(archive),
                                "--output", str(out), "--assume-symbols",
                                *PRODUCER.REQUIRED_SYMBOLS])
            self.assertEqual(rc, 0)
            bundle = out / "InputBundle"
            manifest = bundle / "driver-bundle.json"
            data = CONSUMER.validate_input_driver_manifest(manifest, [bundle / "libQcomInput.a"])
            self.assertEqual(data["integration"]["role"], "touch-input")
            self.assertTrue(data["integration"]["force_load"])
            # Deterministic: re-packaging yields identical bytes.
            first = manifest.read_bytes()
            PRODUCER.main(["package", "--repo-root", str(ROOT), "--archive", str(archive),
                           "--output", str(out), "--assume-symbols", *PRODUCER.REQUIRED_SYMBOLS])
            self.assertEqual(first, manifest.read_bytes())

    def test_package_rejects_missing_symbol_and_bad_archive(self):
        with tempfile.TemporaryDirectory() as d:
            archive = fake_archive(Path(d))
            sources = PRODUCER.source_closure(ROOT)
            with self.assertRaisesRegex(SystemExit, "_native_hid_shim_started"):
                PRODUCER.build_manifest(archive, sources, symbols={"_native_qup_i2c_started",
                                                                   "_native_hid_digitizer_started"})
            archive.write_bytes(b"not-ar")
            with self.assertRaisesRegex(SystemExit, "not an ar archive"):
                PRODUCER.build_manifest(archive, sources, symbols=set(PRODUCER.REQUIRED_SYMBOLS))
            wrong = Path(d) / "libQcomStorage.a"
            wrong.write_bytes(b"!<arch>\n")
            with self.assertRaisesRegex(SystemExit, "must be named"):
                PRODUCER.build_manifest(wrong, sources, symbols=set(PRODUCER.REQUIRED_SYMBOLS))

    def test_tampered_archive_rejected_by_consumer(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "out"
            PRODUCER.main(["package", "--repo-root", str(ROOT), "--archive",
                           str(fake_archive(Path(d))), "--output", str(out),
                           "--assume-symbols", *PRODUCER.REQUIRED_SYMBOLS])
            target = out / "InputBundle/libQcomInput.a"
            target.write_bytes(b"!<arch>\nX")
            with self.assertRaisesRegex(SystemExit, "do not match"):
                CONSUMER.validate_input_driver_manifest(
                    out / "InputBundle/driver-bundle.json", [target])

    def test_workflow_watches_input_paths_and_frozen_workflow_untouched(self):
        text = WORKFLOW.read_text()
        for path in ("drivers/QcomQupI2c/**", "drivers/QcomTouch/**", "drivers/HidShim4903/**",
                     "scripts/ci/compile_r208_input_bundle.py",
                     "tests/test_compile_r208_input_bundle.py",
                     "scripts/build-xnu-4903-native.py"):
            self.assertIn(f"'{path}'", text)
        self.assertIn("compile_r208_input_bundle.py compile", text)
        self.assertNotIn("compile_r208_input_bundle", FROZEN.read_text())


if __name__ == "__main__":
    unittest.main()
