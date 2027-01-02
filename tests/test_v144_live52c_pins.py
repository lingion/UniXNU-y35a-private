"""Lock the live52c driver pins that the kernel workflow downloads."""
import importlib.util
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
ARCHIVES = {
    "battery": "333e23efbe157571237057267922fa70970a3769761734f3e5ce6953522aa238",
    "input": "4dc87aa35a45c80a34d6c2e585913259eaeff7ea215ff88360b5e62d9d6853d7",
    "display": "2f9f52f4d06adffd39ac944bae8d06e5abf1ce26b10c19d8484de44a26aaccb8",
}


def validator():
    spec = importlib.util.spec_from_file_location(
        "v144_kernel_inputs", ROOT / "scripts/ci/validate_v144_kernel_inputs.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_every_live52c_channel_has_a_locked_archive():
    assert sorted(validator().LIVE52C_REBIND) == sorted(ARCHIVES)


@pytest.mark.parametrize("channel", sorted(ARCHIVES))
def test_manifest_and_provenance_carry_the_live52c_pin(channel):
    module = validator()
    pin = module.LIVE52C_REBIND[channel]
    for name in (module.MANIFEST, module.PROVENANCE):
        document = json.loads((ROOT / name).read_text())
        artifact = document[channel + "_driver_artifact"]
        assert artifact["archive"]["sha256"] == ARCHIVES[channel]
        assert artifact["run_id"] == pin["run_id"] and artifact["artifact_id"] == pin["artifact_id"]
        assert artifact["artifact_zip_digest"] == pin["artifact_zip_digest"]
        assert artifact["head_sha"] == artifact["source_sha"] == pin["head_sha"]
        assert artifact["name"] == artifact["artifact_name"] == pin["name"]
        assert document["m7_bringup"]["driver_pins"][channel + "_commit"] == pin["head_sha"]
        assert document["m7_bringup"]["driver_pins"][channel + "_run_id"] == pin["run_id"]
