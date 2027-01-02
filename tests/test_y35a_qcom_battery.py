#!/usr/bin/env python3
"""Contract tests for the v137 QcomBattery channel (BatteryBundle + 0012 personality).

Self-contained unittest suite. It runs from v137-ci-prep-bundle/ (bundle layout)
or from a repository tests/ directory (repo layout): every artifact is located
through a list of candidate paths relative to this file or the current working
directory. No network access; patch application happens only on temporary
copies of fixture files.

Coverage:
  1. r208-battery-validation.yml contract (jobs, steps, commands, triggers).
  2. compile_r208_battery_bundle.py parameters and manifest builder behavior.
  3. KimitkBatteryPowerSource class-name consistency across blueprint, 0012
     patch, driver header and driver source; y35a_batt_ro default off.
  4. 0011 / 0012 same-anchor conflict analysis and the chained apply order.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

try:
    import yaml
except ImportError:  # pragma: no cover - PyYAML is present locally
    yaml = None


HERE = Path(__file__).resolve().parent
ROOTS = [HERE, HERE.parent, Path.cwd(), Path.cwd().parent]

BATTERY_FILES = [
    "QcomBatteryDriver.cpp",
    "QcomBatteryDriver.h",
    "y35a_iopm_powersource_core_v4_v144.h",
    "y35a_batt_verified_inputs_gate_v144.h",
    "y35a_pm8916_charger_bms_core_v2.h",
    "y35a_pm8916_battery_ro_v1.h",
    "y35a_spmi_pm8916_status_ro_v1.h",
    "y35a_cmdline_bitmap_v1.h",
    "y35a_smb358_ro_v144.h",
    "y35a_smb358_qup4_ro_v144.h",
]
FORBIDDEN_TOKENS = [
    "malloc", "calloc", "realloc", "mmap", "writel", "readl", "asm(",
    "__asm", "IOAllocate", "kalloc", "IOFree", "IOLock", "IOConnect",
    "spmi_write",
]
XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"


def find_artifact(*relative_candidates: str) -> Path | None:
    for root in ROOTS:
        for rel in relative_candidates:
            p = root / rel
            if p.is_file():
                return p.resolve()
    return None


def require(path: Path | None, what: str) -> Path:
    if path is None:
        raise AssertionError(f"artifact not found: {what}")
    return path


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load_module(path: Path, name: str):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def git_apply(repo: Path, patch: Path, check_only: bool = False):
    argv = ["git", "apply"]
    if check_only:
        argv.append("--check")
    argv += ["--binary", str(patch)]
    return subprocess.run(argv, cwd=repo, capture_output=True, text=True)


YML = require(
    find_artifact(
        "v137-battery-wire-diff-prep/r208-battery-validation.yml",
        ".github/workflows/r208-battery-validation.yml",
    ),
    "r208-battery-validation.yml",
)
COMPILE_PY = require(
    find_artifact(
        "v137-battery-wire-diff-prep/compile_r208_battery_bundle.py",
        "scripts/ci/compile_r208_battery_bundle.py",
    ),
    "compile_r208_battery_bundle.py",
)
BLUEPRINT = find_artifact(
    "v137-battery-wire-diff-prep/v137-unified.blueprint.json",
    "ci/native-build-manifest.r208-ios12-bringup-v137-unified.json",
)
CHAINED_0012 = require(
    find_artifact(
        "0012-qcom-battery-personality-chained.patch",
        "patches/xnu/0012-qcom-battery-personality.patch",
    ),
    "0012 chained patch",
)
COPY_0011 = require(
    find_artifact(
        "0011-qcom-audio-personality.copy.patch",
        "patches/arm-driver-4903/0011-qcom-audio-personality.patch",
    ),
    "0011 audio personality patch",
)
ORIGINAL_0012 = find_artifact(
    "v137-battery-wire-diff-prep/patches/xnu/0012-qcom-battery-personality.patch",
)
DRIVER_H = find_artifact(
    "v137-battery-v2-ready/QcomBatteryDriver.h",
    "drivers/QcomBattery/QcomBatteryDriver.h",
)
DRIVER_CPP = find_artifact(
    "v137-battery-v2-ready/QcomBatteryDriver.cpp",
    "drivers/QcomBattery/QcomBatteryDriver.cpp",
)
FIX_PRE = find_artifact("fixtures/KernelConfigTables.pre-0011.cpp")
FIX_POST = find_artifact("fixtures/KernelConfigTables.post-0011.cpp")


@unittest.skipIf(yaml is None, "PyYAML not installed")
class TestValidationYamlContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.doc = yaml.safe_load(YML.read_text(encoding="utf-8"))
        cls.jobs = cls.doc["jobs"]
        cls.contracts = cls.jobs["contracts"]["steps"]
        cls.bundle = cls.jobs["battery-bundle"]["steps"]

    def step_run(self, steps, name_prefix):
        for s in steps:
            if s.get("name", "").startswith(name_prefix):
                return s.get("run", "")
        self.fail(f"step not found: {name_prefix}")

    def test_workflow_name_and_triggers(self):
        self.assertEqual(self.doc["name"], "R208 battery validation")
        on = self.doc.get("on")
        if on is None:
            on = self.doc.get(True)  # PyYAML 1.1 parses bare `on` as boolean True
        self.assertIsNotNone(on, "workflow has no on: block")
        for trigger in ("pull_request", "push"):
            paths = on[trigger]["paths"]
            self.assertIn(".github/workflows/r208-battery-validation.yml", paths)
            self.assertIn("drivers/QcomBattery/**", paths)
            self.assertIn("patches/xnu/0012-qcom-battery-personality.patch", paths)
            self.assertIn("scripts/ci/compile_r208_battery_bundle.py", paths)
            self.assertIn("scripts/ci/compile_r208_input_bundle.py", paths)
            self.assertIn("tests/test_y35a_qcom_battery.py", paths)
            self.assertIn("tests/test_native_xnu_build_contract.py", paths)
        dispatch = on["workflow_dispatch"]["inputs"]["runner"]
        self.assertEqual(dispatch["default"], "macos-15-intel")
        self.assertEqual(dispatch["options"], ["macos-15-intel", "macos-15"])
        self.assertEqual(self.doc["permissions"], {"contents": "read"})

    def test_jobs_wiring(self):
        self.assertEqual(set(self.jobs), {"contracts", "battery-bundle"})
        self.assertEqual(self.jobs["contracts"]["runs-on"], "ubuntu-latest")
        self.assertEqual(self.jobs["contracts"]["timeout-minutes"], 10)
        self.assertEqual(self.jobs["battery-bundle"]["needs"], "contracts")
        self.assertEqual(self.jobs["battery-bundle"]["runs-on"],
                         "${{ inputs.runner || 'macos-15-intel' }}")
        self.assertEqual(self.jobs["battery-bundle"]["timeout-minutes"], 30)
        for job in self.jobs.values():
            for s in job["steps"]:
                if s.get("uses", "").startswith("actions/checkout"):
                    self.assertIs(s["with"]["persist-credentials"], False)
                if s.get("uses", "").startswith("actions/setup-python"):
                    self.assertEqual(s["with"]["python-version"], "3.12")

    def test_contract_compile_and_host_suite(self):
        contract = self.step_run(self.contracts, "Battery 16G102 v2 core contract")
        self.assertIn("-std=c++17", contract)
        self.assertIn("-I drivers/QcomBattery", contract)
        self.assertIn("-I drivers/QcomBattery/battery-16g102-v2-fix", contract)
        self.assertIn(
            "drivers/QcomBattery/battery-16g102-v2-fix/test_battery_v2_16g102_contract.cpp",
            contract,
        )
        host = self.step_run(self.contracts, "Battery IOKit shell host suite")
        self.assertIn("for std in 11 14 17; do", host)
        self.assertIn("-fsanitize=address,undefined", host)
        self.assertIn("-fno-sanitize-recover=all", host)
        for src in (
            "drivers/QcomBattery/test_qcom_battery_driver_host.cpp",
            "drivers/QcomBattery/mock_iokit/mock_iokit_host.cpp",
            "drivers/QcomBattery/QcomBatteryDriver.cpp",
        ):
            self.assertIn(src, host)
        self.assertIn(
            '(cd drivers/QcomBattery && "$RUNNER_TEMP/battery_driver_host_cxx$std" .)',
            host,
        )

    def test_token_scan_contract(self):
        scan = self.step_run(self.contracts, "Battery read-only token scan")
        for f in BATTERY_FILES:
            self.assertIn(f, scan)
        for tok in FORBIDDEN_TOKENS:
            self.assertIn(tok, scan)
        self.assertIn("volatile", scan)
        self.assertIn('re.sub(r"/\\*.*?\\*/","",s,flags=re.S)', scan)
        self.assertIn('re.sub(r"//[^\\n]*","",s)', scan)
        self.assertIn("missing battery source", scan)

    def test_smb358_adapter_is_the_only_mmio_file(self):
        scan = self.step_run(self.contracts, "Battery read-only token scan")
        self.assertIn("f=y35a_batt_smb358_live_v144.h", scan)
        root = require(find_artifact(
            "drivers/QcomBattery/y35a_batt_smb358_live_v144.h"),
            "smb358 live adapter").parent
        strip = lambda s: re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", s, flags=re.S))
        for name in BATTERY_FILES:
            path = root / name
            if not path.is_file():
                continue
            self.assertIsNone(
                re.search(r"\bvolatile\b|\bwritel\b|__asm", strip(path.read_text())),
                name)
        live = strip((root / "y35a_batt_smb358_live_v144.h").read_text())
        # One store, in the adapter the transport allow lists sit in front of.
        self.assertEqual(live.count("reinterpret_cast<volatile uint32_t *>(va) = value"), 1)
        self.assertEqual(len(re.findall(r"\*reinterpret_cast<volatile", live)), 1)

    def test_smb358_transport_is_a_subset_of_the_live54_probe(self):
        root = require(find_artifact(
            "drivers/QcomBattery/y35a_smb358_qup4_ro_v144.h"),
            "smb358 transport").parents[2]
        patch = (root / "patches/xnu/native-y35a-order176-live54-qup46-ro-v144.patch").read_text()
        probe = "\n".join(l[1:] for l in patch.splitlines() if l.startswith("+"))
        mine = (root / "drivers/QcomBattery/y35a_smb358_qup4_ro_v144.h").read_text()
        # Transfer engine functions, byte for byte as silicon ran them.
        for name in ("y35a_q46_rd", "y35a_q46_wr", "y35a_q46_clocks",
                     "y35a_q46_poll_state", "y35a_q46_set_state",
                     "y35a_q46_check_status", "y35a_q46_engine_init",
                     "y35a_q46_drain", "y35a_q46_wait_idle",
                     "y35a_q46_read_reg", "y35a_q46_clk_ctl",
                     "y35a_q46_fifo_allowed", "y35a_q46_hw_version_ok"):
            body = re.search(r"^static inline [^\n]*\b" + name + r"\(.*?^}\n",
                             mine, flags=re.S | re.M)
            self.assertIsNotNone(body, name)
            self.assertIn(body.group(0), probe + "\n", name)
        for gone in ("y35a_q46_run_tfa9897", "Y35A_Q46_QUP6_CBCR"):
            self.assertNotIn(gone, mine)

    def test_source_closure_and_pytest_steps(self):
        closure = self.step_run(self.contracts, "BatteryBundle source closure")
        self.assertEqual(
            closure.strip(),
            "python scripts/ci/compile_r208_battery_bundle.py check --repo-root .",
        )
        pytest_step = self.step_run(self.contracts, "BatteryBundle contract tests")
        self.assertIn("python -m pip install --quiet pytest", pytest_step)
        self.assertIn(
            "python -m pytest -q tests/test_y35a_qcom_battery.py tests/test_native_xnu_build_contract.py",
            pytest_step,
        )

    def test_battery_bundle_job_steps(self):
        fetch = self.step_run(self.bundle, "Fetch exact XNU source")
        self.assertIn(
            'git -C "$RUNNER_TEMP/xnu" fetch --depth 1 '
            "https://github.com/apple-oss-distributions/xnu.git " + XNU_COMMIT,
            fetch,
        )
        compile_step = self.step_run(self.bundle, "Compile and package BatteryBundle")
        self.assertIn("python scripts/ci/compile_r208_battery_bundle.py compile --repo-root .", compile_step)
        self.assertIn('--xnu-source "$RUNNER_TEMP/xnu"', compile_step)
        self.assertIn('--generated-headers "$RUNNER_TEMP/xnu-headers"', compile_step)
        self.assertIn('--output "$RUNNER_TEMP/battery-out"', compile_step)
        verify = self.step_run(self.bundle, "Verify exported battery symbols")
        self.assertIn('xcrun nm -g -U -j "$a"', verify)
        self.assertIn("for s in _native_qcom_battery_stats; do", verify)
        consumer = self.step_run(self.bundle, "Validate with the native builder consumer")
        self.assertIn("validate_battery_driver_manifest", consumer)
        self.assertIn("[b / 'libQcomBattery.a']", consumer)
        upload = [
            s for s in self.bundle
            if s.get("uses", "").startswith("actions/upload-artifact")
        ][0]
        self.assertEqual(upload["with"]["name"], "r208-battery-bundle-${{ github.run_id }}")
        self.assertEqual(upload["with"]["path"], "${{ runner.temp }}/battery-out/BatteryBundle")
        self.assertEqual(upload["with"]["if-no-files-found"], "error")


class TestCompileScriptContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = load_module(COMPILE_PY, "compile_r208_battery_bundle_under_test")

    def test_constants(self):
        m = self.m
        self.assertEqual(m.XNU_COMMIT, XNU_COMMIT)
        self.assertEqual(m.ROLE, "battery-powersource")
        self.assertEqual(m.ARCHIVE_NAME, "libQcomBattery.a")
        self.assertEqual(m.BUNDLE_DIR, "BatteryBundle")
        self.assertEqual(m.MANIFEST_NAME, "driver-bundle.json")
        self.assertEqual(m.SCHEMA, "r208-battery-bundle-v1")
        self.assertEqual(m.COMPILE_SOURCES, ("drivers/QcomBattery/QcomBatteryDriver.cpp",))
        self.assertEqual(m.INCLUDE_DIRS, ["drivers/QcomBattery"])
        self.assertEqual(
            m.CONSUMER_CLI, ["--battery-driver-archive", "--battery-driver-manifest"]
        )
        self.assertEqual(m.PERSONALITY_PATCH, "patches/xnu/0012-qcom-battery-personality.patch")
        self.assertEqual(m.PERSONALITY_STACK_ANCHOR, "XNU_NATIVE_AUDIO")
        self.assertEqual(m.REQUIRED_SYMBOLS, ["_native_qcom_battery_stats"])
        self.assertEqual(m.EXPORTED_SYMBOLS, ["_native_qcom_battery_stats"])

    def test_component_closure(self):
        comp = self.m.COMPONENTS
        self.assertEqual(list(comp), ["QcomBattery"])
        cfg = comp["QcomBattery"]
        self.assertEqual(cfg["entry"], "drivers/QcomBattery/QcomBatteryDriver.cpp")
        self.assertEqual(cfg["symbol"], "_native_qcom_battery_stats")
        self.assertEqual(cfg["files"], [
            "drivers/QcomBattery/QcomBatteryDriver.cpp",
            "drivers/QcomBattery/QcomBatteryDriver.h",
            "drivers/QcomBattery/y35a_iopm_powersource_core_v4_v144.h",
            "drivers/QcomBattery/y35a_batt_verified_inputs_gate_v144.h",
            "drivers/QcomBattery/y35a_pm8916_charger_bms_core_v2.h",
            "drivers/QcomBattery/y35a_pm8916_battery_ro_v1.h",
            "drivers/QcomBattery/y35a_spmi_pm8916_status_ro_v1.h",
            "drivers/QcomBattery/y35a_batt_stage4_smb358_vmbms_real_ro_v1.h",
            "drivers/QcomBattery/y35a_batt_smb358_live_v144.h",
            "drivers/QcomBattery/y35a_smb358_ro_v144.h",
            "drivers/QcomBattery/y35a_smb358_qup4_ro_v144.h",
            "drivers/QcomBattery/y35a_cmdline_bitmap_v1.h",
            "drivers/QcomBattery/y35a_l51_probe_emit_v144.h",
        ])
        for prefix in ("__ZN", "__ZNK", "__ZTV", "_IOLog", "_gIOKernelConfigTables"):
            self.assertIn(prefix, self.m.ALLOWED_UNDEFINED_PREFIXES)

    def test_live52_patch_closure_after_apply(self):
        patch = require(
            find_artifact("patches/arm-driver-4903/0012-qcom-battery-live52-fw-printsites.patch"),
            "live52 QcomBattery call-site patch",
        )
        driver = require(
            find_artifact("drivers/QcomBattery/QcomBatteryDriver.cpp"), "QcomBatteryDriver.cpp"
        )
        builder = load_module(
            require(find_artifact("scripts/y35a/build_arm_driver_4903.py"), "4903 driver builder"),
            "build_arm_driver_4903_live52_under_test",
        )
        self.assertEqual(builder.BATTERY_LIVE52_PATCH.resolve(), patch)
        self.assertEqual(builder.component_patches("QcomBattery"), [builder.BATTERY_LIVE52_PATCH])
        self.assertEqual(
            [p.name for p in builder.component_dependency_headers("QcomBattery")],
            ["y35a_l51_probe_emit_v144.h"],
        )
        staged = {Path(rel).name for rel in self.m.COMPONENTS["QcomBattery"]["files"]}
        self.assertIn("y35a_l51_probe_emit_v144.h", staged)
        with tempfile.TemporaryDirectory() as td:
            repo = Path(td)
            (repo / "QcomBattery").mkdir()
            source = repo / "QcomBattery" / "QcomBatteryDriver.cpp"
            shutil.copyfile(driver, source)
            if '#include "y35a_l51_probe_emit_v144.h"' not in source.read_text(encoding="utf-8"):
                result = git_apply(repo, patch)
                self.assertEqual(result.returncode, 0, result.stderr)
            patched = source.read_text(encoding="utf-8")
        local = [line[len('#include "'):].split('"')[0]
                 for line in patched.splitlines() if line.startswith('#include "')]
        self.assertIn("y35a_l51_probe_emit_v144.h", local)
        self.assertEqual([name for name in local if name not in staged], [])

    def test_build_manifest_from_fake_archive(self):
        with tempfile.TemporaryDirectory() as td:
            arch = Path(td) / "libQcomBattery.a"
            arch.write_bytes(b"!<arch>\n" + b"payload-bytes")
            sources = [
                {"component": "QcomBattery", "path": "x.cpp", "sha256": "0" * 64, "size": 1}
            ]
            manifest = self.m.build_manifest(
                arch, sources, symbols={"_native_qcom_battery_stats"},
                producer={"mode": "package"},
            )
            self.assertEqual(manifest["schema"], "r208-battery-bundle-v1")
            self.assertEqual(manifest["integration"], {
                "role": "battery-powersource",
                "force_load": True,
                "consumer": "scripts/build-xnu-4903-native.py",
                "cli": ["--battery-driver-archive", "--battery-driver-manifest"],
            })
            self.assertEqual(manifest["components"], ["QcomBattery"])
            self.assertEqual(manifest["required_symbols"], ["_native_qcom_battery_stats"])
            self.assertEqual(manifest["xnu_commit"], XNU_COMMIT)
            self.assertEqual(manifest["archive"]["name"], "libQcomBattery.a")
            self.assertEqual(manifest["archive"]["size"], arch.stat().st_size)
            self.assertEqual(manifest["archive"]["sha256"], sha256(arch))
            self.assertEqual(manifest["source_files"], sources)
            self.assertEqual(manifest["producer"], {"mode": "package"})

    def test_build_manifest_rejects_bad_archive(self):
        with tempfile.TemporaryDirectory() as td:
            wrong_name = Path(td) / "libWrong.a"
            wrong_name.write_bytes(b"!<arch>\n")
            with self.assertRaises(SystemExit):
                self.m.build_manifest(wrong_name, [], symbols={"_native_qcom_battery_stats"})
            bad_magic = Path(td) / "libQcomBattery.a"
            bad_magic.write_bytes(b"not-an-archive")
            with self.assertRaises(SystemExit):
                self.m.build_manifest(bad_magic, [], symbols={"_native_qcom_battery_stats"})
            good = Path(td) / "libQcomBattery.a"
            good.write_bytes(b"!<arch>\n")
            with self.assertRaises(SystemExit):
                self.m.build_manifest(good, [], symbols=set())

    def test_cli_subcommands_exist(self):
        proc = subprocess.run(
            [sys.executable, str(COMPILE_PY), "--help"],
            capture_output=True, text=True, check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        for cmd in ("check", "package", "compile"):
            self.assertIn(cmd, proc.stdout)
        proc = subprocess.run(
            [sys.executable, str(COMPILE_PY), "compile", "--help"],
            capture_output=True, text=True, check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        for flag in ("--repo-root", "--xnu-source", "--generated-headers", "--output"):
            self.assertIn(flag, proc.stdout)


class TestPersonalityClassAndBootArg(unittest.TestCase):
    @unittest.skipIf(BLUEPRINT is None, "blueprint JSON not present in repo layout")
    def test_blueprint_personality(self):
        bp = json.loads(BLUEPRINT.read_text(encoding="utf-8"))
        personas = bp["m7_bringup"]["driver_personalities"]
        if "_blueprint" in bp:
            self.assertEqual(list(personas), ["KimitkBatteryPowerSource"])
        else:
            self.assertIn("KimitkBatteryPowerSource", personas)
            self.assertIn("KimitkAudioNullSinkDevice", personas)
        p = personas["KimitkBatteryPowerSource"]
        self.assertEqual(p["IOMatchCategory"], "IOPMPowerSource")
        self.assertEqual(p["IOProviderClass"], "IOResources")
        self.assertEqual(p["IOProbeScore"], 1000)
        self.assertEqual(p["guard"], "XNU_NATIVE_BATTERY")
        self.assertIs(p["enabled"], True)
        self.assertEqual(p["enabled_by"], "patches/xnu/0012-qcom-battery-personality.patch")
        self.assertIn("y35a_batt_ro=1", p["boot_arg_gate"])
        self.assertIn("default off", p["boot_arg_gate"])

    def test_chained_patch_class_block(self):
        text = CHAINED_0012.read_text(encoding="utf-8")
        added = [l for l in text.splitlines() if l.startswith("+")]
        joined = "\n".join(added)
        self.assertIn("#if defined(XNU_NATIVE_BATTERY) && XNU_NATIVE_BATTERY", joined)
        self.assertIn("'IOClass'         = KimitkBatteryPowerSource;", joined)
        self.assertIn("'IOProviderClass' = IOResources;", joined)
        self.assertIn("'IOMatchCategory' = IOPMPowerSource;", joined)
        self.assertIn("'IOProbeScore'    = 1000:32;", joined)
        self.assertIn("y35a_batt_ro default off", joined)
        self.assertNotIn("KimitkBatteryDevice", text)
        self.assertIn("Apply AFTER 0011", text)
        self.assertNotIn("Apply 0012 BEFORE 0011", text)
        diff_body = text.split("--- a/iokit/KernelConfigTables.cpp", 1)[1]
        self.assertNotIn("IOPanicPlatformLegacy", diff_body)

    @unittest.skipIf(ORIGINAL_0012 is None, "original 0012 draft not present in repo layout")
    def test_original_draft_is_superseded(self):
        text = ORIGINAL_0012.read_text(encoding="utf-8")
        self.assertIn("IOPanicPlatformLegacy", text)
        self.assertIn("Apply 0012 BEFORE 0011", text)

    @unittest.skipIf(DRIVER_H is None, "driver header not available in this layout")
    def test_driver_header_class_and_bootarg(self):
        h = DRIVER_H.read_text(encoding="utf-8")
        self.assertIn("class KimitkBatteryPowerSource : public IOPMPowerSource", h)
        self.assertIn('#define QCOM_BATTERY_BOOTARG "y35a_batt_ro"', h)
        self.assertNotIn("KimitkBatteryDevice", h)

    @unittest.skipIf(DRIVER_CPP is None, "driver source not available in this layout")
    def test_driver_xnu_4903_compat(self):
        cpp = DRIVER_CPP.read_text(encoding="utf-8")
        self.assertNotIn("OSString::withCStringLen", cpp)
        self.assertNotIn("OSDynamicCast<", cpp)
        self.assertNotIn("unsignedLongLongValue", cpp)
        self.assertNotIn("kIOPMPSTemperatureKey", cpp)
        self.assertIn("kIOPMPSBatteryTemperatureKey", cpp)
        self.assertIn("unsigned64BitValue", cpp)
        self.assertIn("OSDynamicCast(", cpp)

    @unittest.skipIf(DRIVER_CPP is None, "driver source not available in this layout")
    def test_driver_gate_default_off(self):
        cpp = DRIVER_CPP.read_text(encoding="utf-8")
        start = cpp.index("int gateOpenFromBootArg()")
        end = cpp.index("\n}", start)
        gate = cpp[start:end]
        self.assertIn("PE_parse_boot_argn(QCOM_BATTERY_BOOTARG", gate)
        self.assertIn("int value = 0;", gate)
        self.assertIn("return 0;", gate)
        self.assertIn("return (value != 0) ? 1 : 0;", gate)
        self.assertNotIn("return 1;", gate)
        start = cpp.index("bool KimitkBatteryPowerSource::start(")
        body = cpp[start:start + 1200]
        self.assertIn("if (gateOpenFromBootArg() == 0)", body)
        self.assertIn("gate_closed++", body)


@unittest.skipIf(shutil.which("git") is None, "git not installed")
class TestAnchorConflictAndChainedApply(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.p11 = COPY_0011.read_text(encoding="utf-8")
        cls.p12 = CHAINED_0012.read_text(encoding="utf-8")
        cls.p12_orig = ORIGINAL_0012.read_text(encoding="utf-8") if ORIGINAL_0012 else ""

    def test_both_patches_touch_same_file_and_anchor(self):
        self.assertIn("--- a/iokit/KernelConfigTables.cpp", self.p11)
        self.assertIn("--- a/iokit/KernelConfigTables.cpp", self.p12)
        self.assertIn("KimitkAudioNullSinkDevice", self.p11)
        self.assertIn("KimitkBatteryPowerSource", self.p12)
        self.assertIn("'IOClass'         = IOPanicPlatform;", self.p11)
        self.assertIn("'IOClass'         = IOPanicPlatform;", self.p12)
        self.assertIn("'IOProbeScore'    = 1000:32;", self.p11)
        self.assertIn("'IOProbeScore'    = 1000:32;", self.p12)

    def test_0011_patch_shape(self):
        hunk = [l for l in self.p11.splitlines() if l.startswith("@@")][0]
        self.assertEqual(hunk, "@@ -121,6 +121,15 @@")
        added = "\n".join(l for l in self.p11.splitlines() if l.startswith("+"))
        self.assertIn("#if defined(XNU_NATIVE_AUDIO) && XNU_NATIVE_AUDIO", added)
        self.assertIn("'IOMatchCategory' = IOAudio2Device;", added)

    def test_chained_0012_requires_0011(self):
        self.assertIn("KimitkAudioNullSinkDevice", self.p12)
        self.assertIn("@@ -127,9 +127,18 @@", self.p12)
        added = "\n".join(l for l in self.p12.splitlines() if l.startswith("+"))
        self.assertIn("#if defined(XNU_NATIVE_BATTERY) && XNU_NATIVE_BATTERY", added)
        self.assertNotIn("KimitkAudioNullSinkDevice", added)

    @unittest.skipIf(FIX_PRE is None or FIX_POST is None, "anchor fixtures missing")
    def test_0011_then_chained_0012_applies_cleanly(self):
        with tempfile.TemporaryDirectory() as td:
            repo = Path(td)
            (repo / "iokit").mkdir()
            target = repo / "iokit" / "KernelConfigTables.cpp"
            shutil.copyfile(FIX_PRE, target)
            self.assertEqual(
                sha256(target),
                "964527d632269b2bb6e941f513d18cc3444c1c4241718d9904b444731fcad841",
            )
            r = git_apply(repo, COPY_0011)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(
                sha256(target),
                "dccdea0c9a44f794a0cec3aa51b5e1fbb6fc060e028c077af48c401afe7ab5b6",
            )
            self.assertEqual(len(target.read_text().splitlines()), 144)
            r = git_apply(repo, CHAINED_0012, check_only=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            r = git_apply(repo, CHAINED_0012)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(
                sha256(target),
                "87b12f3333519fdc3f798da7e3e766c8c58e67c9e4e0395936dc2ec5148ef4ce",
            )
            text = target.read_text()
            self.assertEqual(len(text.splitlines()), 153)
            self.assertEqual(text.count("KimitkAudioNullSinkDevice"), 1)
            self.assertEqual(text.count("KimitkBatteryPowerSource"), 1)
            self.assertEqual(text.count("IOPanicPlatform"), 1)
            self.assertLess(text.index("KimitkAudioNullSinkDevice"),
                            text.index("KimitkBatteryPowerSource"))
            self.assertLess(text.index("KimitkBatteryPowerSource"),
                            text.index("'IOClass'         = IOPanicPlatform;"))

    @unittest.skipIf(FIX_PRE is None, "anchor fixtures missing")
    def test_chained_0012_fails_before_0011(self):
        with tempfile.TemporaryDirectory() as td:
            repo = Path(td)
            (repo / "iokit").mkdir()
            shutil.copyfile(FIX_PRE, repo / "iokit" / "KernelConfigTables.cpp")
            r = git_apply(repo, CHAINED_0012, check_only=True)
            self.assertNotEqual(r.returncode, 0)

    @unittest.skipIf(FIX_PRE is None or ORIGINAL_0012 is None, "draft or fixtures missing")
    def test_original_0012_fails_in_both_orders(self):
        for order in ("before", "after"):
            with tempfile.TemporaryDirectory() as td:
                repo = Path(td)
                (repo / "iokit").mkdir()
                target = repo / "iokit" / "KernelConfigTables.cpp"
                shutil.copyfile(FIX_PRE, target)
                if order == "after":
                    r = git_apply(repo, COPY_0011)
                    self.assertEqual(r.returncode, 0, r.stderr)
                r = git_apply(repo, ORIGINAL_0012, check_only=True)
                self.assertNotEqual(r.returncode, 0, f"original 0012 unexpectedly fits ({order} 0011)")

    @unittest.skipIf(FIX_POST is None, "anchor fixtures missing")
    def test_real_tree_has_no_legacy_entry(self):
        text = FIX_POST.read_text(encoding="utf-8")
        self.assertNotIn("IOPanicPlatformLegacy", text)
        self.assertEqual(text.count("KimitkAudioNullSinkDevice"), 1)
        self.assertEqual(text.count("IOPanicPlatform"), 1)


if __name__ == "__main__":
    unittest.main()
