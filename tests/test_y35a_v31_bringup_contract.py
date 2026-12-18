"""M7 v31: v30 patches (0..79) unchanged + order 80 native-y35a-exc-bt-v1.patch
(osfmk/kern/exception.c: y35a_exc_budget 32 -> 64, arm64 y35a_exc_reg + 12-frame copyin
y35a_exc_bt under y35a_exec_trace_on(), budget 24, excluding EXC_CORPSE_NOTIFY) = 81 patches.
All driver artifacts are inherited unchanged from M7 v30 (DisplayBundle 50280718106)."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "ci"))
import run_native_build  # noqa: E402

V30 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v30.json"
V30P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v30.json"
V31 = ROOT / "ci/native-build-manifest.r208-ios12-bringup-v31.json"
V31P = ROOT / "ci/native-source-provenance.r208-ios12-bringup-v31.json"
EXC_BT_V1 = "patches/xnu/native-y35a-exc-bt-v1.patch"
DRIVER_KEYS = ("driver_artifact", "input_driver_artifact", "display_driver_artifact", "keystore_driver_artifact")


def h(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def load(p):
    return json.loads(Path(p).read_text())


def _added(path):
    text = (ROOT / path).read_text()
    added = "\n".join(l[1:] for l in text.splitlines() if l.startswith("+") and not l.startswith("+++"))
    removed = "\n".join(l[1:] for l in text.splitlines() if l.startswith("-") and not l.startswith("---"))
    return text, added, removed


def test_v31_patches_are_v30_plus_exc_bt_v1():
    m, v30 = load(V31), load(V30)
    assert m["m7_bringup"]["patch_count"] == 81 == len(m["patches"])
    assert [p["order"] for p in m["patches"]] == list(range(81))
    assert m["patches"][:80] == v30["patches"]
    e80 = m["patches"][80]
    assert e80 == {
        "order": 80,
        "path": EXC_BT_V1,
        "sha256": h(ROOT / EXC_BT_V1),
        "target_tree": "xnu-source",
    }
    assert m["m7_bringup"]["order80_entry"] == e80
    for key in tuple(f"order{i}_entry" for i in range(51, 80)):
        assert m["m7_bringup"][key] == v30["m7_bringup"][key], key
    for p in m["patches"]:
        assert h(ROOT / p["path"]) == p["sha256"], p["path"]


def test_exc_bt_v1_patch_guards_and_budget():
    text, added, removed = _added(EXC_BT_V1)
    assert "+++ b/osfmk/kern/exception.c" in text
    assert len([l for l in text.splitlines() if l.startswith("+++ ")]) == 1
    assert re.search(r"static volatile SInt32 y35a_exc_budget = 64;", added)
    assert re.search(r"static volatile SInt32 y35a_exc_budget = 32;", removed)
    assert re.search(r"static volatile SInt32 y35a_exc_bt_budget = 24;", added)
    assert "#include <machine/machine_routines.h>" in added
    assert "#include <vm/vm_shared_region.h>" in added
    assert "extern int copyin(const user_addr_t user_addr, void *kernel_addr, vm_size_t nbytes);" in added
    assert "y35a_exec_trace_on()" in added
    assert "thread == current_thread()" in added
    assert "exception != EXC_CORPSE_NOTIFY" in added
    assert "OSDecrementAtomic(&y35a_exc_bt_budget) > 0" in added
    assert "ml_validate_nofault((vm_offset_t)y35a_upcb, sizeof(*y35a_upcb))" in added
    assert "is_saved_state64(y35a_upcb)" in added
    assert "copyin((user_addr_t)y35a_fp, y35a_pair, sizeof(y35a_pair))" in added
    assert 'printf("y35a_exc_reg:' in added
    assert 'printf("y35a_exc_bt:' in added


def test_v31_manifest_and_provenance():
    m, pv, v30, v30p = load(V31), load(V31P), load(V30), load(V30P)
    b = m["m7_bringup"]
    assert b["name"] == "r208-ios12-bringup-v31" and b["base"] == "r208-ios12-bringup-v30"
    assert b["patch_count"] == 81
    assert b["adds"] == [EXC_BT_V1]
    assert b["replaces"] == []
    assert "v31" in m["kind"] and "81 patches" in m["kind"]
    assert "native-y35a-exc-bt-v1.patch" in m["kind"]
    assert m["source_provenance"] == "ci/native-source-provenance.r208-ios12-bringup-v31.json"
    assert m["source_provenance_sha256"] == h(V31P)
    assert pv["patches"] == m["patches"] and pv["m7_bringup"] == b
    assert pv["source_provenance_sha256"] == "0" * 64
    old = v30["m7_bringup"]
    for k, v in old.items():
        if k not in ("name", "base", "adds", "replaces", "patch_count"):
            assert b[k] == v, k
    assert set(b) - set(old) == {"order80_entry"}
    for k in DRIVER_KEYS:
        assert m[k] == v30[k], k
        if k in v30p:
            assert pv[k] == v30p[k], k
    skip = {"patches", "m7_bringup", "kind", "source_provenance", "source_provenance_sha256"}
    assert {k: v for k, v in m.items() if k not in skip} == {k: v for k, v in v30.items() if k not in skip}
    pskip = {"patches", "m7_bringup", "source_provenance_sha256"}
    assert {k: v for k, v in pv.items() if k not in pskip} == {k: v for k, v in v30p.items() if k not in pskip}
    run_native_build.validate_native_provenance(m, ROOT)


def test_v1_to_v30_unmodified():
    files = [
        f"ci/native-{k}.r208-ios12-bringup-v{i}.json"
        for i in range(1, 31)
        for k in ("build-manifest", "source-provenance")
    ]
    files = [f for f in files if (ROOT / f).exists()]
    r = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", *files], cwd=ROOT)
    assert r.returncode == 0
