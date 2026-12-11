"""Defect-k eight-shape contract (exp-30b LINKED-GATE plain backscan).

The movk backscan in the plain slot_offsets model walks backwards from a
movk partial write to the mov that materialized the low half, joining the
pair into one base-address write. The defect: the backscan crosses bl/blr
calls. AAPCS64 makes x0-x18 caller-saved, so a mov on w8/x8 BEFORE a call
proves nothing about the register AFTER the call: the joined pair is a
fabricated base write. Callee-saved registers (x19-x28) survive calls, so
their pairs stay valid across any number of calls; a full-register write
after the call re-establishes the base regardless of call boundaries.

The three-generation audit (fixture sha 268665bd..., generations b0c
95734125 / 99b c6942729 / current bc2cb702) measured all eight shapes
identical across generations: this is an inherited defect, not a
bc2cb702 regression. CASES below is extracted VERBATIM from the committed
fixture by AST literal evaluation — the fixture is the truth source, this
file never hand-copies the streams. The fixture's third tuple element is
its measured current expectation; THIS file asserts the POST-FIX
contract:

  C1_movk_across_bl        plain/rich BOTH EMPTY   (RED today)
  C2_movk_across_blr       plain/rich BOTH EMPTY   (RED today)
  C8_movk_x64_across_bl    plain/rich BOTH EMPTY   (RED today)
  C3_movk_no_call          both {0x41}             (green, must stay)
  C4_movk_callee_saved     both {0x41}             (green, must stay)
  C5_full_write_after_call both {0x41}             (green, must stay)
  C6_full_write_repairs    both {0x41}             (green, must stay)
  C7_callee_saved_two      both {0x41}             (green, must stay)

Fix contract (adjudicated): the plain backscan at the movk site stops at
bl/blr when the target register is caller-saved, and continues across
calls when callee-saved. Rich model already empty on C1/C2/C8; the fix
must not disturb it. RED-first: C1/C2/C8 fail against the frozen
bc2cb702 gate; the frozen gate is never edited to make them pass ahead
of the fix batch.
"""
import ast
import hashlib
import importlib.util
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
GATE = ROOT / "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py"
FIXTURE_REL = "tests/fixtures/exp30b-movk/movk_generational_matrix.py"
FIXTURE = ROOT / FIXTURE_REL
FIXTURE_SHA = ("268665bdd0bd15db3904bb1914179e9e6852b856888f8d2cc675ca"
               "518f0ee731")

_spec = importlib.util.spec_from_file_location("gate30b_movk_contract", GATE)
mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(mod)


def _cases():
    data = FIXTURE.read_bytes()
    assert hashlib.sha256(data).hexdigest() == FIXTURE_SHA, \
        "defect-k fixture drift: CASES truth source changed"
    tree = ast.parse(data.decode("utf-8"))
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(
                isinstance(t, ast.Name) and t.id == "CASES"
                for t in node.targets):
            return ast.literal_eval(node.value)
    raise AssertionError("CASES not found in fixture")


CASES = _cases()

# post-fix contract, keyed by the fixture's own case names
POST_FIX = {
    "C1_movk_across_bl": (set(), set()),
    "C2_movk_across_blr": (set(), set()),
    "C3_movk_no_call": ({0x41}, {0x41}),
    "C4_movk_callee_saved": ({0x41}, {0x41}),
    "C5_full_write_after_call": ({0x41}, {0x41}),
    "C6_full_write_repairs_movk": ({0x41}, {0x41}),
    "C7_callee_saved_two_calls": ({0x41}, {0x41}),
    "C8_movk_x64_across_bl": (set(), set()),
}


def test_contract_covers_exactly_the_fixture_eight_shapes():
    assert set(CASES) == set(POST_FIX)
    assert len(CASES) == 8


@pytest.mark.parametrize("name", sorted(POST_FIX))
def test_movk_post_fix_contract_plain_and_rich(name):
    stream = CASES[name][0]
    # fixture call convention: plain gets bare (op, args) pairs, rich
    # gets (pc, op, args) with pc = 0x1000 + 4*i
    rich_stream = [(0x1000 + 4 * i,) + tuple(item)
                   for i, item in enumerate(stream)]
    plain = mod.slot_offsets(list(stream))
    rich = mod.slot_offsets(rich_stream)
    want_plain, want_rich = POST_FIX[name]
    assert plain == want_plain, (name, "plain", sorted(plain))
    assert rich == want_rich, (name, "rich", sorted(rich))