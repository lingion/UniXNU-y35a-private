"""Lock the driver pins that the kernel workflow downloads (live52c, then the live55 Display and Battery repin)."""
import importlib.util
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
# channel: (run_id, artifact_id, archive sha256)
LOCKED = {
    "battery": (53298809075, 18466022787,
                "9c2ab0bb6531408cf09aa2b380e5b79950d283ea0054808eca8cc9cf9dbd2442"),
    "input": (53277300983, 18457826706,
              "4dc87aa35a45c80a34d6c2e585913259eaeff7ea215ff88360b5e62d9d6853d7"),
    "display": (53298809158, 18465764877,
                "61ed31adcdbe00e9401c3dd9d5bf4c3deea779a489429ff3e1c82c39e1b4b0a2"),
}


def validator():
    spec = importlib.util.spec_from_file_location(
        "v144_kernel_inputs", ROOT / "scripts/ci/validate_v144_kernel_inputs.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_every_live52c_channel_has_a_locked_archive():
    assert sorted(validator().LIVE52C_REBIND) == sorted(LOCKED)


def test_live52d_supersedes_only_display():
    assert sorted(validator().LIVE52D_REBIND) == ["display"]


def test_live55_supersedes_display_and_battery_from_one_head():
    module = validator()
    assert sorted(module.LIVE55_REBIND) == ["battery", "display"]
    assert {pin["head_sha"] for pin in module.LIVE55_REBIND.values()} == {module.LIVE55_HEAD}


@pytest.mark.parametrize("channel", sorted(LOCKED))
def test_manifest_and_provenance_carry_the_locked_pin(channel):
    module = validator()
    pin = module.LIVE55_REBIND.get(
        channel, module.LIVE52D_REBIND.get(channel, module.LIVE52C_REBIND[channel]))
    run_id, artifact_id, archive_sha256 = LOCKED[channel]
    for name in (module.MANIFEST, module.PROVENANCE):
        document = json.loads((ROOT / name).read_text())
        artifact = document[channel + "_driver_artifact"]
        assert artifact["archive"]["sha256"] == archive_sha256
        assert artifact["run_id"] == pin["run_id"] == run_id
        assert artifact["artifact_id"] == pin["artifact_id"] == artifact_id
        assert artifact["artifact_zip_digest"] == pin["artifact_zip_digest"]
        assert artifact["bundle_manifest"] == pin["bundle_manifest"]
        assert artifact["head_sha"] == artifact["source_sha"] == pin["head_sha"]
        assert artifact["name"] == artifact["artifact_name"] == pin["name"]
        assert document["m7_bringup"]["driver_pins"][channel + "_commit"] == pin["head_sha"]
        assert document["m7_bringup"]["driver_pins"][channel + "_run_id"] == pin["run_id"]
