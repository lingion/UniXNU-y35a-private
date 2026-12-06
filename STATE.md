# UniXNU Y35A state

Updated: 2026-12-06T07:05:00Z. `device_run_allowed=false`; D1/D2/D3 `NOT_MET`.
Nine RAM-only device runs, zero persistent writes, no `.device.lock`.

## Toolchain and disk

Only Xcode is `/Applications/Xcode.app`: 13 GB, device `16777220`, 14.3.1 /
14E300c, iPhoneOS 16.4 SDK, no `DEVELOPER_DIR`. The real 2026-11-20 duplicate
inside `/Volumes/Mobile/Software/SleepyExternalData.sparsebundle` (13 GB,
identical `clang` hash) has been deleted; the bundle keeps 2.6 GB of package
outputs, and `iOS DeviceSupport` is now an empty local directory.
`build-xnu-4903-native.py` refuses `/Volumes/*` run roots, run parents and
developer dirs. 278 GiB free; the 107.4 GB `disk0` gap is a GPT hole, not files.

## Where the boot stands

`Y35A-EXP-20261206-09` ran `boot3.img` (SHA `97002305`, kernel `5e03eda9`)
once on `efff9d92`. Slot 22 at `0xF0B0` landed as `0x16`, the `Invalid mutex`
panic is gone, and `0x10008` read `5e03eda9ec7dbf3a`. All three criteria hold.
It now panics later on the config thread: `IOPanicPlatform::start`,
`Unable to find driver for this platform: "vivo,pd1502a"`, via
`probeCandidates` <- `startCandidate` <- `_IOConfigThread::main`.

## Root cause (source- and binary-verified)

`iokit/KernelConfigTables.cpp` publishes `ArmDTPlatform` for
`IOPlatformExpertDevice` with `IONameMatch = 'device-tree'` at score 5000, and
`IOPanicPlatform` at 0. The DT root is named `device-tree`, so `ArmDTPlatform`
is meant to answer, but it and `ArmCpu` have zero symbols in the built kernel.
`run_native_build.py` passes only `--y35a-a53 --phase-a-amfi
--y35a-storage-fallback`; `build-xnu-4903-native.py` has no Arm-archive build
or force-load step. Both `drivers/` submodules are unchecked out here.

## Next and not claimed

Publish the platform expert the config table names: vendor `ArmDTPlatform` into
`iokit/Kernel/`, force-load it, then one RAM-only boot. Unverified until CI and
device agree. No launchd, SpringBoard, touch or drivers are claimed; Actions is
the only build/link/package/hash source.
