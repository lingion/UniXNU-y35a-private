"""Keep live51, FG and FP bound by identity when the stack gains patches."""
import json
from pathlib import Path

import pytest

from test_v144_live51_receipt import proof

ROOT = Path(__file__).resolve().parents[1]


def altered_manifest(proof, tmp_path):
    script = proof[0]
    document = json.loads((ROOT / script.MANIFEST).read_text())
    # Put 169 last so the former tail-only SHA check cannot mask a bad FG/FP.
    document["patches"].sort(key=lambda patch: patch["order"] == 169)
    manifest = tmp_path / script.MANIFEST
    manifest.parent.mkdir(parents=True)
    return document, manifest


def issue(proof, manifest):
    script, run, records, evidence, _ = proof
    return script.build_receipt(run, records, evidence, manifest, 1, "123", "a" * 40)


def test_receipt_locates_live51_by_identity_instead_of_tail(proof, tmp_path):
    document, manifest = altered_manifest(proof, tmp_path)
    document["patches"].append(dict(order=len(document["patches"]), path="future.patch",
                                    sha256="f" * 64, target_tree="xnu-source"))
    manifest.write_text(json.dumps(document))
    assert issue(proof, manifest)["status"] == "PASS"


@pytest.mark.parametrize("order", [169, 170, 171, 172, 173, 174, 175, 176, 177, 178])
@pytest.mark.parametrize("mutation", ["missing", "sha256", "path", "order",
                                      "target_tree", "duplicate"])
def test_receipt_rejects_unbound_live51_fg_or_fp(proof, tmp_path, order, mutation):
    document, manifest = altered_manifest(proof, tmp_path)
    entry = next(patch for patch in document["patches"] if patch["order"] == order)
    if mutation == "missing":
        document["patches"].remove(entry)
    elif mutation == "duplicate":
        document["patches"].insert(0, dict(entry))
    else:
        entry[mutation] = {"sha256": "0" * 64, "path": "other.patch",
                           "order": 999, "target_tree": "other-tree"}[mutation]
    manifest.write_text(json.dumps(document))
    with pytest.raises(ValueError, match="live51 .*patch is not bound"):
        issue(proof, manifest)
