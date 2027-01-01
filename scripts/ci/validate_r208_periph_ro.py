#!/usr/bin/env python3
"""Run no-mock PD1502 core sanitizers or compile a real XNU IOService kext object.

All outputs are exclusive-created beneath --output, which must not exist.
Never edits XNU sources, downloads files, accesses a device, deletes or kills.
Pass installhdrs output as --generated-headers in CI. For a raw local XNU
checkout, --bootstrap-mig generates missing MIG headers from the exact defs.

  contracts  source-only contract checks (no compiler)
  host       real production core, C++11/C++14/C++17, ASan/UBSan, no mocks
  negatives  compile-fail proofs that no RTC write / vibrator enable API exists
  syntax     arm64-apple-ios12 -fsyntax-only of the device shell on exact XNU
  kext       arm64-apple-ios12 object build on exact XNU + MIG, nm audit
"""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys

XNU_COMMIT = "494ffe1c29d37ca720c37328feb83069c9641b67"
SOURCE_DIR = "drivers/Pd1502RtcVibSensorsRo"
BOOT_ARG = "y35a_rtc_vib_ro"

PRODUCTION = (
    "Pd1502RtcVibSensorsRoDevice.cpp", "Pd1502RtcVibSensorsRoDevice.h",
    "Pd1502RtcVibSensorsRoCore.h", "pd1502_rtc_vib_sensors_ro_spec.h",
)
FORBIDDEN_TOKENS = (
    "IOStorage", "IOBlockStorage", "IOKit/network/", "IO80211", "IOEthernet",
    "IONetwork", "mock_iokit", "withCStringLen", "OSDynamicCast<",
    "IOMemoryMap", "IOInterruptEventSource", "IOBufferMemoryDescriptor",
    "IODMACommand", "IOCommandGate", "IOSleep", "IOTimerEventSource",
    "IOWorkLoop", "IODeviceTree", "IOPlatformDevice", "IOPCIDevice",
    "IOACPIPlatformDevice", "IOFilterInterruptEventSource",
)
FORBIDDEN_CALLS = (
    r"\b(?:write32|write16|write8|writel|mmio_write|mmio_write32|mmio_read32|readl)\s*\(",
    r"\b(?:i2c_write|i2c_transfer|i2c_read|spmi_write|spmi_read|spmi_command)\s*\(",
    r"\b(?:rtc_write|rtc_set_time|rtc_set_alarm|vibrator_enable|vib_enable)\s*\(",
    r"\b(?:malloc|calloc|realloc|mmap|ml_io_map)\s*\(",
    r"\b(?:outb|outw|outl|inb|inw|inl)\s*\(",
)


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def save(path, value):
    with Path(path).open("x", encoding="utf-8") as f:
        json.dump(value, f, indent=2, ensure_ascii=False)
        f.write("\n")
        f.flush()
        os.fsync(f.fileno())


def code_only(s):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", s, flags=re.S)


def source_contract(root):
    src = root / SOURCE_DIR
    production = [src / n for n in PRODUCTION]
    for p in production:
        if not p.is_file():
            raise RuntimeError(f"missing production source: {p}")
    all_code = "\n".join(code_only(p.read_text()) for p in production)
    for token in FORBIDDEN_TOKENS:
        if token in all_code:
            raise RuntimeError(f"forbidden production token: {token}")
    if re.search(r"\bvolatile\b|\b(?:asm|__asm__)\s*\(", all_code):
        raise RuntimeError("raw access/assembly in production")
    for pattern in FORBIDDEN_CALLS:
        if re.search(pattern, all_code):
            raise RuntimeError(f"forbidden call in production: {pattern}")
    header = code_only((src / "Pd1502RtcVibSensorsRoDevice.h").read_text())
    if "class Pd1502RtcVibSensorsRoDevice : public IOService" not in header:
        raise RuntimeError("IOService superclass missing")
    if "class Pd1502RtcVibSensorsRoUserClient : public IOUserClient" not in header:
        raise RuntimeError("IOUserClient subclass missing")
    device = code_only((src / "Pd1502RtcVibSensorsRoDevice.cpp").read_text())
    if f'static const char kBootArg[] = "{BOOT_ARG}";' not in device:
        raise RuntimeError("boot-arg gate name drifted")
    start = device.split("bool Pd1502RtcVibSensorsRoDevice::start(", 1)[1].split(
        "bool Pd1502RtcVibSensorsRoDevice::publishProperties", 1)[0]
    order = ["gateOpen(", "super::start(", "IOLockAlloc(", "evaluate(", "readRtc(",
             "readVib(", "readSensors(", "readVkeys(", "publishProperties(",
             "registerService("]
    positions = [start.index(t) for t in order]
    if positions != sorted(positions):
        raise RuntimeError("boot gate/start ordering contract failed")
    # Gate must precede the superclass call, not merely appear before it textually.
    gate_body = start.split("if (!gateOpen(present, value)) return false;", 1)
    if len(gate_body) != 2 or "super::start(" in gate_body[0]:
        raise RuntimeError("gate does not guard super::start")
    core = code_only((src / "Pd1502RtcVibSensorsRoCore.h").read_text())
    for required in ("kWriteForbidden", "kOpWrite", "kOpSetRtcTime", "kOpSetRtcAlarm",
                     "kOpEnableVibrator", "kOpI2cTransfer", "out->counter_verified = 0u",
                     "out->verified = 0u", "gateOpen(int present, uint32_t value)"):
        if required not in core:
            raise RuntimeError(f"core contract missing: {required}")
    spec = code_only((src / "pd1502_rtc_vib_sensors_ro_spec.h").read_text())
    for required in ("D10_HARDWARE_VERIFIED = 0", "d10_rtc_write_declaration = 0u",
                     "d10_hardware_access_allowed", "d10_rtc_write_allowed_by_dts"):
        if required not in spec:
            raise RuntimeError(f"spec contract missing: {required}")
    # No write-shaped identifier may be defined in the implementation units.
    for name in PRODUCTION[:3]:
        text = code_only((src / name).read_text())
        if re.search(r"\b(?:rtc_write|rtcWrite|vibrator_enable|vibratorEnable|mmio_write|"
                     r"i2c_write|spmi_write|write32|writel)\b", text):
            raise RuntimeError("write-shaped identifier in " + name)
    if "IOMemoryMap" in device or "mapDeviceMemoryWithIndex" in device:
        raise RuntimeError("mapping call in device")
    if '"y35a-rtc-vib-hardware-verified", false' not in device:
        raise RuntimeError("hardware-verified property is not pinned to false")
    if '"y35a-rtc-vib-provenance", "UNVERIFIED_ON_PD1502"' not in device:
        raise RuntimeError("provenance property drifted")
    return [{"path": str(p.relative_to(root)), "size": p.stat().st_size,
             "sha256": digest(p)} for p in production]


class Runner:
    def __init__(self, output):
        self.output = output
        self.steps = []

    def run(self, argv, *, allowed_failure=False, env=None):
        p = subprocess.run(list(map(str, argv)), capture_output=True, text=True, env=env)
        step = dict(argv=list(map(str, argv)), exit_code=p.returncode,
                    stdout=p.stdout, stderr=p.stderr)
        self.steps.append(step)
        save(self.output / f"step-{len(self.steps):02d}.json", step)
        if p.returncode and not allowed_failure:
            raise RuntimeError(p.stderr or p.stdout or f"command exit {p.returncode}")
        return p


def host(args, root, run):
    cc = args.clang or shutil.which("clang++")
    if not cc:
        raise RuntimeError("clang++ unavailable")
    flags = [cc]
    if sys.platform == "darwin":
        flags += ["-isysroot", run.run(["xcrun", "--sdk", "macosx", "--show-sdk-path"]).stdout.strip()]
    d = root / SOURCE_DIR
    records = []
    for std in (11, 14, 17):
        out = args.output / f"pd1502_ro_host_cxx{std}"
        run.run(flags + [f"-std=c++{std}", "-Wall", "-Wextra", "-Werror", "-pedantic",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-fno-omit-frame-pointer", "-g", "-I", d,
            d / "test_pd1502_rtc_vib_sensors_ro_host.cpp", "-o", out])
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = "halt_on_error=1"
        env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
        p = run.run([out], env=env)
        if "failures=0" not in p.stdout:
            raise RuntimeError("host suite reported failures: " + p.stdout)
        print(f"C++{std}: {p.stdout.strip()}")
        records.append(dict(standard=std, result=p.stdout.strip(),
                            executable_sha256=digest(out)))
    return dict(mode="host-core-asan-ubsan", no_iokit_replacements=True, runs=records)


def negatives(args, root, run):
    cc = args.clang or shutil.which("clang++")
    if not cc:
        raise RuntimeError("clang++ unavailable")
    d = root / SOURCE_DIR
    cases = (
        ("rtc_write", "negative_rtc_write_compile_fail.cpp", "rtcWrite"),
        ("vibrator_enable", "negative_vibrator_enable_compile_fail.cpp", "vibratorEnable"),
    )
    records = []
    for label, name, symbol in cases:
        src = d / name
        if not src.is_file():
            raise RuntimeError(f"missing negative source: {src}")
        out = args.output / f"negative_{label}"
        p = run.run([cc, "-x", "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                     "-pedantic", "-fsyntax-only", "-I", d, src], allowed_failure=True)
        if p.returncode == 0:
            raise RuntimeError(f"negative {label} compiled: a write API is expressible")
        if symbol not in p.stderr:
            raise RuntimeError(f"negative {label} failed for the wrong reason: {p.stderr[-400:]}")
        print(f"negative {label}: exit={p.returncode} ({symbol} absent)")
        records.append(dict(case=label, source=str(src.relative_to(root)),
                            exit_code=p.returncode, symbol_absent=symbol))
    return dict(mode="compile-fail-negatives", cases=records)


def generated_roots(g):
    return [p for p in (g, g / "System/Library/Frameworks/Kernel.framework/Headers",
        g / "System/Library/Frameworks/Kernel.framework/PrivateHeaders",
        g / "usr/include") if p.is_dir()]


def check_dependencies(deps, xnu):
    paths = shlex.split(deps)
    if any("mock_iokit" in p for p in paths):
        raise RuntimeError("replacement IOKit dependency")
    for p in paths:
        if "/IOKit/" in p and not p.startswith(str(xnu / "iokit/IOKit") + "/"):
            raise RuntimeError("non-XNU IOKit dependency: " + p)
        if "/SDKs/" in p and "/usr/include/mach/" in p:
            raise RuntimeError("SDK Mach MIG fallback dependency: " + p)
    for name in ("IOService.h", "IOLocks.h", "IOUserClient.h"):
        if str(xnu / "iokit/IOKit" / name) not in paths:
            raise RuntimeError("exact XNU " + name + " absent from dependency list")


def make_mig(name, xnu, gen, sdk, run):
    base = name.removesuffix("_server")
    defs = xnu / "osfmk/mach" / (base + ".defs")
    if not defs.is_file():
        raise RuntimeError(f"no exact MIG source for {name}")
    (gen / "mach").mkdir(exist_ok=True, parents=True)
    migout = run.output / "mig"
    migout.mkdir(exist_ok=True)
    header = gen / "mach" / (base + ".h")
    sheader = gen / "mach" / (base + "_server.h")
    if header.exists() or sheader.exists():
        raise RuntimeError(f"refuse to overwrite generated MIG files for {name}")
    run.run(["xcrun", "mig", "-arch", "arm64", "-DKERNEL", "-DKERNEL_PRIVATE",
        "-D__LP64__", "-isysroot", sdk, "-I" + str(xnu / "osfmk"),
        "-I" + str(xnu / "bsd"), "-I" + str(xnu / "EXTERNAL_HEADERS"),
        "-header", header, "-sheader", sheader, "-user", migout / (base + "-user.c"),
        "-server", migout / (base + "-server.c"), defs])
    return dict(name=base, defs_sha256=digest(defs),
                header_sha256=digest(header), server_header_sha256=digest(sheader))


def _xnu_flags(cc, xnu, sdk, overlay, args):
    flags = [cc, "-target", "arm64-apple-ios12", "-isysroot", sdk, "-std=gnu++17",
        "-fapple-kext", "-mkernel", "-fno-builtin", "-fno-common", "-fno-exceptions",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
        "-fno-rtti", "-fno-strict-aliasing", "-mgeneral-regs-only", "-O2",
        "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-ferror-limit=8",
        "-DARM64_BOARD_CONFIG_T7001", "-Darm64", "-DARM64", "-D__ARM64__", "-DLP64",
        "-D__API__=v4", "-DPLATFORM_iPhoneOS", "-DAPPLE", "-DKERNEL", "-DKERNEL_PRIVATE",
        "-DXNU_KERNEL_PRIVATE", "-DCONFIG_EMBEDDED=1", "-DPRIVATE", "-D__MACHO__=1",
        "-DDRIVER_PRIVATE", "-DIOKIT_KERNEL_PRIVATE", "-DIOASSERT=1"]
    for d in ("iokit", "osfmk", "bsd", "libkern", "pexpert", "EXTERNAL_HEADERS",
              "config", "", "osfmk/libsa"):
        flags += ["-isystem", str(xnu / d)]
    for d in (generated_roots(overlay) if args.bootstrap_mig else []) + generated_roots(args.generated_headers.resolve(strict=True)):
        flags += ["-isystem", str(d)]
    return flags


def _compile_with_mig(args, root, run, xnu, sdk, cc, overlay, *, syntax_only):
    generated = []
    if args.bootstrap_mig:
        overlay.mkdir()
        interface = (xnu / "osfmk/mach/mach_interface.h").read_text()
        names = re.findall(r"#include <mach/([a-zA-Z0-9_]+)[.]h>", interface)
        bases = sorted({n.removesuffix("_server") for n in names})
        for base in bases:
            if (xnu / "osfmk/mach" / (base + ".defs")).is_file():
                generated.append(make_mig(base, xnu, overlay, sdk, run))
    flags = _xnu_flags(cc, xnu, sdk, overlay, args)
    src = root / SOURCE_DIR / "Pd1502RtcVibSensorsRoDevice.cpp"
    obj = args.output / "Pd1502RtcVibSensorsRoDevice.o"
    dep = args.output / "Pd1502RtcVibSensorsRoDevice.d"
    if syntax_only:
        command = flags + ["-fsyntax-only", "-I", root / SOURCE_DIR, src]
    else:
        command = flags + ["-I", root / SOURCE_DIR, "-MD", "-MF", dep,
                           "-c", src, "-o", obj]
    for attempt in range(20):
        p = run.run(command, allowed_failure=True)
        if not p.returncode:
            break
        m = re.search(r"fatal error: 'mach/([a-zA-Z0-9_]+)\.h' file not found", p.stderr)
        if not args.bootstrap_mig or not m or any(
                r["name"] == m[1].removesuffix("_server") for r in generated):
            raise RuntimeError(p.stderr)
        generated.append(make_mig(m[1], xnu, overlay, sdk, run))
    else:
        raise RuntimeError("MIG header generation bound exhausted")
    return generated, obj, dep, src


def syntax(args, root, run):
    if args.generated_headers is None:
        raise RuntimeError("--generated-headers is required for syntax")
    xnu = args.xnu_source.resolve(strict=True)
    head = run.run(["git", "-C", xnu, "rev-parse", "HEAD"]).stdout.strip()
    if head != XNU_COMMIT:
        raise RuntimeError(f"XNU pin mismatch: {head}")
    cc = args.clang or run.run(["xcrun", "--find", "clang++"]).stdout.strip()
    sdk = run.run(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"]).stdout.strip()
    overlay = args.output / "generated-headers"
    generated, _obj, _dep, src = _compile_with_mig(
        args, root, run, xnu, sdk, cc, overlay, syntax_only=True)
    print(f"arm64-apple-ios12 -fsyntax-only: exit=0 ({src.name}); mig_generated={len(generated)}")
    return dict(mode="arm64-apple-ios12-syntax-only", xnu_commit=head,
        target="arm64-apple-ios12", no_iokit_replacements=True,
        source=str(src.relative_to(root)), syntax_exit_code=0,
        generated_mig=generated,
        io_service_header_sha256=digest(xnu / "iokit/IOKit/IOService.h"),
        io_user_client_header_sha256=digest(xnu / "iokit/IOKit/IOUserClient.h"),
        io_locks_header_sha256=digest(xnu / "iokit/IOKit/IOLocks.h"))


def kext(args, root, run):
    if args.generated_headers is None:
        raise RuntimeError("--generated-headers is required for kext")
    xnu = args.xnu_source.resolve(strict=True)
    head = run.run(["git", "-C", xnu, "rev-parse", "HEAD"]).stdout.strip()
    if head != XNU_COMMIT:
        raise RuntimeError(f"XNU pin mismatch: {head}")
    cc = args.clang or run.run(["xcrun", "--find", "clang++"]).stdout.strip()
    sdk = run.run(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"]).stdout.strip()
    overlay = args.output / "generated-headers"
    generated, obj, dep, _src = _compile_with_mig(
        args, root, run, xnu, sdk, cc, overlay, syntax_only=False)
    deps = dep.read_text().replace("\\\n", " ")
    check_dependencies(deps, xnu)
    undef = set(run.run(["xcrun", "nm", "-u", "-j", obj]).stdout.split())
    defined = set(run.run(["xcrun", "nm", "-g", "-U", "-j", obj]).stdout.split())
    if "_native_pd1502_rtc_vib_sensors_ro_stats" not in defined:
        raise RuntimeError("missing driver export")
    if any(any(t in s for t in ("IOStorage", "IOBlockStorage", "IO80211", "IOEthernet",
                                "IONetwork", "mock_", "withCStringLen", "Dispatch",
                                "_RESERVED")) for s in undef):
        raise RuntimeError("unexpected family or modern IOKit ABI import")
    missing = None
    if args.kernel:
        raw = run.run(["xcrun", "nm", "-g", args.kernel]).stdout
        exports = {parts[-1] for line in raw.splitlines()
                   if len(parts := line.split()) >= 3 and parts[-2] != "U"}
        missing = sorted(undef - exports)
        if missing:
            raise RuntimeError("kernel missing imports: " + ", ".join(missing))
    load = run.run(["xcrun", "otool", "-l", obj]).stdout
    if any(s in load for s in ("__eh_frame", "__gcc_except_tab", "__unwind_info")):
        raise RuntimeError("exception/unwind sections in kext object")
    archive = args.output / "libPd1502RtcVibSensorsRo.a"
    run.run(["xcrun", "ar", "-rcs", archive, obj])
    print(f"arm64-apple-ios12 kext object: {obj.stat().st_size} bytes; imports={len(undef)}; missing={missing}")
    return dict(mode="real-xnu-kext-object", xnu_commit=head, target="arm64-apple-ios12",
        no_iokit_replacements=True, object_sha256=digest(obj), object_bytes=obj.stat().st_size,
        archive_sha256=digest(archive), undefined_symbols=sorted(undef),
        missing_kernel_symbols=missing, generated_mig=generated,
        io_service_header_sha256=digest(xnu / "iokit/IOKit/IOService.h"),
        io_locks_header_sha256=digest(xnu / "iokit/IOKit/IOLocks.h"),
        kernel_sha256=digest(args.kernel) if args.kernel else None)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("mode", choices=["host", "kext", "contracts", "negatives", "syntax"])
    p.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--xnu-source", type=Path)
    p.add_argument("--generated-headers", type=Path)
    p.add_argument("--bootstrap-mig", action="store_true")
    p.add_argument("--kernel", type=Path)
    p.add_argument("--clang")
    a = p.parse_args()
    a.output = a.output.resolve()
    a.output.mkdir(parents=True, exist_ok=False)
    temporary = a.output / "tmp"
    temporary.mkdir()
    os.environ["TMPDIR"] = str(temporary)
    run = Runner(a.output)
    try:
        sources = source_contract(a.root)
        result = (host(a, a.root, run) if a.mode == "host" else
                  kext(a, a.root, run) if a.mode == "kext" else
                  negatives(a, a.root, run) if a.mode == "negatives" else
                  syntax(a, a.root, run) if a.mode == "syntax" else
                  dict(mode="source-contracts"))
        result.update(status="PASS", sources=sources, steps=len(run.steps))
        save(a.output / "validation.json", result)
        print("PASS", a.mode)
        return 0
    except Exception as e:
        save(a.output / "failure.json", dict(status="FAIL", error=str(e), steps=len(run.steps)))
        print(str(e), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
