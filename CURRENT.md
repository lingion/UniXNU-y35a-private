# CURRENT — UniXNU Y35A

Derived summary. Source of record is `LIVE-TARGET.md`, `STATE.md` and
`docs/coordination/claude-codex-sync/LOG.md`. Updated 2026-12-06T10:10:00Z.

## Mission state

D1 `NOT_MET`, D2 `NOT_MET`, D3 `NOT_MET`. Nine RAM-only device runs, zero
persistent writes, no `.device.lock`.

## Where the boot stops now

`Y35A-EXP-20261206-09` (kernel `5e03eda9`, `boot3.img` `97002305`, native run
`47573946841`, package run `47576554332`) booted once on serial `efff9d92`.
All three pass criteria hold: slot 22 at `0xF0B0` read `0x16` for the first
time, no `Invalid mutex` remains in the page, and `0x10008` read
`5e03eda9ec7dbf3a`, this kernel's own SHA-256 prefix. The `devsw_init()`
ordering defect is closed.

Panic in the same page at `0x74`:

```
panic(cpu 0 caller 0xfffffff00765605c): "Unable to find driver for this platform: \"vivo,pd1502a\"."
```

Stack: `IOPanicPlatform::start+0x40` <- `IOService::startCandidate+0x88` <-
`IOService::probeCandidates+0x95c` <- `IOService::doServiceMatch+0x2bc` <-
`_IOConfigThread::main+0x1ac`.

## Root cause

`iokit/KernelConfigTables.cpp` publishes `ArmDTPlatform` for
`IOProviderClass = IOPlatformExpertDevice`, `IONameMatch = 'device-tree'`,
score 5000, plus `IOPanicPlatform` at score 0. The shipped device tree root is
named `device-tree`, so `ArmDTPlatform` is the personality meant to answer.

`ArmDTPlatform` and `ArmCpu` do not exist in the built kernel: `llvm-nm` finds
zero symbols for either class and only the two literal config entries appear in
`strings`. `scripts/ci/run_native_build.py` forwards only the manifest's
`--y35a-a53 --phase-a-amfi --y35a-storage-fallback` to
`scripts/build-xnu-4903-native.py`, which has no Arm-archive build or
force-load step; that machinery exists only in the older
`scripts/build-xnu-4k-baseline.sh` path. `drivers/ArmDTPlatform` and
`drivers/ArmCpu` are not checked out here.

## Next action

exp-10: publish the platform expert the config table already names. Build
`ArmDTPlatform` with the 4903 patches and force-load it into the native link,
with `ArmCpu` as its companion, then one RAM-only boot. Fallback route is the
historical r150 `IOPanicPlatform` takeover, which is a registered HACK.

## Environment rules in force

- Source trees, temporary build directories and all intermediate files go on
  the local APFS SSD. Never compile on `/Volumes/Mobile`.
- Move artifacts to `/Volumes/Mobile/UniXNU-build/` as soon as they exist.
- Xcode is fixed at `/Applications/Xcode.app`. Never move Xcode, simulators,
  SDKs or any local build dependency to an external disk.
- Local builds do not replace GitHub Actions as formal evidence.
- Do not touch the user's own `/tmp` directories.
