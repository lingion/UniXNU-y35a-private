# Finding: test_y35a_data_resolver_source_contract.py references a patch absent from the active series

Date: 2026-12-02
Status: investigation only — no series/test/patch files modified, no build/test/git apply run.

## Scope and constraints

This document reports a read-only verification of a previously logged inconsistency. No changes were made to `profiles/arch/arm64/patches/xnu/series`, to `tests/test_y35a_data_resolver_source_contract.py`, to any patch file, or to `GOAL.md`, `LIVE-TARGET.md`, `STATE.md`, or `LOG.md`. All conclusions below are offered as recommendations for the main thread / user to decide and execute.

## 1. What the test file actually references

Full read of `tests/test_y35a_data_resolver_source_contract.py` (84 lines):

- Line 9: `PATCH = ROOT / "patches/xnu/native-y35a-data-mount-v1.patch"`
- This is the **only** patch path referenced anywhere in the file. There is exactly one `PATCH` constant and it is used by `resolver_text_from_patch()` (lines 19-29) to extract the C++ text between the first line starting with `+extern "C" int` and the next line that is exactly `+#endif`.
- The extracted text is checked by a series of `unittest` cases (`DataResolverSourceContractTest`, lines 32-83) that assert the resolver source contains specific IOKit idioms: `volume->getProperty("Whole")`, `volumeWhole != kOSBooleanFalse`, `strcmp(volumeUUID->getCStringNoCopy(), uuid) != 0`, `parent->getParentEntry(gIOServicePlane)`, `foundWholeMedia`, `"Apple_APFS"`, and rejects reliance on `IOMedia.h` / `OSDynamicCast(IOMedia,...)` / `->isWhole()`.
- Conclusion: the account's claim about line 9 is confirmed exactly as described. The test references only `patches/xnu/native-y35a-data-mount-v1.patch`, nothing else.

## 2. What is and is not in the active series file

Full read of `profiles/arch/arm64/patches/xnu/series` (57 lines, alphabetically ordered list of relative patch paths):

- `native-y35a-data-mount-v1.patch` does **not** appear anywhere in the 57 lines. Checked against the full alphabetical run of `native-*` entries (lines 14-29: `native-4k-bootstrap-capacity`, `native-4k-signature-hash-cache`, `native-4k-user-abi`, `native-aes-personality`, `native-arm-pan`, `native-dt-panic-region`, `native-lookup-trace`, `native-priv-work-interval`, `native-quiet-managed-page-report`, `native-text-fixup`, `native-trust-cache-runtime`, `native-union-getattrlistbulk`, `native-union-lower-directory`, `native-work-interval-soft-fail`, `native-work-interval-trace`, `native-work-interval-instance`) — no `native-y35a-*` entry exists in this range or anywhere else in the file. Confirmed absent.
- `offline-owner-systemos-mount.patch` **does** appear, at **line 41**: `../../../../../patches/xnu/offline-owner-systemos-mount.patch`. Its immediate context (lines 37-42) is:
  ```
  37  ../../../../../patches/xnu/offline-owner-boot-manifest.patch
  38  ../../../../../patches/xnu/offline-owner-cache-carrier.patch
  39  ../../../../../patches/xnu/offline-owner-root-binding-audit.patch
  40  ../../../../../patches/xnu/offline-owner-root-crypto-probe.patch
  41  ../../../../../patches/xnu/offline-owner-systemos-mount.patch
  42  ../../../../../patches/xnu/offline-owner-z-air-init.patch
  ```
  It sits among a cluster of other active `offline-owner-*` patches, consistent with being a currently-applied, non-orphaned patch.
- Conclusion: both ledger claims about the series file are confirmed exactly as described.

## 3. What the two patch files actually contain

### 3a. `patches/xnu/native-y35a-data-mount-v1.patch` (not in series; referenced by the test)

- Touches `iokit/bsddev/IOKitBSDInit.cpp` and `bsd/kern/kern_exec.c`.
- The IOKitBSDInit.cpp hunk (patch lines 7-88) is guarded by `#if defined(XNU_Y35A_STORAGE_FALLBACK) && XNU_Y35A_STORAGE_FALLBACK` (patch line 7) and defines `native_y35a_resolve_apfs_volume(...)` — an IOKit-based resolver that walks `boot-uuid-media` / `IOUUIDMatching()` / `IOService::waitForService`, then validates the resolved `IORegistryEntry`: `getProperty("Whole")` (line 45), `volumeWhole != kOSBooleanFalse` (line 46), UUID `strcmp` (line 51), a `getParentEntry(gIOServicePlane)` walk setting `foundWholeMedia` (lines 55-63), and a `"Apple_APFS"` content check (line 75). This is exactly the logic the test's `resolver_text_from_patch()` extracts and exercises — the function signature and body match the test's contract assertions line-for-line.
- The kern_exec.c hunk (patch lines 93-185) is **also** guarded by `#if defined(XNU_Y35A_STORAGE_FALLBACK) && XNU_Y35A_STORAGE_FALLBACK` (patch line 99) and defines `native_y35a_mount_data_before_launchd(...)`, which calls `copyout("apfs", ...)`, `copyout("/private/var", request.path, 13)` (patch line 132), mounts, then `vnode_lookup("/private/var", ...)` (patch line 148) and validates the resulting device/mount matches what was resolved.
- **The macro guarding this patch is `XNU_Y35A_STORAGE_FALLBACK`, not `XNU_OWNER_DATA_MOUNT`.** The ledger's macro name does not belong to this patch; it belongs to the other one (see 3b).

### 3b. `patches/xnu/offline-owner-systemos-mount.patch` (active, in series)

- Touches `bsd/kern/kern_exec.c`. Contains **two** separate guarded blocks:
  - `native_owner_cache_prepare(...)`, guarded by `XNU_OWNER_CACHE_MOUNT` (patch line 16) — mounts `/` or `/private/preboot` (SystemOS/cache), not `/private/var`.
  - `native_owner_data_prepare(...)`, guarded by `#if defined(XNU_OWNER_DATA_MOUNT) && XNU_OWNER_DATA_MOUNT` (patch line 180, confirmed verbatim). This function does call `copyout("/private/var", request.path, 13)` (patch line 240) and `vnode_lookup("/private/var", 0, &data_root, vfs_context_current())` (patch line 247), matching the ledger's description of a private-var mount/lookup guarded by `XNU_OWNER_DATA_MOUNT`.
  - This function resolves its device via `native_ram_block_volume_seed(...)` (under `XNU_NATIVE_RAM_BLOCK`) or `mdevlookup(0)`/`mdevgetrange(0, ...)` — a typed-provider / memory-device-based approach, **not** the IOKit `boot-uuid-media` resolver used by the y35a patch. There is no `native_y35a_resolve_apfs_volume`-equivalent function here; the validation logic (`getProperty("Whole")`, `foundWholeMedia`, UUID `strcmp`, etc.) that the test asserts on does not appear in this patch at all.
- Conclusion: the ledger's description of `offline-owner-systemos-mount.patch` (private/var mount + `XNU_OWNER_DATA_MOUNT` guard) is confirmed exactly, down to the macro name and the line it appears on.

## 4. Root cause analysis

The two patches implement two **different, non-interchangeable** approaches to the same general goal (mounting a Data volume before launchd starts):

| | native-y35a-data-mount-v1.patch (orphaned) | offline-owner-systemos-mount.patch (active) |
|---|---|---|
| Guard macro | `XNU_Y35A_STORAGE_FALLBACK` | `XNU_OWNER_DATA_MOUNT` |
| Resolver | `native_y35a_resolve_apfs_volume` via IOKit `boot-uuid-media` / `IOUUIDMatching` | `native_owner_data_prepare` via `native_ram_block_volume_seed` or `mdevlookup`/`mdevgetrange` |
| In series file | No | Yes (line 41) |
| Tested by the contract test | Yes (only this one) | No |

This is not a one-line typo: the test is not merely pointing at the wrong *file name* for an otherwise-equivalent patch — it is specifically exercising a resolver function (`native_y35a_resolve_apfs_volume`) and macro (`XNU_Y35A_STORAGE_FALLBACK`) that exist **only** in the orphaned patch and have no counterpart in the active one. The active patch's data-mount path uses a structurally different resolution strategy (typed RAM-block/memory-device provider) and a different macro (`XNU_OWNER_DATA_MOUNT`), and contains none of the IOKit idioms the test asserts on.

The `-v1` suffix on the orphaned patch's filename, combined with it sharing the same high-level purpose (resolve a Data/private-var APFS volume and mount it before launchd) as logic now folded into the active `offline-owner-systemos-mount.patch` under a different macro and a different resolution strategy, is the strongest signal here. The evidence is most consistent with: **the y35a patch was an earlier, IOKit-based implementation of Data-volume mounting that was later superseded by the typed-provider (`mdevlookup`/`native_ram_block_volume_seed`) approach now embedded in `offline-owner-systemos-mount.patch` under the `XNU_OWNER_DATA_MOUNT` guard — and the contract test was never updated or retired when that switch happened.** That is, this looks like scenario (c) in the task's framing: a historical/superseded patch whose test was not synchronized, rather than (a) a test typo or (b) a simple omission from the series.

That said, the available evidence (file contents + series listing) cannot fully rule out scenario (b) — that `native-y35a-data-mount-v1.patch` was simply never added to the series by oversight and is still intended to be an active, applied patch in parallel with (or instead of) the data-mount portion of `offline-owner-systemos-mount.patch`. Confirming which of these is true would require checking source control history (commit log / blame) for both the patch file and the test file, and/or the project's design rationale docs for `XNU_Y35A_STORAGE_FALLBACK` vs `XNU_OWNER_DATA_MOUNT` — neither of which this investigation was authorized to do (no git/build commands were run, per the task's constraints). This document therefore presents the supersession hypothesis as the best-supported explanation given the code evidence, while flagging the simple-omission hypothesis as the main alternative to rule in or out before acting.

## 5. Recommended fix (not applied — for main thread / user decision)

Three candidate directions, in order of how well they fit the evidence above:

1. **Most likely correct: retire the test, not the patch.** If `native-y35a-data-mount-v1.patch` is confirmed (via history/design docs) to be superseded by the `XNU_OWNER_DATA_MOUNT` logic in `offline-owner-systemos-mount.patch`, then `tests/test_y35a_data_resolver_source_contract.py` is testing dead code that was intentionally replaced. The fix would be to retire/remove this test (and decide whether `native-y35a-data-mount-v1.patch` itself should be deleted from `patches/xnu/` or kept as historical reference) — but only after confirming supersession through history, since the ledger instructions explicitly forbid deleting any patch file in this investigation, and retiring a test is also an authority-sensitive, series-adjacent change.
2. **If instead the omission was accidental:** add `patches/xnu/native-y35a-data-mount-v1.patch` to `profiles/arch/arm64/patches/xnu/series` (likely alphabetically between `native-work-interval-instance.patch` at line 29 and `non-apple-cache-monitor.patch` at line 30, i.e. a new line 30), and additionally verify there is no macro collision or behavioral conflict between enabling both `XNU_Y35A_STORAGE_FALLBACK` and `XNU_OWNER_DATA_MOUNT` simultaneously (both attempt to mount a Data volume at/under `/private/var` before launchd, in `kern_exec.c`'s `load_init_program_at_path` call site) — these two code paths look mutually exclusive in intent and enabling both unconditionally could double-mount or conflict.
3** Minimum-risk interim step, regardless of which hypothesis is correct:** before either action, check source control history for both `patches/xnu/native-y35a-data-mount-v1.patch` and `tests/test_y35a_data_resolver_source_contract.py` to see which commit introduced the test, whether `offline-owner-systemos-mount.patch`'s `XNU_OWNER_DATA_MOUNT` block postdates or predates the y35a patch, and whether any commit message or design doc discusses the `XNU_Y35A_STORAGE_FALLBACK` → `XNU_OWNER_DATA_MOUNT` naming change. This should resolve the ambiguity between options 1 and 2 definitively.

No series file, test file, or patch file was modified as part of producing this finding, and no build, test, `git apply`, or device command was run.
