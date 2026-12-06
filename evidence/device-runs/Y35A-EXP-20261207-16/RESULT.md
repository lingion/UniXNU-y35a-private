# RESULT Y35A-EXP-20261207-16 — the pthread probe runs and the boot moves to a data abort

Status: one RAM-only boot, zero persistent writes, device lock removed after the
capture. Awaiting independent adjudication.

## Build and binding

- Variable: patch order 21 only, `patches/xnu/native-y35a-pthread-kpi-probe-v1.patch`,
  SHA-256 `5f56789f09dda7f8e7460abdaec5e43a3bef07a94fd9443e87a6e7d4e9a70936`.
  Orders 0..20 are exp-15 unchanged.
- Native run `47696516587`, headSha
  `2f50e3c8c00411929fd1f85456e8fe5d92fbb014`, artifact
  `unixnu-kernel-47696516587` id `16006823656`, digest
  `sha256:e9daa1d350651dfed149017a7495b2b38ae37836fe99294135c08b8cfb985e99`.
- Package run `47697603959` on tag `y35a-native-2f50e3c`; `validate` and
  `package` both `success`.
- `boot3.img` 56,094,720 B
  `13c8fa1181ba8d97b2eef318a13c79e40c3a9b405d44a67e5714c3474c38963a`.
- `kernel.macho` 12,859,592 B
  `f6371beb0ce974f516f91ec412f10bf7304d97554d00991c94d1e5fb863f330c`.
  `native-build-plan.json` lists 22 patches.

The first exp-16 native run `47695203343` failed before linking: the bsd tree
has no osfmk include path, so `#include <arm/y35a_diag.h>` was a fatal error.
Commit `2f50e3c` defines the marker locally instead; the successful run above
contains that fix.

## Device facts

G0: product `lk2nd-msm8916`, version `0.5`, unlocked `yes`, secure `no`,
max-download-size `0x10000000`, serialno `efff9d92`, layout
`ramdisk=0x85700000 tags=0x85800000`. One `download` and one `boot`, both
`OKAY`. No second boot.

- Baseline page before `download`
  `a6bf16998b3429ea9c6323f7d3f1d1a3f805c7fe395e5538996bb152958807cb`, exactly
  the exp-15 candidate page, one of the two permitted values.
- Candidate page after the boot
  `4fc565d3201e7901fdc8e9e267b021e17e79711e98576131c8dc6c82e9a0d28a`.

The post-boot capture had to be taken the same way as exp-15: the handle opened
at re-enumeration returns `Access denied`, so the run waited for the watchdog
reset and then opened a fresh process, which read the page on the first
attempt.

## Marker ladder

Offsets are `0xF000 + 8 * slot` from `gPanicBase`.

| slot | offset | baseline | candidate | reading |
| --- | --- | --- | --- | --- |
| `0x40` | `0xF200` | `0x40` | `0x40` | inherited |
| `0x41`..`0x4C` | `0xF208`..`0xF260` | own index | own index | inherited from exp-15, not new evidence |
| `0x50` | `0xF280` | `0x50` | `0x50` | inherited |
| `0x51` | `0xF288` | `0x51` | `0x51` | inherited |
| `0x52` | `0xF290` | `0` | `0x52` | **new this boot: NULL branch taken** |
| `0x53` | `0xF298` | `0` | `0` | non-NULL branch not taken |
| `0x54` | `0xF2A0` | `0` | `0` | function-table call not reached |

`0x10008` changed from `0xa67ec34d267cc2bc` to `0xf574e90ceb1b37f6`, the
byte-reversed first eight bytes of this kernel's SHA-256
(`f6371beb0ce974f5`), so the page belongs to this kernel.

Disassembly of this exact `kernel.macho` confirms the patch: `cbz x9` at
`_pthread_init+0x20` jumps to `+0x60`, and the non-NULL branch stores `#83`
(`0x53`) at `[x8, #62104]` = `0xF298`.

## New blocker

The pthread panic is gone. The boot now panics later with a different fault:

```
panic(cpu 0 caller 0xfffffff007250130): Kernel data abort. (saved state: 0xfffffff006eb3620)
pc: 0xfffffff00760e2c0  esr: 0x96000005  far: 0x78
Kernel UUID: 28B34972-562B-3686-A573-BEEB093DAF2D
Panicked task: pid 0: kernel_task, tid 101
```

Symbolication against this kernel:

```
0xfffffff007513564  _bsd_init + 0xb9c
0xfffffff00758d1c4  _domaininit + 0x2fc
0xfffffff00758bfec  _init_domain + 0x58
0xfffffff007451f88  _in_dinit + 0x138
0xfffffff00758c748  _net_init_proto + 0x54
0xfffffff0074777a8  _tcp_init + 0x11c
0xfffffff00760e2c0  _aes_encrypt_key128 + 0x24   (pc)
0xfffffff007129210  _panic + 0x30
```

The fault is a level-1 translation fault on `far = 0x78`, i.e. a load through a
near-NULL base plus `0x78`, reached from `tcp_init` during `bsd_init`'s domain
initialization. The exact callee name at `pc` is resolved only by symbol table
proximity and must be confirmed by disassembling that address before it is used
as a conclusion.

## Verdict on H1

H1 holds: with the NULL branch returning instead of panicking, `0x52` lands and
`0x53`/`0x54` stay empty, and the kernel moves on to `domaininit`/`tcp_init`
where it dies on a data abort. The pthread function table really is NULL in
this build, and it was not the last blocker.

Not proven: stability, launchd, SpringBoard, touch. `0x41`..`0x4C` and
`0x50`/`0x51` are inherited from exp-15's page, so this run is direct evidence
only for `0x52` and the new panic.
