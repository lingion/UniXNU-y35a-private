# UniXNU Y35A state

Updated: 2026-12-05T03:10:00Z. `device_run_allowed=false`; D1/D2/D3 `NOT_MET`. Three RAM-only device runs, zero persistent writes.

## Where the boot actually stands

`Y35A-EXP-20261205-03` ran `boot3.img` (SHA `893211c1`, 56,086,528 B, package artifact `15893222852` / run `47430018628`) once on `efff9d92` and read back, at physical `0x859f0280`, the word `0x0000000000000104`. Baseline at the same address was `0`. That is the fourth and last pre-MMU stage store of the order-9 cold-boot patch.

Independent adjudication `/root/adjudicate_exp03`: claims 1-2 CONFIRMED, claims 3-4 CONFIRMED-narrow, claim 5 CONTRADICTED, claim 6 partly supported. Main thread rechecked and replaced the reason for claim 5.

Reproducible control-flow review (`evidence/device-runs/Y35A-EXP-20261205-03/verify_exp03_stage_path.py`, SHA `eb675409`): from `_start_first_cpu`, 208 of 244 instructions reachable, all four stage stores reachable, blocking any one makes `msr SCTLR_EL1` unreachable, and the five instructions between the S4 store and `msr SCTLR_EL1` are branch-free and memory-free.

Real limit: `_resume_idle_cpu` / `_start_cpu` are sibling entries that jump to `common_start` and skip S1/S2 (`xnu-ios12` `494ffe1c`, `osfmk/arm64/start.s:283-300`). `0x0104` proves `common_start`, `VBAR_EL1`, S3 and S4 ran; S1/S2 follow from the recorded entry `0xa02520a0` = `__start` -> `b _start_first_cpu`, with `cpus=1`.

## Not claimed

`msr SCTLR_EL1` completion, `isb`, `CPACR_EL1`, `TPIDR_EL1`, `ret`, `arm_init` and every fault register are unobserved. No `ESR_EL1`/`FAR_EL1`/`ELR_EL1` was captured and they are gone after the watchdog reset. Not D1, D2 or D3, not bootability.

## Measured blocker

lk2nd reads only `0x859e0000..0x9fffffff`; every probe at `0xa0000000` or above aborts the USB transfer. All XNU witnesses after `0x0104` land above `0xa0000000`. `gPanicBase` `0x859e0000` holds `0x4000`, not `KNUF`, and the 16 `LowExceptionVectorBase` slots are all `b .`, so an early synchronous exception spins silently until the watchdog.

## Next

exp-04: CI-build a candidate whose post-MMU witness or real EL1 vector persists into the lk2nd-readable window, plus a `LowExceptionVectorBase` handler that records `ESR`/`FAR`/`ELR`/`SPSR`. Register as HACK with a replacement plan. One RAM boot, independent adjudication.

## Repository

HEAD `6e0fc433a8e2e3eec18df67e9656cfc07257ec4b` equals `origin/codex/unixnu-ci-package-v2`. GitHub Actions is the only build/link/package/hash source. DT is `derived`. Probe/runtime/root-selection/card-binding/eMMC-fallback unresolved.
