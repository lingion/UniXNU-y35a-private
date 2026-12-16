# IOHID Phase-C bridge: 16G102 wire format (W6-3)

This document covers the userspace ABI that iOS 12.4.1 (16G102, IOHIDFamily-1090.270.6) `backboardd` expects from an IOHIDEventService user client, and how `drivers/HidShim4903/HidEventWire12.h` reproduces that ABI byte for byte. It also cross-checks the IOMobileFramebuffer selectors against W5-2.

## 1. Sources

| Item | Path | sha256 |
|---|---|---|
| Rootfs DMG (read-only copy) | `/tmp/w6-3-16G102.dmg` (copy of `048-78033-095.dmg`), mounted at `/tmp/w6-3-dmg` | - |
| dyld_shared_cache_arm64 | rootfs | `33d3c48f27e649989cdc7fa97c406b91161391dff38665809496f7b6d830decd` |
| backboardd | `/usr/libexec/backboardd` | `4979e93a9e8e775ee3875e1cf94d4e544a2d724296c5f0e538593e9de23211ba` |
| IOHIDLib.plugin (IOHIDEventServiceClass) | `IOHIDFamily.kext/PlugIns/IOHIDLib.plugin/IOHIDLib` | `844db5eb77a186a688995da0921d3e34574f145e636824f2c42801a38add1c92` |
| IOKit.framework | extracted from the cache (W5-2 extractor) | - |
| IOMobileFramebuffer | extracted from the cache | `ee9d6b3caa4999e523a55cc477f42574e6125e9e9f13ff648f0eaec59b267214` |

The image was already attached at `/tmp/w6-4-dmg` by another worker (W6-4), so attaching it again failed with "resource busy". To keep the required unique mount point without touching W6-4's mount, I attached a private copy instead.

## 2. User client contract (IOHIDLib IOHIDEventServiceClass)

| Step | Call | Value |
|---|---|---|
| probe | `IOObjectConformsTo(service, "IOHIDEventService")` | anything else returns `kIOReturnUnsupported` (0xe00002c2) |
| start | `IOServiceOpen(service, mach_task_self, type, &conn)` | type `0x48494444` ('HIDD') |
| start | registry property `QueueSize` (CFNumber) | memory is mapped only if this is nonzero |
| start | `IOConnectMapMemory(conn, 0, task, &addr, &size, kIOMapAnywhere)` | memory type 0 |
| open | `IOConnectCallScalarMethod(conn, 0, [options], 1, out, 1)` | selector 0, 1 scalar in, 1 scalar out |
| close | `IOConnectCallScalarMethod(conn, 1, [options], 1, ...)` | selector 1 |
| schedule | `IODataQueueAllocateNotificationPort`, then `IOConnectSetNotificationPort(conn, 0, port, 0)` | notify type 0; the message is a bare `mach_msg_header_t` and only its arrival matters |
| dequeue | `IODataQueuePeek` -> `IOHIDEventCreateWithBytes(alloc, entry+4, size)` -> `IODataQueueDequeue` | one serialized IOHIDEvent stream per queue entry |

Registry keys read by IOHIDLib and IOKit: `PrimaryUsagePage`, `PrimaryUsage`, `DeviceUsagePairs`, `Built-In`, `DisplayIntegrated`, `Transport`, `DeviceUsagePage`, `DeviceUsage`, `QueueSize`, `ReportInterval`. The bridge publishes all of them except `DeviceUsagePairs`, which IOKit derives from the primary pair when it is absent.

## 3. IODataQueueMemory (from `___IODataQueuePeek` and `_IODataQueueDequeue`)

| Offset | Field |
|---|---|
| 0x0 | u32 queueSize (size of the data region) |
| 0x4 | u32 head (consumer, store-release) |
| 0x8 | u32 tail (producer, `ldar`/`stlr`) |
| 0xc | data region, entries `{u32 size; u8 data[size]}` |

- The queue is empty when head equals tail.
- An entry wraps when `head + 4 > queueSize` or `head + 4 + size > queueSize`. The consumer then reads the entry at data offset 0, and the new head is `size(@0) + 4`.
- The producer (`DataQueueProducer::enqueueStream`) follows the xnu `IOSharedDataQueue::enqueue` rules. When the entry does not fit at the tail, it writes the entry at offset 0 only if `head > entrySize`, then writes the size word at the old tail if 4 bytes remain there. When `tail < head`, the entry fits only if `tail + entrySize < head`, which keeps one byte free so a full queue is never mistaken for an empty one.
- A notification is sent when the queue was empty before the enqueue, or when the reader had caught up.

## 4. IOHIDEvent stream (from `_IOHIDEventCreateWithBytes` and `_IOHIDEventReadBytes`)

Stream header (0x1c bytes, little-endian):

| Offset | Size | Field |
|---|---|---|
| 0x00 | 8 | timestamp (mach absolute time) |
| 0x08 | 8 | senderID (copied to event +0x18; set to the service registry entry ID) |
| 0x10 | 4 | options of the root event |
| 0x14 | 4 | attribute length (must be smaller than len - 0x1c; 0 here) |
| 0x18 | 4 | record count (must be nonzero) |

Records follow at +0x1c. Each record starts with `{u32 size >= 0x10; u32 type; u32 options; u8 depth @+0xc}`. A record whose depth is greater than the previous record's depth becomes its child. Otherwise the parser walks up the parent chain (event +0x58, depth at event +0x7c).

Digitizer record (type 0xb, size 0x68). The offsets below are record-relative. In memory the event object holds the record at +0x70, so the disassembly stores at event+0x80 correspond to record+0x10.

| Rec off | Field | Evidence (`IOHIDEventCreateDigitizerEvent` / `...FingerEventWithQuality`) |
|---|---|---|
| 0x10 / 0x14 / 0x18 | x, y, z in Q16.16 | `fcvtzs #0x10`, `stp w8,w10,[x0,#0x80]`, z `[x0,#0x88]` |
| 0x1c | index | `stp w11,w21,[x0,#0x88]` |
| 0x20 | transducer type (finger 2, hand 3) | `str w22,[x0,#0x90]` |
| 0x24 / 0x28 | identity, eventMask | `stp w20,w23,[x0,#0x94]` |
| 0x2c | child event mask | parent union written by the bridge |
| 0x30 / 0x34 | buttonMask, tipPressure Q16.16 | `stp w19,w8,[x0,#0xa0]` |
| 0x3c | barrel pressure Q16.16 | `str w8,[x0,#0xac]` |
| 0x40 | orientation type (2 = quality) | `stp w19(=2),w8,[x0,#0xb0]` |
| 0x44 to 0x54 | twist, quality, density, major and minor radius (Q16.16) | `[x0,#0xb4..0xc4]` |
| 0x58 | irregularity, zeroed | `str wzr,[x0,#0xc8]` |

Record option bits, from the `csinc`/`orr` sequence ahead of `___IOHIDEventCreate(alloc, 0x68, 0xb, ...)`:

| Bit | Meaning |
|---|---|
| 0x1 | absolute position |
| 0x10000 | range |
| 0x20000 | touch |

The stylus path also uses 0x40000 (invert). I found no display-integrated bit in the digitizer creators, so the bridge carries display integration only through the `DisplayIntegrated` registry property. An earlier draft used an unproven 0x80000 bit; I removed it and the host test now asserts that the stream does not depend on that flag.

The bridge stream contains one hand parent at depth 0, then one finger child per contact at depth 1, in controller order. Lift children carry range = touch = 0 and the mask Range|Touch. Stream length is `0x1c + 0x68 * (1 + n)`, so a full ten-finger stream is 1172 bytes (1176 bytes with the queue entry header).

## 5. Kernel integration

- `HidShimEventService` keeps the Phase-B ring unchanged. A user client opened with type 'HIDD' gets the Phase-C queue instead: memory type 0 maps to the queue, notify type 0 registers the wire port, and selectors 0 and 1 open and close the wire.
- The queue mapping is 16 KB: a 12-byte header plus a 16372-byte data region (`QueueSize` = 16372).
- `HIDSHIM_PHASEC_WIRE12=0` compiles the whole Phase-C path out.
- TMARK slot **0xEA** (`native_hid_wire12_tmark`): 0 off, 1 queue mapped, 2 'HIDD' opened, 3 first stream enqueued. There are no other uses of 0xEA..0xEF in the repo, and 0xE9 is still owned only by the targettype fallback patch.
- Method names avoid `enqueue` and `dequeue`, because xnu `kern/queue.h` defines function-like macros with those names. The first kernel syntax check failed for exactly that reason.

## 6. IOMobileFramebuffer selector cross-check (16G102)

I extracted the selector immediates from all 60 IOConnect call sites (Scalar stub 0x1811231e8, Struct 0x18112316c, Method 0x181122f48).

| Selector | Function | Kind | W5-2 |
|---|---|---|---|
| 3 | kern_GetLayerDefaultSurface | Scalar | match |
| 4 | kern_SwapBegin (1 out, swap id) | Scalar | match |
| 5 | kern_SwapEnd (struct in 0x278) | Struct | match |
| 6 | kern_SwapWait / WithTimeout | Scalar | match |
| 7 | kern_GetID | Scalar | match |
| 8 | kern_GetDisplaySize (2 out) | Scalar | match |
| 17 / 27 | SetGammaTable / GetGammaTable | Struct | match (17 confirmed in SetGammaTable) |
| 18 | IsMainDisplay | Scalar | match |
| 20 | SwapSignal | Scalar | match |
| 52 | SwapCancel | Scalar | match |
| 53 | SetCanvasSize | Scalar | match |
| 72 | Enable/DisableNotifications | Scalar | match |

Other selectors not in the W5-2 table:

- **Scalar:** 10 SetTVOutMode, 11 SetWSSInfo, 12 RequestPowerChange, 13 EnableStatistics, 14 SetFlags, 15 SetDebugFlags, 16 SetTVOutSignalType, 18 IsMainDisplay, 19 SetWhiteOnBlackMode, 22 SetDisplayDevice, 23 SetDigitalOutMode, 25 GetDigitalOutState, 28 GetDotPitch, 30 EnableDisableDithering, 31 SetUnderrunColor, 33 to 35, 41 EnableMirroring, 47/48 HDCP, 49 SurfaceIsReplaceable, 50 SetBrightnessCorrection, 51/57 Set/GetColorRemapMode, 59/60 ALSS RGB coefficients, 66/67 SPLC brightness, 73 ChangeFrameInfo, 76 GetDriverInstance, 77 GetCurrentAbsoluteTime.
- **Struct:** 24 GetHDCPDownstreamState, 29 GetDisplayArea, 42 to 44 mirroring and rendering angle, 63/64 ALSSGetWindows, 69 SwapSetColorMatrix.
- **Method:** 54/55 Get/SetMatrix, 65 ALSSGetWindowsSums, 68 SetParameter, 74 SupportedFrameInfo, 78/79 Set/GetBlock.

I found no conflicts with W5-2. The field layout of the 0x278-byte SwapEnd struct remains open, as W5-2 already recorded.
