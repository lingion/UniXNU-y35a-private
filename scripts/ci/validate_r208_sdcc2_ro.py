#!/usr/bin/env python3
"""Run no-mock SDCC2 core sanitizers or compile a real XNU IOService kext object.

All outputs are exclusive-created beneath --output, which must not exist.
Never edits XNU sources, downloads files, accesses a device, deletes or kills.
Pass installhdrs output as --generated-headers in CI. For a raw local XNU
checkout, --bootstrap-mig generates missing MIG headers from the exact defs.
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
SOURCE_DIR = "drivers/QcomSdcc2Ro"

PRODUCTION = (
    "QcomSdcc2RoDevice.cpp", "QcomSdcc2RoDevice.h", "QcomSdcc2RoCore.h",
    "y35a_sdcc2_dtb10_ro_spec_v1.h",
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
    all_code = "\n".join(code_only(p.read_text()) for p in production)
    for token in ("IOStorage", "IOBlockStorage", "IOKit/network/", "IO80211", "IOEthernet",
                  "IONetwork", "mock_iokit", "withCStringLen", "OSDynamicCast<",
                  "IOMemoryMap", "IOInterruptEventSource", "IOBufferMemoryDescriptor",
                  "IODMACommand", "IOCommandGate", "IOSleep"):
        if token in all_code:
            raise RuntimeError(f"forbidden production token: {token}")
    if re.search(r"\bvolatile\b|\b(?:asm|__asm__)\s*\(", all_code):
        raise RuntimeError("raw access/assembly in production")
    if re.search(r"\b(?:write32|writel|mmio_write|write8|write16|mmio_write32)\s*\(", all_code):
        raise RuntimeError("hardware write call in production")
    if re.search(r"\b(?:outb|outw|outl|inb|inw|inl)\s*\(", all_code):
        raise RuntimeError("port I/O in production")
    header = code_only((src / "QcomSdcc2RoDevice.h").read_text())
    if "class QcomSdcc2RoDevice : public IOService" not in header:
        raise RuntimeError("IOService superclass missing")
    device = code_only((src / "QcomSdcc2RoDevice.cpp").read_text())
    start = device.split("bool QcomSdcc2RoDevice::start(", 1)[1].split("bool QcomSdcc2RoDevice::publishProperties", 1)[0]
    order = ["gateOpen(", "super::start(", "IOLockAlloc(", "readSnapshot(",
             "publishProperties(", "registerService("]
    positions = [start.index(t) for t in order]
    if positions != sorted(positions):
        raise RuntimeError("boot gate/start ordering contract failed")
    core = code_only((src / "QcomSdcc2RoCore.h").read_text())
    if "out->verified = Y35A_SDCC2_SILICON_VERIFIED" not in core:
        raise RuntimeError("verified is not pinned to the spec constant")
    if not re.search(r'kBootArg\[\] = "y35a_sdcc2_ro"', core):
        raise RuntimeError("boot-arg gate name drifted")
    if "y35a-sdcc2-verified" not in device or '"y35a-sdcc2-verified", false' not in device:
        raise RuntimeError("verified property is not pinned to false")
    # Only the spec header may name write-shaped identifiers at all.
    for name in PRODUCTION[:3]:
        text = code_only((src / name).read_text())
        if re.search(r"\b(?:write|writel|mmio_write)\b", text):
            raise RuntimeError("write-shaped identifier in " + name)
    return [{"path": str(p.relative_to(root)), "size": p.stat().st_size,
             "sha256": digest(p)} for p in production]


class Runner:
    def __init__(self, output):
        self.output = output
        self.steps = []

    def run(self, argv, *, allowed_failure=False, env=None):
        p = subprocess.run(list(map(str, argv)), capture_output=True, text=True, env=env)
        step = dict(argv=list(map(str, argv)), exit_code=p.returncode, stdout=p.stdout, stderr=p.stderr)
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
        out = args.output / f"sdcc2_ro_host_cxx{std}"
        run.run(flags + [f"-std=c++{std}", "-Wall", "-Wextra", "-Werror", "-pedantic",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-fno-omit-frame-pointer", "-g", "-I", d, d / "test_qcom_sdcc2_ro_host.cpp", "-o", out])
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = "halt_on_error=1"
        env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
        p = run.run([out], env=env)
        print(f"C++{std}: {p.stdout.strip()}")
        records.append(dict(standard=std, result=p.stdout.strip(), executable_sha256=digest(out)))
    return dict(mode="host-core-asan-ubsan", no_iokit_replacements=True, runs=records)


def generated_roots(g):
    return [p for p in (g, g / "System/Library/Frameworks/Kernel.framework/Headers",
        g / "System/Library/Frameworks/Kernel.framework/PrivateHeaders", g / "usr/include") if p.is_dir()]


def check_dependencies(deps, xnu):
    paths = shlex.split(deps)
    if any("mock_iokit" in p for p in paths):
        raise RuntimeError("replacement IOKit dependency")
    for p in paths:
        if "/IOKit/" in p and not p.startswith(str(xnu / "iokit/IOKit") + "/"):
            raise RuntimeError("non-XNU IOKit dependency: " + p)
        if "/SDKs/" in p and "/usr/include/mach/" in p:
            raise RuntimeError("SDK Mach MIG fallback dependency: " + p)
    for name in ("IOService.h", "IOLocks.h"):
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


def kext(args, root, run):
    xnu = args.xnu_source.resolve(strict=True)
    gen = args.generated_headers.resolve(strict=True)
    head = run.run(["git", "-C", xnu, "rev-parse", "HEAD"]).stdout.strip()
    if head != XNU_COMMIT:
        raise RuntimeError(f"XNU pin mismatch: {head}")
    cc = args.clang or run.run(["xcrun", "--find", "clang++"]).stdout.strip()
    sdk = run.run(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"]).stdout.strip()
    generated = []
    # Existing SDK MIG headers can be present yet ABI-incompatible. Generate
    # the pinned mach_interface closure before compiling, not only missing files.
    # Keep the supplied headers and XNU checkout immutable.
    overlay = args.output / "generated-headers"
    if args.bootstrap_mig:
        overlay.mkdir()
        interface = (xnu / "osfmk/mach/mach_interface.h").read_text()
        names = re.findall(r"#include <mach/([a-zA-Z0-9_]+)[.]h>", interface)
        bases = sorted({n.removesuffix("_server") for n in names})
        for base in bases:
            if (xnu / "osfmk/mach" / (base + ".defs")).is_file():
                generated.append(make_mig(base, xnu, overlay, sdk, run))
    flags = [cc, "-target", "arm64-apple-ios12", "-isysroot", sdk, "-std=gnu++17",
        "-fapple-kext", "-mkernel", "-fno-builtin", "-fno-common", "-fno-exceptions",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
        "-fno-rtti", "-fno-strict-aliasing", "-mgeneral-regs-only", "-O2",
        "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-ferror-limit=8",
        "-DARM64_BOARD_CONFIG_T7001", "-Darm64", "-DARM64", "-D__ARM64__", "-DLP64",
        "-D__API__=v4", "-DPLATFORM_iPhoneOS", "-DAPPLE", "-DKERNEL", "-DKERNEL_PRIVATE",
        "-DXNU_KERNEL_PRIVATE", "-DCONFIG_EMBEDDED=1", "-DPRIVATE", "-D__MACHO__=1",
        "-DDRIVER_PRIVATE", "-DIOKIT_KERNEL_PRIVATE", "-DIOASSERT=1"]
    # osfmk/libsa/Makefile exports the actual kernel string.h at the root.
    # Leaving this out selects libc string.h/strings.h from a newer SDK.
    # Keep BSD arm/types.h ahead of libsa's standalone arm/types.h.
    for d in ("iokit", "osfmk", "bsd", "libkern", "pexpert", "EXTERNAL_HEADERS", "config", "", "osfmk/libsa"):
        flags += ["-isystem", str(xnu / d)]
    for d in (generated_roots(overlay) if args.bootstrap_mig else []) + generated_roots(gen):
        flags += ["-isystem", str(d)]
    obj = args.output / "QcomSdcc2RoDevice.o"
    dep = args.output / "QcomSdcc2RoDevice.d"
    command = flags + ["-I", root / SOURCE_DIR, "-MD", "-MF", dep,
        "-c", root / SOURCE_DIR / "QcomSdcc2RoDevice.cpp", "-o", obj]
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
    deps = dep.read_text().replace("\\\n", " ")
    check_dependencies(deps, xnu)
    undef = set(run.run(["xcrun", "nm", "-u", "-j", obj]).stdout.split())
    defined = set(run.run(["xcrun", "nm", "-g", "-U", "-j", obj]).stdout.split())
    if "_native_qcom_sdcc2_ro_stats" not in defined:
        raise RuntimeError("missing driver export")
    if any(any(t in s for t in ("IOStorage", "IOBlockStorage", "IO80211", "IOEthernet", "IONetwork",
                                "mock_", "withCStringLen", "Dispatch", "_RESERVED")) for s in undef):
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
    archive = args.output / "libQcomSdcc2Ro.a"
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
    p.add_argument("mode", choices=["host", "kext", "contracts"])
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
        result = host(a, a.root, run) if a.mode == "host" else (
            kext(a, a.root, run) if a.mode == "kext" else dict(mode="source-contracts"))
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
