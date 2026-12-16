# W8-2 — 16G102 DSC graphics & keystore audit

## Sources
The DMG was not re-mounted. The dylibs were reused from the W7-2 extract `/tmp/w7-2-extract/dsc/out`. The IOMobileFramebuffer sha matches W5-2 (`ee9d6b3c…`). Hashes are in `logs/sha.txt`. Cross-dylib branch targets were resolved against the IOKit, libsystem, CF and objc exports of the cache (script: `logs/sites.py`). Every selector below was read from the `mov w1,#imm` instruction just before an `IOConnectCall*` call.

## 1. IOSurfaceRoot

### Connect path (`__iosConnectInitalize`, `logs/init.txt`)
1. The service is found by name: `IOServiceGetMatchingService(IOServiceNameMatching("IOCoreSurfaceRoot"))`. Matching is by **name**, not by class.
2. If no service is found, it calls `sleep(1)` and retries. The counter starts at `0xffffff0f`, so it makes **241 attempts (≈4 min)**. After that, `__assert_rtn` fires ("unable to locate IOSurface kernel service", line 0x1c7) and the process **aborts**.
3. If `IOServiceOpen` fails, it builds an asprintf message and asserts at line 0x1ab, which is also an **abort**.
4. Next it calls selector 13 (`0xd`) as a version handshake with a struct output. On a mismatch it logs "IOSurface.framework versus IOSurface.kext version mismatch" and closes the connection; the lazy connect then fails.

**Verdict: P0.** `backboardd` imports `IOSurfaceCreate` directly, and QuartzCore imports Create/Lookup/Lock/Unlock/CreateMachPort. SpringBoard imports `IOSurfaceCreateMachPort`. Without the service, the first surface call stalls for about 4 minutes and then aborts. Neither process degrades gracefully.

### Selector map (IOSurfaceRootUserClient, 16G102)
| sel | function | in | out |
|---|---|---|---|
| 0 | ClientCreate | struct = IOCFSerialize(props dict) | struct **0xdd0** (lock result → `_ioSurfaceClientCreateWithLockResult`) |
| 1 | Release | 1 scalar (surface id) | – |
| 2 | Lock | struct 0xc {u32 id, u32 options, u32 seed/0} | struct (seed) |
| 3 | Unlock | struct 0xc {u32 id, u32 options, u32 0} | struct (seed) |
| 4 | Lookup | 1 scalar (id) | struct 0xdd0 lock result |
| 5 | SetYCbCrMatrix | – | – |
| 6 / 7 | WrapClientImage / WrapClientMemory | | |
| 9 / 10 / 11 | SetValue / CopyAllValues / RemoveValue | serialized CF | |
| 0xc | BindAccel | | |
| 0xd | version handshake (connect) | – | struct |
| 0xe / 0xf | Increment / DecrementUseCount | scalar id | |
| 0x11 / 0x12 | Set / RemoveSurfaceNotify (async) | | |
| 0x13 | IOSurfaceLog | | |
| 0x14 | SetPurgeable | | |
| 0x15 / 0x16 / 0x18 | SetTiled / IsTiled / GetTileFormat | | |
| 0x17 / 0x20 | SetTimestamp / SetIndexedTimestamp | | |
| 0x19 | CopyDataValueBytes | | |
| 0x1a | SetBulkAttachments | | |
| 0x1c | PrefetchPages | | |
| 0x1d | debug surfaceDescriptions | | |
| 0x1e | SetCompressedTileDataRegionMemoryUsed | | |
| 0x1f | GetGraphicsCommPageAddress | | |
| 0x21 / 0x22 | LookupFromMachPort / CreateMachPort | | |
| 0x23–0x28 | IOSurfaceSharedEvent (init/set/get/notify/add/remove listener) | | |
| 0x29 | SignalEvent | | |
Full arg setup for each selector is in `logs/iosurface-sites.txt`.

### Stand-in driver spec (`QcomIOSurfaceRoot`)
- Publish a service whose **registry name is `IOCoreSurfaceRoot`**, plus a user client.
- **Must implement (P0):** 0xd (the handshake has to return the version the framework expects), 0, 1, 2, 3, 4, 0xe, 0xf, 0x21, 0x22, and 9/10/11 (backed by a plain CF-dictionary store). Every other selector returns `kIOReturnUnsupported`. The framework only aborts on connect, so unsupported results are survivable for those selectors (see the `_abort` note below).
- Exception: `IOSurfaceClientSetValue` has an `_abort` call site. The failing condition still has to be checked before 9 is stubbed, so implement 9 for real.
- **Open blocker:** the layout of the 0xdd0-byte lock-result struct has not been recovered, nor has the version value 0xd expects. The next step is to disassemble `_ioSurfaceClientCreateWithLockResult` and the selector-0xd output handling. Do not write the driver until these two are known.
- Memory: allocate wired, page-aligned backing (`IOBufferMemoryDescriptor`), map it into the caller task, and put the address, alloc size and id in the lock result.

## 2. IOMFB SwapEnd 0x278 struct (`logs/iomfb-build.txt`)
- `kern_SwapBegin`: sel 4 is a scalar call that returns the swap id. Then `bzero(fb+0x18, 0x278)`, then `*(u32*)(fb+0x58) = swap_id`.
- `kern_SwapEnd`: `IOConnectCallStructMethod(conn, 5, fb+0x18, 0x278, NULL, NULL)`.
- `kern_SwapSetLayer` rejects `layer >= 3`, so at most **3 layers**.

Offsets are relative to the start of the struct (S = fb+0x18). Confidence is high for offsets taken directly from store instructions:

| off | type | meaning |
|---|---|---|
| 0x40 | u32 | swap id (from SwapBegin) |
| 0x44 + 4·i | u32 ×3 | IOSurface id per layer (0 = clear) |
| 0x50 + 16·i | i32[4] ×3 | dst rect {x,y,w,h}, clamped to the display |
| 0x80 + 4·i | u32 ×3 | layer valid = 1 |
| 0x8c + 4·i | u32 ×3 | 0 (reserved) |
| 0x98 + 16·i | i32[4] ×3 | src rect {x,y,w,h} in surface pixels |
| 0xc8 | u32 | layer-enable bitmask, `|= 1<<i` |
| 0xd8 + 4·i | u32 ×3 | per-layer transform/orientation enum (table lookup on flags&0xf) |
| 0xe4 | u16[8] | set to 0x03ff ×8 when layer 2 is set (probably a 10-bit default for colour or alpha) |
| 0xf4 | u32 | zeroed by SwapBegin |
| 0x258 / 0x25a | u8 | flags (SetLayer flag bit 5 / bit 31) |
| ~0x1cc–0x1dc, ~0x10c–0x118 | – | DirtyRegion / ActiveRegion fields. The base register was not confirmed, so these offsets are **unverified**. |

**QcomDisplay validation:**
1. Require `inputStructCnt == 0x278` and copy the struct into kernel memory.
2. Mask `0xc8 &= 0x7`.
3. For each enabled layer:
   - Look up the surface id through the stand-in IOSurfaceRoot. Drop the layer if the id is unknown.
   - Require the src rect to lie inside the surface's w/h and the dst rect inside the panel, with w,h > 0 and no overflow (compute in 64-bit).
   - Reject a transform enum greater than 7.
4. Ignore every field not listed above.
5. Never dereference a user pointer; the struct holds none.

## 3. AppleKeyStore / AMFI
- MobileKeyBag `__copy_aks_client_connection`:
  1. It tries `IORegistryEntryFromPath("IOService:/IOResources/AppleKeyStore")`, then `IOServiceGetMatchingService`.
  2. If both fail, it registers a first-match notification and **runs the runloop for 30 s** waiting for the service.
  3. If the service is still missing, the connection is 0.
- Every `aks_*` call returns `0xe00002bc` (`kIOReturnError`) when there is no connection; MKB itself has no abort. `MKBGetDeviceLockState` returns the error code *in place of* the lock state (`csel w0, state, err`), so callers see the non-state value `0xe00002bc`.
- Selector map (`logs/mkb-sites.txt`): device state 0x23, unlock_device 9, unlock_bag 0xc, create_bag 2, internal_state 0x10, stash 0x21–0x25/0x33/0x35/0x36, and others.
- **Verdict: P1-degraded (no crash in MKB).** The cost is a 30 s stall per connect attempt, plus an undefined lock state reaching SpringBoard (`SBFMKBErrorDomain`). SpringBoard's handling of that value was **not** disassembled. **Recommendation:** add a minimal `AppleKeyStore` IOResources stub that answers 0x23 with "unlocked, no passcode", answers 9/0xc with success, and returns unsupported for everything else. This removes both the stall and the ambiguity.
- AMFI: `backboardd` and `SpringBoard` do not import `csops`/AMFI directly. `csops` is a plain syscall in libsystem_kernel. The behaviour of `amfid` and `lockdownd` was **not audited** in this wave and remains open.
