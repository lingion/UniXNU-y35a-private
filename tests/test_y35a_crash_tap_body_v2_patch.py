import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-crash-tap-body-v2.patch"
EXEC_PATCH = ROOT / "patches/xnu/native-y35a-exec-trace-v1.patch"
EXIT_PATCH = ROOT / "patches/xnu/native-y35a-exit-reason-trace-v1.patch"
XNU = Path("/Users/lingion_k/unixnu-offline-scratch/exp43-prep/xnu")
SRC = "bsd/kern/sys_generic.c"
BASE_FILES = ("bsd/kern/kern_exec.c", "bsd/kern/kern_exit.c", SRC)


def added_lines(text):
    return [l[1:] for l in text.splitlines()
            if l.startswith("+") and not l.startswith("+++")]


def removed_lines(text):
    return [l[1:] for l in text.splitlines()
            if l.startswith("-") and not l.startswith("---")]


class CrashTapBodyStructureTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = PATCH.read_text()
        cls.added = "\n".join(added_lines(cls.text))
        cls.removed = removed_lines(cls.text)

    def test_touches_only_sys_generic(self):
        files = re.findall(r"(?m)^diff --git a/(\S+) b/\S+", self.text)
        self.assertEqual(files, [SRC])
        self.assertNotIn("ci/", "".join(files))

    def test_only_removal_is_the_old_unconditional_call_site(self):
        # Exactly one line is replaced: the legacy unconditional call, which is
        # re-added below, wrapped in the nbyte >= 256 guard. Nothing else changes.
        self.assertEqual([l.strip() for l in self.removed if l.strip()],
                         ["y35a_crash_tap(p, uap);"])

    def test_legacy_tap_is_kept_but_skips_small_json_headers(self):
        self.assertIn("y35a_crash_tap(p, uap);", self.added)
        self.assertRegex(
            self.added,
            r"if \(uap->nbyte >= 256\) \{\s*\n\s*y35a_crash_tap\(p, uap\);")

    def test_new_tap_is_called_inside_exec_trace_gate_in_write_nocancel(self):
        # Raw diff text: the gate is a context line, the new call a '+' line.
        m = re.search(
            r" \tif \(y35a_exec_trace_on\(\)\) \{\n"
            r"-\t\ty35a_crash_tap\(p, uap\);\n"
            r"\+\t\ty35a_crash_tap_body\(p, uap->fd, uap->cbuf, uap->nbyte\);", self.text)
        self.assertIsNotNone(m)
        code = re.sub(r"/\*.*?\*/", "", self.added, flags=re.S)
        for banned in ("kalloc", "MALLOC", "lck_", "proc_lock", "IOMalloc"):
            self.assertNotIn(banned, code)

    def test_no_second_boot_arg_parse_and_no_new_externals(self):
        self.assertNotIn("PE_parse_boot_argn", self.added)
        self.assertEqual(re.findall(r"(?m)^extern .*;$", self.added), [])

    def test_reportcrash_path_gates_and_thresholds(self):
        self.assertIn("fd >= 3 && nbyte >= 256", self.added)
        self.assertIn('strncmp(p->p_comm, "ReportCrash", 11) == 0', self.added)
        self.assertIn("static volatile SInt32 y35a_crash_body_budget = 16;", self.added)
        self.assertIn("OSDecrementAtomic(&y35a_crash_body_budget) > 0", self.added)
        # peek happens before the budget is burned
        self.assertLess(self.added.index("y35a_cb_match(cbuf, nbyte)"),
                        self.added.index("OSDecrementAtomic(&y35a_crash_body_budget)"))

    def test_all_required_keywords_present(self):
        for kw in ("Incident Identifier", "Exception Type:", "Exception Codes:",
                   "Last Exception Backtrace", "Application Specific Information",
                   "Termination Reason:", "Triggered by Thread:", "Thread 0 Crashed",
                   "Crashed Thread:", "Terminating app due to uncaught exception",
                   "First throw call stack"):
            self.assertIn('"%s"' % kw, self.added, kw)

    def test_stackshot_reject_markers_present_and_checked_before_match(self):
        for kw in ('\\"288\\"', "residentMemoryBytes",
                   "ServiceManager bootstrap timeout", "threadById", "memoryStatus",
                   '\\"bug_type\\":\\"288\\"', '\\"bug_type\\" : \\"288\\"'):
            self.assertIn('"%s"' % kw, self.added, kw)
        body = self.added[self.added.index("y35a_cb_match(user_addr_t"):]
        body = body[:body.index("\n}\n")]
        self.assertLess(body.index("y35a_cb_is_stackshot(hdr, n1)"),
                        body.index("y35a_cb_is_crash(hdr, n1)"))
        self.assertIn("y35a_cb_is_stackshot(hdr, n2)", body)

    def test_old_loose_heuristics_are_gone(self):
        for gone in ("y35a_cb_mostly_printable", '"Process:"', '"Termination"',
                     '"Last Exception"', '"Application Specific"',
                     'y35a_cb_has(hdr, n1, "backboardd")',
                     'y35a_cb_has(hdr, n1, "SpringBoard")'):
            self.assertNotIn(gone, self.added, gone)

    def test_two_256_byte_chunks_cover_a_512_byte_peek(self):
        self.assertIn("char hdr[256];", self.added)
        self.assertIn("nbyte < 256 ? nbyte : 256", self.added)
        self.assertIn("copyin(cbuf + 256, hdr", self.added)
        self.assertIn("nbyte < 512 ? nbyte : 512", self.added)

    def test_printable_fallback_is_removed(self):
        self.assertNotIn("mostly_printable", self.added)
        self.assertNotIn("!hit && nbyte >= 512", self.added)
        self.assertNotIn("hlen < 64 ? hlen : 64", self.added)

    def test_dump_is_bounded_chunked_sanitized_and_formatted(self):
        self.assertIn("nbyte < 3072 ? nbyte : 3072", self.added)
        self.assertIn("off += 128", self.added)
        self.assertIn("char buf[132];", self.added)
        self.assertIn('printf("y35a_crash_body: pid=%d fd=%d nbyte=%llu\\n"', self.added)
        self.assertIn('printf("y35a_cb+%03x: %s\\n", (unsigned int)off, buf);', self.added)
        self.assertIn("(unsigned long long)nbyte", self.added)
        self.assertIn("(c < 0x20 && c != '\\n') || c >= 0x7f", self.added)
        self.assertIn("buf[chunk] = '\\0';", self.added)

    def test_stderr_path_for_crash_related_daemons(self):
        self.assertIn("fd == 2 && y35a_stderr_comm(p)", self.added)
        for comm, n in (("backboardd", 10), ("SpringBoard", 11), ("tccd", 4),
                        ("aggregated", 10), ("ReportCrash", 11)):
            self.assertIn('strncmp(p->p_comm, "%s", %d) == 0' % (comm, n), self.added, comm)
        self.assertIn("static volatile SInt32 y35a_stderr_budget = 32;", self.added)
        self.assertIn("OSDecrementAtomic(&y35a_stderr_budget) > 0", self.added)
        self.assertIn("nbyte < 256 ? nbyte : 256", self.added)
        self.assertIn("char buf[260];", self.added)
        self.assertIn('printf("y35a_stderr: pid=%d %s: %s\\n", p->p_pid, p->p_comm, buf);',
                      self.added)

    def test_writev_is_not_tapped_without_proven_context(self):
        code = re.sub(r"/\*.*?\*/", "", self.added, flags=re.S)
        self.assertNotIn("writev", code)
        self.assertEqual(re.findall(r"(?m)^diff --git a/(\S+) b/\S+", self.text), [SRC])
        self.assertEqual(len(re.findall(r"(?m)^@@ ", self.text)), 2)

    def test_nbyte_zero_is_rejected_first(self):
        self.assertRegex(self.added, r"y35a_crash_tap_body\([^)]*\)\n\{\n\tif \(nbyte == 0\) \{")

    def test_helpers_that_hold_buffers_are_noinline(self):
        for fn in ("y35a_cb_match", "y35a_cb_dump", "y35a_stderr_dump",
                   "y35a_crash_tap_body"):
            self.assertRegex(self.added,
                             r"static __attribute__\(\(noinline\)\) (int|void)\n%s\(" % fn)

    def test_largest_stack_buffer_is_256_and_no_function_stacks_two_big_buffers(self):
        sizes = [int(x) for x in re.findall(r"char \w+\[(\d+)\];", self.added)]
        self.assertTrue(sizes)
        self.assertLessEqual(max(sizes), 260)
        # each helper declares exactly one char buffer
        for fn in ("y35a_cb_match", "y35a_cb_dump", "y35a_stderr_dump"):
            body = self.added[self.added.index(fn + "("):]
            body = body[:body.index("\n}\n")]
            self.assertEqual(len(re.findall(r"char \w+\[\d+\];", body)), 1, fn)


@unittest.skipUnless(XNU.is_dir(), "exp43-prep/xnu not present")
class CrashTapBodyApplyTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="w30-3-test-"))
        for rel in BASE_FILES:
            dst = self.tmp / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(XNU / rel, dst)
        self._git("init", "-q", ".")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def _git(self, *args, check=True):
        return subprocess.run(["git", *args], cwd=self.tmp, check=check,
                              capture_output=True, text=True)

    def _chain(self):
        self._git("apply", str(EXEC_PATCH))
        self._git("apply", str(EXIT_PATCH))

    def test_rejected_on_pristine_and_on_exec_trace_only(self):
        self.assertNotEqual(
            self._git("apply", "--check", str(PATCH), check=False).returncode, 0)
        self._git("apply", str(EXEC_PATCH))
        self.assertNotEqual(
            self._git("apply", "--check", str(PATCH), check=False).returncode, 0)

    def test_git_apply_chain_and_reapply_rejected_and_reversible(self):
        self._chain()
        self._git("apply", "--check", str(PATCH))
        self._git("apply", str(PATCH))
        self.assertNotEqual(
            self._git("apply", "--check", str(PATCH), check=False).returncode, 0)
        self._git("apply", "--check", "-R", str(PATCH))
        c = (self.tmp / SRC).read_text()
        self.assertIn("y35a_crash_tap_body(p, uap->fd, uap->cbuf, uap->nbyte);", c)
        self.assertIn("y35a_crash_tap(p, uap);", c)

    def test_unix_patch_p1_chain(self):
        self._chain()
        with PATCH.open("rb") as fh:
            res = subprocess.run(["patch", "-p1", "-s"], cwd=self.tmp, stdin=fh,
                                 capture_output=True, text=True)
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)
        self.assertFalse(list(self.tmp.rglob("*.rej")))
        self.assertFalse(list(self.tmp.rglob("*.orig")))

    def test_prior_patches_are_not_modified(self):
        before = (EXEC_PATCH.read_bytes(), EXIT_PATCH.read_bytes())
        self._chain()
        self._git("apply", str(PATCH))
        self.assertEqual((EXEC_PATCH.read_bytes(), EXIT_PATCH.read_bytes()), before)

    def test_write_forwards_to_write_nocancel_so_both_entry_points_are_tapped(self):
        c = (XNU / SRC).read_text()
        self.assertIn("return write_nocancel(p, (struct write_nocancel_args *)uap, retval);", c)
        # write_nocancel_args is generated (sysproto.h) at build time; the patch
        # only uses the same fields the existing tap already uses.
        self.assertIn("uap->cbuf", c)
        self.assertIn("uap->nbyte", c)
        self.assertIn("int fd = uap->fd;", c)


@unittest.skipUnless(XNU.is_dir() and shutil.which("clang"), "needs xnu tree and clang")
class CrashTapBodyHostCompileTest(unittest.TestCase):
    HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef int32_t SInt32;
typedef uint64_t user_addr_t;
typedef uint64_t user_size_t;
struct proc { int p_pid; char p_comm[17]; };
static char g_user[4096];
static SInt32 OSDecrementAtomic(volatile SInt32 *p) { SInt32 o = *p; (*p)--; return o; }
static int copyin(user_addr_t a, void *d, user_size_t n) {
	if (a + n > sizeof(g_user)) return 14;
	memcpy(d, g_user + a, (size_t)n);
	return 0;
}
#define printf(...) ((void)fprintf(stdout, __VA_ARGS__))
#include "added.inc"
#undef printf
int main(void)
{
	struct proc rc = { 81, "ReportCrash" };
	struct proc bb = { 60, "backboardd" };
	struct proc lc = { 1, "launchd" };
	int fails = 0;
	memset(g_user, 0, sizeof g_user);
	strcpy(g_user, "{\"bug_type\":\"288\"}");
	y35a_crash_tap_body(&rc, 3, 0, 155);
	if (y35a_crash_body_budget != 16) fails |= 1;
	memset(g_user, 'A', 300);
	memcpy(g_user + 10, "Incident Identifier: 1", 22);
	y35a_crash_tap_body(&rc, 4, 0, 300);
	if (y35a_crash_body_budget != 15) fails |= 2;
	memset(g_user, 0x01, 600);
	memcpy(g_user + 400, "Triggered by Thread:", 20);
	y35a_crash_tap_body(&rc, 3, 0, 600);
	if (y35a_crash_body_budget != 14) fails |= 4;
	memset(g_user, 'z', 700);
	y35a_crash_tap_body(&rc, 5, 0, 700);
	if (y35a_crash_body_budget != 14) fails |= 8;
	memset(g_user, 'A', 700);
	memcpy(g_user + 10, "Incident Identifier", 19);
	memcpy(g_user + 100, "ServiceManager bootstrap timeout", 32);
	y35a_crash_tap_body(&rc, 5, 0, 700);
	if (y35a_crash_body_budget != 14) fails |= 16;
	y35a_crash_tap_body(&rc, 2, 0, 700);
	if (y35a_crash_body_budget != 14) fails |= 32;
	if (y35a_stderr_budget != 31) fails |= 64;
	strcpy(g_user, "boom");
	y35a_crash_tap_body(&bb, 2, 0, 4);
	if (y35a_stderr_budget != 30) fails |= 64;
	y35a_crash_tap_body(&bb, 1, 0, 4);
	y35a_crash_tap_body(&lc, 2, 0, 4);
	if (y35a_stderr_budget != 30) fails |= 128;
	return fails;
}
'''

    def test_strict_clang_compiles_and_behaves(self):
        text = PATCH.read_text()
        added = "\n".join(added_lines(text))
        end = "y35a_stderr_dump(p, cbuf, nbyte);\n\t}\n}\n"
        helpers = added[:added.index(end) + len(end)]
        tmp = Path(tempfile.mkdtemp(prefix="w30-3-cc-"))
        try:
            (tmp / "added.inc").write_text(helpers)
            (tmp / "h.c").write_text(self.HARNESS)
            cc = subprocess.run(
                ["clang", "-Wall", "-Wextra", "-Werror", "-Wformat=2",
                 "-Wformat-security", "-Wframe-larger-than=512", "-I", str(tmp),
                 str(tmp / "h.c"), "-o", str(tmp / "h")],
                capture_output=True, text=True)
            self.assertEqual(cc.returncode, 0, cc.stdout + cc.stderr)
            run = subprocess.run([str(tmp / "h")], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, "bitmask=%d\n%s" % (run.returncode, run.stdout))
            self.assertIn("y35a_crash_body: pid=81 fd=4 nbyte=300", run.stdout)
            self.assertIn("y35a_cb+000:", run.stdout)
            self.assertIn("y35a_stderr: pid=60 backboardd: boom", run.stdout)
            # Stackshot text on a crash-body fd (>= 3) must never be mirrored; the
            # only ServiceManager text allowed is the fd=2 stderr diagnostic line.
            self.assertEqual(
                [l for l in run.stdout.splitlines()
                 if "ServiceManager" in l and not l.startswith("y35a_stderr:")], [])
            self.assertNotIn("nbyte=155", run.stdout)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
