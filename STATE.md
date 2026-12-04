# UniXNU Y35A state

Updated: 2026-12-05T02:35:00Z. `device_run_allowed=false`; D1/D2/D3 `NOT_MET`. Two RAM-only device runs, zero persistent writes.

## Where the boot actually stands

`Y35A-EXP-20261205-02` ran the CI candidate `boot3.img` (SHA `751dea36`, 56088576 B, package run `47297694341` on exact SHA `39d0af6`, artifact `15822549701`) once on `efff9d92`. Independent adjudication `/root/exp02_adjudicator_v2` = **CONFIRMED, narrow**. Evidence: shim ran at EL1 with MMU off, copied every segment, stamped `Y35AXNU2` at physical `0x859f0000`, recorded entry `0xa02520a0`, and branched. Read-back `0xd503201f140007ee` matches `kernel-packed.macho` offset `0x24e0a0`. Baseline vs candidate differ in exactly 50 bytes, all inside the report page.

Claim ceiling: control reached `br x1`. XNU executing `start_first_cpu` is NOT established.

## Measured blocker (2026-12-05 post-run, read-only)

DRAM survives the watchdog reset: `oem debug readq 0x859f0000` still returns `0x32554e5841353359`. But lk2nd maps only `0x859e0000..0x9fffffff`; every probe at `0xa0000000`, `0xa0004000`, `0xa0080000`, `0xa02520a0`, `0xa35ec000` kills the USB transfer with I/O error. XNU's bootstrap tables, boot args copy and carriers all sit above `0xa0000000`, so the existing image cannot be re-read for XNU evidence.

`gPanicBase=0x859e0000` is readable and holds `0x4000`, not `KNUF`; `oem ramoops raw` (524288 B) contains no `KNUF`/`panic`/`XNU`. Supporting hypothesis: a synchronous exception early in `start_first_cpu` before the panic path is armed, then a spin on XNU's own `LowExceptionVectorBase` until watchdog reset. Not confirmed; `ESR_EL1`/`FAR_EL1`/`ELR_EL1` are gone after reset.

A shim-installed `VBAR_EL1` cannot witness this: `start_first_cpu` overwrites `VBAR_EL1` with XNU's `LowExceptionVectorBase` within its first few instructions.

## Next

CI-build an early-witness candidate (progress markers plus a real EL1 vector writing into the readable `0x859f0xxx` page), one RAM boot, independent adjudication. `boot-args.bin` was re-parsed at the correct layout: all fields clean (virtBase `0xfffffff007004000`, physBase `0xa0004000`, memSize/memSizeActual `0x10000000`, topOfKernelData `0xa35ec000`, cmdline `-v serial=3 cpus=1 debug=0x8 rd=md0`). The earlier "dirty memSizeActual" note was a misparse, not a defect.

## Repository

HEAD `97561fe2c80385dfd7d1d8498c1bd8cda837552a` equals `origin/codex/unixnu-ci-package-v2`. GitHub Actions is the only build/link/package/hash source. DT is `derived`; `/tmp/unixnu-offline-audits/dt-derived-basis-20261205.md` rates its basis SUFFICIENT. Probe/runtime/root-selection/card-binding/eMMC-fallback all unresolved.
