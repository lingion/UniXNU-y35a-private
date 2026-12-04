# Independent adjudication: Y35A-EXP-20261205-02

Date: 2026-12-05  
Adjudicator: independent offline execution entity; this adjudicator did not produce the run plan, image, or raw captures and did not contact the device.  
Verdict: **CONFIRMED, narrow** — the exact `boot3.img` image passed lk2nd delivery, entered the handoff shim at EL1, completed all shim copy/cache operations, and copied the real XNU kernel entry bytes. The evidence does not establish that XNU reached `start_first_cpu`, launchd, SpringBoard, D1, D2, or D3.

## Scope

This adjudication uses only the existing files. No device command was executed and no repository file was modified. The claim ceiling is the run-plan hypothesis and witness ladder, not general XNU bootability.

## Evidence re-verified

Commands run:

```bash
shasum -a 256 \
  /tmp/unixnu-offline-audits/exp02-baseline-raw.bin \
  /tmp/unixnu-offline-audits/exp02-candidate-raw.bin \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/boot3.img \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/entry.bin \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/kernel-packed.macho \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/combined-trustcache.bin \
  /tmp/unixnu-offline-audits/exp02-post-boot.bin

stat -f '%N %z bytes' \
  /tmp/unixnu-offline-audits/exp02-baseline-raw.bin \
  /tmp/unixnu-offline-audits/exp02-candidate-raw.bin \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/boot3.img \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/entry.bin \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/kernel-packed.macho \
  /tmp/unixnu-offline-audits/ramboot-47297694341/pkg/combined-trustcache.bin \
  /tmp/unixnu-offline-audits/exp02-post-boot.bin
```

Results:

| file | bytes | SHA-256 |
|---|---:|---|
| `exp02-baseline-raw.bin` | 69,632 | `33e453b7c8ab56ad729fe54b0a4131bfb3953af8680ab827168fbec69ef316ab` |
| `exp02-candidate-raw.bin` | 69,632 | `15824538fa7515c1b74aec45ee569a993f997fe6754e1dab5c0896a6bd560317` |
| `boot3.img` | 56,088,576 | `751dea36aa83cf1e93fc29849c627d694fd452f3099d3d7ddd21299874aa1ac5` |
| `entry.bin` | 12,908,584 | `fe2d8421a39440b7533703887a515b5e85f6da2bcb4bad150b9ba060aa323999` |
| `kernel-packed.macho` | 12,852,680 | `81fcfc72a6a6c8037496cdcbe05080cbe09f3ffcebb0d2ace2cdb9e566230cd1` |
| `combined-trustcache.bin` | 41,318 | `00729ce8d7f64cbcac06dd9ccf868862e1ff30a8eb7d09b5bd96d943eea93244` |
| `exp02-post-boot.bin` | 69,632 | `33e453b7c8ab56ad729fe54b0a4131bfb3953af8680ab827168fbec69ef316ab` |

The baseline is byte-identical to the prior probe-run raw `exp02-post-boot.bin`; the candidate is not identical to either.

## Report placement

The run transcript and prior transport audit define the `oem y35a panic` upload as 0x11000 bytes, staging physical `0x859e0000..0x859f1000`. The report page at physical `0x859f0000` therefore starts at upload body offset:

```text
0x859f0000 - 0x859e0000 = 0x10000
```

The candidate is 0x11000 bytes long. Its byte at 0x10000 begins the observed report page, and all candidate-vs-baseline differences are constrained to 0x10000..0x1009f:

```text
diff count 50
first 0x10004
last  0x1009f
all diffs in report page 0x10000..0x11000: True
PRAM/body-first-0x10000 diff count: 0
report-page diff count: 50
```

This placement is independently supported by the byte contents: the baseline begins `Y35ARD01` at 0x10000 while the candidate begins `Y35AXNU2` at 0x10000.

## Witness derivation from `entry.S`

The source first sets `x10 = 0x859f0000`, writes `Y35AXNU1` at `[x10]`, the run constant at `[x10,#8]`, `CurrentEL` at `[x10,#16]`, then checks `CurrentEL == 4` and `sctlr_el1.M == 0`.

After copying and cleaning all kernel segments, boot args, tree, second stage, and trustcache, it writes the copied trustcache word to `[x10,#32]`; then writes final magic `Y35AXNU2` to `[x10]` and kernel entry `0xa02520a0` to `[x10,#24]`.

It separately writes the retained carrier in the probe-preserved gap:

- `0x859f0080`: `0x3059504330363252` (`R260C0PY0`)
- `0x859f0088`: `0xa02520a0`
- `0x859f0090`: first 8 bytes read from copied kernel entry
- `0x859f0098`: next 8 bytes read from copied kernel entry

Observed candidate values at body offset 0x10000:

| physical address | body offset | observed |
|---:|---:|---:|
| `0x859f0000` | `+0x00` | `0x32554e5841353359` (`Y35AXNU2`) |
| `0x859f0008` | `+0x08` | `0x03c8a6a672fcfc81` |
| `0x859f0010` | `+0x10` | `0x0000000000000004` (`CurrentEL = EL1`) |
| `0x859f0018` | `+0x18` | `0x00000000a02520a0` (overwritten final value) |
| `0x859f0020` | `+0x20` | `0x0000001c00000001` (trustcache copy witness) |
| `0x859f0080` | `+0x80` | `0x3059504330363252` (`R260C0PY0`) |
| `0x859f0088` | `+0x88` | `0x00000000a02520a0` |
| `0x859f0090` | `+0x90` | `0xd503201f140007ee` |
| `0x859f0098` | `+0x98` | `0xd503201fd503201f` |

The `Y35AXNU1` literal occurs once in `entry.bin` at file offset 616 and is absent from both raw captures. This is expected because the final write replaces it with `Y35AXNU2`.

## Kernel-entry cross-check

From `entry.S` and the extracted segment table, the copied kernel segment is:

```text
source offset 0x0f0000
destination   0xa00f4000
size          0x608000
```

The declared XNU entry `0xa02520a0` lies in this segment. Its source offset is:

```text
0x0f0000 + (0xa02520a0 - 0xa00f4000) = 0x24e0a0
```

Independent read of `kernel-packed.macho`:

```text
kernel bytes at 0x24e0a0: ee0700141f2003d5
interpreted little-endian u64: 0xd503201f140007ee
candidate witness at 0x859f0090: 0xd503201f140007ee
match: True
```

The first observed instruction is therefore `0xee000714`, not `0x140007ee` as a standalone first instruction. Interpreting the two 32-bit words separately:

```text
word[0] = 0xee000714
word[1] = 0xd503201f
```

`0xd503201f` is the canonical ARM64 `nop`. The candidate's packed 64-bit value equals the exact two 32-bit kernel bytes at the calculated source offset, so the copy witness is genuine. The run plan's shorthand label “first two instructions” is byte-accurate as a copy witness; it does not by itself identify instruction semantics or prove XNU execution.

The trustcache source begins `01 00 00 00 d4 34 54 9e`; its lower 32-bit value is `0x00000001`. The raw at `+0x20` contains `0x1c00000001`, which preserves that lower word in the low half while other report-page bytes occupy the high half. This supports the shim's sidecar read witness but is weaker than the kernel-entry byte match.

## Competing-hypothesis decisions

### C1 — image never executed

**Refuted.** The baseline contains neither `Y35AXNU1`, `Y35AXNU2`, nor `R260C0PY0`; the candidate contains the final magic and retained carrier exactly once. The candidate also differs from the baseline in 50 bytes confined to the report page. For `Y35AXNU1` to be overwritten by `Y35AXNU2`, the shim must have passed its EL/cache checks and reached the final write sequence. The image therefore was delivered and its kernel payload entered.

### C2 — stale residue

**Refuted.** The preboot baseline is exactly the prior probe-run raw (`Y35ARD01`, SHA `33e453b7…`) and contains no `Y35AXNU1`/`Y35AXNU2`/`R260C0PY0`. The candidate replaces that page with the XNU-specific final ladder and has a different SHA (`15824538…`). Prior probe evidence also demonstrated that a re-read without boot preserves the previous report; therefore re-staging alone cannot fabricate this change.

### C3 — shim halted at EL check

**Refuted.** `CurrentEL` is 4, i.e. EL1. The final `Y35AXNU2` write cannot occur if the branch to `halt` is taken. The retained `R260C0PY0` witness at `0x859f0080` also postdates all segment-copy operations.

### C4 — handoff reached XNU entry but XNU faulted immediately

**Partially supported, not fully adjudicable.** `Y35AXNU2`, the copied kernel-entry address, and the exact two entry words at `0x859f0090` confirm the shim reached its final branch site with the real kernel bytes copied. They do not prove the CPU executed XNU after the branch. The absence of the XNU-side `R84FS00` marker from this capture leaves post-branch XNU execution `UNVERIFIED`; a fault before that marker cannot be distinguished from a fault immediately after the branch.

## Persistent-write assessment

The raw evidence covers only the staged RAM report window. It contains no partition-image bytes, GPT structure, or before/after storage comparison. The operation transcript records `fastboot boot` only. On the existing evidence, there is no positive indication of persistent writes, but this adjudication cannot affirmatively prove the absence of all storage-side effects. The only supported storage statement is: no flash/erase/GPT/RPMB/eFuse/relock command appears in the recorded operation transcript.

## What the evidence does not support

- No claim that XNU reached `start_first_cpu` or `R84FS00`.
- No claim that XNU initialized the VM, IOKit, APFS, launchd, or PID 1.
- No claim of SpringBoard, touch response, P0/P1/P2 driver function, or D1/D2/D3.
- No claim of rootfs selection, card binding, eMMC fallback, or runtime qualification.
- No claim of three stable boots or ten-minute stability.
- No proof of the absence of every possible persistent side effect.
- No claim that the derived DT is runtime-qualified beyond the narrow byte-identity audit.

## Strongest evidence

1. Candidate report base is exactly `Y35AXNU2`, which is written only after the shim's copy and cache-clean ladder.
2. The retained entry witness at `0x859f0090` equals the exact 8 bytes at `kernel-packed.macho` offset `0x24e0a0`, derived from the declared segment mapping and XNU entry `0xa02520a0`.
3. The preboot baseline is byte-identical to the prior `Y35ARD01` probe raw, contains no XNU magic, and all 50 changed bytes are confined to the XNU report page.

## Recommended next experiment

The next candidate should add an XNU-side early marker before any code that can fault, ideally at the earliest reachable `start_first_cpu` instruction, while preserving the shim ladder. It should be paired with a baseline and one single RAM boot, and adjudicate only whether the CPU executed that marker after the branch. Until that marker is observed, XNU execution must remain `UNVERIFIED`, regardless of the shim completion evidence.
