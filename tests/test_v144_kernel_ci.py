"""Opt-in flags must reach the real make command without changing DEFAULT=0."""
import importlib.util
import contextlib
import io
import json
from pathlib import Path
import subprocess
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]


def builder():
    spec = importlib.util.spec_from_file_location(
        "v144_native_builder", ROOT / "scripts/build-xnu-4903-v144.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class EarlylogBuildOptIn(unittest.TestCase):
    def test_default_zero_and_explicit_one_reach_make(self):
        module = builder()
        options = dict(run_root=Path("/run"), source=Path("/source"),
                       fakeroot=Path("/fakeroot"), overlay=Path("/overlay"),
                       make=Path("/make"), host_sdkroot=Path("/host-sdk"),
                       toolchain=Path("/toolchain"), memory_bytes=1,
                       physical_cpu_count=1, logical_cpu_count=1, jobs=1,
                       host_os_version="24.0", y35a_a53=True)
        for target in ("installhdrs", "build"):
            with self.subTest(target=target):
                default = module.make_step_command(target, **options)
                zero = module.make_step_command(target, earlylog_default_on=0, **options)
                one = module.make_step_command(target, earlylog_default_on=1, **options)
                self.assertEqual(default, zero)
                self.assertEqual(default, module._make_step_command(target, **options))
                self.assertFalse(any("Y35A_EARLYLOG_DEFAULT_ON_V144" in t for t in default))
                if target == "build":
                    self.assertEqual(
                        one, [t + " " + module.Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG
                              if t.startswith("OTHER_CFLAGS=") else t for t in default])
                else:
                    self.assertEqual(default, one)

    def test_parser_is_default_closed_and_rejects_other_values(self):
        module = builder()
        self.assertEqual(module.parse_args([]).earlylog_default_on, 0)
        self.assertEqual(module.parse_args(["--earlylog-default-on", "0"]).earlylog_default_on, 0)
        self.assertEqual(module.parse_args(["--earlylog-default-on", "1"]).earlylog_default_on, 1)
        for value in ("2", "-1", "true"):
            with self.subTest(value=value), self.assertRaises(SystemExit):
                module.parse_args(["--earlylog-default-on", value])

    def test_profile_records_the_adapter_only_for_explicit_one(self):
        module = builder()
        original = dict(build_profile=dict(other_cflags=["-DXNU_NATIVE_EARLY_FAULT=1"]))
        recorded = json.loads(module.ProfileJSON().dumps(original))
        self.assertEqual(original["build_profile"]["other_cflags"], ["-DXNU_NATIVE_EARLY_FAULT=1"])
        self.assertEqual(recorded["build_profile"]["earlylog_default_on"], 1)
        self.assertEqual(recorded["build_profile"]["other_cflags"].count(module.Y35A_EARLYLOG_DEFAULT_ON_V144_FLAG), 1)
        with mock.patch.object(module._base, "main", return_value=0) as native:
            self.assertEqual(module.main([]), 0)
            native.assert_called_once_with([])
        self.assertIs(module._base.json, json)


class VersionedRunner(unittest.TestCase):
    def module(self):
        spec = importlib.util.spec_from_file_location(
            "v144_native_runner", ROOT / "scripts/ci/run_v144_native_build.py")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module

    def test_zero_delegates_to_the_unchanged_runner(self):
        module = self.module()
        with mock.patch.object(module.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as run:
            self.assertEqual(module.main(["--earlylog-default-on", "0", "--plan-only"]), 0)
            self.assertEqual(run.call_args.args[0], [module.sys.executable, "-B", str(module.BASE_PATH), "--plan-only"])

    def test_one_plans_with_frozen_runner_and_executes_the_printed_command(self):
        module = self.module()
        original = ["python3", str(ROOT / "scripts/build-xnu-4903-native.py"), "--source", "unchanged"]
        report = dict(ok=True, plan_only=True, command=original)
        planned = subprocess.CompletedProcess([], 0, json.dumps(report), "")
        executed = subprocess.CompletedProcess([], 0)
        output = io.StringIO()
        with contextlib.redirect_stdout(output), mock.patch.object(module.subprocess, "run", side_effect=[planned, executed]) as run:
            self.assertEqual(module.main(["--manifest", str(ROOT / module.MANIFEST), "--repo-root", str(ROOT), "--earlylog-default-on", "1"]), 0)
        shown = json.loads(output.getvalue())
        actual = run.call_args_list[1].args[0]
        self.assertEqual(shown["command"], actual)
        self.assertFalse(shown["plan_only"])
        self.assertIn("--plan-only", run.call_args_list[0].args[0])
        self.assertEqual(actual[:3], ["python3", "-B", str(ROOT / "scripts/build-xnu-4903-v144.py")])
        self.assertEqual(actual[3:-2], original[2:])
        self.assertEqual(actual[-2:], ["--earlylog-default-on", "1"])

    def test_wrong_manifest_is_rejected_before_the_backend_runs(self):
        module = self.module()
        with mock.patch.object(module.subprocess, "run") as run, self.assertRaises(SystemExit):
            module.main(["--manifest", str(ROOT / "ci/native-build-manifest.r208-ios12-bringup-v143-dry-run.json"), "--earlylog-default-on", "1"])
        run.assert_not_called()


if __name__ == "__main__":
    unittest.main()
