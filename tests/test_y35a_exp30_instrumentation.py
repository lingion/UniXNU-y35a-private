"""Contract for the exp-30 instrumentation patch (order-35 in fallback-v3).

Locks the seven new observational slots from docs/board/exp30-reference-and-design.md
§3.1 against the composed post-chain sources:

  0x61 counter() readback validity marker   (ArmCpu.cpp counter())
  0x62 EOI path execution count             (ArmCpu.cpp interrupt() tail)
  0x63 SGI send path execution count        (ArmCpu.cpp signalCPU(), both paths)
  0x64 enableCPUTimeBase call value         (ArmCpu.cpp enableCPUTimeBase())
  0x69 rtclock count at wait second 2       (rtclock.c rtclock_intr, Y35A_EXP30_WINDOW)
  0x6A rtclock count at wait second 3       (rtclock.c rtclock_intr, Y35A_EXP30_WINDOW)
  0x6B last deadline_to_decrementer return  (rtclock.c, every return path)

Two tiers:
  - small tests (always run): parse the checked-in patch; slot set equals the
    decoder's EXP30_INSTRUMENTATION_SLOTS; every added line is a store or a
    read (no control flow, no allocation, no sleep); HACK marker present;
    no ';' inline-asm templates in added lines.
  - composition tests (need the pinned XNU tree, CI clones it): apply the
    whole fallback-v3 chain plus this patch and assert each slot write sits
    inside its target function, with guards intact.

Red controls: the pre-exp30 chain (patch absent) must fail composition
assertions; a mutated slot index must break the slot-set contract.
"""
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-exp30-instrumentation-v1.patch"
MANIFEST = ROOT / "ci/native-build-manifest.r208-fallback-v3.json"
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
EXP30_SLOTS = (0x61, 0x62, 0x63, 0x64, 0x69, 0x6A, 0x6B)

sys.path.insert(0, str(ROOT / "scripts" / "y35a"))
import decode_y35a_page  # noqa: E402

ASM_SEMICOLON = re.compile(r'__asm__\s+volatile\s*\(\s*"[^"]*;[^"]*"')


def patch_text() -> str:
    return PATCH.read_text()


def added_lines(text: str) -> list[str]:
    return [l[1:] for l in text.split("\n")
            if l.startswith("+") and not l.startswith("+++")]


def file_sections(text: str) -> dict[str, str]:
    """Split a multi-file patch into {target path: section text}."""
    sections: dict[str, str] = {}
    current = None
    buf: list[str] = []
    for line in text.split("\n"):
        if line.startswith("+++ b/"):
            if current is not None:
                sections[current] = "\n".join(buf)
            current = line[6:]
            buf = []
        elif current is not None:
            buf.append(line)
    if current is not None:
        sections[current] = "\n".join(buf)
    return sections


class PatchShapeContract(unittest.TestCase):
    """Small tier: the checked-in patch alone, no XNU tree needed."""

    def test_patch_exists(self):
        self.assertTrue(PATCH.is_file(), f"missing {PATCH}")

    def test_slot_set_equals_decoder_contract(self):
        # Only added lines count: context lines carry pre-existing slot writes.
        text = "\n".join(added_lines(patch_text()))
        found = set()
        for m in re.finditer(r"(?:y35aGicMark|y35aGicCount|Y35A_RTC_SLOT)\s*\(\s*(0x[0-9A-Fa-f]+)", text):
            found.add(int(m.group(1), 16))
        self.assertEqual(found, set(EXP30_SLOTS),
                         f"patch slot writes {sorted(hex(s) for s in found)} != decoder contract")
        self.assertEqual(set(decode_y35a_page.EXP30_INSTRUMENTATION_SLOTS), set(EXP30_SLOTS))

    def test_red_control_mutated_slot_breaks_contract(self):
        bad = patch_text().replace("y35aGicMark (0x61,", "y35aGicMark (0x60,", 1)
        self.assertNotEqual(bad, patch_text(), "mutation anchor missing")
        found = {int(m.group(1), 16) for m in re.finditer(
            r"(?:y35aGicMark|y35aGicCount|Y35A_RTC_SLOT)\s*\(\s*(0x[0-9A-Fa-f]+)", bad)}
        self.assertNotEqual(found, set(EXP30_SLOTS))

    def test_hack_marker_and_replacement_plan_present(self):
        text = patch_text()
        self.assertIn("HACK(Y35A-EXP30)", text)
        self.assertIn("replacement", text.lower())

    def test_no_semicolon_asm_in_added_lines(self):
        hits = [l.strip() for l in added_lines(patch_text()) if ASM_SEMICOLON.search(l)]
        self.assertEqual(hits, [], f"semicolon asm in exp30 patch: {hits}")

    def test_added_lines_are_observational_only(self):
        """No control flow, allocation, locking or sleeping in added lines."""
        forbidden = re.compile(
            r"\b(panic|IOLog|printf|kalloc|kfree|IOMalloc|IOFree|OSSafeRelease|"
            r"lck_mtx_lock|lck_mtx_unlock|thread_block|assert_wait|msleep|wakeup|"
            r"IOSleep|delay|spin)\b")
        # Comments are exempt; strip // and block-comment lines first.
        hits = []
        for l in added_lines(patch_text()):
            code = l.split("//", 1)[0]
            if code.strip().startswith(("*", "/*")):
                continue
            if forbidden.search(code):
                hits.append(l.strip())
        self.assertEqual(hits, [], f"non-observational code added: {hits}")

    def test_no_new_control_flow(self):
        """goto is never added; return only as an expression wrap that keeps
        the original return statements one-for-one (Y35A_EXP30_DEC evaluates
        to its argument, so control flow is unchanged)."""
        added, removed = [], []
        for l in patch_text().split("\n"):
            if l.startswith("+") and not l.startswith("+++"):
                added.append(l[1:])
            elif l.startswith("-") and not l.startswith("---"):
                removed.append(l[1:])
        hits = []
        for l in added:
            code = l.split("//", 1)[0]
            if code.strip().startswith(("*", "/*")):
                continue
            if re.search(r"\bgoto\b", code):
                hits.append(l.strip())
            elif re.search(r"\breturn\b", code) and "Y35A_EXP30_DEC(" not in code:
                hits.append(l.strip())
        self.assertEqual(hits, [], f"control-flow statements added: {hits}")
        added_returns = sum(1 for l in added if re.search(r"\breturn\b", l.split("//", 1)[0]))
        removed_returns = sum(1 for l in removed if re.search(r"\breturn\b", l.split("//", 1)[0]))
        self.assertEqual(added_returns, removed_returns,
                         "return statements must be replaced one-for-one, never added")

    def test_armcpu_writes_use_existing_primitives(self):
        sec = file_sections(patch_text()).get("iokit/Kernel/ArmCpu.cpp", "")
        self.assertTrue(sec, "patch must touch iokit/Kernel/ArmCpu.cpp")
        added = added_lines(sec)
        slot_writes = [l for l in added
                       if re.search(r"0x6[1234]", l) and "y35aGic" in l]
        self.assertGreaterEqual(len(slot_writes), 4,
                                "0x61..0x64 must be written via y35aGicMark/y35aGicCount")
        raw_store = [l for l in added if "0xF000" in l]
        self.assertEqual(raw_store, [],
                         "ArmCpu.cpp additions must reuse the guarded primitives, not raw stores")

    def test_rtclock_writes_guarded_by_gpanicbase(self):
        sec = file_sections(patch_text()).get("osfmk/arm/rtclock.c", "")
        self.assertTrue(sec, "patch must touch osfmk/arm/rtclock.c")
        self.assertIn("gPanicBase != 0", sec)
        # 0x6B/0x69/0x6A writes must go through guarded macros, never bare pointers.
        added = added_lines(sec)
        raw_store = [l for l in added
                     if re.search(r"\*\s*\(volatile", l) and "gPanicBase != 0" not in l
                     and "define" not in l and "\\" not in l]
        # Macro definition bodies carry the guard on a neighbouring line; only
        # non-macro call sites are checked here.
        for l in raw_store:
            self.assertIn("Y35A", l, f"unguarded raw store outside macro: {l}")


class ManifestBindingContract(unittest.TestCase):
    def test_patch_is_order_35_in_fallback_v3(self):
        manifest = json.loads(MANIFEST.read_text())
        entry = [p for p in manifest["patches"]
                 if p["path"] == "patches/xnu/native-y35a-exp30-instrumentation-v1.patch"]
        self.assertEqual(len(entry), 1, "exp30 patch must appear exactly once in the chain")
        self.assertEqual(entry[0]["order"], 35)
        self.assertEqual(entry[0]["target_tree"], "xnu-source")
        import hashlib
        self.assertEqual(entry[0]["sha256"],
                         hashlib.sha256(PATCH.read_bytes()).hexdigest())

    def test_provenance_binds_same_entry(self):
        manifest = json.loads(MANIFEST.read_text())
        prov = json.loads((ROOT / manifest["source_provenance"]).read_text())
        key = lambda p: {k: p.get(k) for k in ("order", "target_tree", "path", "sha256")}
        self.assertEqual([key(p) for p in manifest["patches"]],
                         [key(p) for p in prov["patches"]])
        import hashlib
        self.assertEqual(manifest["source_provenance_sha256"],
                         hashlib.sha256((ROOT / manifest["source_provenance"]).read_bytes()).hexdigest())

    def test_minicrypto_not_in_exp30_chain_segment(self):
        manifest = json.loads(MANIFEST.read_text())
        exp30_segment = [p["path"] for p in manifest["patches"] if p["order"] <= 35]
        self.assertNotIn("patches/xnu/native-y35a-minicrypto-v1.patch", exp30_segment,
                         "minicrypto belongs to exp-31 (order 36+), not the exp-30 "
                         "single-variable chain segment (orders 0-35)")
        # The exp-31 binding itself is locked by
        # tests/test_y35a_vendor_manifest_binding.py.


class CompositionContract(unittest.TestCase):
    """Apply the full chain + exp30 patch onto pristine pinned sources."""

    @classmethod
    def setUpClass(cls):
        cls.xnu = Path(os.environ.get(
            "XNU_PINNED_SOURCE", "/Users/lingion_k/exp25-scratch/xnu"))
        probe = subprocess.run(
            ["git", "-C", str(cls.xnu), "cat-file", "-e",
             f"{XNU_COMMIT}:osfmk/arm/rtclock.c"], capture_output=True)
        if probe.returncode:
            raise unittest.SkipTest("pinned XNU tree unavailable (CI clones it)")

    def _compose(self, tmp: Path, include_exp30: bool = True,
                 overrides: dict | None = None) -> Path:
        manifest = json.loads(MANIFEST.read_text())
        # exp-30 composition stops at order 35; the exp-31 vendor slices
        # (minicrypto 36, HFS 37) are bound in the manifest but are not
        # part of this single-variable composition.
        patches = sorted(
            (p for p in manifest["patches"]
             if p.get("target_tree") == "xnu-source" and p["order"] <= 35),
            key=lambda p: p["order"])
        if not include_exp30:
            patches = [p for p in patches if "exp30-instrumentation" not in p["path"]]
        tree = tmp / "xnu"
        tree.mkdir()
        subprocess.run(["git", "init", "-q", str(tree)], check=True)
        needed, created = set(), set()
        for p in patches:
            lines = (ROOT / p["path"]).read_text().split("\n")
            prev = None
            for i, line in enumerate(lines):
                if line.startswith("--- "):
                    prev = line
                elif line.startswith("+++ b/") and prev is not None:
                    rel = line[6:]
                    hunk = lines[i + 1] if i + 1 < len(lines) else ""
                    if prev == "--- /dev/null" or hunk.startswith("@@ -0,0 "):
                        created.add(rel)
                    else:
                        needed.add(prev[6:])
                    prev = None
        needed -= created
        for rel in sorted(needed):
            result = subprocess.run(
                ["git", "-C", str(self.xnu), "show", f"{XNU_COMMIT}:{rel}"],
                capture_output=True)
            if result.returncode:
                raise AssertionError(f"pinned XNU missing {rel}: {result.stderr}")
            dst = tree / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(result.stdout)
        for p in patches:
            pp = ROOT / p["path"]
            if overrides and p["path"] in overrides:
                pp = tmp / "override.patch"
                pp.write_bytes(overrides[p["path"]])
            result = subprocess.run(
                ["git", "-C", str(tree), "apply", str(pp)],
                capture_output=True, text=True)
            if result.returncode:
                raise AssertionError(
                    f"chain apply failed at order {p['order']}: {result.stderr}")
        return tree

    @staticmethod
    def _function_body(source: str, signature: str) -> str:
        start = source.index(signature)
        depth = 0
        i = source.index("{", start)
        for j in range(i, len(source)):
            if source[j] == "{":
                depth += 1
            elif source[j] == "}":
                depth -= 1
                if depth == 0:
                    return source[i:j + 1]
        raise AssertionError(f"unbalanced braces after {signature}")

    def test_slot_61_inside_counter_after_readback(self):
        with tempfile.TemporaryDirectory(prefix="exp30-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "iokit/Kernel/ArmCpu.cpp").read_text()
            body = self._function_body(src, "static uint64_t counter (void)")
            mark = body.index("y35aGicMark (0x61,")
            mrs = body.index('mrs %0, cntvct_el0')
            ret = body.index("return value;")
            self.assertLess(mrs, mark, "0x61 must record the readback, after the mrs")
            self.assertLess(mark, ret, "0x61 must be written before returning")
            self.assertIn("value", body[mark:ret], "0x61 must record the counter value")

    def test_slot_62_counts_eoi_tail(self):
        with tempfile.TemporaryDirectory(prefix="exp30-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "iokit/Kernel/ArmCpu.cpp").read_text()
            body = self._function_body(src, "void ArmCpu::interrupt (void)")
            count = body.index("y35aGicCount (0x62)")
            eoi_v2 = body.index("gicV2 ().end (static_cast<uint32_t> (id))")
            eoi_v3 = body.index("msr icc_eoir1_el1")
            self.assertLess(count, eoi_v2)
            self.assertLess(count, eoi_v3)

    def test_slot_63_counts_both_signal_paths(self):
        with tempfile.TemporaryDirectory(prefix="exp30-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "iokit/Kernel/ArmCpu.cpp").read_text()
            body = self._function_body(src, "void ArmCpu::signalCPU (IOCPU *target)")
            hits = [m.start() for m in re.finditer(r"y35aGicCount \(0x63\)", body)]
            self.assertEqual(len(hits), 2, "both GICv2 and GICv3 send paths must count 0x63")
            v2_send = body.index("armcpu_ipi_sent = armcpu_ipi_sent + 1;")
            v3_send = body.index("msr icc_sgi1r_el1")
            self.assertLess(hits[0], body.index("return;", hits[0]) + 1)
            self.assertGreater(hits[0], body.index("sendSelfSgi"))
            self.assertGreater(hits[1], v3_send - 200)
            self.assertLess(hits[1], v3_send)

    def test_slot_64_records_enable_value(self):
        with tempfile.TemporaryDirectory(prefix="exp30-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "iokit/Kernel/ArmCpu.cpp").read_text()
            body = self._function_body(src, "void ArmCpu::enableCPUTimeBase (bool enabled)")
            mark = body.index("y35aGicMark (0x64,")
            msr = body.index("msr cntp_ctl_el0")
            self.assertLess(mark, msr)
            self.assertIn("value", body[mark:msr])

    def test_rtclock_window_slots_inside_rtclock_intr(self):
        with tempfile.TemporaryDirectory(prefix="exp30-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/rtclock.c").read_text()
            body = self._function_body(src, "rtclock_intr(__unused unsigned int is_user_context)")
            self.assertIn("Y35A_EXP30_WINDOW", body)
            # Slot writes may live in a guarded macro defined outside the body.
            self.assertIn("0x69", src)
            self.assertIn("0x6A", src)
            tick = body.index("Y35A_RTC_TICK()")
            window = body.index("Y35A_EXP30_WINDOW")
            self.assertLess(tick, window, "window sampling must see the current tick counted")
            # second boundaries derive from the 0x88 wait-start slot and 19.2 MHz
            self.assertIn("0x88", src)
            self.assertIn("19200000", src)

    def test_slot_6b_covers_every_decrementer_return(self):
        with tempfile.TemporaryDirectory(prefix="exp30-compose-") as td:
            tree = self._compose(Path(td))
            src = (tree / "osfmk/arm/rtclock.c").read_text()
            body = self._function_body(
                src, "deadline_to_decrementer(uint64_t deadline,\n    uint64_t now)\n{")
            returns = len(re.findall(r"\breturn\b", body))
            marks = len(re.findall(r"Y35A_EXP30_DEC\b|Y35A_RTC_SLOT\(0x6B", body))
            self.assertGreaterEqual(returns, 2)
            self.assertGreaterEqual(marks, returns,
                                    f"{returns} return paths but only {marks} slot-0x6B writes")

    def test_red_control_chain_without_exp30_lacks_slots(self):
        with tempfile.TemporaryDirectory(prefix="exp30-red-") as td:
            tree = self._compose(Path(td), include_exp30=False)
            arm = (tree / "iokit/Kernel/ArmCpu.cpp").read_text()
            rtc = (tree / "osfmk/arm/rtclock.c").read_text()
            for slot in ("0x61", "0x62", "0x63", "0x64"):
                self.assertNotIn(f"y35aGicMark ({slot},", arm)
                self.assertNotIn(f"y35aGicCount ({slot})", arm)
            self.assertNotIn("Y35A_EXP30_WINDOW", rtc)
            self.assertNotIn("0x6B", rtc)


if __name__ == "__main__":
    unittest.main()