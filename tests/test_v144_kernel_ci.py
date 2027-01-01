"""Opt-in flags must reach the real make command without changing DEFAULT=0."""
import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]


def builder():
    spec = importlib.util.spec_from_file_location(
        "v144_native_builder", ROOT / "scripts/build-xnu-4903-native.py")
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


if __name__ == "__main__":
    unittest.main()
