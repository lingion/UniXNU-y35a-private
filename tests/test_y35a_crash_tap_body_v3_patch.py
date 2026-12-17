import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-crash-tap-body-v3.patch"
EXEC_PATCH = ROOT / "patches/xnu/native-y35a-exec-trace-v1.patch"
EXIT_PATCH = ROOT / "patches/xnu/native-y35a-exit-reason-trace-v1.patch"
XNU = Path("/Users/lingion_k/unixnu-offline-scratch/exp43-prep/xnu")
SRC = "bsd/kern/sys_generic.c"
BASE_FILES = ("bsd/kern/kern_exec.c", "bsd/kern/kern_exit.c", SRC)
DAEMONS = ("backboardd", "SpringBoard", "tccd", "aggregated", "ReportCrash", "logd")


def added_lines(text):
    return [l[1:] for l in text.splitlines()
            if l.startswith("+") and not l.startswith("+++")]


def removed_lines(text):
    return [l[1:] for l in text.splitlines()
            if l.startswith("-") and not l.startswith("---")]


def strip_comments(text):
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


class CrashTapBodyV3StructureTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = PATCH.read_text()
        cls.added = "\n".join(added_lines(cls.text))
        cls.removed = removed_lines(cls.text)
        cls.code = strip_comments(cls.added)

    def test_touches_only_sys_generic_in_three_hunks(self):
        files = re.findall(r"(?m)^diff --git a/(\S+) b/\S+", self.text)
        self.assertEqual(files, [SRC])
        self.assertNotIn("ci/", "".join(files))
        self.assertNotIn("drivers/", "".join(files))
        self.assertEqual(len(re.findall(r"(?m)^@@ ", self.text)), 3)

    def test_only_removal_is_the_old_unconditional_call_site(self):
        self.assertEqual([l.strip() for l in self.removed if l.strip()],
                         ["y35a_crash_tap(p, uap);"])

    def test_legacy_tap_is_kept_but_skips_small_json_headers(self):
        self.assertRegex(
            self.added,
            r"if \(uap->nbyte >= 256\) \{\s*\n\s*y35a_crash_tap\(p, uap\);")

    def test_write_nocancel_call_site_is_inside_exec_trace_gate(self):
        m = re.search(
            r" \tif \(y35a_exec_trace_on\(\)\) \{\n"
            r"-\t\ty35a_crash_tap\(p, uap\);\n"
            r"\+\t\ty35a_crash_tap_body\(p, uap->fd, uap->cbuf, uap->nbyte\);", self.text)
        self.assertIsNotNone(m)

    def test_writev_nocancel_is_tapped_inside_exec_trace_gate(self):
        # v3: the new tap sits in writev_nocancel() behind the same gate and
        # before the iovcnt range check, passing the raw user args.
        m = re.search(
            r"\+\tif \(y35a_exec_trace_on\(\)\) \{\n"
            r"\+\t\ty35a_stderr_writev_tap\(p, uap->fd, uap->iovp, uap->iovcnt\);\n"
            r"\+\t\}\n"
            r"\+\n"
            r" \t/\* Verify range bedfore calling uio_create\(\) \*/", self.text)
        self.assertIsNotNone(m)
        self.assertRegex(self.text,
                         r"@@ [^@]+@@ writev_nocancel\(struct proc \*p, "
                         r"struct writev_nocancel_args \*uap")

    def test_writev_tap_is_noinline_and_defined_before_use(self):
        self.assertRegex(
            self.added,
            r"static __attribute__\(\(noinline\)\) void\ny35a_stderr_writev_tap\(")
        self.assertLess(self.added.index("y35a_stderr_writev_tap(struct proc"),
                        self.text.index("y35a_stderr_writev_tap(p, uap->fd"))

    def test_no_allocation_locks_externals_or_extra_boot_arg(self):
        for banned in ("kalloc", "MALLOC", "lck_", "proc_lock", "IOMalloc"):
            self.assertNotIn(banned, self.code)
        self.assertNotIn("PE_parse_boot_argn", self.added)
        self.assertEqual(re.findall(r"(?m)^extern .*;$", self.added), [])

    def test_reportcrash_body_path_unchanged_from_v2(self):
        self.assertIn("fd >= 3 && nbyte >= 256", self.added)
        self.assertIn('strncmp(p->p_comm, "ReportCrash", 11) == 0', self.added)
        self.assertIn("static volatile SInt32 y35a_crash_body_budget = 16;", self.added)
        self.assertIn("OSDecrementAtomic(&y35a_crash_body_budget) > 0", self.added)
        self.assertLess(self.added.index("y35a_cb_match(cbuf, nbyte)"),
                        self.added.index("OSDecrementAtomic(&y35a_crash_body_budget)"))

    def test_stackshot_reject_markers_checked_before_crash_match(self):
        for kw in ('\\"288\\"', "residentMemoryBytes",
                   "ServiceManager bootstrap timeout", "threadById", "memoryStatus",
                   '\\"bug_type\\":\\"288\\"', '\\"bug_type\\" : \\"288\\"'):
            self.assertIn('"%s"' % kw, self.added, kw)
        body = self.added[self.added.index("y35a_cb_match(user_addr_t"):]
        body = body[:body.index("\n}\n")]
        self.assertLess(body.index("y35a_cb_is_stackshot(hdr, n1)"),
                        body.index("y35a_cb_is_crash(hdr, n1)"))
        self.assertIn("y35a_cb_is_stackshot(hdr, n2)", body)

    def test_crash_dump_cap_is_3072_in_128_byte_chunks(self):
        self.assertIn("nbyte < 3072 ? nbyte : 3072", self.added)
        self.assertIn("off += 128", self.added)
        self.assertIn('printf("y35a_cb+%03x: %s\\n", (unsigned int)off, buf);', self.added)

    def test_stderr_comm_list_has_all_six_daemons_including_logd(self):
        for comm in DAEMONS:
            n = len(comm)
            self.assertIn('strncmp(p->p_comm, "%s", %d) == 0' % (comm, n),
                          self.added, comm)
        body = self.added[self.added.index("y35a_stderr_comm(const struct proc"):]
        body = body[:body.index("\n}\n")]
        self.assertEqual(len(re.findall(r"strncmp\(", body)), 6)
        self.assertIn('strncmp(p->p_comm, "logd", 4) == 0', body)

    def test_stderr_budget_raised_to_64_and_crash_budget_stays_16(self):
        self.assertIn("static volatile SInt32 y35a_stderr_budget = 64;", self.added)
        self.assertNotIn("y35a_stderr_budget = 32;", self.added)
        self.assertIn("static volatile SInt32 y35a_crash_body_budget = 16;", self.added)
        self.assertIn("OSDecrementAtomic(&y35a_stderr_budget) > 0", self.added)
        self.assertIn("OSDecrementAtomic(&y35a_stderr_budget) <= 0", self.added)

    def test_write_stderr_path_for_fd2(self):
        self.assertIn("fd == 2 && y35a_stderr_comm(p)", self.added)
        self.assertIn("char buf[260];", self.added)
        self.assertIn("nbyte < 256 ? nbyte : 256", self.added)
        self.assertIn('printf("y35a_stderr: pid=%d %s: %s\\n", p->p_pid, p->p_comm, buf);',
                      self.added)

    def test_writev_tap_guards_and_limits(self):
        body = self.added[self.added.index("y35a_stderr_writev_tap(struct proc"):]
        body = body[:body.index("\n}\n")]
        self.assertIn("fd != 2 || iovcnt <= 0 || iovp == 0 || !y35a_stderr_comm(p)", body)
        self.assertLess(body.index("y35a_stderr_comm(p)"),
                        body.index("OSDecrementAtomic(&y35a_stderr_budget)"))
        self.assertIn("nvecs = iovcnt < 8 ? iovcnt : 8;", body)
        self.assertIn("copied < 1024", body)
        self.assertIn("1024 - copied", body)
        self.assertIn("char buf[132];", body)
        self.assertIn("off += 128", body)

    def test_writev_tap_handles_both_iovec_widths(self):
        body = self.added[self.added.index("y35a_stderr_writev_tap(struct proc"):]
        self.assertIn("IS_64BIT_PROCESS(p)", body)
        self.assertIn("struct user64_iovec iov64;", body)
        self.assertIn("struct user32_iovec iov32;", body)
        self.assertIn("iov64.iov_base", body)
        self.assertIn("iov32.iov_base", body)
        self.assertIn("(user_addr_t)v * sizeof(iov64)", body)
        self.assertIn("(user_addr_t)v * sizeof(iov32)", body)

    def test_writev_tap_output_format_and_sanitizing(self):
        self.assertIn('printf("y35a_stderrv: pid=%d %s (iov=%d):\\n", p->p_pid, p->p_comm,',
                      self.added.replace("\n\t    ", " "))
        self.assertIn('printf("y35a_stderrv[%d]+%03x: %s\\n", v,', self.added)
        body = self.added[self.added.index("y35a_stderr_writev_tap(struct proc"):]
        self.assertIn("(c < 0x20 && c != '\\n') || c >= 0x7f", body)
        self.assertIn("buf[chunk] = '\\0';", body)

    def test_nbyte_zero_is_rejected_first(self):
        self.assertRegex(self.added, r"y35a_crash_tap_body\([^)]*\)\n\{\n\tif \(nbyte == 0\) \{")

    def test_helpers_that_hold_buffers_are_noinline(self):
        for fn in ("y35a_cb_match", "y35a_cb_dump", "y35a_stderr_dump",
                   "y35a_crash_tap_body", "y35a_stderr_writev_tap"):
            self.assertRegex(self.added,
                             r"static __attribute__\(\(noinline\)\) (int|void)\n%s\(" % fn)

    def test_stack_buffers_bounded_one_per_helper(self):
        sizes = [int(x) for x in re.findall(r"char \w+\[(\d+)\];", self.added)]
        self.assertTrue(sizes)
        self.assertLessEqual(max(sizes), 260)
        for fn in ("y35a_cb_match", "y35a_cb_dump", "y35a_stderr_dump"):
            body = self.added[self.added.index(fn + "("):]
            body = body[:body.index("\n}\n")]
            self.assertEqual(len(re.findall(r"char \w+\[\d+\];", body)), 1, fn)


@unittest.skipUnless(XNU.is_dir(), "exp43-prep/xnu not present")
class CrashTapBodyV3ApplyTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="w32b-1-test-"))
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
        self.assertIn("y35a_stderr_writev_tap(p, uap->fd, uap->iovp, uap->iovcnt);", c)
        self.assertIn("y35a_crash_tap(p, uap);", c)

    def test_writev_tap_lands_inside_writev_nocancel(self):
        self._chain()
        self._git("apply", str(PATCH))
        c = (self.tmp / SRC).read_text()
        start = c.index("writev_nocancel(struct proc *p, struct writev_nocancel_args *uap")
        call = c.index("y35a_stderr_writev_tap(p, uap->fd, uap->iovp, uap->iovcnt);", start)
        self.assertLess(call - start, 1200)
        self.assertEqual(c.count("y35a_stderr_writev_tap(p, uap->fd"), 1)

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


@unittest.skipUnless(shutil.which("clang"), "needs clang")
class CrashTapBodyV3HostCompileTest(unittest.TestCase):
    HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef int32_t SInt32;
typedef uint64_t user_addr_t;
typedef uint64_t user_size_t;
struct proc { int p_pid; char p_comm[17]; int is64; };
struct user64_iovec { uint64_t iov_base; uint64_t iov_len; };
struct user32_iovec { uint32_t iov_base; uint32_t iov_len; };
#define IS_64BIT_PROCESS(p) ((p)->is64)
static char g_user[8192];
static SInt32 OSDecrementAtomic(volatile SInt32 *p) { SInt32 o = *p; (*p)--; return o; }
static int copyin(user_addr_t a, void *d, user_size_t n) {
	if (a + n > sizeof(g_user)) return 14;
	memcpy(d, g_user + a, (size_t)n);
	return 0;
}
#define printf(...) ((void)fprintf(stdout, __VA_ARGS__))
#include "added.inc"
#undef printf

static const char *EXC =
	"*** Terminating app due to uncaught exception "
	"'NSInternalInconsistencyException', reason: "
	"'No window server display found'";

static user_addr_t build_iov(int is64, user_addr_t iov_at, user_addr_t data_at,
    const char **strs, int n)
{
	user_addr_t d = data_at;
	int i;
	for (i = 0; i < n; i++) {
		size_t l = strlen(strs[i]);
		memcpy(g_user + d, strs[i], l);
		if (is64) {
			struct user64_iovec v = { d, l };
			memcpy(g_user + iov_at + (size_t)i * sizeof(v), &v, sizeof(v));
		} else {
			struct user32_iovec v = { (uint32_t)d, (uint32_t)l };
			memcpy(g_user + iov_at + (size_t)i * sizeof(v), &v, sizeof(v));
		}
		d += l + 1;
	}
	return iov_at;
}

static int run_daemons(void)
{
	static const char *const daemons[] = { "backboardd", "SpringBoard", "tccd",
		"aggregated", "ReportCrash", "logd" };
	int fails = 0, k, is64;
	for (k = 0; k < 6; k++) {
		struct proc d;
		d.p_pid = 100 + k;
		d.is64 = 1;
		memset(d.p_comm, 0, sizeof d.p_comm);
		strcpy(d.p_comm, daemons[k]);
		strcpy(g_user, "boom");
		y35a_crash_tap_body(&d, 2, 0, 4);
		for (is64 = 0; is64 < 2; is64++) {
			const char *strs[2] = { EXC, "\n" };
			d.is64 = is64;
			memset(g_user, 0, sizeof g_user);
			build_iov(is64, 64, 512, strs, 2);
			y35a_stderr_writev_tap(&d, 2, 64, 2);
		}
	}
	if (y35a_stderr_budget != 64 - 6 * 3) fails |= 1;
	return fails;
}

int main(void)
{
	static struct proc rc = { 81, "ReportCrash", 1 };
	static struct proc bb = { 60, "backboardd", 1 };
	static struct proc lc = { 1, "launchd", 1 };
	const char *strs[2] = { EXC, "\n" };
	int fails = 0;

	if (y35a_crash_body_budget != 16 || y35a_stderr_budget != 64) fails |= 2;

	/* Stackshot 288 rejection (budget=16) and bug_type 109 matching. */
	memset(g_user, 0, sizeof g_user);
	strcpy(g_user, "{\"bug_type\":\"288\"}");
	y35a_crash_tap_body(&rc, 3, 0, 155);
	memset(g_user, 'A', 600);
	memcpy(g_user + 10, "Incident Identifier: 1", 22);
	memcpy(g_user + 100, "residentMemoryBytes", 19);
	y35a_crash_tap_body(&rc, 3, 0, 600);
	if (y35a_crash_body_budget != 16) fails |= 4;
	memset(g_user, 'A', 300);
	memcpy(g_user + 10, "Incident Identifier: 1", 22);
	y35a_crash_tap_body(&rc, 4, 0, 300);
	if (y35a_crash_body_budget != 15) fails |= 8;

	/* cap=3072: a 4000-byte crash write dumps rows +000 .. +b80 only. */
	memset(g_user, 'B', 4000);
	memcpy(g_user + 5, "Exception Type:", 15);
	y35a_crash_tap_body(&rc, 4, 0, 4000);
	if (y35a_crash_body_budget != 14) fails |= 16;

	/* fd=2 on ReportCrash burns a stderr slot, not a crash slot. */
	y35a_crash_tap_body(&rc, 2, 0, 700);
	if (y35a_crash_body_budget != 14 || y35a_stderr_budget != 63) fails |= 32;
	y35a_stderr_budget = 64;

	fails |= run_daemons() << 8;

	/* writev: non-target proc and fd != 2 are ignored, no budget burned. */
	y35a_stderr_budget = 64;
	memset(g_user, 0, sizeof g_user);
	build_iov(1, 64, 512, strs, 2);
	y35a_stderr_writev_tap(&lc, 2, 64, 2);
	y35a_stderr_writev_tap(&bb, 1, 64, 2);
	y35a_stderr_writev_tap(&bb, 3, 64, 2);
	y35a_stderr_writev_tap(&bb, 2, 64, 0);
	y35a_stderr_writev_tap(&bb, 2, 0, 2);
	if (y35a_stderr_budget != 64) fails |= 64;
	y35a_stderr_writev_tap(&bb, 2, 64, 2);
	if (y35a_stderr_budget != 63) fails |= 128;
	return fails;
}
'''

    def test_strict_clang_compiles_and_behaves(self):
        text = PATCH.read_text()
        added = "\n".join(added_lines(text))
        start = added.index("static volatile SInt32 y35a_crash_body_budget")
        end_marker = "\n}\n"
        fn = added.index("y35a_stderr_writev_tap(struct proc")
        end = added.index(end_marker, fn) + len(end_marker)
        helpers = added[start:end]
        tmp = Path(tempfile.mkdtemp(prefix="w32b-1-cc-"))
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
            out = run.stdout
            self.assertIn("y35a_crash_body: pid=81 fd=4 nbyte=300", out)
            self.assertIn("y35a_cb+b80:", out)
            self.assertNotIn("y35a_cb+c00:", out)
            self.assertNotIn("nbyte=155", out)
            self.assertNotIn("nbyte=600", out)
            self.assertIn("y35a_stderr: pid=100 backboardd: boom", out)
            self.assertIn("y35a_stderr: pid=105 logd: boom", out)
            self.assertIn("y35a_stderrv: pid=105 logd (iov=2):", out)
            self.assertIn(
                "y35a_stderrv[0]+000: *** Terminating app due to uncaught exception "
                "'NSInternalInconsistencyException', reason: "
                "'No window server display found'", out)
            self.assertIn("y35a_stderrv[1]+000: \n", out)
            self.assertNotIn("launchd", out)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
