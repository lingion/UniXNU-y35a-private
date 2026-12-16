"""exp43 binding backfill contract (DRAFT, stage2 S1-exp43-land).

Locks the W1-verified exp43 package identity (run 49466460236 / artifact
16845427006), the DRAFT/UNBOUND discipline (bound=false, device_run_allowed
=false, baseline PENDING_PROBE) and the board.adt / ramdisk-hfs.raw delta
audit conclusions. Set Y35A_EXP43_ROOT to the staged tree to run pre-landing.
"""
import hashlib, json, os, pathlib, re
import pytest

ROOT = pathlib.Path(os.environ.get("Y35A_EXP43_ROOT", pathlib.Path(__file__).resolve().parents[1]))
EV = ROOT / "evidence/device-runs/Y35A-EXP-20261215-43"
PKG = pathlib.Path("/Users/lingion_k/unixnu-offline-scratch/exp43-fixA/g3-672/unpacked")
PKG42 = pathlib.Path("/Users/lingion_k/unixnu-offline-scratch/exp42-package-49229907388/unpacked")


def _no_dup(pairs):
    keys = [k for k, _ in pairs]
    assert len(keys) == len(set(keys)), "duplicate json keys"
    return dict(pairs)


def _b():
    return json.loads((EV / "exp43-binding.json").read_text(), object_pairs_hook=_no_dup)


def _sha(p):
    return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()


PINS = {
    "experiment_id": "Y35A-EXP-20261215-43",
    "kernel_sha": "db3d6604aae35aeaa7897b4b62355113a588e5b8127677f570172065faeaa5db",
    "kernel_prefix": "db3d6604aae35aea",
    "kernel_size": 13435000,
    "img_sha": "99b5b205d4c560c154bd15af3dc60cb2c5e5a06370aa003359c6396de4b56aa6",
    "native_run_id": 49407581796,
    "native_head_sha": "d21c2ef31301ae7dedbbf6dd88867ff837139501",
    "native_artifact_id": 16816323368,
    "package_run_id": 49466460236,
    "package_artifact_id": 16845427006,
    "package_artifact_digest": "sha256:0a4225a98f5cea3e08014d9091d95e2650073a406b7c9c5c5bc066782a479888",
    "package_manifest_sha256": "4e4d212a09269af5f0e4c3a53ef9ac2eaf1184012e1085ac3e953866bfebdd8a",
    "package_provenance_sha256": "5b3a5336d8dd784f603088709c26bcf5e1860a3967504d80da4d95329b9a1ce6",
    "kernel_artifact_sha256": "3fd5d24a37a03aeb45e3cf18829d9ee943f86fb9b038b185df6c03261e4b96d0",
    "build_provenance_sha256": "b932ed3f716f4f02958ed4dd22c4cf0158a6373748d26fb0f0166947fb37bee0",
    "boot_args_sha256": "c27f36b9c30f52d5b60539bf0e025d6c0d4b2ce2ef6a4fe9623ab621e09751c8",
}


def test_package_values_pinned():
    b = _b()
    for k, v in PINS.items():
        assert b[k] == v, k


def test_exp42_identity_not_cited():
    b = _b()
    audit = b.pop("package_delta_audit")
    text = json.dumps(b, ensure_ascii=False)
    for banned in ("49229907388", "16724174363", "7566d8da7f2f9c03", "a61f2df06dd1", "9de27909", "Y35A-EXP-20261214-42"):
        assert banned not in text, banned
    for k in ("boot_consumed", "notes", "order41_patch"):
        assert k not in b, k
    assert set(audit) == {"board.adt", "ramdisk-hfs.raw"}


def test_draft_discipline():
    b = _b()
    assert b["bound"] is False and b["device_run_allowed"] is False
    assert b["authorization"] is None
    assert b["baseline_status"] == "PENDING_PROBE" and b["baseline_allowed"] == []
    assert len(b["bound_blockers"]) == 3 and all("READY" in x for x in b["bound_blockers"])


def test_delta_audit_conclusions():
    a = _b()["package_delta_audit"]
    assert a["board.adt"]["exp43"].startswith("e878b9b8") and a["board.adt"]["exp42"].startswith("23059252")
    assert a["board.adt"]["differing_byte_range"].startswith("0x150..0x18f")
    assert a["board.adt"]["other_nodes_changed"] is False
    assert a["ramdisk-hfs.raw"]["exp43"].startswith("dc7a1b62")
    assert a["ramdisk-hfs.raw"]["root_tree_files_changed"] == ["CLOSURE.json"]
    for v in a.values():
        assert v["verdict"].startswith("EXPECTED")


def test_entry_script_pins_match_files():
    for n, e in _b()["entry_scripts"].items():
        assert _sha(ROOT / e["path"]) == e["sha256"], n


@pytest.mark.skipif(not PKG.is_dir(), reason="physical package not present")
def test_real_package_matches_pins():
    b = _b()
    assert _sha(PKG / "kernel.macho") == b["kernel_sha"]
    assert _sha(PKG / "boot3.img") == b["img_sha"]
    assert _sha(PKG / "boot-args.bin") == b["boot_args_sha256"]
    blob = (PKG / "boot3.img").read_bytes(); off = blob.find(b"Y35AXNU1")
    assert off >= 0 and blob[off + 8:off + 16].hex() == b["kernel_prefix"]


@pytest.mark.skipif(not (PKG.is_dir() and PKG42.is_dir()), reason="packages not present")
def test_board_adt_delta_is_random_seed_only():
    a = (PKG42 / "board.adt").read_bytes(); c = (PKG / "board.adt").read_bytes()
    assert len(a) == len(c) == 13192
    d = [i for i in range(len(a)) if a[i] != c[i]]
    assert d and all(0x150 <= i < 0x190 for i in d)
    assert a[0x128:0x13c] == b"chosen\0\0random-seed\0"[:20] or b"random-seed" in a[0x12c:0x140]


@pytest.mark.skipif(not (PKG.is_dir() and PKG42.is_dir()), reason="packages not present")
def test_root_tree_only_closure_changed():
    def tree(p):
        return {str(f.relative_to(p)): _sha(f) for f in p.rglob("*") if f.is_file()}
    t42, t43 = tree(PKG42 / "root-tree"), tree(PKG / "root-tree")
    assert t42.keys() == t43.keys()
    assert [k for k in t42 if t42[k] != t43[k]] == ["CLOSURE.json"]
    strip = lambda p: re.sub(r"y35a-package-[a-z0-9]{8}", "X", (p / "root-tree/CLOSURE.json").read_text())
    assert strip(PKG42) == strip(PKG)
