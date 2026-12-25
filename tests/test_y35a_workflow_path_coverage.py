"""Contract test: workflow path filters must cover the inputs their gates read.

Background: L-2026-12-02-02 and L-2026-12-12-06 are the same defect seen
twice. A workflow path filter was written from the files a change happened to
touch, instead of from the repository inputs its steps actually read. The
consequence is silent: a gate stops running whenever the artifact it guards
changes, and nothing turns red.

This test pins the relationship. Each entry below names a gate test and the
repository inputs that gate reads. The test asserts two things:

1. the gate source really contains a reference to that input, so the mapping
   cannot drift away from the code it describes; and
2. the package workflow's push and pull_request path filters both cover that
   input, either by an exact entry or by a directory glob that contains it.

Removing a path entry, renaming an input, or pointing a gate at a new file
without declaring it here all fail this test.
"""

from __future__ import annotations

from pathlib import Path
import re
import json
import unittest


ROOT = Path(__file__).resolve().parents[1]
PACKAGE_WORKFLOW = ROOT / ".github/workflows/y35a-ci-package.yml"
VALIDATION_WORKFLOW = ROOT / ".github/workflows/unixnu-validation.yml"

# gate source -> repository inputs that the gate reads
GATE_INPUTS: dict[str, tuple[str, ...]] = {
    "tests/test_y35a_d2_d3_offline_driver_gate.py": (
        "docs/design/d2-d3-offline-driver-matrix-20261202.md",
        "devices.toml",
        "components.toml",
        "profiles/arch/arm64/patches/xnu/series",
        # G-RUN-ALLOWED registered-window exemption (exp41 G8 batch,
        # adapted from the verified exp40-line fix 81ccd81): the gate
        # now reads both registered bindings and their landed plans.
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
        "evidence/run-plans/Y35A-EXP-20261212-40-run-plan.md",
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
        "evidence/run-plans/Y35A-EXP-20261213-41-run-plan.md",
        "evidence/device-runs/Y35A-EXP-20261214-42/exp42-binding.json",
        "evidence/run-plans/Y35A-EXP-20261214-42-run-plan.md",
    ),
    "tests/test_y35a_data_resolver_source_contract.py": (
        "patches/xnu/native-y35a-data-mount-v2.patch",
    ),
    # exp-30b LINKED-GATE wiring (design §4.4a/§7): the normalize contract
    # test imports the mother gate under evidence/, which no directory glob
    # in either workflow watched before this registration. GATE_INPUTS is
    # declaration-driven — new gates must be listed here by hand.
    "tests/test_y35a_linked_gate_normalize.py": (
        "evidence/gates/2026-12-10T0015Z-exp30/gen_linked_gate.py",
    ),
    # exp-30b LINKED-GATE (30b copy-and-reanchor): the 30b contract test
    # imports the 30b gate under evidence/ and recomputes the order-38
    # patch line deltas from the pinned patch bytes. The mother entry
    # above stays: the mother contract test still reads the mother gate.
    "tests/test_y35a_linked_gate_30b_normalize.py": (
        "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py",
        "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch",
    ),
    # exp40 LINKED-GATE (G5, derived from the 30b normalize mother): the
    # exp40 contract imports the exp40 gate under evidence/ and
    # recomputes BOTH observation patches' line deltas from the pinned
    # bytes (order-38 + order-40; the exp31 chain lacks order 38).
    "tests/test_y35a_linked_gate_exp40_normalize.py": (
        "evidence/gates/2026-12-13T0125Z-exp40/gen_linked_gate_exp40.py",
        "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch",
        "patches/xnu/native-y35a-mountroot-path-probe-v2.patch",
    ),
    # exp40 LINKED-GATE formal Actions workflow wiring lock (30b precedent):
    # the test reads the exp40 workflow and the exp40-owned pin manifest.
    "tests/test_y35a_linked_gate_exp40_workflow.py": (
        ".github/workflows/y35a-linked-gate-exp40.yml",
        "evidence/gates/2026-12-13T0125Z-exp40/PINS-exp40.json",
    ),
    # exp41 LINKED-GATE formal Actions workflow wiring lock (exp40
    # precedent): the test reads the exp41 workflow and the exp41-owned
    # pin manifest.
    "tests/test_y35a_linked_gate_exp41_workflow.py": (
        ".github/workflows/y35a-linked-gate-exp41.yml",
        "evidence/gates/2026-12-13T0902Z-exp41/PINS-exp41.json",
    ),
    # exp41 LINKED-GATE normalize (derived from the exp40 normalize
    # mother): the contract imports the exp41 gate, recomputes order-41
    # line deltas from the pinned patch bytes, reads the 30b mother gate
    # for the shared negative-blob checks and drives the real decoder CLI.
    "tests/test_y35a_linked_gate_exp41_normalize.py": (
        "evidence/gates/2026-12-13T0902Z-exp41/gen_linked_gate_exp41.py",
        "patches/xnu/native-y35a-sysctl-register-probe-v1.patch",
        "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py",
        "scripts/y35a/decode_y35a_page.py",
    ),
    # exp42 LINKED-GATE formal Actions workflow wiring lock (exp41
    # precedent): the test reads the exp42 workflow and the exp42-owned
    # pin manifest.
    "tests/test_y35a_linked_gate_exp42_workflow.py": (
        ".github/workflows/y35a-linked-gate-exp42.yml",
        "evidence/gates/2026-12-14T0202Z-exp42/PINS-exp42.json",
    ),
    # exp42 LINKED-GATE normalize (derived from the exp41 normalize
    # mother): the contract imports the exp42 gate, recomputes the
    # idempotent guard patch line deltas from the pinned bytes, reads
    # the 30b mother gate for the shared negative-blob checks, the
    # and drives the real decoder CLI. The mother exp41 tracked xz
    # (baseline derivation quadruple pin) is read through split path
    # literals in the contract; its watch coverage comes from the
    # package workflow's evidence/gates/2026-12-13T0902Z-exp41/** glob
    # (exp41 registration), so no full-path GATE_INPUTS entry here.
    "tests/test_y35a_linked_gate_exp42_normalize.py": (
        "evidence/gates/2026-12-14T0202Z-exp42/gen_linked_gate_exp42.py",
        "patches/xnu/native-y35a-sysctl-idempotent-v1.patch",
        "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py",
        "scripts/y35a/decode_y35a_page.py",
    ),
    # exp43 LINKED-GATE formal Actions workflow wiring lock (exp42
    # precedent): the test reads the exp43 workflow and the exp43-owned
    # pin manifest.
    "tests/test_y35a_linked_gate_exp43_workflow.py": (
        ".github/workflows/y35a-linked-gate-exp43.yml",
        "evidence/gates/2026-12-14T2341Z-exp43/PINS-exp43.json",
    ),
    # exp43 LINKED-GATE normalize (derived from the exp42 normalize
    # mother): the contract imports the exp43 gate, recomputes the TWO
    # experiment patch line deltas (order-42 pthread-shim-null-guard,
    # order-43 launchd-window-probe) from the pinned bytes, reads the
    # 30b mother gate for the shared negative-blob checks, and drives
    # the real decoder CLI. The mother exp42 tracked xz (baseline
    # derivation quadruple pin) is read through split path literals in
    # the contract; its watch coverage comes from the package
    # workflow's evidence/gates/2026-12-14T0202Z-exp42/** glob (exp42
    # registration), so no full-path GATE_INPUTS entry here.
    "tests/test_y35a_linked_gate_exp43_normalize.py": (
        "evidence/gates/2026-12-14T2341Z-exp43/gen_linked_gate_exp43.py",
        "patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch",
        "patches/xnu/native-y35a-launchd-window-probe-v1.patch",
        "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py",
        "scripts/y35a/decode_y35a_page.py",
    ),
    # exp40 pins contract (ruling C2): reads the exp40 manifest, the exp40
    # gate's pinned constants, and the shared 30b manifest for the three
    # negative blobs' value equality.
    "tests/test_y35a_disasm_pins_exp40.py": (
        "evidence/gates/2026-12-13T0125Z-exp40/PINS-exp40.json",
        "evidence/gates/2026-12-13T0125Z-exp40/gen_linked_gate_exp40.py",
        "evidence/gates/disasm-pins/PINS.json",
    ),
    # exp-30b LINKED-GATE formal Actions inputs: the committed xz disasm
    # pins must stay byte-equal to the gate's own pinned sha constants,
    # so the pins contract reads both the manifest and the gate source.
    "tests/test_y35a_disasm_pins.py": (
        "evidence/gates/disasm-pins/PINS.json",
        "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py",
    ),
    # exp-30b LINKED-GATE formal Actions workflow wiring lock: the test
    # reads the workflow itself and the fifth (candidate-stripped) pin
    # manifest entry; both must stay watched.
    "tests/test_y35a_linked_gate_workflow.py": (
        ".github/workflows/y35a-linked-gate.yml",
        "evidence/gates/disasm-pins/PINS.json",
    ),
    # exp-30b PROBE-GATE (design rev6.11): the gates suite drives the real
    # decoder CLI over the 69-page matrix and the 77/79 clause-A pair, both
    # with their expected tables. Fixture directories live under tests/, so
    # the validation globs already watch them; the package workflow needs
    # explicit entries for every input declared here.
    "tests/test_y35a_exp30b_gates.py": (
        "scripts/y35a/decode_y35a_page.py",
        "tests/fixtures/exp30b-probe-pages/expected.tsv",
        "tests/fixtures/exp30b-rev611-pages/expected.tsv",
    ),
    # exp-30b write-order hygiene gate (seven-page adjudication batch): the
    # test imports the fixture generator (checker + PAGES payloads) and
    # reads the landed page bins slot-by-slot. Both inputs live under the
    # probe-pages fixture directory; the comment anchor in the gate source
    # pins the full literal paths.
    "tests/test_y35a_exp30b_write_order.py": (
        "tests/fixtures/exp30b-probe-pages/gen_probe_pages.py",
        "tests/fixtures/exp30b-probe-pages/33-c7-cross-window.bin",
    ),
    # exp-30b dialect normalizer (plan B, six locks): the contract reads the
    # 30b gate, the frozen 14 stripped pin manifest, and the committed LLVM
    # 17 sample / LLVM 14 symtab fixtures with their identity manifest.
    "tests/test_y35a_dialect_normalizer.py": (
        "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py",
        "evidence/gates/disasm-pins/PINS.json",
        "tests/fixtures/exp30b-dialect/DIALECT.json",
        "tests/fixtures/exp30b-dialect/runner17-candidate.disasm.xz",
        "tests/fixtures/exp30b-dialect/candidate-symtab-objdump-t.txt.xz",
    ),
    # defect-k eight-shape contract: CASES are AST-extracted from the
    # committed three-generation audit fixture (sha-pinned in the test).
    "tests/test_y35a_movk_defect_k_contract.py": (
        "evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py",
        "tests/fixtures/exp30b-movk/movk_generational_matrix.py",
    ),
    # exp-30b derived boot/capture contract (run plan Device operations 1/3
    # + Rulings 14): reads the derived scripts, their binding, the frozen
    # exp-31 templates and the in-repo external tool copies. All live under
    # evidence/, watched by the evidence/** glob in both workflows.
    "tests/test_y35a_exp30b_boot_capture.py": (
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_boot.py",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_capture.py",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
        "evidence/device-runs/Y35A-EXP-20261210-31/exp31_boot.py",
        "evidence/device-runs/Y35A-EXP-20261210-31/exp31_capture.py",
        "evidence/tools/fb2.py",
        "evidence/tools/usb_watch.py",
    ),
    # exp40 variant contract (order-40 mountroot path probe): reads the
    # landed manifest/provenance pair, the frozen probe patch, the exp-31
    # baseline page and the three workflows plus the package allowlist it
    # asserts wiring against. ci/ and patches/xnu/ entries are listed
    # explicitly in the package workflow paths (no directory glob).
    "tests/test_y35a_exp40_variant_contract.py": (
        "ci/native-build-manifest.r208-exp40-v1.json",
        "ci/native-source-provenance.r208-exp40-v1.json",
        "patches/xnu/native-y35a-mountroot-path-probe-v2.patch",
        "evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin",
        ".github/workflows/unixnu-validation.yml",
        ".github/workflows/r208-tf-validation.yml",
        ".github/workflows/y35a-ci-package.yml",
        "scripts/ci/build_y35a_ci_package.py",
        "scripts/ci/verify_r208_native_kernel.py",
    ),
    # exp41 variant contract (order-40 sysctl-register probe): same input
    # shape as the exp40 variant contract above, pointed at the exp41 pair,
    # the sysctl-register probe and the landed pre-registered DESIGN.
    "tests/test_y35a_exp41_variant_contract.py": (
        "ci/native-build-manifest.r208-exp41-v1.json",
        "ci/native-source-provenance.r208-exp41-v1.json",
        "patches/xnu/native-y35a-sysctl-register-probe-v1.patch",
        "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md",
        "evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin",
        ".github/workflows/unixnu-validation.yml",
        ".github/workflows/r208-tf-validation.yml",
        ".github/workflows/y35a-ci-package.yml",
        "scripts/ci/build_y35a_ci_package.py",
        "scripts/ci/verify_r208_native_kernel.py",
    ),
    # exp42 variant contract (order-41 sysctl idempotence guard): same
    # input shape as the exp41 variant contract above, pointed at the
    # exp42 pair, the frozen guard patch, the landed pre-registered
    # DESIGN, the pre-4 measured baseline page and the exp41 base-chain
    # manifest it freezes orders 0..40 against.
    "tests/test_y35a_exp42_variant_contract.py": (
        "ci/native-build-manifest.r208-exp42-v1.json",
        "ci/native-source-provenance.r208-exp42-v1.json",
        "patches/xnu/native-y35a-sysctl-idempotent-v1.patch",
        "evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md",
        "evidence/device-runs/Y35A-EXP-20261214-42/captures/probe1-page.bin",
        "ci/native-build-manifest.r208-exp41-v1.json",
        ".github/workflows/unixnu-validation.yml",
        ".github/workflows/r208-tf-validation.yml",
        ".github/workflows/y35a-ci-package.yml",
        "scripts/ci/build_y35a_ci_package.py",
        "scripts/ci/verify_r208_native_kernel.py",
    ),
    # exp43 variant contract (order-42 pthread shim NULL guard + order-43
    # launchd-window probe): reads the landed manifest/provenance pair, the
    # two frozen patches, the EV43 design, the exp42 baseline page and the
    # exp42 base manifest plus the same three workflows and package
    # allowlist. ci/, patches/xnu/ and tests/ entries are explicit in the
    # package workflow paths; evidence/ is covered by its directory glob.
    "tests/test_y35a_exp43_variant_contract.py": (
        "ci/native-build-manifest.r208-exp43-v1.json",
        "ci/native-source-provenance.r208-exp43-v1.json",
        "patches/xnu/native-y35a-pthread-shim-null-guard-v1.patch",
        "patches/xnu/native-y35a-launchd-window-probe-v1.patch",
        "evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md",
        "evidence/device-runs/Y35A-EXP-20261214-42/captures/probe1-page.bin",
        "ci/native-build-manifest.r208-exp42-v1.json",
        ".github/workflows/unixnu-validation.yml",
        ".github/workflows/r208-tf-validation.yml",
        ".github/workflows/y35a-ci-package.yml",
        "scripts/ci/build_y35a_ci_package.py",
        "scripts/ci/verify_r208_native_kernel.py",
    ),
    # exp42 decoder sixth-key contract: loads the real decoder module
    # via EXP42_DECODER (repo-relative default) and locks the sixth
    # closed key against the exp42 DESIGN pre-registered clause (slot
    # set inherits exp41 verbatim, adjudication table inherited).
    "tests/test_y35a_exp42_decoder_key.py": (
        "scripts/y35a/decode_y35a_page.py",
        "evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md",
    ),
    # exp43 decoder seventh-key contract: loads the real decoder module
    # via EXP43_DECODER (repo-relative default) and locks the seventh
    # closed key against the exp43 DESIGN pre-registered clause (36-slot
    # independent row, order-42/43 marker + snapshot semantics).
    "tests/test_y35a_exp43_decoder_key.py": (
        "scripts/y35a/decode_y35a_page.py",
        "evidence/device-runs/Y35A-EXP-20261215-43/DESIGN.md",
    ),
    # exp40 binding backfill (G3 21-key batch): reads the landed exp40
    # binding, the 30B binding count pair and the validation focused list
    # (HEAD blobs). Both bindings live under evidence/, watched by the
    # evidence/** glob in both workflows; the workflow file is listed
    # explicitly in the package workflow paths.
    "tests/test_y35a_exp40_binding_backfill.py": (
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
        ".github/workflows/unixnu-validation.yml",
    ),
    # cur-bt v59 bring-up contract: reads the frozen v59 probe patch, which
    # carries the y35a_slots / y35a_mode / y35a_layer0 lines the package
    # gate decodes.  The patch was absent from both package filters until
    # 5c34082, so a push that only touched it built no kernel artifact and
    # nothing turned red; this entry pins it.
    "tests/test_y35a_v59_bringup_contract.py": (
        "patches/xnu/native-y35a-cur-bt-v59.patch",
    ),
    "tests/test_y35a_exp41_boot_capture.py": (
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py",
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41_capture.py",
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40_boot.py",
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40_capture.py",
        "evidence/device-runs/Y35A-EXP-20261212-40/captures/candidate-page.bin",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_boot.py",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_capture.py",
        "evidence/tools/fb2.py",
        "evidence/tools/usb_watch.py",
        ".github/workflows/unixnu-validation.yml",
    ),
    # exp41 condition-3 atomic fail-safe dra writeback contract: reads the
    # hardened entries, the repinned binding and EV41 SHA256SUMS, the
    # exp40 frozen baseline page, both sibling bindings (committed count
    # pair over three generations), the in-repo tool copies and the
    # validation focused list (HEAD-blob count pair). Full path literals
    # are anchored in the contract docstring.
    "tests/test_y35a_exp41_dra_writeback.py": (
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41_boot.py",
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41_capture.py",
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
        "evidence/device-runs/Y35A-EXP-20261213-41/SHA256SUMS",
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
        "evidence/device-runs/Y35A-EXP-20261212-40/captures/candidate-page.bin",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
        "evidence/tools/fb2.py",
        "evidence/tools/usb_watch.py",
        ".github/workflows/unixnu-validation.yml",
    ),
    "tests/test_y35a_exp41_binding_backfill.py": (
        "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
        "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md",
        "evidence/device-runs/Y35A-EXP-20261212-40/criteria/exp40-compare-plan.md",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
        "evidence/run-plans/Y35A-EXP-20261213-41-run-plan.md",
        "ci/native-build-manifest.r208-exp41-v1.json",
        "ci/native-source-provenance.r208-exp41-v1.json",
        "ci/native-build-manifest.r208-fallback-v3.json",
        "ci/native-source-provenance.r208-fallback-v3.json",
        "scripts/y35a/decode_y35a_page.py",
        "tests/test_y35a_exp41_gates.py",
        ".github/workflows/unixnu-validation.yml",
    ),
    # exp42 binding backfill (G3 21-key batch, focused 66->67): same shape
    # as the exp41 entry, reanchored to the exp42 identity pair; the
    # exp42 manifest/provenance replace the exp41 pair, the shared
    # exp40 compare-plan and fallback v3 pair stay.
    "tests/test_y35a_exp42_binding_backfill.py": (
        "evidence/device-runs/Y35A-EXP-20261214-42/exp42-binding.json",
        "evidence/device-runs/Y35A-EXP-20261214-42/DESIGN.md",
        "evidence/device-runs/Y35A-EXP-20261212-40/criteria/exp40-compare-plan.md",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
        "evidence/run-plans/Y35A-EXP-20261214-42-run-plan.md",
        "ci/native-build-manifest.r208-exp42-v1.json",
        "ci/native-source-provenance.r208-exp42-v1.json",
        "ci/native-build-manifest.r208-fallback-v3.json",
        "ci/native-source-provenance.r208-fallback-v3.json",
        "scripts/y35a/decode_y35a_page.py",
        "tests/test_y35a_exp41_gates.py",
        ".github/workflows/unixnu-validation.yml",
    ),
    # exp40 PROBE-GATE (G4 landing): the gates suite drives the real
    # decoder CLI over the 57-page matrix with its expected table, the
    # machine-readable probe matrix and the fixture generator (hygiene
    # checker + PAGES payloads). The comment anchor in the gate source
    # pins the full literal paths; the package workflow needs the gates
    # file and the exp40 fixture glob explicitly.
    "tests/test_y35a_exp40_gates.py": (
        "scripts/y35a/decode_y35a_page.py",
        "tests/fixtures/exp40-probe-pages/expected.tsv",
        "tests/fixtures/exp40-probe-pages/probe-matrix.json",
        "tests/fixtures/exp40-probe-pages/gen_probe_pages.py",
    ),
    # exp41 PROBE-GATE adjudication contract (storage P2 wiring batch):
    # drives the real decoder module over the DESIGN pre-registered
    # adjudication table (inline cases, no fixture directory yet). The
    # DESIGN path literal lives in the gate source header; the decoder is
    # imported via EXP41_DECODER with this repo-relative default.
    "tests/test_y35a_exp41_gates.py": (
        "scripts/y35a/decode_y35a_page.py",
        "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md",
    ),
    # exp41 C5=3 非法现场 rc3 回归锁(C5 越闸修复成对批): imports the real
    # decoder module via EXP41_DECODER (repo-relative default) and locks the
    # exp40 M0/M6 completeness prefix ahead of the SR-* ladder, per the
    # DESIGN pre-registered preamble (身份四验+M0 沿用 exp40 口径).
    "tests/test_y35a_exp41_c5_illegal_rc3.py": (
        "scripts/y35a/decode_y35a_page.py",
        "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md",
    ),
    # exp41 PROBE-GATE page-matrix contract (probe integration batch,
    # landed from staging): 31-page fixture matrix + landed generator,
    # exp40 gates precedent shape. DESIGN pre-registered table is the
    # truth source for every expected row.
    "tests/test_y35a_exp41_probe_contract.py": (
        "scripts/y35a/decode_y35a_page.py",
        "evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md",
        "tests/fixtures/exp41-probe-pages/expected.tsv",
        "tests/fixtures/exp41-probe-pages/probe-matrix.json",
        "tests/fixtures/exp41-probe-pages/gen_probe_pages_exp41.py",
    ),
    # exp40 P3 coverage-strength companion (2026-12-13 landing): imports
    # the mother gates contract for dec/PAGES/EXPECTED/MATRIX and pins the
    # frozen exp-31 baseline page for undeclared-slot truth. Same decoder/
    # fixture inputs as the mother entry above; the mother entry stays.
    "tests/test_y35a_exp40_gates_p3_coverage.py": (
        "tests/test_y35a_exp40_gates.py",
        "scripts/y35a/decode_y35a_page.py",
        "tests/fixtures/exp40-probe-pages/expected.tsv",
        "tests/fixtures/exp40-probe-pages/probe-matrix.json",
        "tests/fixtures/exp40-probe-pages/gen_probe_pages.py",
        "evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin",
    ),
    # exp40 derived boot/capture contract (entry landing batch, derived from
    # the 30b mother): reads the derived scripts, their binding, the frozen
    # 30b/31 templates, the exp-31 baseline page, the in-repo external tool
    # copies and the validation focused list (HEAD-blob count pair). All
    # evidence/ inputs are watched by the evidence/** glob in both
    # workflows; the validation workflow file is covered by the explicit
    # entry the backfill contract already declared.
    "tests/test_y35a_exp40_boot_capture.py": (
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40_boot.py",
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40_capture.py",
        "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_boot.py",
        "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b_capture.py",
        "evidence/device-runs/Y35A-EXP-20261210-31/exp31_boot.py",
        "evidence/device-runs/Y35A-EXP-20261210-31/exp31_capture.py",
        "evidence/device-runs/Y35A-EXP-20261210-31/captures/candidate-page.bin",
        "evidence/tools/fb2.py",
        "evidence/tools/usb_watch.py",
        ".github/workflows/unixnu-validation.yml",
    ),
}

# workflow -> directory globs that must be watched by that workflow
# The gate list GATE_INPUTS is expected to declare, pinned as a literal so
# that dropping an entry cannot pass silently.  The subtests this file runs
# are counted per (gate, input) pair, so removing one entry only lowers the
# subtest count: without this pin, "the coverage test still passes" says
# nothing about whether a gate is still declared.  Adding a gate means
# adding its key here, which is the point.
EXPECTED_GATE_KEYS: frozenset[str] = frozenset({
    "tests/test_y35a_d2_d3_offline_driver_gate.py",
    "tests/test_y35a_data_resolver_source_contract.py",
    "tests/test_y35a_dialect_normalizer.py",
    "tests/test_y35a_disasm_pins.py",
    "tests/test_y35a_disasm_pins_exp40.py",
    "tests/test_y35a_exp30b_boot_capture.py",
    "tests/test_y35a_exp30b_gates.py",
    "tests/test_y35a_exp30b_write_order.py",
    "tests/test_y35a_exp40_binding_backfill.py",
    "tests/test_y35a_exp40_boot_capture.py",
    "tests/test_y35a_exp40_gates.py",
    "tests/test_y35a_exp40_gates_p3_coverage.py",
    "tests/test_y35a_exp40_variant_contract.py",
    "tests/test_y35a_exp41_binding_backfill.py",
    "tests/test_y35a_exp41_boot_capture.py",
    "tests/test_y35a_exp41_c5_illegal_rc3.py",
    "tests/test_y35a_exp41_dra_writeback.py",
    "tests/test_y35a_exp41_gates.py",
    "tests/test_y35a_exp41_probe_contract.py",
    "tests/test_y35a_exp41_variant_contract.py",
    "tests/test_y35a_exp42_binding_backfill.py",
    "tests/test_y35a_exp42_decoder_key.py",
    "tests/test_y35a_exp42_variant_contract.py",
    "tests/test_y35a_exp43_decoder_key.py",
    "tests/test_y35a_exp43_variant_contract.py",
    "tests/test_y35a_linked_gate_30b_normalize.py",
    "tests/test_y35a_linked_gate_exp40_normalize.py",
    "tests/test_y35a_linked_gate_exp40_workflow.py",
    "tests/test_y35a_linked_gate_exp41_normalize.py",
    "tests/test_y35a_linked_gate_exp41_workflow.py",
    "tests/test_y35a_linked_gate_exp42_normalize.py",
    "tests/test_y35a_linked_gate_exp42_workflow.py",
    "tests/test_y35a_linked_gate_exp43_normalize.py",
    "tests/test_y35a_linked_gate_exp43_workflow.py",
    "tests/test_y35a_linked_gate_normalize.py",
    "tests/test_y35a_linked_gate_workflow.py",
    "tests/test_y35a_movk_defect_k_contract.py",
    "tests/test_y35a_v59_bringup_contract.py",
})


REQUIRED_WORKFLOW_GLOBS: dict[str, tuple[str, ...]] = {
    ".github/workflows/y35a-ci-package.yml": (
        "docs/design/**",
        "devices.toml",
        "components.toml",
        "profiles/arch/arm64/patches/xnu/series",
        "tests/test_y35a_data_resolver_source_contract.py",
        "tests/test_y35a_d2_d3_offline_driver_gate.py",
        "tests/test_y35a_workflow_path_coverage.py",
        "ci/native-build-manifest.r208-exp30b-v1.json",
        "ci/native-source-provenance.r208-exp30b-v1.json",
        "patches/xnu/native-y35a-exp30b-instrumentation-v1.patch",
        "tests/test_y35a_exp30b_instrumentation.py",
        "evidence/**",
    ),
    ".github/workflows/unixnu-validation.yml": (
        "ci/**",
        "docs/**",
        "scripts/**",
        "tests/**",
        "evidence/**",
        ".github/workflows/y35a-probe.yml",
    ),
    ".github/workflows/r208-tf-validation.yml": (
        ".github/workflows/r208-tf-validation.yml",
        "ci/native-source-provenance.r208.json",
        "ci/manifests/r208-root-fallback-contract.json",
        "ci/native-build-manifest.r208-fallback-v3.json",
        "ci/native-source-provenance.r208-fallback-v3.json",
        "patches/xnu/local-availability.patch",
        "patches/xnu/native-y35a-data-mount-v2.patch",
        "patches/xnu/native-y35a-apfs-preroot-provider-v2.patch",
        "scripts/build-xnu-4903-native.py",
        "scripts/ci/audit_native_source_pins.py",
        "scripts/ci/verify_apfs_preroot_source.py",
        "scripts/ci/verify_r208_fallback_v3_source.py",
        "scripts/ci/verify_r208_native_kernel.py",
        "scripts/ci/run_native_build.py",
        "scripts/y35a/package_native.py",
        "tests/test_y35a_d2_d3_offline_driver_gate.py",
    ),
}


def workflow_paths(text: str, event: str) -> list[str]:
    """Return the path filter entries of one ``on:`` event.

    The workflow uses a single-quoted YAML list under ``paths:``. Only the
    first ``paths:`` block that belongs to the requested event is read.
    """
    event_match = re.search(
        rf"^  {re.escape(event)}:\n(?:(?!^  \w+:).*\n)*?^    paths:\n((?:      - .*\n)+)",
        text,
        re.MULTILINE,
    )
    if event_match is None:
        raise AssertionError(f"no {event}.paths block found")
    return re.findall(r"^      -\s+'?([^'\n]+)'?\s*$", event_match.group(1), re.MULTILINE)


def covered(paths: list[str], candidate: str) -> bool:
    """Return True when a path filter entry covers the candidate path."""
    for entry in paths:
        if entry == candidate:
            return True
        if entry.endswith("/**") and candidate.startswith(entry[:-2]):
            return True
    return False


class WorkflowPathCoverageTest(unittest.TestCase):
    def test_package_workflow_declares_both_path_lists(self) -> None:
        text = PACKAGE_WORKFLOW.read_text(encoding="utf-8")
        for event in ("push", "pull_request"):
            with self.subTest(event=event):
                self.assertTrue(workflow_paths(text, event))

    def test_validation_workflow_declares_both_path_lists(self) -> None:
        text = VALIDATION_WORKFLOW.read_text(encoding="utf-8")
        for event in ("push", "pull_request"):
            with self.subTest(event=event):
                self.assertTrue(workflow_paths(text, event))

    def test_gate_sources_really_read_their_declared_inputs(self) -> None:
        for gate, inputs in GATE_INPUTS.items():
            text = (ROOT / gate).read_text(encoding="utf-8")
            for item in inputs:
                with self.subTest(gate=gate, input=item):
                    self.assertIn(
                        item,
                        text,
                        f"{gate} no longer references {item}; update GATE_INPUTS",
                    )

    def test_package_workflow_watches_every_gate_input(self) -> None:
        text = PACKAGE_WORKFLOW.read_text(encoding="utf-8")
        for event in ("push", "pull_request"):
            paths = workflow_paths(text, event)
            for gate, inputs in GATE_INPUTS.items():
                for item in inputs:
                    with self.subTest(event=event, gate=gate, input=item):
                        self.assertTrue(
                            covered(paths, item),
                            f"{event}.paths does not cover {item} read by {gate}",
                        )

    def test_required_workflow_globs_are_present(self) -> None:
        for workflow, globs in REQUIRED_WORKFLOW_GLOBS.items():
            text = (ROOT / workflow).read_text(encoding="utf-8")
            for event in ("push", "pull_request"):
                paths = workflow_paths(text, event)
                for glob in globs:
                    with self.subTest(workflow=workflow, event=event, glob=glob):
                        self.assertIn(glob, paths)

    def test_gate_inputs_declares_every_expected_gate(self) -> None:
        # The coverage subtests are counted per (gate, input) pair, so a
        # dropped GATE_INPUTS entry only lowers the subtest count and the
        # suite stays green.  Pin the gate key set as a literal so removing
        # a gate, or adding one without updating EXPECTED_GATE_KEYS, fails
        # here instead of passing quietly.
        missing = EXPECTED_GATE_KEYS - set(GATE_INPUTS)
        unexpected = set(GATE_INPUTS) - EXPECTED_GATE_KEYS
        self.assertFalse(
            missing,
            f"GATE_INPUTS no longer declares {sorted(missing)}; "
            "restore the entry or remove its key from EXPECTED_GATE_KEYS",
        )
        self.assertFalse(
            unexpected,
            f"GATE_INPUTS declares {sorted(unexpected)}, which "
            "EXPECTED_GATE_KEYS does not list; add the key there too",
        )

    def test_focused_list_count_pairs_with_binding_counts(self) -> None:
        # paired-pen lock (verifier-line suggestion adopted at the exp43
        # LINKED-GATE authoring batch): the validation focused list entry
        # count must equal probe_gate.validation_pytest_manifest_files in
        # ALL FOUR tracked bindings, in the same pen. A focused-list edit
        # without the binding count bump (or vice versa) fails here
        # instead of drifting silently.
        text = VALIDATION_WORKFLOW.read_text(encoding="utf-8")
        i = text.index("Run focused verifier tests")
        m = re.search(r"\n      - name:", text[i:])
        block = text[i:i + m.start()] if m else text[i:]
        entries = re.findall(r"tests/\S+\.py", block)
        self.assertTrue(entries, "focused list block empty")
        count = len(entries)
        for rel in (
            "evidence/device-runs/Y35A-EXP-20261210-30B/exp30b-binding.json",
            "evidence/device-runs/Y35A-EXP-20261212-40/exp40-binding.json",
            "evidence/device-runs/Y35A-EXP-20261213-41/exp41-binding.json",
            "evidence/device-runs/Y35A-EXP-20261214-42/exp42-binding.json",
        ):
            binding = json.loads((ROOT / rel).read_text(encoding="utf-8"))
            with self.subTest(binding=rel):
                self.assertEqual(
                    binding["probe_gate"]["validation_pytest_manifest_files"],
                    count,
                    f"{rel} probe_gate count != focused list {count}; "
                    "focused-list edits pair with the four binding counts "
                    "in the same pen",
                )

    def test_r208_workflow_paths_cover_manifest_source_files(self) -> None:
        manifest = json.loads(
            (ROOT / "ci/manifests/r208-tf-sd-driver.json").read_text(encoding="utf-8")
        )
        workflow = (ROOT / ".github/workflows/r208-tf-validation.yml").read_text(encoding="utf-8")
        for event in ("push", "pull_request"):
            paths = workflow_paths(workflow, event)
            for source_path in manifest["source_files"]:
                with self.subTest(event=event, source_path=source_path):
                    self.assertTrue(
                        covered(paths, source_path),
                        f"R208 {event}.paths does not cover source_files entry {source_path}",
                    )


if __name__ == "__main__":
    unittest.main()
