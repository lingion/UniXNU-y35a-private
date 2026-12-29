"""Contract: the InputBundle producer emits what build-xnu-4903-native.py accepts."""
from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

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

    def test_button_sources_and_external_mask_codec(self):
        units = list(PRODUCER.compile_units())
        self.assertEqual([Path(source).name for _, source, _ in units], [
            "NativeQupI2c.cpp", "NativeHidDigitizer.cpp", "IOHIDDevice4903.cpp",
            "Y35aPhysicalKeys.cpp", "Y35aPhysButtonsGlue_v2.cpp",
        ])
        self.assertEqual(len({obj for _, _, obj in units}), len(units))
        for component, source, _ in units:
            self.assertEqual(PRODUCER.COMPONENTS[component]["files"].count(source), 1)
        files = PRODUCER.COMPONENTS["HidShim4903"]["files"]
        for header in ("y35a_m7_boot_mask_v2.h", "y35a_m7_probe_dispatch_v1.h"):
            self.assertIn("drivers/HidShim4903/" + header, files)
        with self.assertRaisesRegex(SystemExit, "defines AUX symbols"):
            PRODUCER.check_mask_linkage(Path("libQcomInput.a"), {"_y35a_m7_parse_v2"}, {})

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
            with mock.patch.object(CONSUMER, "input_archive_defined_symbols",
                                   return_value=set(PRODUCER.REQUIRED_SYMBOLS)):
                data = CONSUMER.validate_input_driver_manifest(
                    manifest, [bundle / "libQcomInput.a"])
            self.assertIn("_native_hid_event_service_started", data["effective_required_symbols"])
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

    def test_phaseb_closure_and_symbol(self):
        files = PRODUCER.COMPONENTS["HidShim4903"]["files"]
        for rel in ("drivers/HidShim4903/HidEventCore.h",
                    "drivers/HidShim4903/HidShimEventService.h",
                    "drivers/HidShim4903/HidShimEventService.cpp"):
            self.assertIn(rel, files)
        self.assertIn("_native_hid_event_service_started", PRODUCER.REQUIRED_SYMBOLS)
        self.assertIn("_native_hid_event_service_started", CONSUMER.INPUT_DRIVER_REQUIRED_SYMBOLS)
        entry = (ROOT / PRODUCER.COMPONENTS["HidShim4903"]["entry"]).read_text()
        self.assertIn('#include "HidShimEventService.cpp"', entry)
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaisesRegex(SystemExit, "_native_hid_event_service_started"):
                PRODUCER.build_manifest(fake_archive(Path(d)), PRODUCER.source_closure(ROOT),
                                        symbols={"_native_qup_i2c_started",
                                                 "_native_hid_digitizer_started",
                                                 "_native_hid_shim_started"})

    def test_workflow_runs_phaseb_suite(self):
        self.assertIn("drivers/HidShim4903/Test/hid_phaseb_host.cpp", WORKFLOW.read_text())

    def test_phasec_wire12_closure_and_suite(self):
        self.assertIn("drivers/HidShim4903/HidEventWire12.h",
                      PRODUCER.COMPONENTS["HidShim4903"]["files"])
        rels = {r["path"] for r in PRODUCER.source_closure(ROOT)}
        self.assertIn("drivers/HidShim4903/HidEventWire12.h", rels)
        self.assertIn("drivers/HidShim4903/Test/hid_wire12_host.cpp", WORKFLOW.read_text())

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


BASELINE = sorted(CONSUMER.INPUT_DRIVER_BASELINE_SYMBOLS)
PHASEB = "_native_hid_event_service_started"


def packaged(directory: Path, required=None) -> tuple[Path, Path]:
    out = directory / "out"
    PRODUCER.main(["package", "--repo-root", str(ROOT), "--archive", str(fake_archive(directory)),
                   "--output", str(out), "--assume-symbols", *PRODUCER.REQUIRED_SYMBOLS])
    manifest = out / "InputBundle/driver-bundle.json"
    if required is not None:
        data = json.loads(manifest.read_text())
        data["required_symbols"] = required
        manifest.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
    return manifest, out / "InputBundle/libQcomInput.a"


class InputPhaseBCompatibilityContract(unittest.TestCase):
    """Commit-A M7 (Phase-A pinned bundle) stays valid; Phase-B is enforced fail-closed."""

    def test_baseline_symbols_are_phase_a_triple(self):
        self.assertEqual(BASELINE, ["_native_hid_digitizer_started", "_native_hid_shim_started",
                                    "_native_qup_i2c_started"])
        self.assertEqual(CONSUMER.INPUT_DRIVER_PHASEB_SYMBOLS, frozenset({PHASEB}))

    def test_phase_a_bundle_passes_without_nm(self):
        with tempfile.TemporaryDirectory() as d:
            manifest, archive = packaged(Path(d), BASELINE)
            with mock.patch.object(CONSUMER, "input_archive_defined_symbols",
                                   side_effect=AssertionError("nm must not run")):
                data = CONSUMER.validate_input_driver_manifest(manifest, [archive])
            self.assertEqual(data["effective_required_symbols"], BASELINE)

    def test_phase_a_bundle_missing_baseline_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            manifest, archive = packaged(Path(d), BASELINE[:2])
            with self.assertRaisesRegex(SystemExit, "baseline missing"):
                CONSUMER.validate_input_driver_manifest(manifest, [archive])

    def test_unknown_symbol_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            manifest, archive = packaged(Path(d), sorted(BASELINE + ["_bogus"]))
            with self.assertRaisesRegex(SystemExit, "unknown symbols"):
                CONSUMER.validate_input_driver_manifest(manifest, [archive])

    def test_phase_b_bundle_fails_closed_when_archive_lacks_symbol(self):
        with tempfile.TemporaryDirectory() as d:
            manifest, archive = packaged(Path(d))
            with mock.patch.object(CONSUMER, "input_archive_defined_symbols",
                                   return_value=set(BASELINE)):
                with self.assertRaisesRegex(SystemExit, PHASEB):
                    CONSUMER.validate_input_driver_manifest(manifest, [archive])

    def test_require_phaseb_flag_rejects_phase_a_bundle(self):
        with tempfile.TemporaryDirectory() as d:
            manifest, archive = packaged(Path(d), BASELINE)
            with mock.patch.object(CONSUMER, "input_archive_defined_symbols",
                                   return_value=set(BASELINE)):
                with self.assertRaisesRegex(SystemExit, PHASEB):
                    CONSUMER.validate_input_driver_manifest(manifest, [archive],
                                                            require_phaseb=True)
            with mock.patch.object(CONSUMER, "input_archive_defined_symbols",
                                   return_value=set(BASELINE) | {PHASEB}):
                data = CONSUMER.validate_input_driver_manifest(manifest, [archive],
                                                               require_phaseb=True)
            self.assertIn(PHASEB, data["effective_required_symbols"])

    def test_require_phaseb_needs_manifest(self):
        with self.assertRaisesRegex(SystemExit, "requires --input-driver-manifest"):
            CONSUMER.load_input_driver_integration([], None, require_phaseb=True)
