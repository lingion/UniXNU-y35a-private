# RESULT Y35A-EXP-20261207-15 — commpage passes, the bootstrap thread reaches bsd_init

Status: awaiting independent adjudication. Produced by the main thread, which
also authored the run plan and the image; it is not its own adjudicator.

## Identity

- experiment_id: `Y35A-EXP-20261207-15`
- run plan: `evidence/run-plans/Y35A-EXP-20261207-15-run-plan.md`, commit
  `f11ccfb`
- native run: `47691828008`, headSha `34bf9ae`, `success`
- package run: `47692874752`, tag `y35a-native-34bf9ae`, `success`
- `boot3.img` 56,094,720 B,
  `4deaeb0ca74d3c9885c7932ddd93966b9e89adff16be7e2efb21b17834572661`
- kernel.macho 12,859,592 B,
  `bcc27c264dc37ea6e74489d0186c8473d19c6b552007c6ee3bb6834595972285`
- serial `efff9d92`, one RAM-only boot, zero persistent writes
- `.device.lock` created `2026-12-06T19:50:31Z` and removed after the capture

## G0

```
getvar:product            OKAY lk2nd-msm8916
getvar:version            OKAY 0.5
getvar:unlocked           OKAY yes
getvar:secure             OKAY no
getvar:max-download-size  OKAY 0x10000000
getvar:serialno           OKAY efff9d92
oem y35a layout           OKAY Y35A XNU layout v1: ramdisk=0x85700000 tags=0x85800000
oem help                  OKAY lists oem y35a panic, boot, download:, upload
```

## Pages

- baseline before `download`: 69,632 B,
  `c2d871356192b10727ff69b589bbc7a90b581661817f41da8e0427ba7a378ecb`
  — exactly the exp-14 candidate page, one of the two permitted values.
- candidate after `boot`: 69,632 B,
  `a6bf16998b3429ea9c6323f7d3f1d1a3f805c7fe395e5538996bb152958807cb`
- `0x10008..0x1000F` reads `bcc27c264dc37ea6`, the first eight bytes of this
  kernel's SHA-256.

## Slot ladder

All offsets are `0xF000 + 8 * slot` from the captured page base.

| slot | offset | baseline | candidate | verdict |
| --- | --- | --- | --- | --- |
| `0x16` | `0xF0B0` | `0x16` | `0x16` | unchanged |
| `0x17` | `0xF0B8` | `0x17` | `0x17` | unchanged |
| `0x23` | `0xF118` | `0x23` | `0x23` | unchanged |
| `0x24` | `0xF120` | `0x24` | `0x24` | unchanged |
| `0x27` | `0xF138` | `0x27` | `0x27` | unchanged |
| `0x28` | `0xF140` | `0x28` | `0x28` | unchanged |
| `0x29` | `0xF148` | `0x29` | `0x29` | unchanged |
| `0x41` | `0xF208` | `0x41` | `0x41` | unchanged |
| `0x42` | `0xF210` | `0x42` | `0x42` | unchanged |
| `0x43` | `0xF218` | `0` | `0x43` | NEW |
| `0x44` | `0xF220` | `0` | `0x44` | NEW |
| `0x45` | `0xF228` | `0` | `0x45` | NEW |
| `0x46` | `0xF230` | `0` | `0x46` | NEW |
| `0x47` | `0xF238` | `0` | `0x47` | NEW |
| `0x48` | `0xF240` | `0` | `0x48` | NEW |
| `0x49` | `0xF248` | `0` | `0x49` | NEW |
| `0x4A` | `0xF250` | `0` | `0x4A` | NEW |
| `0x4B` | `0xF258` | `0` | `0x4B` | NEW |
| `0x4C` | `0xF260` | `0` | `0x4C` | NEW |
| `0x50` | `0xF280` | `0` | `0x50` | NEW |
| `0x51` | `0xF288` | `0` | `0x51` | NEW |

Every landed value equals its own slot index. The whole exp-13 ladder
`0x41..0x4C` landed: `commpage_populate()` entered, `pmap_create_sharedpage()`
returned, `commpage_init_cpu_capabilities()` returned and the rest of
`commpage_populate()` completed. H1 is confirmed: publishing
`ml_init_max_cpus()` from `kernel_bootstrap_thread()` unblocked the
`ml_get_max_cpus()` wait and the boot is past the commpage.

## New blocker

The candidate page is no longer just the marker ladder; it carries a panic
record. ASCII extraction from `candidate-page.bin`:

```
panic(cpu 0 caller 0xfffffff00750cbac): "pthread kernel extension not loaded (function table is NULL)."
Debugger message: panic
Memory ID: 0x0
OS version: Not set yet
Kernel version: Darwin Kernel Version 18.7.0: Sun Dec  6 19:38:49 UTC 2026; runner:obj/DEVELOPMENT_ARM64_T7001
Kernel UUID: C97C2647-6579-38CD-864F-3E91D608A29C
secure boot?: YES
Paniclog version: 13
mach_absolute_time: 0x1ffd25759e
Panicked task 0xfffffff00097c798: 2079 pages, 24 threads: pid 0: kernel_task
Panicked thread: 0xfffffff0077b5af0, backtrace: 0xfffffff006f0b4f0, tid: 101
  lr: 0xfffffff007129858  fp: 0xfffffff006f0b580
  lr: 0xfffffff00725d628  fp: 0xfffffff006f0b5a0
  lr: 0xfffffff007251094  fp: 0xfffffff006f0b650
  lr: 0xfffffff00724d5e4  fp: 0xfffffff006f0b660
  lr: 0xfffffff007129048  fp: 0xfffffff006f0ba00
  lr: 0xfffffff007129d4c  fp: 0xfffffff006f0ba60
  lr: 0xfffffff007129210  fp: 0xfffffff006f0ba80
  lr: 0xfffffff00750cbac  fp: 0xfffffff006f0baa0
  lr: 0xfffffff0075134f8  fp: 0xfffffff006f0bc50
  lr: 0xfffffff00714e740  fp: 0xfffffff006f0bc90
  lr: 0xfffffff007254674  fp: 0x0000000000000000
** Stackshot Succeeded ** Bytes Traced 8144 **
```

Symbolication against this exact `kernel.macho`:

| address | symbol |
| --- | --- |
| `0xfffffff007129858` | `_handle_debugger_trap + 0x450` |
| `0xfffffff00725d628` | `_kdp_trap + 0x20` |
| `0xfffffff007251094` | `_sleh_synchronous + 0xeec` |
| `0xfffffff00724d5e4` | `fleh_synchronous + 0x28` |
| `0xfffffff007129048` | `_DebuggerTrapWithState + 0x64` |
| `0xfffffff007129d4c` | `_panic_trap_to_debugger + 0x1d8` |
| `0xfffffff007129210` | `_panic + 0x30` |
| `0xfffffff00750cbac` | `_pthread_init + 0x24` |
| `0xfffffff0075134f8` | `_bsd_init + 0xb78` |
| `0xfffffff00714e740` | `_kernel_bootstrap_thread + 0x4f4` |
| `0xfffffff007254674` | `_Call_continuation + 0x34` |

So the bootstrap thread continues past `vm_shared_region_init()` and
`bsd_init()` into `pthread_init()`, which panics because the pthread kernel
extension function table is NULL. This kernel is built without the pthread
kext, and something in this boot reaches a libkern pthread call that the
extension normally satisfies.

## What this does not show

- No launchd PID 1, no SpringBoard, no touch response; D1, D2, D3 remain
  `NOT_MET`.
- The panic proves the boot got further than exp-13/14, not that it is stable;
  the device still returned to fastboot after the panic.
- Only one boot was made; there is no repeat run for this candidate.

## Next candidate (not started)

exp-16 should address the pthread KPI gap at `_pthread_init`, keeping every
other variable fixed. Candidate directions, to be chosen after reading the
pinned `pthread_init` source and the kext list: provide the pthread function
table from the built-in kernel path, or avoid the pthread provider call that
faults at `pthread_init + 0x24`. This is a new blocker and must not be bundled
with the max_cpus change.
