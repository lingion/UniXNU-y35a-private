# IOSurface 16G102 ABI (IOCoreSurfaceRoot) — W9-2

Source: `/tmp/w7-2-extract/dsc/out/System/Library/Frameworks/IOSurface.framework/IOSurface` (16G102 dyld_shared_cache, arm64, read-only reuse; no DMG attached). Disassembly via Xcode `llvm-objdump`; working dumps were kept in `/tmp/w9-2-logs` (cleaned up after the run).

## Service and connection
- The service is found with `IOServiceNameMatching("IOCoreSurfaceRoot")`, i.e. by **name**. The stand-in calls `setName("IOCoreSurfaceRoot")` and publishes class `IOSurfaceRoot` / `IOSurfaceRootUserClient`.
- Selector **0xd** (handshake, sent right after `IOServiceOpen`): **0 scalar in, 0 struct in, 0x18-byte struct out**. The framework accepts the connection only if **u16 @ +0x16 == 1**. Otherwise it retries (241×) and then aborts.

## Selector map (minimum set implemented)
| sel | name | scalar in | struct in | struct out | scalar out |
|---|---|---|---|---|---|
| 0x0 | Create | 0 | OSSerializeBinary props (1..64K) | 0xdd0 lock result | 0 |
| 0x1 | Release | 1 (id) | – | – | 0 |
| 0x2 | Lock | 0 | 0xc `{u32 id, u32 options, u32 0}` | 0xdd0 lock result | 0 |
| 0x3 | Unlock | 0 | 0xc (same) | 4 (u32 seed) | 0 |
| 0x4 | Lookup | 1 (id) | – | 0xdd0 | 0 |
| 0x9 | SetValue | 0 | 8-byte hdr `{u32 id, u32 0}` + OSSerializeBinary | – | 0 |
| 0xa | CopyAllValues | 0 | 8-byte hdr | serialized dict (≥ 8) | 0 |
| 0xb | RemoveValue | 0 | 8-byte hdr + key | – | 0 |
| 0xd | Handshake | 0 | – | 0x18 | 0 |
| 0xe / 0xf | Increment/DecrementUseCount | 1 (id) | – | – | 0 |
| 0x21 | LookupFromMachPort | 1 (port) | – | 0xdd0 | 0 |
| 0x22 | CreateMachPort | 1 (id) | – | – | 1 (port) |

Note: the `_abort` in SetValue is the noreturn tail after `__stack_chk_fail`, not a semantic failure path.

## 0xdd0 lock result
`0xdd0 = 0x50 header + 32 planes × 0x6c`. `__ioSurfaceClientCreateWithLockResult` allocates `malloc(0xe28 − trim)` and copies the result to **client + 0x58**. Trim is `(32 − planeCount) × 0x6c`, or `0xd14` when planeCount == 0. So for a non-planar surface plane[0] is still kept (0x58 + 0x50 + 0x6c).

**Correction to W8-2:** the client object is **0xe28** bytes (`mov w8,#3624`), not 0xe20. 0xe20 − 0x58 ≠ 0xdd0, and the host test's static_assert caught this.

Header (offsets within the lock result, which is the client offset − 0x58):
| off | type | field |
|---|---|---|
| 0x00 | u64 | baseAddress (user VA of the mapping) |
| 0x08 | u64 | user VA of the shared info block (dereferenced; must be valid) |
| 0x10 | u64 | user VA of u64 timestamps[] |
| 0x18 | u32 | surfaceID |
| 0x1c | u32 | allocSize |
| 0x20 / 0x24 | u32 | width / height |
| 0x28 | u32 | bytesPerRow |
| 0x2c | u32 | offset (pixels = base + offset) |
| 0x30 | u32 | pixelFormat |
| 0x38 | u32 | planeCount (≤ 32) |
| 0x40 | u16 | bytesPerElement |
| 0x42 / 0x43 | u8 | elementWidth / elementHeight |
| 0x44 | u32 | cacheMode |

Plane[i] sits at `0x50 + 0x6c·i`: width +0x00, height +0x04, offset +0x0c, bytesPerRow +0x10, bytesPerElement +0x18, componentCount +0x1c, compressed +0x54.

Shared info block (pointed to by +0x08): registryID u64 +0x00, seed u32 +0x0c, useCount u32 +0x14, detachMode u64 +0x20, displayable u8 +0x25, sysMemOnly u8 +0x26, protection u64 +0x28, timestamps u64[8] +0x40.

## Stand-in mapping model
Each surface is backed by one `IOBufferMemoryDescriptor` (`kIOMemoryKernelUserShared`) of size `roundPage(allocSize) + 4K`. The tail page holds the info block. The backing is mapped into the calling task on first adopt (Create/Lookup/LookupFromMachPort), so the user pointers in the lock result are real. `clientMemoryForType(type = surfaceID)` returns the same descriptor, and only for surfaces the client holds.

## Still unverified (Phase-1 caveats)
- The Phase-1 "mach port" is an opaque `id ^ 0x49530000` token returned as a scalar, not a real send right. Real 16G102 callers expect a `mach_port_t` from the kernel, so `IOSurfaceCreateMachPort` consumers across tasks need Phase 2 (`ipc_kobject`).
- Planar formats (planeCount > 0) are rejected implicitly: planeCount is reported as 0.
- Create property keys are taken from the public `kIOSurface*` names. The binary-serialized key spelling the framework sends was not traced byte-for-byte.
