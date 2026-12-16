import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "verify_sd_root_fallback_contract",
    ROOT / "scripts/y35a/verify_sd_root_fallback_contract.py",
)
MODULE = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(MODULE)


class SdRootFallbackContractTest(unittest.TestCase):
    def test_state_matrix_selects_tf_when_ready(self):
        self.assertEqual(MODULE.select_root("ready", "ready"), "tf")

    def test_tf_initialization_or_read_failure_falls_back_to_emmc(self):
        for state in ("card_absent", "init_failed", "first_read_failed"):
            with self.subTest(state=state):
                self.assertEqual(MODULE.select_root(state, "ready"), "emmc")

    def test_both_media_fail_closed(self):
        for tf_state in ("card_absent", "init_failed", "first_read_failed"):
            with self.subTest(tf_state=tf_state):
                self.assertEqual(MODULE.select_root(tf_state, "failed"), "fail")
                self.assertEqual(MODULE.select_root(tf_state, "unavailable"), "fail")

    def test_unknown_state_is_unverified(self):
        self.assertEqual(MODULE.select_root("unknown", "ready"), "unverified")

    def test_failed_tf_with_unknown_emmc_is_unverified(self):
        for state in ("card_absent", "init_failed", "first_read_failed"):
            with self.subTest(state=state):
                self.assertEqual(MODULE.select_root(state, "unknown"), "unverified")

    def test_contract_requires_ordered_fallback_scenarios(self):
        contract = json.loads((ROOT / "ci/manifests/r208-root-fallback-contract.json").read_text())
        self.assertEqual(MODULE.validate_contract(contract), [])

    def test_contract_names_the_actual_xnu_coordinator_and_helper(self):
        contract = json.loads((ROOT / "ci/manifests/r208-root-fallback-contract.json").read_text())
        implementation = contract["implementation"]
        self.assertEqual(implementation["coordinator_symbol"], "IOFindBSDRoot")
        self.assertEqual(implementation["fallback_helper_symbol"], "IOY35ARequestEmmcRootFallback")

    def test_contract_uses_the_linked_fallback_v3_candidate(self):
        contract = json.loads((ROOT / "ci/manifests/r208-root-fallback-contract.json").read_text())
        patch = contract["implementation"]["candidate_patch"]
        self.assertEqual(patch["path"], "patches/xnu/native-y35a-tf-emmc-root-fallback-v3.patch")
        self.assertEqual(patch["sha256"], "01c105678d3c959a868bafb774cbded77bde3e5b01b31fd4f34db845e7a5cf25")

    def test_contract_rejects_tf_priority_after_emmc(self):
        contract = json.loads((ROOT / "ci/manifests/r208-root-fallback-contract.json").read_text())
        contract["priority"] = ["emmc", "tf"]
        failures = MODULE.validate_contract(contract)
        self.assertTrue(any("priority" in failure for failure in failures))

    def test_contract_rejects_invalid_failure_policy_and_implementation(self):
        contract = json.loads((ROOT / "ci/manifests/r208-root-fallback-contract.json").read_text())
        invalid_fields = {
            "schema_version": 2,
            "roots": {"tf": {}},
            "implementation.coordinator_symbol": "wrong_coordinator",
            "implementation.status": "boot-ready",
            "device_run_allowed": True,
        }
        for name, value in invalid_fields.items():
            with self.subTest(field=name):
                candidate = json.loads(json.dumps(contract))
                if "." in name:
                    section, field = name.split(".")
                    candidate[section][field] = value
                else:
                    candidate[name] = value
                failures = MODULE.validate_contract(candidate)
                self.assertNotEqual(failures, [])

        policy_cases = {
            "tf_card_absent": "fail-closed",
            "tf_init_failed": "fail-closed",
            "tf_first_read_failed": "fail-closed",
            "emmc_failed": "fallback-to-emmc-if-ready",
            "both_failed": "unverified",
            "unknown": "fail-closed",
        }
        for key, value in policy_cases.items():
            with self.subTest(failure_policy=key):
                candidate = json.loads(json.dumps(contract))
                candidate["failure_policy"][key] = value
                failures = MODULE.validate_contract(candidate)
                self.assertTrue(any("failure_policy" in failure for failure in failures))

    def test_contract_rejects_missing_superseded_fallback_patches(self):
        contract = json.loads((ROOT / "ci/manifests/r208-root-fallback-contract.json").read_text())
        del contract["implementation"]["superseded_patches"]
        failures = MODULE.validate_contract(contract)
        self.assertTrue(any("superseded_patches" in failure for failure in failures))


if __name__ == "__main__":
    unittest.main()
