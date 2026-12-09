from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "verify_r208_native_kernel", ROOT / "scripts/ci/verify_r208_native_kernel.py")
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


def make_bsd_ar_archive(member_name: str, member_payload: bytes) -> tuple[bytes, dict]:
    embedded_name = member_name.encode("utf-8").ljust(20, b"\0")
    record = embedded_name + member_payload
    name_field = f"#1/{len(embedded_name)}".encode("ascii").ljust(16, b" ")
    header = (name_field + b"0".ljust(12, b" ") + b"0".ljust(6, b" ")
              + b"0".ljust(6, b" ") + b"100644".ljust(8, b" ")
              + str(len(record)).encode("ascii").ljust(10, b" ") + b"`\n")
    archive = b"!<arch>\n" + header + record + (b"\n" if len(record) & 1 else b"")
    metadata = {
        "name_format": "bsd-extended",
        "embedded_name_bytes": len(embedded_name),
        "declared_member_size": len(record),
        "raw_member_payload_size": len(member_payload),
        "policy": "bsd-extended-odd-member-terminal-lf-v1",
        "normalized_payload_size": len(member_payload) - 1,
        "trimmed_padding_hex": "0a",
    }
    return archive, metadata


def make_short_ar_archive(member_name: str, payload: bytes) -> bytes:
    name_field = (member_name + "/").encode("ascii").ljust(16, b" ")
    header = (name_field + b"0".ljust(12, b" ") + b"0".ljust(6, b" ")
              + b"0".ljust(6, b" ") + b"100644".ljust(8, b" ")
              + str(len(payload)).encode("ascii").ljust(10, b" ") + b"`\n")
    return b"!<arch>\n" + header + payload + (b"\n" if len(payload) & 1 else b"")


class R208NativeKernelGateTests(unittest.TestCase):
    def test_apfs_preroot_link_gate_requires_every_provider_witness_symbol(self):
        required = [
            "_native_apfs_preroot_load_status",
            "_native_apfs_preroot_match_count",
            "_native_apfs_preroot_root_capable",
            "_native_apfs_preroot_required",
        ]
        self.assertEqual(MODULE.require_apfs_preroot_symbols(required, set(required)),
                         required)
        with self.assertRaisesRegex(ValueError, "missing APFS pre-root provider symbols"):
            MODULE.require_apfs_preroot_symbols(required, set(required[:-1]))

    def test_staged_patch_binding_accepts_ordered_input_prefix(self):
        self.assertTrue(MODULE.staged_patch_matches(
            "/run/inputs/06-native-y35a-phase-a-amfi-pid1.patch",
            "patches/xnu/native-y35a-phase-a-amfi-pid1.patch"))
        self.assertTrue(MODULE.staged_patch_matches(
            "/run/inputs/native-y35a-phase-a-amfi-pid1.patch",
            "patches/xnu/native-y35a-phase-a-amfi-pid1.patch"))
        self.assertFalse(MODULE.staged_patch_matches(
            "/run/inputs/06-native-y35a-phase-a-amfi-pid1.patch",
            "patches/xnu/native-y35a-phase-a-amfi-pid1.patch".replace(
                "phase-a-amfi", "phase-b-amfi")))

    def test_ar_member_normalization_is_exact_or_one_bound_bsd_lf_byte(self):
        with tempfile.TemporaryDirectory() as temp:
            archive_path = Path(temp) / "libQcomStorage.a"
            short_payload = b"ordinary member bytes"
            archive_path.write_bytes(make_short_ar_archive("QcomStorage.o", short_payload))
            normalized, exact_record = MODULE.normalize_ar_member_payload(
                archive_path, "QcomStorage.o", short_payload, len(short_payload),
                hashlib.sha256(short_payload).hexdigest())
            self.assertEqual(normalized, short_payload)
            self.assertEqual(exact_record["policy"], "exact")
            self.assertEqual(exact_record["trimmed_padding_hex"], "")

            expected = b"linked object payload!!"
            self.assertEqual(len(expected) % 2, 1)
            archive, metadata = make_bsd_ar_archive("QcomStorage.o", expected + b"\n")
            archive_path.write_bytes(archive)

            normalized, record = MODULE.normalize_ar_member_payload(
                archive_path, "QcomStorage.o", expected + b"\n", len(expected),
                hashlib.sha256(expected).hexdigest())
            self.assertEqual(normalized, expected)
            self.assertEqual(record, metadata)

            with self.assertRaisesRegex(ValueError, "must be exactly"):
                MODULE.normalize_ar_member_payload(
                    archive_path, "QcomStorage.o/", expected + b"\n", len(expected),
                    hashlib.sha256(expected).hexdigest())
            with self.assertRaisesRegex(ValueError, "raw archive member record"):
                MODULE.normalize_ar_member_payload(
                    archive_path, "QcomStorage.o", expected + b"\n\0", len(expected),
                    hashlib.sha256(expected).hexdigest())

            hidden_suffix = bytearray(archive)
            hidden_suffix[68:88] = b"QcomStorage.o\0evil".ljust(20, b"\0")
            archive_path.write_bytes(hidden_suffix)
            with self.assertRaisesRegex(ValueError, "BSD ar member name padding"):
                MODULE.normalize_ar_member_payload(
                    archive_path, "QcomStorage.o", expected + b"\n", len(expected),
                    hashlib.sha256(expected).hexdigest())

            slash_alias = bytearray(archive)
            slash_alias[68:88] = b"QcomStorage.o//".ljust(20, b"\0")
            archive_path.write_bytes(slash_alias)
            with self.assertRaisesRegex(ValueError, "exactly one QcomStorage.o record"):
                MODULE.normalize_ar_member_payload(
                    archive_path, "QcomStorage.o", expected + b"\n", len(expected),
                    hashlib.sha256(expected).hexdigest())

            negative_size = bytearray(archive)
            negative_size[56:66] = b"-60".ljust(10, b" ")
            archive_path.write_bytes(negative_size)
            with self.assertRaisesRegex(ValueError, "invalid ar member size"):
                MODULE.normalize_ar_member_payload(
                    archive_path, "QcomStorage.o", expected + b"\n", len(expected),
                    hashlib.sha256(expected).hexdigest())

            even = b"even-sized objects"
            self.assertEqual(len(even) % 2, 0)
            archive_path.write_bytes(make_bsd_ar_archive("QcomStorage.o", even + b"\n")[0])
            with self.assertRaisesRegex(ValueError, "pinned BSD ar odd-member terminal-LF rule"):
                MODULE.normalize_ar_member_payload(
                    archive_path, "QcomStorage.o", even + b"\n", len(even),
                    hashlib.sha256(even).hexdigest())

    def test_rejects_kernel_built_from_a_non_unified_storage_archive(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            kernel = root / "kernel.macho"
            kernel.write_bytes(b"linked kernel fixture")
            staged = root / "run/src"
            table = staged / "iokit/KernelConfigTables.cpp"
            table.parent.mkdir(parents=True)
            table.write_text("NativeSdcard NativeSdcc\n")
            (staged / "kernel-source.c").write_text("source")
            diff = root / "run/inputs/staged-source-compatibility.diff"
            diff.parent.mkdir(parents=True)
            diff.write_bytes(b"compat diff")
            archive = root / "StorageBundle/libQcomStorage.a"
            archive.parent.mkdir(parents=True)
            archive.write_bytes(b"unified storage archive")
            drivers = [
                {"order": 0, "component": "QcomSdcard", "role": "tf-storage",
                 "required_symbols": ["_native_sdcard_probe_bound", "_native_sdcard_ready",
                                      "_native_sdcard_started"], "force_load": True},
                {"order": 1, "component": "QcomSdcc", "role": "userdata-window",
                 "required_symbols": ["_native_sdcc_probe_bound", "_native_sdcc_started",
                                      "_native_sdcc_store_attached"], "force_load": True},
            ]
            bundle = {"drivers": drivers,
                      "archive": {"path": "StorageBundle/libQcomStorage.a",
                                  "name": "libQcomStorage.a",
                                  "sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
                                  "size": archive.stat().st_size}}
            manifest = root / "driver-bundle.json"
            manifest.write_text(json.dumps(bundle))
            provenance = root / "run/build-provenance.json"
            provenance.write_text(json.dumps({
                "run_root": str(root / "run"), "status": "complete",
                "source_identity": {"commit": "494ffe1c29d37ca720c37328feb83069c9641b67"},
                "build_profile": {"y35a_a53": True, "phase_a_amfi": False,
                                  "y35a_storage_fallback": False,
                                  "other_cflags": ["-DXNU_Y35A_A53=1",
                                                   "-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"]},
                "staged_inputs": {
                    "source_tree_after_compatibility_sha256": MODULE.tree_sha256(staged),
                    "source_compatibility_diff": {"sha256": hashlib.sha256(diff.read_bytes()).hexdigest(),
                                                   "bytes": diff.stat().st_size},
                },
                "steps": [{"name": name, "status": "passed", "exit_code": 0}
                          for name in ("installhdrs", "build")],
                "kernel_artifact": {"sha256": hashlib.sha256(kernel.read_bytes()).hexdigest(),
                                    "bytes": kernel.stat().st_size},
                "driver_integration": {
                    "status": "passed", "archive_sha256": bundle["archive"]["sha256"],
                    "components": ["QcomSdcard", "QcomSdcc"],
                    "drivers": [{"component": item["component"], "role": item["role"],
                                 "archive_sha256": bundle["archive"]["sha256"],
                                 "force_load": True, "status": "passed", "missing_symbols": [],
                                 "required_symbols": item["required_symbols"]}
                                for item in drivers],
                },
                "inputs": {"source_diff": [],
                           "driver_archives": [{
                               "path": "inputs/archives/libQcomSdcard.a",
                               "sha256": bundle["archive"]["sha256"]}],
                           "driver_manifest": {"sha256": hashlib.sha256(manifest.read_bytes()).hexdigest()}},
            }))
            symbols = {symbol for item in drivers for symbol in item["required_symbols"]}
            with mock.patch.object(MODULE, "parse_macho", return_value={
                    "base": 0xfffffff007004000, "entry": 0xfffffff007004100}), \
                 mock.patch.object(MODULE.subprocess, "run", return_value=mock.Mock(
                     returncode=0, stdout="", stderr="")):
                with self.assertRaisesRegex(
                        ValueError, "storage archive other than the bound unified bundle"):
                    MODULE.verify(kernel, provenance, manifest, staged,
                                  nm_symbols=symbols, archive_symbols=symbols)

    def test_unified_storage_archive_must_bind_both_driver_roles_and_personalities(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            kernel = root / "kernel.macho"
            kernel.write_bytes(b"linked kernel fixture")
            staged = root / "run/src"
            table = staged / "iokit/KernelConfigTables.cpp"
            table.parent.mkdir(parents=True)
            table.write_text("NativeSdcard NativeSdcc\n")
            (staged / "kernel-source.c").write_text("source")
            diff = root / "run/inputs/staged-source-compatibility.diff"
            diff.parent.mkdir(parents=True)
            diff.write_bytes(b"compat diff")
            archive = root / "StorageBundle/libQcomStorage.a"
            archive.parent.mkdir(parents=True)
            archive.write_bytes(b"unified storage archive")
            object_paths = [
                root / "QcomSdcard/QcomSdcard-IOStorage.o",
                root / "QcomSdcc/NativeSdcc.o",
            ]
            object_paths[0].parent.mkdir(parents=True)
            object_paths[0].write_bytes(b"combined tf and IOStorage object")
            object_paths[1].parent.mkdir(parents=True)
            object_paths[1].write_bytes(b"eMMC object")
            combined_object = root / "StorageBundle/QcomStorage.o"
            combined_object.write_bytes(b"linked storage bundle object!")
            self.assertEqual(combined_object.stat().st_size % 2, 1)
            archive_bytes, extraction_metadata = make_bsd_ar_archive(
                "QcomStorage.o", combined_object.read_bytes() + b"\n")
            archive.write_bytes(archive_bytes)
            drivers = [
                {"order": 0, "component": "QcomSdcard", "role": "tf-storage",
                 "required_symbols": ["_native_sdcard_probe_bound", "_native_sdcard_ready",
                                      "_native_sdcard_started"], "force_load": True},
                {"order": 1, "component": "QcomSdcc", "role": "userdata-window",
                 "required_symbols": ["_native_sdcc_probe_bound", "_native_sdcc_started",
                                      "_native_sdcc_store_attached"], "force_load": True},
            ]
            source_hashes = ["a" * 64, "b" * 64]
            input_object_records = []
            for index, (driver, component, source_sha, object_path) in enumerate(zip(
                    drivers, ("QcomSdcard", "QcomSdcc"), source_hashes, object_paths)):
                object_record = {"sha256": hashlib.sha256(object_path.read_bytes()).hexdigest(),
                                 "size": object_path.stat().st_size,
                                 "path": str(object_path)}
                object_field = "combined_object" if component == "QcomSdcard" else "object"
                report_path = root / component / "compile-report.json"
                report_path.write_text(json.dumps({
                    "component": component, "source_sha256": source_sha,
                    "xnu_commit": "494ffe1c29d37ca720c37328feb83069c9641b67",
                    "iostorage_commit": "0e637763592184691a0e51a0995f10fa110f0780",
                    object_field: object_record,
                }))
                report_record = {"path": report_path.relative_to(root).as_posix(),
                                 "sha256": hashlib.sha256(report_path.read_bytes()).hexdigest(),
                                 "size": report_path.stat().st_size}
                driver.update({
                    "source_sha256": source_sha,
                    "object_path": object_path.relative_to(root).as_posix(),
                    "object_sha256": object_record["sha256"],
                    "object_size": object_record["size"],
                    "compile_report": report_record,
                    "xnu_commit": "494ffe1c29d37ca720c37328feb83069c9641b67",
                    "iostorage_commit": "0e637763592184691a0e51a0995f10fa110f0780",
                })
                input_object_records.append({"path": object_path.relative_to(root).as_posix(),
                                             "sha256": object_record["sha256"],
                                             "size": object_record["size"]})
            bundle = {"drivers": drivers,
                      "archive": {"path": "StorageBundle/libQcomStorage.a",
                                  "name": archive.name,
                                  "sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
                                  "size": archive.stat().st_size},
                      "producer_implementation": {
                          relative: hashlib.sha256((MODULE.REPO_ROOT / relative).read_bytes()).hexdigest()
                          for relative in ("scripts/ci/compile_r208_sdcard.py",
                                           ".github/workflows/r208-tf-validation.yml")},
                      "composition": {
                          "schema_version": 1,
                          "link_argv": ["xcrun", "ld", "-r", "-arch", "arm64", "-o",
                                        "StorageBundle/QcomStorage.o", *[item["path"] for item in input_object_records]],
                          "executed_link_argv": ["xcrun", "ld", "-r", "-arch", "arm64", "-o",
                                                  str(combined_object),
                                                  str(object_paths[0]), str(object_paths[1])],
                          "input_objects": input_object_records,
                          "output_object": {"path": "StorageBundle/QcomStorage.o",
                                            "sha256": hashlib.sha256(combined_object.read_bytes()).hexdigest(),
                                            "size": combined_object.stat().st_size},
                          "archive_argv": ["xcrun", "ar", "-rcs", "StorageBundle/libQcomStorage.a",
                                           "StorageBundle/QcomStorage.o"],
                          "executed_archive_argv": ["xcrun", "ar", "-rcs", str(archive),
                                                     str(combined_object)],
                          "archive_members": ["QcomStorage.o"],
                          "archive_payload_member": {
                              "name": "QcomStorage.o",
                              "sha256": hashlib.sha256(combined_object.read_bytes()).hexdigest(),
                              "size": combined_object.stat().st_size,
                              "extraction": extraction_metadata,
                          },
                      }}
            manifest = root / "driver-bundle.json"
            manifest.write_text(json.dumps(bundle))
            provenance = root / "run/build-provenance.json"
            provenance.write_text(json.dumps({
                "run_root": str(root / "run"), "status": "complete",
                "source_identity": {"commit": "494ffe1c29d37ca720c37328feb83069c9641b67"},
                "build_profile": {"y35a_a53": True, "phase_a_amfi": False,
                                  "y35a_storage_fallback": False,
                                  "other_cflags": ["-DXNU_Y35A_A53=1",
                                                   "-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"]},
                "staged_inputs": {
                    "source_tree_after_compatibility_sha256": MODULE.tree_sha256(staged),
                    "source_compatibility_diff": {"sha256": hashlib.sha256(diff.read_bytes()).hexdigest(),
                                                   "bytes": diff.stat().st_size},
                },
                "steps": [{"name": name, "status": "passed", "exit_code": 0}
                          for name in ("installhdrs", "build")],
                "kernel_artifact": {"sha256": hashlib.sha256(kernel.read_bytes()).hexdigest(),
                                    "bytes": kernel.stat().st_size},
                "driver_integration": {
                    "status": "passed", "archive_sha256": bundle["archive"]["sha256"],
                    "components": ["QcomSdcard", "QcomSdcc"],
                    "drivers": [{"component": item["component"], "role": item["role"],
                                 "archive_sha256": bundle["archive"]["sha256"],
                                 "force_load": True, "status": "passed", "missing_symbols": [],
                                 "required_symbols": item["required_symbols"]}
                                for item in drivers],
                },
                "inputs": {"source_diff": [],
                           "driver_archives": [{"path": "inputs/archives/libQcomStorage.a",
                                                "sha256": bundle["archive"]["sha256"]}],
                           "driver_manifest": {"sha256": hashlib.sha256(manifest.read_bytes()).hexdigest()}},
            }))
            symbols = {symbol for item in drivers for symbol in item["required_symbols"]}
            extracted_suffix = b"\n"
            extraction_exit_code = 0
            emit_member = True

            def extract_member(command, **kwargs):
                if command[:3] == ["xcrun", "nm", "-u"]:
                    return mock.Mock(returncode=0, stdout="", stderr="")
                self.assertEqual(command[:3], ["xcrun", "ar", "-x"])
                self.assertEqual(command[-1], "QcomStorage.o")
                if emit_member:
                    Path(kwargs["cwd"], "QcomStorage.o").write_bytes(
                        combined_object.read_bytes() + extracted_suffix)
                return mock.Mock(returncode=extraction_exit_code, stdout=b"",
                                 stderr=b"ar extraction failed" if extraction_exit_code else b"")

            with mock.patch.object(MODULE, "parse_macho", return_value={
                    "base": 0xfffffff007004000, "entry": 0xfffffff007004100}), \
                 mock.patch.object(MODULE.subprocess, "run", side_effect=extract_member):
                result = MODULE.verify(kernel, provenance, manifest, staged,
                                       nm_symbols=symbols, archive_symbols=symbols,
                                       archive_members=["QcomStorage.o"])
            self.assertTrue(result["ok"])
            self.assertEqual([item["role"] for item in result["driver_symbols"]],
                             ["tf-storage", "userdata-window"])

            extracted_suffix = b"\n\0"
            with mock.patch.object(MODULE, "parse_macho", return_value={
                    "base": 0xfffffff007004000, "entry": 0xfffffff007004100}), \
                 mock.patch.object(MODULE.subprocess, "run", side_effect=extract_member):
                with self.assertRaisesRegex(ValueError, "ar -x output differs from the raw archive member record"):
                    MODULE.verify(kernel, provenance, manifest, staged,
                                  nm_symbols=symbols, archive_symbols=symbols,
                                  archive_members=["QcomStorage.o"])

            extracted_suffix = b""
            emit_member = False
            with mock.patch.object(MODULE, "parse_macho", return_value={
                    "base": 0xfffffff007004000, "entry": 0xfffffff007004100}), \
                 mock.patch.object(MODULE.subprocess, "run", side_effect=extract_member):
                with self.assertRaisesRegex(ValueError, "ar extraction did not emit"):
                    MODULE.verify(kernel, provenance, manifest, staged,
                                  nm_symbols=symbols, archive_symbols=symbols,
                                  archive_members=["QcomStorage.o"])

            emit_member = True
            extraction_exit_code = 1
            with mock.patch.object(MODULE, "parse_macho", return_value={
                    "base": 0xfffffff007004000, "entry": 0xfffffff007004100}), \
                 mock.patch.object(MODULE.subprocess, "run", side_effect=extract_member):
                with self.assertRaisesRegex(ValueError, "ar extraction failed"):
                    MODULE.verify(kernel, provenance, manifest, staged,
                                  nm_symbols=symbols, archive_symbols=symbols,
                                  archive_members=["QcomStorage.o"])

            provenance_data = json.loads(provenance.read_text())
            provenance_data["driver_integration"]["drivers"] = provenance_data[
                "driver_integration"]["drivers"][:1]
            provenance.write_text(json.dumps(provenance_data))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                    "base": 0xfffffff007004000, "entry": 0xfffffff007004100}), \
                 mock.patch.object(MODULE.subprocess, "run", return_value=mock.Mock(
                     returncode=0, stdout="", stderr="")):
                with self.assertRaisesRegex(ValueError, "every storage-driver role"):
                    MODULE.verify(kernel, provenance, manifest, staged,
                                  nm_symbols=symbols, archive_symbols=symbols,
                                  archive_members=["QcomStorage.o"],
                                  archive_member_payload=combined_object.read_bytes() + b"\n")

    def test_passes_only_with_matching_kernel_build_and_driver_symbols(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            kernel = root / "kernel.macho"
            kernel.write_bytes(b"linked kernel fixture")
            staged_source = root / "src"
            staged_source.mkdir()
            (staged_source / "kernel-source.c").write_text("source")
            personality = staged_source / "iokit/KernelConfigTables.cpp"
            personality.parent.mkdir(parents=True)
            personality.write_text("NativeSdcard NativeSdcc\n")
            diff_path = root / "inputs/staged-source-compatibility.diff"
            diff_path.parent.mkdir()
            diff_path.write_bytes(b"compat diff")
            driver_manifest = root / "driver-manifest.json"
            driver_manifest.write_text(json.dumps({
                "archive": {"sha256": "a" * 64},
            }))
            driver_manifest_sha = hashlib.sha256(driver_manifest.read_bytes()).hexdigest()
            provenance = root / "build-provenance.json"
            provenance.write_text(json.dumps({
                "run_root": str(root),
                "status": "prepared",
                "source_identity": {"commit": "494ffe1c29d37ca720c37328feb83069c9641b67"},
                "build_profile": {"y35a_a53": True, "phase_a_amfi": False,
                                   "y35a_storage_fallback": True,
                                   "other_cflags": ["-DXNU_Y35A_A53=1",
                                                    "-DXNU_Y35A_STORAGE_FALLBACK=1",
                                                    "-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"]},
                "staged_inputs": {
                    "source_tree_after_compatibility_sha256": MODULE.tree_sha256(staged_source),
                    "source_compatibility_diff": {
                        "sha256": hashlib.sha256(diff_path.read_bytes()).hexdigest(),
                        "bytes": diff_path.stat().st_size,
                    },
                },
                "steps": [
                    {"name": "installhdrs", "status": "passed", "exit_code": 0},
                    {"name": "build", "status": "passed", "exit_code": 0},
                ],
                "kernel_artifact": {
                    "sha256": hashlib.sha256(kernel.read_bytes()).hexdigest(),
                    "bytes": kernel.stat().st_size,
                },
                "driver_integration": {
                    "status": "passed", "role": "tf-storage", "force_load": True,
                    "required_symbols": ["_native_sdcard_started", "_native_sdcard_ready"],
                    "missing_symbols": [],
                },
                "inputs": {
                    "source_diff": [{
                        "path": "/repo/patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch",
                        "sha256": "d" * 64,
                    }],
                    "driver_archives": [{"sha256": "a" * 64}],
                    "driver_manifest": {"sha256": driver_manifest_sha},
                },
                "staging": {"applied_patches": [{
                    "path": str(root / "inputs/04-native-y35a-tf-emmc-root-fallback-v3.patch"),
                    "sha256": "d" * 64,
                }]},
            }))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                result = MODULE.verify(
                    kernel, provenance, driver_manifest, staged_source,
                    nm_symbols={"_native_sdcard_started", "_native_sdcard_ready"})
            self.assertTrue(result["ok"])
            self.assertEqual(result["missing_driver_symbols"], [])
            data = json.loads(provenance.read_text())
            data["build_profile"]["y35a_storage_fallback"] = False
            data["build_profile"]["other_cflags"].remove("-DXNU_Y35A_STORAGE_FALLBACK=1")
            provenance.write_text(json.dumps(data))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "fallback-v3 source patch is present"):
                    MODULE.verify(
                        kernel, provenance, driver_manifest, staged_source,
                        nm_symbols={"_native_sdcard_started", "_native_sdcard_ready"})
            data = json.loads(provenance.read_text())
            data["build_profile"]["y35a_storage_fallback"] = True
            data["build_profile"]["other_cflags"].append("-DXNU_Y35A_STORAGE_FALLBACK=1")
            data["inputs"]["source_diff"] = []
            provenance.write_text(json.dumps(data))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "fallback build macro is enabled without"):
                    MODULE.verify(
                        kernel, provenance, driver_manifest, staged_source,
                        nm_symbols={"_native_sdcard_started", "_native_sdcard_ready"})

    def _vendor_fixture(self, root: Path, *, minicrypto: bool, hfs: bool):
        """Minimal provenance fixture carrying the two exp-31 vendor slices."""
        kernel = root / "kernel.macho"
        kernel.write_bytes(b"linked kernel fixture")
        staged_source = root / "src"
        staged_source.mkdir()
        personality = staged_source / "iokit/KernelConfigTables.cpp"
        personality.parent.mkdir(parents=True)
        personality.write_text("NativeSdcard NativeSdcc\n")
        diff_path = root / "inputs/staged-source-compatibility.diff"
        diff_path.parent.mkdir()
        diff_path.write_bytes(b"compat diff")
        driver_manifest = root / "driver-manifest.json"
        driver_manifest.write_text(json.dumps({"archive": {"sha256": "a" * 64}}))
        driver_manifest_sha = hashlib.sha256(driver_manifest.read_bytes()).hexdigest()
        cflags = ["-DXNU_Y35A_A53=1", "-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"]
        source_diff, applied = [], []
        slices = []
        if minicrypto:
            slices.append(("36-native-y35a-minicrypto-v1.patch",
                           "patches/xnu/native-y35a-minicrypto-v1.patch", "e" * 64))
            cflags.append("-DXNU_NATIVE_MINICRYPTO=1")
        if hfs:
            slices.append(("37-native-y35a-hfs-root-v1.patch",
                           "patches/xnu/native-y35a-hfs-root-v1.patch", "f" * 64))
            cflags.append("-DXNU_NATIVE_HFS=1")
        for staged_name, rel, sha in slices:
            source_diff.append({"path": "/repo/" + rel, "sha256": sha})
            applied.append({"path": str(root / "inputs" / staged_name), "sha256": sha})
        provenance = root / "build-provenance.json"
        provenance.write_text(json.dumps({
            "run_root": str(root),
            "status": "prepared",
            "source_identity": {"commit": "494ffe1c29d37ca720c37328feb83069c9641b67"},
            "build_profile": {"y35a_a53": True, "phase_a_amfi": False,
                               "y35a_storage_fallback": False,
                               "native_minicrypto": minicrypto,
                               "native_hfs": hfs,
                               "other_cflags": cflags},
            "staged_inputs": {
                "source_tree_after_compatibility_sha256": MODULE.tree_sha256(staged_source),
                "source_compatibility_diff": {
                    "sha256": hashlib.sha256(diff_path.read_bytes()).hexdigest(),
                    "bytes": diff_path.stat().st_size,
                },
            },
            "steps": [
                {"name": "installhdrs", "status": "passed", "exit_code": 0},
                {"name": "build", "status": "passed", "exit_code": 0},
            ],
            "kernel_artifact": {
                "sha256": hashlib.sha256(kernel.read_bytes()).hexdigest(),
                "bytes": kernel.stat().st_size,
            },
            "driver_integration": {
                "status": "passed", "role": "tf-storage", "force_load": True,
                "required_symbols": ["_native_sdcard_started", "_native_sdcard_ready"],
                "missing_symbols": [],
            },
            "inputs": {
                "source_diff": source_diff,
                "driver_archives": [{"sha256": "a" * 64}],
                "driver_manifest": {"sha256": driver_manifest_sha},
            },
            "staging": {"applied_patches": applied},
        }))
        return kernel, provenance, driver_manifest, staged_source

    VENDOR_SYMBOLS = {"_native_sdcard_started", "_native_sdcard_ready",
                      "_y35a_minicrypto_init", "_mc_md5_di",
                      "_hfs_vfsops", "_y35a_hfs_register"}

    def test_vendor_slices_require_activation_flags_and_linked_symbols(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            kernel, provenance, dm, src = self._vendor_fixture(
                root, minicrypto=True, hfs=True)
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                result = MODULE.verify(kernel, provenance, dm, src,
                                       nm_symbols=set(self.VENDOR_SYMBOLS))
            self.assertTrue(result["ok"])
            # Negative control 1: HFS glue symbol absent from the link.
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "HFS root slice symbols"):
                    MODULE.verify(kernel, provenance, dm, src,
                                  nm_symbols=self.VENDOR_SYMBOLS - {"_y35a_hfs_register"})
            # Negative control 2: minicrypto MD5 dispatch absent.
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "minicrypto slice symbols"):
                    MODULE.verify(kernel, provenance, dm, src,
                                  nm_symbols=self.VENDOR_SYMBOLS - {"_mc_md5_di"})
            # Negative control 3: patch applied but activation flag off.
            data = json.loads(provenance.read_text())
            data["build_profile"]["native_hfs"] = False
            data["build_profile"]["other_cflags"].remove("-DXNU_NATIVE_HFS=1")
            provenance.write_text(json.dumps(data))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "HFS root slice.*not enabled"):
                    MODULE.verify(kernel, provenance, dm, src,
                                  nm_symbols=set(self.VENDOR_SYMBOLS))

    def test_vendor_activation_flag_without_patch_is_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            kernel, provenance, dm, src = self._vendor_fixture(
                root, minicrypto=False, hfs=False)
            data = json.loads(provenance.read_text())
            data["build_profile"]["native_minicrypto"] = True
            data["build_profile"]["other_cflags"].append("-DXNU_NATIVE_MINICRYPTO=1")
            provenance.write_text(json.dumps(data))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "minicrypto.*without.*patch"):
                    MODULE.verify(kernel, provenance, dm, src,
                                  nm_symbols=set(self.VENDOR_SYMBOLS))

    def test_fallback_patch_must_match_the_staged_applied_patch_digest(self):
        with tempfile.TemporaryDirectory() as temp:
            provenance = {
                "inputs": {"source_diff": [{
                    "path": "/repo/patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch",
                    "sha256": "d" * 64,
                }]},
                "staging": {"applied_patches": [{
                    "path": "/run/inputs/04-native-y35a-tf-emmc-root-fallback-v3.patch",
                    "sha256": "e" * 64,
                }]},
            }
            with self.assertRaisesRegex(ValueError, "not uniquely bound"):
                MODULE.fallback_v3_is_applied(provenance)

    def test_fallback_patch_binding_accepts_repo_relative_declaration(self):
        provenance = {
            "inputs": {"source_diff": [{
                "path": "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch",
                "sha256": "d" * 64,
            }]},
            "staging": {"applied_patches": [{
                "path": "/run/inputs/04-native-y35a-tf-emmc-root-fallback-v3.patch",
                "sha256": "d" * 64,
            }]},
        }
        self.assertTrue(MODULE.fallback_v3_is_applied(provenance))

    def test_rejects_wrong_kernel_bytes_or_missing_force_loaded_symbol(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            kernel = root / "kernel.macho"
            kernel.write_bytes(b"linked kernel fixture")
            staged_source = root / "src"
            staged_source.mkdir()
            (staged_source / "kernel-source.c").write_text("source")
            personality = staged_source / "iokit/KernelConfigTables.cpp"
            personality.parent.mkdir(parents=True)
            personality.write_text("NativeSdcard NativeSdcc\n")
            diff_path = root / "inputs/staged-source-compatibility.diff"
            diff_path.parent.mkdir()
            diff_path.write_bytes(b"compat diff")
            driver_manifest = root / "driver-manifest.json"
            driver_manifest.write_text(json.dumps({"archive": {"sha256": "a" * 64}}))
            provenance = root / "build-provenance.json"
            provenance.write_text(json.dumps({
                "run_root": str(root),
                "status": "prepared",
                "source_identity": {"commit": "494ffe1c29d37ca720c37328feb83069c9641b67"},
                "build_profile": {"y35a_a53": True, "phase_a_amfi": False,
                                   "other_cflags": ["-DXNU_Y35A_A53=1",
                                                    "-DXNU_NATIVE_SDCC=1", "-DXNU_NATIVE_SDCARD=1"]},
                "staged_inputs": {
                    "source_tree_after_compatibility_sha256": MODULE.tree_sha256(staged_source),
                    "source_compatibility_diff": {
                        "sha256": hashlib.sha256(diff_path.read_bytes()).hexdigest(),
                        "bytes": diff_path.stat().st_size,
                    },
                },
                "steps": [
                    {"name": "installhdrs", "status": "passed", "exit_code": 0},
                    {"name": "build", "status": "passed", "exit_code": 0},
                ],
                "kernel_artifact": {"sha256": "0" * 64, "bytes": kernel.stat().st_size},
                "driver_integration": {
                    "status": "passed", "role": "tf-storage", "force_load": True,
                    "required_symbols": ["_native_sdcard_ready"], "missing_symbols": [],
                },
                "inputs": {
                    "driver_archives": [{"sha256": "a" * 64}],
                    "driver_manifest": {"sha256": hashlib.sha256(driver_manifest.read_bytes()).hexdigest()},
                },
            }))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "kernel bytes do not match"):
                    MODULE.verify(kernel, provenance, driver_manifest, staged_source, nm_symbols=set())
            data = json.loads(provenance.read_text())
            data["kernel_artifact"]["sha256"] = hashlib.sha256(kernel.read_bytes()).hexdigest()
            provenance.write_text(json.dumps(data))
            with mock.patch.object(MODULE, "parse_macho", return_value={
                "base": 0xfffffff007004000, "entry": 0xfffffff007004100,
            }):
                with self.assertRaisesRegex(ValueError, "missing TF-storage symbols"):
                    MODULE.verify(kernel, provenance, driver_manifest, staged_source, nm_symbols=set())


if __name__ == "__main__":
    unittest.main()
