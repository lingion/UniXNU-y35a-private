"""Lock the driver pins that the kernel workflow downloads (live52c plus the live52d Display repin)."""
import importlib.util
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
# channel: (run_id, artifact_id, archive sha256)
LOCKED = {
    "battery": (53262685909, 18450928753,
                "333e23efbe157571237057267922fa70970a3769761734f3e5ce6953522aa238"),
    "input": (53277300983, 18457826706,
              "4dc87aa35a45c80a34d6c2e585913259eaeff7ea215ff88360b5e62d9d6853d7"),
    "display": (53284592268, 18459589360,
                "74435057e6f005c6d5027a44fc41dd55f12417a56f60331f22d7a77b13e24e56"),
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


@pytest.mark.parametrize("channel", sorted(LOCKED))
def test_manifest_and_provenance_carry_the_locked_pin(channel):
    module = validator()
    pin = module.LIVE52D_REBIND.get(channel, module.LIVE52C_REBIND[channel])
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


def test_live55_supersedes_only_wifi_and_binds_the_rebuilt_bundle():
    module = validator()
    assert sorted(module.LIVE55_REBIND) == ["wifi"]
    pin = module.LIVE55_REBIND["wifi"]
    assert pin["run_id"] == 53302102322 and pin["artifact_id"] == 18467503564
    for name in (module.MANIFEST, module.PROVENANCE):
        document = json.loads((ROOT / name).read_text())
        artifact = document["wifi_driver_artifact"]
        assert artifact["archive"]["sha256"] == "8757b1925be62511dd1638f9c897a92a0b6cb937cddab5a2e821468fd7fb4f8b"
        assert artifact["run_id"] == pin["run_id"] and artifact["artifact_id"] == pin["artifact_id"]
        assert artifact["artifact_zip_digest"] == pin["artifact_zip_digest"]
        assert artifact["bundle_manifest"] == pin["bundle_manifest"]
        assert artifact["head_sha"] == artifact["source_sha"] == pin["head_sha"]
        assert document["m7_bringup"]["driver_pins"]["wifi_commit"] == pin["head_sha"]
        assert document["m7_bringup"]["driver_pins"]["wifi_run_id"] == pin["run_id"]
