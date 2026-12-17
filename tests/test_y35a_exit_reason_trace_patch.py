import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-exit-reason-trace-v1.patch"
BASE_PATCH = ROOT / "patches/xnu/native-y35a-exec-trace-v1.patch"
XNU = Path("/Users/lingion_k/unixnu-offline-scratch/exp43-prep/xnu")
TOUCHED = ("bsd/kern/kern_exit.c", "bsd/kern/sys_generic.c")
# kern_exec.c is needed so the exec-trace base patch applies.
BASE_FILES = ("bsd/kern/kern_exec.c",) + TOUCHED


def split_files(text):
    parts = re.split(r"(?m)^(?=diff --git )", text)
    out = {}
    for part in parts:
        m = re.match(r"diff --git a/(\S+) b/\S+", part)
        if m:
            out[m.group(1)] = part
    return out


def added_lines(text):
    return [l[1:] for l in text.splitlines()
            if l.startswith("+") and not l.startswith("+++")]


class ExitReasonTracePatchStructureTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = PATCH.read_text()
        cls.files = split_files(cls.text)
        cls.base_text = BASE_PATCH.read_text()

    def test_touches_exactly_the_two_owned_source_files(self):
        self.assertEqual(sorted(self.files), sorted(TOUCHED))
        self.assertNotIn("ci/", "".join(self.files))

    def test_is_purely_additive(self):
        for name, body in self.files.items():
            removed = [l for l in body.splitlines()
                       if l.startswith("-") and not l.startswith("---")]
            self.assertEqual(removed, [], name)

    def test_does_not_modify_or_duplicate_exec_trace_patch(self):
        # The base patch's own hooks must not be re-added by this patch.
        self.assertNotIn("int y35a_exec_trace_on(void) {", self.text)
        self.assertNotIn("PE_parse_boot_argn", self.text)
        self.assertNotIn("y35a_exec_trace = -1", self.text)
        self.assertIn("y35a_exec_trace_on", self.base_text)

    def test_every_hook_is_gated_by_the_exec_trace_boot_arg(self):
        exit_added = "\n".join(added_lines(self.files["bsd/kern/kern_exit.c"]))
        self.assertRegex(exit_added, r"if \(y35a_exec_trace_on\(\) &&")
        sg_added = "\n".join(added_lines(self.files["bsd/kern/sys_generic.c"]))
        self.assertIn("extern int y35a_exec_trace_on(void);", sg_added)
        self.assertRegex(sg_added, r"if \(y35a_exec_trace_on\(\)\) \{\s*\n\s*y35a_crash_tap\(p, uap\);")

    def test_exit_reason_is_gated_on_abnormal_exit_and_budgeted(self):
        added = "\n".join(added_lines(self.files["bsd/kern/kern_exit.c"]))
        self.assertIn("static volatile SInt32 y35a_exit_reason_budget = 48;", added)
        self.assertIn("p->p_xstat != 0 || p->p_exit_reason != OS_REASON_NULL", added)
        self.assertIn("OSDecrementAtomic(&y35a_exit_reason_budget) > 0", added)
        # Short-circuit order: boot-arg, then abnormal-exit, then budget.
        self.assertLess(added.index("y35a_exec_trace_on()"),
                        added.index("p->p_xstat != 0"))
        self.assertLess(added.index("p->p_xstat != 0"),
                        added.index("OSDecrementAtomic(&y35a_exit_reason_budget)"))

    def test_exit_reason_print_formats_and_null_safety(self):
        added = "\n".join(added_lines(self.files["bsd/kern/kern_exit.c"]))
        self.assertIn(
            'y35a_exit_reason: pid=%d %s ns=%u code=0x%llx desc=%.120s\\n', added)
        self.assertIn(
            'y35a_exit_exc: pid=%d %s exc=%d code=0x%llx sub=0x%llx\\n', added)
        self.assertIn("uth != NULL && uth->uu_exception != 0", added)
        self.assertIn("desc != NULL ? desc : \"none\"", added)
        self.assertIn("launchd_exit_reason_get_string_desc(r)", added)
        # 64-bit values must be cast for -Wformat under clang arm64.
        self.assertIn("(unsigned long long)r->osr_code", added)
        self.assertIn("(unsigned long long)uth->uu_code", added)
        self.assertIn("(unsigned long long)uth->uu_subcode", added)
        self.assertIn("(unsigned int)r->osr_namespace", added)

    def test_exit_helper_is_defined_after_desc_function_and_noinline(self):
        body = self.files["bsd/kern/kern_exit.c"]
        self.assertIn("static __attribute__((noinline)) void\n"
                      "+y35a_exit_reason_print(proc_t p, struct uthread *uth)", body)
        # Inserted in the hunk that precedes launchd_crashed_panic, i.e. after
        # launchd_exit_reason_get_string_desc() (declared in sys/reason.h too).
        self.assertIn("launchd_crashed_panic(proc_t p, int rv)", body)
        self.assertLess(body.index("y35a_exit_reason_print(proc_t p"),
                        body.index("launchd_crashed_panic(proc_t p, int rv)"))

    def test_exit_hook_is_layered_right_after_the_base_y35a_exit_print(self):
        body = self.files["bsd/kern/kern_exit.c"]
        self.assertIn('printf("y35a_exit: pid=%d %s status=0x%x\\n"', body)
        self.assertIn("proc_lock(p);", body)
        self.assertLess(body.index("y35a_exit: pid="),
                        body.index("y35a_exit_reason_print(p, uth);"))

    def test_crash_tap_budget_and_header_peek_precede_budget_burn(self):
        added = "\n".join(added_lines(self.files["bsd/kern/sys_generic.c"]))
        self.assertIn("static volatile SInt32 y35a_crash_tap_budget = 4;", added)
        self.assertIn('strncmp(p->p_comm, "ReportCrash", 11) != 0', added)
        self.assertIn("uap->nbyte < 64", added)
        self.assertIn("copyin(uap->cbuf, hdr, (user_size_t)n)", added)
        self.assertIn("uap->nbyte < 256 ? uap->nbyte : 256", added)
        self.assertLess(added.index("copyin(uap->cbuf, hdr"),
                        added.index("OSDecrementAtomic(&y35a_crash_tap_budget) <= 0"))
        for marker in ("Process:", "Exception Type:", "Termination Reason:",
                       "Triggered by Thread", "Dyld Error Message"):
            self.assertIn('"%s"' % marker, added)

    def test_crash_tap_output_is_bounded_chunked_and_sanitized(self):
        added = "\n".join(added_lines(self.files["bsd/kern/sys_generic.c"]))
        self.assertIn("uap->nbyte < 1024 ? uap->nbyte : 1024", added)
        self.assertIn("off += 128", added)
        self.assertIn("char buf[132];", added)
        self.assertIn("(c < 0x20 && c != '\\n') || c >= 0x7f", added)
        self.assertIn("buf[i] = '.';", added)
        self.assertIn("buf[chunk] = '\\0';", added)
        self.assertNotIn("kalloc", added)
        self.assertNotIn("MALLOC", added)

    def test_crash_tap_is_noinline_helper_keeping_write_frame_small(self):
        body = self.files["bsd/kern/sys_generic.c"]
        self.assertIn("static __attribute__((noinline)) void\n"
                      "+y35a_crash_tap(struct proc *p, struct write_nocancel_args *uap)",
                      body)
        # write_nocancel itself only gains a 3-line call, no new locals.
        tail = body[body.index("@@ -471"):]
        self.assertEqual(len([l for l in tail.splitlines() if l.startswith("+")
                              and not l.startswith("+++")]), 4)

    def test_no_new_externals_beyond_the_boot_arg_gate(self):
        added = "\n".join(added_lines(self.files["bsd/kern/sys_generic.c"]))
        self.assertEqual(re.findall(r"(?m)^extern .*;$", added),
                         ["extern int y35a_exec_trace_on(void);"])


@unittest.skipUnless(XNU.is_dir(), "exp43-prep/xnu not present")
class ExitReasonTracePatchAppliesTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="w29-5-test-"))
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

    def test_applies_after_exec_trace_and_not_before(self):
        # On pristine XNU the new patch must NOT apply (it layers on exec-trace).
        pristine = self._git("apply", "--check", str(PATCH), check=False)
        self.assertNotEqual(pristine.returncode, 0)
        self._git("apply", str(BASE_PATCH))
        self._git("apply", "--check", str(PATCH))
        self._git("apply", str(PATCH))
        exit_c = (self.tmp / "bsd/kern/kern_exit.c").read_text()
        sg_c = (self.tmp / "bsd/kern/sys_generic.c").read_text()
        self.assertIn("y35a_exit_reason_print(p, uth);", exit_c)
        self.assertIn("y35a_crash_tap(p, uap);", sg_c)

    def test_second_application_is_rejected_and_reverse_is_clean(self):
        self._git("apply", str(BASE_PATCH))
        self._git("apply", str(PATCH))
        again = self._git("apply", "--check", str(PATCH), check=False)
        self.assertNotEqual(again.returncode, 0)
        self._git("apply", "--check", "-R", str(PATCH))

    def test_unix_patch_p1_dry_run_chain(self):
        self._git("apply", str(BASE_PATCH))
        with PATCH.open("rb") as fh:
            res = subprocess.run(["patch", "-p1", "--dry-run", "-s"], cwd=self.tmp,
                                 stdin=fh, capture_output=True, text=True)
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)

    def test_base_exec_trace_patch_is_not_modified_by_applying_ours(self):
        before = BASE_PATCH.read_bytes()
        self._git("apply", str(BASE_PATCH))
        self._git("apply", str(PATCH))
        self.assertEqual(BASE_PATCH.read_bytes(), before)

    def test_real_field_names_exist_in_xnu_headers(self):
        user_h = (XNU / "bsd/sys/user.h").read_text()
        for field in ("int     uu_exception;", "mach_exception_code_t uu_code;",
                      "mach_exception_subcode_t uu_subcode;"):
            self.assertIn(field, user_h)
        exc_h = (XNU / "osfmk/mach/exception_types.h").read_text()
        self.assertRegex(exc_h, r"typedef int64_t\s+mach_exception_data_type_t;")
        reason_h = (XNU / "bsd/sys/reason.h").read_text()
        self.assertIn("char *launchd_exit_reason_get_string_desc(os_reason_t exit_reason);",
                      reason_h)


if __name__ == "__main__":
    unittest.main()
