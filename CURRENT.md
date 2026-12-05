# CURRENT — UniXNU Y35A

Derived summary. Source of record is `LIVE-TARGET.md`, `STATE.md` and
`docs/coordination/claude-codex-sync/LOG.md`. Updated 2026-12-06T04:20:00Z.

## Mission state

D1 `NOT_MET`, D2 `NOT_MET`, D3 `NOT_MET`. Eight RAM-only device runs, zero
persistent writes, no `.device.lock`.

## Where the boot stops now

`Y35A-EXP-20261206-08` (kernel `b216f505`, `boot3.img` `08c6b982`, native run
`47556469853`, package run `47558218146`) booted once on serial `efff9d92`.

Landing slots: 0 through 21 all correct, so `cpu_machine_idle_init(TRUE)`
returned and the boot walked `PE_init_platform` .. `bsd_early_init`. Slot 22 at
`0xF0B0` did not land.

Panic in the same page at `0x74`:

```
panic(cpu 0 caller 0xfffffff007246e04): "Invalid mutex 0xfffffff0077a8700"
```

Stack: `_lck_mtx_unlock+0x34` <- `_bdevsw_add+0xec` <-
`IOMediaBSDClientGlobals` ctor `+0xa0` <- `OSRuntimeCallStructorsInSection` <-
`_OSRuntimeInitializeCPP+0xd0` <- `_OSlibkernInit+0x28` <- `_StartIOKit+0xd0`
<- `_PE_init_iokit+0x364`.

## Root cause

`IOStartIOKit.cpp:152-155` calls `OSlibkernInit()` before `devsw_init()`.
`OSlibkernInit()` runs the built-in C++ static constructors, one of which calls
`devsw_add()`, which locks a mutex that `devsw_init()` has not initialised yet.
Apple loads IOStorageFamily as a kext after `devsw_init()`; this build links it
into the kernel.

## Next action

exp-09 patch: move `devsw_init()` ahead of `OSlibkernInit()` under
`XNU_Y35A_A53`. Pass criterion is readable on device: `0xF0B0` reads `0x16`
and `0x74` no longer carries `Invalid mutex`.

## Environment rules in force

- Builds in CI only; local builds are diagnostic only.
- Build on the local volume, move artifacts to `/Volumes/Mobile/UniXNU-build/`
  as soon as they exist.
- Never move Xcode, simulators or other local build dependencies off the local
  disk.
- Do not touch the user's own `/tmp` directories.
