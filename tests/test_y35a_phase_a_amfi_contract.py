from __future__ import annotations

import hashlib
import json
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-phase-a-amfi-pid1.patch"
MINIAMFI_PATCH = ROOT / "patches/xnu/native-y35a-miniamfi-v1.patch"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
PROVENANCE = ROOT / "ci/native-source-provenance.r208-fallback-v3.json"
NATIVE_WORKFLOW = ROOT / ".github/workflows/unixnu-native-build.yml"
PACKAGE_WORKFLOW = ROOT / ".github/workflows/y35a-ci-package.yml"
NATIVE_VERIFIER = ROOT / "scripts/ci/verify_r208_native_kernel.py"
PACKAGE_VERIFIER = ROOT / "scripts/ci/verify_r208_fallback_v3_source.py"
PRELINK_RUNNER = ROOT / "scripts/ci/run_y35a_prelink.py"

from scripts.ci.run_y35a_prelink import audit_kernel_binding_closure


class PhaseAAmfiContractTests(unittest.TestCase):
    def test_manifest_provenance_and_ordered_patch_bind_one_bounded_policy(self):
        # Order 39 swapped the PID1 stub body in place: the chain-final
        # contract is the miniamfi swap form. The order-6 patch entry stays
        # in the chain byte-bound (the hfs order-37 context depends on its
        # bsd/conf/files line); only the contract moves to order 39.
        manifest = json.loads(MANIFEST.read_text())
        provenance = json.loads(PROVENANCE.read_text())
        swap_sha = hashlib.sha256(MINIAMFI_PATCH.read_bytes()).hexdigest()
        order6_sha = hashlib.sha256(PATCH.read_bytes()).hexdigest()
        expected = {
            "version": 2,
            "status": "miniamfi-swap-source-bound",
            "patch": "patches/xnu/native-y35a-miniamfi-v1.patch",
            "patch_sha256": swap_sha,
            "policy_name": "AMFI",
            "allowed_request": [90, 96, 102],
            "allowed_pid": "any",
            "output_flags": 511,
            "adhoc_platform_binary_grant": True,
            "other_requests": "ENOPOLICY",
            "vnode_signature_bypass": False,
            "trustcache_or_ppl_implementation": False,
            "original_amfi_kext_selected_for_prelink": False,
            "device_run_allowed": False,
        }
        self.assertEqual(manifest["phase_a_amfi"], expected)
        self.assertEqual(provenance["phase_a_amfi"], expected)
        self.assertIn("--phase-a-amfi", manifest["build"]["flags"])
        self.assertIn("--native-miniamfi", manifest["build"]["flags"])
        self.assertEqual(
            [item for item in manifest["patches"]
             if item["path"] == "patches/xnu/native-y35a-phase-a-amfi-pid1.patch"],
            [{"order": 6, "path": "patches/xnu/native-y35a-phase-a-amfi-pid1.patch",
              "sha256": order6_sha, "target_tree": "xnu-source"}],
        )
        self.assertEqual(
            [item for item in manifest["patches"] if item["path"] == expected["patch"]],
            [{"order": 39, "path": expected["patch"], "sha256": swap_sha,
              "target_tree": "xnu-source"}],
        )
        self.assertEqual(manifest["patches"][-1]["path"], expected["patch"])
        self.assertEqual(manifest["patches"], provenance["patches"])
        verifier_sha = hashlib.sha256(NATIVE_VERIFIER.read_bytes()).hexdigest()
        self.assertEqual(provenance["static_verification"]["sha256"], verifier_sha)
        self.assertEqual(
            manifest["static_verification"], provenance["static_verification"],
        )

    def test_patch_registers_after_mach_policy_init_and_fails_closed(self):
        patch = PATCH.read_text()
        startup = patch.split("+++ b/osfmk/kern/startup.c", 1)[1]
        policy = patch.split("+++ b/bsd/kern/kern_phase_a_amfi.c", 1)[1]
        self.assertIn("mac_policy_initmach();", startup)
        self.assertLess(startup.index("mac_policy_initmach();"),
                        startup.index("y35a_phase_a_amfi_init();"))
        for required in (
                "#define Y35A_PHASE_A_AMFI_DYLD_POLICY 0x5a",
                "proc_pid(p) != 1",
                "call != Y35A_PHASE_A_AMFI_DYLD_POLICY",
                "return ENOPOLICY;",
                "uint64_t output = 0xff;",
                "copyin(arg, &args, sizeof(args))",
                "copyout(&output, args.output_flags, sizeof(output))",
                '.mpc_name = \"AMFI\"',
                ".mpo_policy_syscall = y35a_phase_a_amfi_syscall",
                "mac_policy_register(&y35a_phase_a_amfi_conf",
                "if (error != 0)",
                "Y35A Phase-A AMFI policy registration failed"):
            self.assertIn(required, policy)
        self.assertNotIn("mpo_vnode_check_signature", policy)
        self.assertNotIn("CS_PLATFORM_BINARY", policy)

    def test_order39_swap_keeps_init_callsite_and_fails_closed(self):
        # The order-39 swap replaces the stub body in place: filename,
        # init symbol and the fail-closed panic survive, and the swap never
        # re-creates the file (order-37 hfs context depends on order 6).
        swap = MINIAMFI_PATCH.read_text()
        self.assertNotIn("--- /dev/null\n+++ b/bsd/kern/kern_phase_a_amfi.c", swap)
        for rel in ("bsd/conf/files", "osfmk/kern/startup.c"):
            self.assertNotIn(f"--- a/{rel}", swap)
            self.assertNotIn(f"+++ b/{rel}", swap)
        policy = swap.split("+++ b/bsd/kern/kern_phase_a_amfi.c", 1)[1]
        added = "\n".join(line[1:] for line in policy.split("\n")
                          if line.startswith("+"))
        for required in (
                "y35a_phase_a_amfi_init(void)",
                ".mpo_policy_syscall = y35a_phase_a_amfi_syscall",
                ".mpo_vnode_check_signature = y35a_phase_a_amfi_vnode_check_signature",
                "mac_policy_register(&y35a_phase_a_amfi_conf",
                "if (error != 0)",
                "Y35A Phase-A AMFI policy registration failed"):
            self.assertIn(required, added)
        self.assertNotIn("proc_pid(p) != 1", added)
        self.assertEqual(added.count('.mpc_name = "AMFI"'), 1)

    def test_source_pin_audit_is_wired_to_actions_summary_without_local_fallback(self):
        workflow = (ROOT / ".github/workflows/unixnu-validation.yml").read_text()
        audit_step = workflow.split("- name: Audit current fallback-v3 source pin values", 1)[1]
        audit_step = audit_step.split("- name: Compile Python helpers", 1)[0]
        self.assertIn("scripts/ci/audit_native_source_pins.py", audit_step)
        self.assertIn("GITHUB_STEP_SUMMARY", audit_step)
        self.assertIn("test_native_source_pin_audit.py", workflow)

    def test_static_and_source_gates_bind_policy_and_prelink_scope(self):
        source_gate = PACKAGE_VERIFIER.read_text()
        static_gate = NATIVE_VERIFIER.read_text()
        prelink = PRELINK_RUNNER.read_text()
        # Shared invariants survive both contract forms.
        for token in (
                "kern_phase_a_amfi.c",
                "y35a_phase_a_amfi_init();",
                "return ENOPOLICY;"):
            self.assertIn(token, source_gate)
            self.assertIn(token, static_gate)
        # The static verifier keeps the legacy PID1 branch verbatim for
        # exp-30b-era fixtures and adds the swap branch.
        for token in (
                "proc_pid(p) != 1",
                "call != Y35A_PHASE_A_AMFI_DYLD_POLICY",
                "uint64_t output = 0xff;",
                "call != Y35A_MINIAMFI_CHECK_DYLD_POLICY",
                "uint64_t output = Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL;",
                "*cs_flags |= CS_PLATFORM_BINARY;"):
            self.assertIn(token, static_gate)
        # The source gate verifies the chain-final tree, which after order
        # 39 is the miniamfi swap form.
        for token in (
                "call != Y35A_MINIAMFI_CHECK_DYLD_POLICY",
                "uint64_t output = Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL;",
                ".mpo_vnode_check_signature = y35a_phase_a_amfi_vnode_check_signature",
                "*cs_flags |= CS_PLATFORM_BINARY;"):
            self.assertIn(token, source_gate)
        self.assertIn("_y35a_phase_a_amfi_init", static_gate)
        self.assertIn("_y35a_phase_a_amfi_syscall", static_gate)
        self.assertIn("_miniamfi_entitlement_boolean", static_gate)
        self.assertIn('"output_flags": phase_a_contract["output_flags"]', static_gate)
        self.assertIn('"trustcache_or_ppl_implementation": False', static_gate)
        self.assertIn('phase_a_static.get("output_flags") != phase_a_contract.get("output_flags")',
                      (ROOT / "scripts/ci/build_y35a_ci_package.py").read_text())
        self.assertIn("original_amfi_kext_selected\"] = (", prelink)
        self.assertIn("original_amfi_component_selected", prelink)
        self.assertIn("audit_kernel_binding_closure", prelink)
        self.assertIn("binding_closure[\"unresolved_count\"]", prelink)
        self.assertIn("binding_closure[\"ambiguous_count\"]", prelink)
        self.assertIn("binding_closure[\"inventory_complete\"]", prelink)
        self.assertIn("binding_closure[\"original_amfi_component_selected\"]", prelink)
        self.assertLess(
            prelink.index("prelink binding closure is incomplete"),
            prelink.index('emit = tool_root / "emit_prelink.py"'),
        )

    def test_both_actions_validation_jobs_execute_this_contract(self):
        native = NATIVE_WORKFLOW.read_text()
        package = PACKAGE_WORKFLOW.read_text()
        self.assertIn("tests/test_y35a_phase_a_amfi_contract.py", native)
        self.assertIn("tests/test_y35a_phase_a_amfi_contract.py", package)
        self.assertIn("scripts/ci/verify_r208_fallback_v3_source.py", package)

    def test_pending_source_pins_are_reported_without_claiming_source_apply(self):
        verifier = (ROOT / "scripts/ci/verify_r208_fallback_v3_source.py").read_text()
        self.assertIn('"status": "awaiting_ci_pin_reconciliation"', verifier)
        self.assertIn('"exact_source_apply": "not-run"', verifier)
        self.assertIn('"native_build_allowed": False', verifier)
        self.assertIn("Phase-A AMFI source pins are pending; native build is prohibited",
                      (ROOT / "scripts/ci/run_native_build.py").read_text())
        workflow = PACKAGE_WORKFLOW.read_text()
        self.assertIn("Resolve fallback v3 pins or apply the exact XNU source chain", workflow)
        self.assertIn("fallback-v3-source-state.json", workflow)

    def test_binding_audit_records_all_missing_and_ambiguous_references(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            tool = root / "XnuPrelink"
            tool.mkdir()
            (tool / "native_prelink.py").write_text(
                """
def macho(data):
    return {"segments": [{"name": "__TEXT", "size": 1, "va": 4096}]}

def unique_kernel_binding(address, original_exports, native_by_name):
    raise AssertionError("test planner binding hook was not installed")

def plan(native_data, original_data, roots, slide):
    unique_kernel_binding(0x1000, {0x1000: ["_missing"]}, {})
    unique_kernel_binding(0x1000, {0x1000: ["_missing"]}, {})
    unique_kernel_binding(0x2000, {0x2000: ["_ambiguous"]}, {"_ambiguous": {0x3000, 0x4000}})
    return {"components": [], "kernel_interfaces": [], "pointer_counts": {"kernel": 3}}
"""
            )
            kernel = root / "kernel"
            cache = root / "kernelcache"
            kernel.write_bytes(b"kernel")
            cache.write_bytes(b"cache")

            report = audit_kernel_binding_closure(tool, kernel, cache, ["root"])

            self.assertEqual(report["unresolved_count"], 1)
            self.assertEqual(report["ambiguous_count"], 1)
            self.assertEqual(report["unresolved_reference_count"], 2)
            self.assertEqual(report["ambiguous_reference_count"], 1)
            self.assertFalse(report["original_amfi_component_selected"])
            self.assertTrue(report["inventory_complete"])
            missing = next(item for item in report["unresolved_bindings"]
                           if item["resolution"] == "missing")
            self.assertEqual(missing["occurrences"], 2)
            self.assertFalse(report["placeholder_bindings_emitted"])
            self.assertFalse(report["loadable"])

    def test_binding_audit_preserves_partial_symbols_if_planner_later_fails(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            tool = root / "XnuPrelink"
            tool.mkdir()
            (tool / "native_prelink.py").write_text(
                """
def macho(data):
    return {"segments": [{"name": "__TEXT", "size": 1, "va": 4096}]}

def unique_kernel_binding(address, original_exports, native_by_name):
    raise AssertionError("test planner binding hook was not installed")

def plan(native_data, original_data, roots, slide):
    unique_kernel_binding(0x1000, {0x1000: ["_missing"]}, {})
    raise ValueError("later non-binding planner limitation")
"""
            )
            kernel = root / "kernel"
            cache = root / "kernelcache"
            kernel.write_bytes(b"kernel")
            cache.write_bytes(b"cache")

            report = audit_kernel_binding_closure(tool, kernel, cache, ["root"])

            self.assertFalse(report["inventory_complete"])
            self.assertEqual(report["planner_error"], "ValueError: later non-binding planner limitation")
            self.assertEqual(report["unresolved_count"], 1)
            self.assertFalse(report["placeholder_bindings_emitted"])


if __name__ == "__main__":
    unittest.main()
