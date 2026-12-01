from __future__ import annotations

import hashlib
import json
from pathlib import Path
import struct
import unittest


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-prelink-abi-v1.patch"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-fallback-v3.json"
PACKAGE_WORKFLOW = ROOT / ".github/workflows/y35a-ci-package.yml"
PRELINK_RUNNER = ROOT / "scripts/ci/run_y35a_prelink.py"
LZSS_REQUIREMENTS = ROOT / "ci/requirements-prelink.txt"
LZSS_BUILD_REQUIREMENTS = ROOT / "ci/requirements-prelink-build.txt"
LEGACY_LZSS = ROOT / "scripts/unixnu/complzss.py"
PACKAGE_MANIFEST = ROOT / "ci/y35a-ci-package-manifest.json"

from scripts.ci.run_y35a_prelink import (
    derive_prelink_layout,
    select_arm64_macho,
    verify_emitted_prelink_layout,
    validate_arm64_kernelcache,
)


ARM64_CPU_TYPE = 0x0100000C
MACHO64_LE_MAGIC = b"\xcf\xfa\xed\xfe"
FAT_MAGIC = b"\xca\xfe\xba\xbe"


def thin_macho(cpu_type: int = ARM64_CPU_TYPE) -> bytes:
    return MACHO64_LE_MAGIC + struct.pack("<I", cpu_type) + bytes(24)


def fat_macho(slices: list[tuple[int, bytes]]) -> bytes:
    table_end = 8 + len(slices) * 20
    entries = []
    payload = bytearray()
    offset = table_end
    for cpu_type, data in slices:
        entries.append(struct.pack(">5I", cpu_type, 0, offset, len(data), 0))
        payload.extend(data)
        offset += len(data)
    return FAT_MAGIC + struct.pack(">I", len(slices)) + b"".join(entries) + bytes(payload)


def layout_fixture(segments: list[tuple[str, int, int]]) -> bytes:
    return json.dumps({
        "segments": [
            {
                "name": name,
                "va": address,
                "size": size,
                "sections": [{}] if size == 0 else [],
            }
            for name, address, size in segments
        ],
    }).encode()


def parse_layout_fixture(data: bytes) -> dict:
    return json.loads(data)


class Y35APrelinkAbiContractTests(unittest.TestCase):
    def test_prelink_slide_is_derived_from_the_native_empty_reservation(self):
        native = layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_0400_4000, 0),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_077F_4000, 0),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_077F_4000, 0),
            ("__PRELINK_DATA", 0xFFFF_FFF0_077F_4000, 0),
            ("__TEXT", 0xFFFF_FFF0_0700_4000, 0x1000),
            ("__TEXT_EXEC", 0xFFFF_FFF0_0700_8000, 0x1000),
        ])
        original = layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_05CA_0000, 0x1000),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_0612_8000, 0x1000),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_06DE_C000, 0x1000),
            ("__PRELINK_DATA", 0xFFFF_FFF0_076F_4000, 0x1000),
        ])

        layout = derive_prelink_layout(native, original, macho_parser=parse_layout_fixture)

        self.assertEqual(layout["policy"], "native-empty-__PRELINK_TEXT-anchor")
        self.assertEqual(layout["slide"], -0x01C9C000)
        self.assertEqual(layout["mapped_ranges"][0]["mapped_va"], 0xFFFF_FFF0_0400_4000)
        self.assertEqual(layout["native_segment_collisions"], 0)
        emitted = layout_fixture([
            (item["name"], item["mapped_va"], item["size"])
            for item in layout["mapped_ranges"]
        ])
        self.assertEqual(
            verify_emitted_prelink_layout(emitted, layout, parse_layout_fixture)["status"],
            "passed",
        )

    def test_prelink_layout_rejects_any_mapped_range_overlapping_native_segments(self):
        native = layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_0400_4000, 0),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_077F_4000, 0),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_077F_4000, 0),
            ("__PRELINK_DATA", 0xFFFF_FFF0_077F_4000, 0),
            ("__TEXT_EXEC", 0xFFFF_FFF0_0400_4000, 0x1000),
        ])
        original = layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_05CA_0000, 0x1000),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_0612_8000, 0x1000),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_06DE_C000, 0x1000),
            ("__PRELINK_DATA", 0xFFFF_FFF0_076F_4000, 0x1000),
        ])

        with self.assertRaisesRegex(ValueError, "collides with native __TEXT_EXEC"):
            derive_prelink_layout(native, original, macho_parser=parse_layout_fixture)

    def test_prelink_layout_rejects_nonempty_native_reservation(self):
        native = layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_0400_4000, 0x1000),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_077F_4000, 0),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_077F_4000, 0),
            ("__PRELINK_DATA", 0xFFFF_FFF0_077F_4000, 0),
        ])
        original = layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_05CA_0000, 0x1000),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_0612_8000, 0x1000),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_06DE_C000, 0x1000),
            ("__PRELINK_DATA", 0xFFFF_FFF0_076F_4000, 0x1000),
        ])

        with self.assertRaisesRegex(ValueError, "not an empty reservation"):
            derive_prelink_layout(native, original, macho_parser=parse_layout_fixture)

    def test_prelink_layout_rejects_reservation_without_emitter_section_slot(self):
        native = json.loads(layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_0400_4000, 0),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_077F_4000, 0),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_077F_4000, 0),
            ("__PRELINK_DATA", 0xFFFF_FFF0_077F_4000, 0),
        ]))
        native["segments"][1]["sections"] = []
        original = layout_fixture([
            ("__PRELINK_TEXT", 0xFFFF_FFF0_05CA_0000, 0x1000),
            ("__PLK_TEXT_EXEC", 0xFFFF_FFF0_0612_8000, 0x1000),
            ("__PLK_DATA_CONST", 0xFFFF_FFF0_06DE_C000, 0x1000),
            ("__PRELINK_DATA", 0xFFFF_FFF0_076F_4000, 0x1000),
        ])

        with self.assertRaisesRegex(ValueError, "exactly one section slot"):
            derive_prelink_layout(
                json.dumps(native).encode(), original, macho_parser=parse_layout_fixture,
            )

    def test_prelink_runner_has_no_user_selected_slide_override(self):
        runner = PRELINK_RUNNER.read_text()
        self.assertIn("derive_prelink_layout(", runner)
        self.assertIn('"slide": slide', runner)
        self.assertNotIn('parser.add_argument("--slide"', runner)

    def test_prelink_workflow_requires_derived_and_emitted_layout_evidence(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn('.prelink_layout.policy == "native-empty-__PRELINK_TEXT-anchor"', workflow)
        self.assertIn('.prelink_layout.native_segment_collisions == 0', workflow)
        self.assertIn('.prelink_layout.slide == .xnu_prelink.slide', workflow)
        self.assertIn('.prelink_layout.emitted.status == "passed"', workflow)
        self.assertIn('.component_layout.status == "passed"', workflow)
        self.assertIn('.component_layout.prelinked_component_overlap_count == 0', workflow)
        self.assertIn('.component_layout.collision_count == 0', workflow)
        self.assertIn('.component_layout.outside_coalesced_range_count == 0', workflow)
        self.assertIn('.component_layout.missing_dependency_count == 0', workflow)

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

    def test_prelink_workflow_rejects_native_artifacts_from_another_commit(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("ref: ${{ needs.validate.outputs.package_source_sha }}", workflow)
        self.assertIn("PACKAGE_SOURCE_SHA: ${{ needs.validate.outputs.package_source_sha }}", workflow)
        self.assertIn('test "$NATIVE_SHA" = "$PACKAGE_SOURCE_SHA"', workflow)
        self.assertIn('and .headSha == $sha', workflow)

    def test_prelink_tool_checkout_is_pinned_and_uses_actions_checkout(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("repository: UniXNU/XnuPrelink", workflow)
        self.assertIn("ref: f876e3ee62e18fc06653dd75ed7dafcfb3950ac0", workflow)
        self.assertNotIn("git clone", workflow)

    def test_prelink_workflow_selects_every_requested_root(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        prelink_job = workflow.split("  prelink-diagnostic:", 1)[1].split("  tf-apfs-intermediate:", 1)[0]
        for root in (
                "com.apple.driver.AppleARMPlatform",
                "com.apple.filesystems.apfs"):
            self.assertIn(f"--root {root}", workflow)
        self.assertNotIn(
            "--root com.apple.driver.AppleMobileFileIntegrity", prelink_job)
        self.assertNotIn(
            "--early-security-init com.apple.driver.AppleMobileFileIntegrity=", prelink_job)
        self.assertIn('"phase_a_amfi": {', PRELINK_RUNNER.read_text())
        self.assertIn('"original_amfi_kext_selected": False', PRELINK_RUNNER.read_text())

    def test_prelink_dispatch_uses_an_existing_input_and_validates_internal_provenance(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("inputs.native_manifest_path == 'prelink-diagnostic'", workflow)
        self.assertIn("native_manifest_path: ${{ inputs.native_manifest_path == 'prelink-diagnostic'", workflow)
        self.assertIn("prelink-diagnostic:\n    needs: validate", workflow)
        self.assertIn("inputs.native_manifest_path != 'prelink-diagnostic'", workflow)
        self.assertIn("validate_native_artifact(", workflow)
        self.assertIn("ci/native-build-manifest.r208-fallback-v3.json", workflow)

    def test_prelink_mode_is_exclusive_and_flattens_exact_artifact_contents(self):
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("Reject unrelated package modes for prelink diagnostic", workflow)
        self.assertIn('prelink-diagnostic cannot be combined with $field', workflow)
        self.assertIn("merge-multiple: true", workflow)
        self.assertIn('OUTPUT_ROOT="$RUNNER_TEMP/y35a-prelink-artifacts"', workflow)
        self.assertIn('> "$OUTPUT_ROOT/dispatch-inputs.json"', workflow)
        self.assertIn('path: ${{ runner.temp }}/y35a-prelink-artifacts', workflow)
        self.assertIn("if-no-files-found: error", workflow)

    def test_diagnostic_report_binds_native_artifact_and_stays_unqualified(self):
        runner = PRELINK_RUNNER.read_text()
        for field in (
                '"run_id": int(args.native_run_id)',
                '"head_branch": args.native_head_branch',
                '"head_sha": args.native_head_sha',
                '"artifact_id": int(args.native_artifact_id)',
                '"artifact_digest": args.native_artifact_digest',
                '"device_ready": False',
                '"root_selection_status": "unverified"',
                '"root_mount_bound": False',
                '"card_binding": {"status": "pending"}',
                '"emmc_fallback_bound": False'):
            self.assertIn(field, runner)
        self.assertIn('report["status"] = "failed"', runner)
        self.assertLess(runner.index('if (candidate_report.get("candidate_sha256")'),
                        runner.index('report["status"] = "passed"'))
        self.assertIn('candidate_report.get("loadable") is not False', runner)
        self.assertIn('candidate_report.get("runtime_qualified") is not False', runner)
        self.assertIn('"candidate_kind": "offline-prelink-diagnostic"', runner)

    def test_16g102_prelink_uses_pinned_legacy_complzss_decoder(self):
        runner = PRELINK_RUNNER.read_text()
        decoder = LEGACY_LZSS.read_text()
        self.assertIn("payload.startswith(b\"complzss\")", runner)
        self.assertIn("decode_complzss(payload)", runner)
        self.assertIn("unsupported 16G102 KernelCache payload format", runner)
        self.assertIn('MAGIC = b"complzss"', decoder)
        self.assertIn("zlib.adler32(output)", decoder)
        self.assertIn("len(output) != raw_size", decoder)
        self.assertIn("lzss==0.3", LZSS_REQUIREMENTS.read_text())
        self.assertIn("setuptools==72.2.0", LZSS_BUILD_REQUIREMENTS.read_text())

    def test_16g102_kernelcache_output_hash_is_pinned(self):
        firmware = json.loads(PACKAGE_MANIFEST.read_text())["firmware"]
        self.assertEqual(firmware["kernelcache"]["decompressed_arm64_bytes"], 30228480)
        self.assertEqual(
            firmware["kernelcache"]["decompressed_arm64_sha256"],
            "70e80388d42fe2376096bb6248073b0380dd87b85b1a792b36205ba60c722ce1",
        )


class Arm64KernelcacheSliceTests(unittest.TestCase):
    def test_accepts_exact_arm64_macho_and_binds_size_and_hash(self):
        image = thin_macho()
        selected, report = validate_arm64_kernelcache(
            image,
            expected_bytes=len(image),
            expected_sha256=hashlib.sha256(image).hexdigest(),
        )
        self.assertEqual(selected, image)
        self.assertEqual(report["cpu_type"], "0x0100000c")

    def test_selects_arm64_from_a_bounded_fat_image(self):
        arm64 = thin_macho()
        universal = fat_macho([(0x01000007, thin_macho(0x01000007)), (ARM64_CPU_TYPE, arm64)])
        self.assertEqual(select_arm64_macho(universal), arm64)

    def test_rejects_truncated_fat_architecture_table(self):
        malformed = FAT_MAGIC + struct.pack(">I", 2) + bytes(20)
        with self.assertRaisesRegex(ValueError, "architecture table is truncated"):
            select_arm64_macho(malformed)

    def test_rejects_fat_slice_outside_file(self):
        malformed = FAT_MAGIC + struct.pack(">I", 1) + struct.pack(">5I", ARM64_CPU_TYPE, 0, 28, 32, 0)
        with self.assertRaisesRegex(ValueError, "invalid range"):
            select_arm64_macho(malformed)

    def test_rejects_overlapping_fat_slices(self):
        image = bytearray(fat_macho([(0x01000007, thin_macho(0x01000007)), (ARM64_CPU_TYPE, thin_macho())]))
        struct.pack_into(">I", image, 36, 60)
        with self.assertRaisesRegex(ValueError, "slices overlap"):
            select_arm64_macho(bytes(image))

    def test_rejects_wrong_cpu_type_even_when_macho_magic_is_valid(self):
        with self.assertRaisesRegex(ValueError, "CPU type is not ARM64"):
            select_arm64_macho(thin_macho(0x01000007))

    def test_rejects_cache_size_or_digest_mismatch(self):
        image = thin_macho()
        with self.assertRaisesRegex(ValueError, "identity mismatch"):
            validate_arm64_kernelcache(
                image,
                expected_bytes=len(image) + 1,
                expected_sha256=hashlib.sha256(image).hexdigest(),
            )
        with self.assertRaisesRegex(ValueError, "identity mismatch"):
            validate_arm64_kernelcache(
                image,
                expected_bytes=len(image),
                expected_sha256="0" * 64,
            )


if __name__ == "__main__":
    unittest.main()
