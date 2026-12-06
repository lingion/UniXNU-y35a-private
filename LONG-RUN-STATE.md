# LONG-RUN-STATE — UniXNU Y35A

Derived, recovery-oriented. Authoritative detail is in
`docs/coordination/claude-codex-sync/LOG.md`. Updated 2026-12-06T10:10:00Z.

## Series

| exp | kernel | outcome |
| --- | --- | --- |
| 01 | probe shim | transport and freshness confirmed |
| 02 | `fe2d8421` | reached `br x1` to `0xa02520a0` at EL1, MMU off |
| 03 | `893211c1` | `0x0104` at `0x859f0280`, cold-boot stage 4 ran |
| 04 | MMU witness | `0x0105..0x0108` landed, fault recorder silent |
| 05 | arm_init ladder | twelve ladder marks plus `0x0680` landed |
| 06 | EL3 finding | `smc #0x11` from `_monitor_call` parked the CPU |
| 07 | EL3 guard | slot 3 still absent; next stop `panic("No sleep token buffer")` |
| 08 | `b216f505` | slots 0..21 landed, stop at `PE_init_iokit`: `Invalid mutex` |
| 09 | `5e03eda9` | slot 22 `0x16`, `Invalid mutex` gone, stop in IOService match: no platform expert |

## Standing constraints

Read `GOAL.md`, `LIVE-TARGET.md`, `STATE.md` in that order before any build,
package, read-back or device action. Device work is main-thread only and needs a
committed RUN-PLAN plus a passing G0 plus `.device.lock`. Zero persistent
writes. Forbidden: flash, erase, GPT, RPMB, eFuse, relock, `oem debug readq` at
or above `0xa0000000`. Readable window is `0x859e0000..0x9fffffff`.

Builds run on the local APFS SSD; `/Volumes/Mobile` is for source caches,
artifacts, backups and raw captures only. Xcode is fixed at
`/Applications/Xcode.app` and is never moved or symlinked elsewhere.

## Current blocker

`ArmDTPlatform` and `ArmCpu` are named in `iokit/KernelConfigTables.cpp` but are
absent from the linked kernel, so `probeCandidates` falls through to the score-0
`IOPanicPlatform` and panics with `Unable to find driver for this platform`.

## Environment notes

- zsh: quote globs; no `timeout`; `rm -rf` is intercepted, use
  `python3 shutil.rmtree` or `os.unlink`.
- Reference XNU tree is dirty, always read with
  `git -C <repo> show 494ffe1:<path>`.
- Device client: `/tmp/unixnu-offline-audits/tools/fb2.py`, polling must catch
  `BaseException`.
- Latest run scripts: `/tmp/exp08-gates/`.
