# Data mount resolver reference report (2026-12-02)

## Scope and verdict

Reference trees were read-only. Primary XNU source is the pinned iOS 12/XNU 4903 tree at commit `494ffe1c29d37ca720c37328feb83069c9641b67`. The GPT reference tree is at commit `9d3ba12296319ac7d37923e633a7ea8ef3e74e64`; the DarwinBoot reference tree is also at commit `9d3ba12296319ac7d37923e633a7ea8ef3e74e64`.

### Executive conclusion

1. **CONFIRMED:** XNU 4903 mounts the **BSD root filesystem** in the kernel before the first user process. `bsd_init()` calls `setconf()`, then `vfs_mountroot()`, obtains `/`, and only later calls `bsd_utaskbootstrap()` and `load_init_program()` for PID 1/launchd. `setconf()` delegates root-device discovery to `IOFindBSDRoot()`, including the `boot-uuid-media` resource path.
2. **UNVERIFIED (not refuted):** The supplied XNU 4903 source does **not** show the Data APFS volume being mounted at `/private/var`. It has no `mount_apfs`, `fstab` parser, launchd source, or `/private/var` Data-volume mount routine in this tree. Therefore the question “stock iOS 12 mounts Data in kernel versus launchd calls `mount_apfs` from fstab” cannot be proven from this source snapshot alone. The evidence is consistent with the normal split: kernel mounts root; a later user-space component mounts additional volumes, but the launchd-side implementation is absent here.
3. **CONFIRMED as a source-level classification:** `native-y35a-data-mount-v1.patch` adds an opt-in kernel `mount()` of an APFS device at `/private/var` from inside `load_init_program_at_path` immediately before launchd execution. This is not present in stock XNU 4903 and should be registered as a **Y35A HACK / compatibility mechanism**, not treated as the stock launchd contract. It must remain explicitly gated and separately validated.
4. **CONFIRMED:** `IOUUIDMatching()` is a resource matcher for `boot-uuid-media`, and `IOFindBSDRoot()` waits for that resource, dereferences the `boot-uuid-media` property to the matching `IOMedia`, then extracts the BSD name/major/minor. The boot UUID is a selection key/resource handshake, not itself a mount operation.
5. **CONFIRMED:** For GPT, `IOGUIDPartitionScheme` reads the GPT header/entries and sets the partition IOMedia `UUID` property directly from `gpt_ent.ent_uuid`; the disk/scheme `UUID` is separately set from `gpt_hdr.hdr_uuid`. Thus a resolver must match the **partition IOMedia UUID**, not the disk GUID or GPT type GUID.
6. **CONFIRMED:** DarwinBoot's handoff does not select or mount a Data volume. It receives an already-selected EFI `Request->Volume`, reads the kernel and `.adt`, copies an optional initrd/RAM disk into the XNU memory window, and writes the RAM disk address/size into `/chosen/memory-map/RAMDisk`. Root/Data APFS selection is therefore outside this loader contract.

## 1. Kernel root mount versus Data mount

### 1.1 Kernel root path is explicit

- `bsd_init()` documents and executes “Mount the root file system.” It loops over `setconf()` followed by `vfs_mountroot()` until success (`bsd_init.c:925-955`, commit `494ffe1c`).
- After root mount, it marks the mount as `MNT_ROOTFS`, obtains `rootvnode`, then calls `bsd_utaskbootstrap()` (`bsd_init.c:957-1025`, commit `494ffe1c`).
- `bsd_utaskbootstrap()` clones PID 1, and `bsdinit_task()` eventually calls `load_init_program(p)` (`bsd_init.c:1046-1073`, commit `494ffe1c`).
- `load_init_program()` loads `/sbin/launchd` (or development variants) only after `bsd_init()` has completed; the function's comment says the manufactured first process reaches it via the first BSD AST, specifically to ensure `bsd_init()` has run to completion (`kern_exec.c:5340-5361`, commit `494ffe1c`; launchd search loop `kern_exec.c:5374-5416`, commit `494ffe1c`).

This establishes the ordering **root mount -> root vnode/devfs/bootstrap -> PID 1 exec**, but it does not establish a Data APFS mount.

### 1.2 Root device selection and `vfs_mountroot()` contract

- `setconf()` calls `IOFindBSDRoot(rootdevice, ..., &rootdev, &flags)` and, for non-network roots, leaves `mountroot = NULL` so VFS determines the root filesystem (`bsd_init.c:1099-1124`, commit `494ffe1c`).
- `IOFindBSDRoot()` first waits for the IOBSD resource to let filesystem registration settle (`IOKitBSDInit.cpp:428-439`, commit `494ffe1c`). It then resolves either a `/chosen` root-matching dictionary, a `/chosen` `boot-uuid`, an `rd=uuid`/`boot-uuid` boot argument, a BSD name, or a fallback HFS match (`IOKitBSDInit.cpp:457-488`, `:550-594`, commit `494ffe1c`).
- The root match is waited on with `IOService::waitForService`; for UUID matching the service is then replaced by its `boot-uuid-media` property before BSD identity is read (`IOKitBSDInit.cpp:610-639`, `:654-689`, commit `494ffe1c`).

The source describes a root-device discovery/resource protocol. It does not contain an analogous built-in `/private/var` Data mount. **Important source-wide caveat:** in the supplied XNU 4903 tree, `boot-uuid-media` is read at the three root-flow sites above (`IOUUIDMatching()` plus the `/chosen` and `rd=uuid` branches), but no in-kernel writer/publisher for that property was found. The property is therefore an external storage/filesystem/userspace publication dependency in this snapshot, not a resource the pre-launchd resolver can assume already exists. A resolver invoked before launchd that waits on or dereferences `boot-uuid-media` without adding an earlier sanctioned publisher has no demonstrated success path and may fail/panic. This is stronger than merely saying the publisher is outside the visible function: the source search found zero kernel-side writes.

### 1.3 Stock Data mount question: evidence boundary

**UNVERIFIED:** No launchd source is present in the supplied XNU repositories, and no stock XNU 4903 source hit proves that launchd parses `/etc/fstab` or calls `mount_apfs` for `/private/var`.

- `grep` over `xnu-ios12/repo` and `xnu-current/repo` found only fstab *man-page references* and generic mount/VFS code, not an fstab consumer or `mount_apfs` implementation. The `/private/var` hits in XNU 4903 are path consumers (for example core/swap/data-protection paths), not a Data-volume mount routine.
- This absence cannot distinguish “launchd does it” from “another userspace early-boot service does it” or an out-of-tree/private component. It does establish that the mount is not implemented by the visible `IOFindBSDRoot()`/`bsd_init()` root path.
- Therefore do not use the current source snapshot to claim that fstab is the exact launchd contract. Obtain a matching iOS 12 launchd/early-boot userspace source or runtime trace before changing the resolver’s contract.

### 1.4 Candidate patch classification

The candidate patch (worktree file `patches/xnu/native-y35a-data-mount-v1.patch`, no source commit) adds:

- a UUID-based APFS resolver using the `boot-uuid-media` resource (`patch:8-87`);
- a kernel `mount()` request for type `apfs`, path `/private/var`, and a constructed APFS payload (`patch:103-146`);
- post-mount checks for selected device, writable state, and `f_fstypename == "apfs"` (`patch:147-162`);
- invocation in `load_init_program_at_path()` before the launchd image is loaded (`patch:169-180`).

That is a deliberate kernel-side pre-launchd mount. It changes the stock first-process execution path and is therefore a **HACK requiring explicit provenance, feature gating, and runtime/linked evidence**. It may be useful as a compatibility fallback for UniXNU, but it must not be described as proof of Apple’s stock iOS 12 behavior. The resolver should also document whether the intended contract is “kernel pre-launchd mount” or “userspace fstab mount”; they are not interchangeable.

## 2. Complete `boot-uuid` / `boot-uuid-media` flow

### 2.1 Matcher construction

- `IOUUIDMatching()` is only:

  ```cpp
  return IOService::resourceMatching("boot-uuid-media");
  ```

  (`IOKitBSDInit.cpp:211-215`, commit `494ffe1c`).

- `IOKitBSDInit()` publishes the `IOBSD` resource (`IOKitBSDInit.cpp:104-110`, commit `494ffe1c`). The root code waits for IOBSD first, then constructs the UUID resource matcher.

### 2.2 `/chosen/boot-uuid` path

`IOFindBSDRoot()` checks `/chosen` in the device-tree plane. If it has `root-matching`, it deserializes that dictionary. Otherwise, if `/chosen` has `boot-uuid`, it publishes that value as the `boot-uuid` resource, creates `IOUUIDMatching()`, and sets `mediaProperty = "boot-uuid-media"` (`IOKitBSDInit.cpp:457-488`, commit `494ffe1c`).

### 2.3 `rd=uuid` plus boot argument path

If no earlier matcher exists and `rd`/`rootdev` names `uuid`, the code requires `boot-uuid=<value>`; it publishes the value as the `boot-uuid` resource, logs that it is waiting for the volume, creates the same `boot-uuid-media` resource matcher, and sets `mediaProperty` (`IOKitBSDInit.cpp:550-581`, commit `494ffe1c`). Missing `boot-uuid` is a panic for `rd=uuid` (`:565-568`).

### 2.4 Wait and media dereference

The matcher is passed to `IOService::waitForService()` with `ROOTDEVICETIMEOUT` (60 seconds in release, 120 in DEBUG), retrying after a failed mount attempt (`IOKitBSDInit.cpp:610-635`, `:45-50`, `:441-444`, commit `494ffe1c`). Once matched, the service is replaced with `service->getProperty("boot-uuid-media")` (`:637-639`). BSD name, major, and minor are then read from that media object and returned as `rootdev`; network interfaces set the network flag (`:644-689`).

The important contract is therefore:

```text
boot-uuid string
  -> publish resource "boot-uuid"
  -> wait for a service/resource matching "boot-uuid-media"
  -> read the matching service's boot-uuid-media IOMedia property
  -> extract IOMedia BSD name/major/minor
  -> set rootdev
  -> VFS mounts the root filesystem
```

`boot-uuid-media` is a synchronization/resource publication contract between storage/filesystem code and XNU root selection. It is not a second UUID namespace and it does not mount `/private/var` by itself.

## 3. GPT IOMedia UUID provenance

### 3.1 GPT disk/scheme UUID

`IOGUIDPartitionScheme::scan()` reads and validates the GPT header, then publishes the GPT disk GUID (`gpt_hdr.hdr_uuid`) as the partition-scheme `UUID` property (`IOGUIDPartitionScheme.cpp:468-484`, commit `9d3ba122`).

### 3.2 Partition UUID

The scan swaps/normalizes each partition type and partition UUID, validates the entry, and creates an IOMedia object for each used partition (`IOGUIDPartitionScheme.cpp:515-550`, commit `9d3ba122`). In `instantiateMediaObject()`, the partition UUID comes from `gpt_ent.ent_uuid`, is formatted with `uuid_unparse()`, and is assigned to the child IOMedia through `kIOMediaUUIDKey` (`IOGUIDPartitionScheme.cpp:628-704`, commit `9d3ba122`). The same routine sets partition base, partition ID, GPT attributes, content hint, name, and location (`:667-703`).

The header defines `kIOGUIDPartitionSchemeUUIDKey` (`"UUID"`) as the GPT **disk** GUID and separately documents GPT partition attributes (`IOGUIDPartitionScheme.h:92-110`, commit `9d3ba122`). The child IOMedia UUID used for volume matching is the partition-entry GUID, not `ent_type` (the filesystem/type GUID), not the GPT disk header GUID, and not a synthesized APFS volume UUID.

Resolver implication: validate the exact child IOMedia `UUID` and then follow its IOMedia/BSD identity. Do not compare a Data APFS volume UUID to the enclosing disk/scheme UUID or to the GPT type GUID.

## 4. DarwinBoot root/data and RAM-disk handoff

### 4.1 What DarwinBoot actually selects

DarwinBoot's README states that UniXNU passes the selected boot entry's arguments to DarwinBoot, which copies them into XNU's command line before handoff (`DarwinBoot/README.md:10-15`, commit `9d3ba122`). `DarwinBoot()` requires an EFI `Request->Volume`, opens that volume's Simple File System protocol, and reads the requested kernel and its `.adt` sidecar (`DarwinBoot.c:830-881`, commit `9d3ba122`). This is the **already-selected boot volume**; DarwinBoot does not probe GPT UUIDs or mount APFS Data.

### 4.2 RAM disk discovery and placement

The ADT parser accepts `RAMDisk` or `PackedRAMDisk` only under `/chosen/memory-map`; it records a single 16-byte address/size slot, rejects duplicates/invalid lengths, and tracks the packed flag (`DarwinBoot.c:333-341`, `:375-411`, commit `9d3ba122`). If a request carries an initrd, the loader requires that slot to be empty, lays out the kernel/tree/RAM disk in its memory window, copies/decompresses the RAM disk, and writes its physical address and size back into the `/chosen/memory-map/RAMDisk` property (`DarwinBoot.c:959-1005`, commit `9d3ba122`).

`LoaderInputs.h` explains that the payload RAM disk is identified by the first-stage loader's `/chosen/linux,initrd-start` and `linux,initrd-end`; the loader verifies the range through the firmware block device, copies it into the XNU window, and XNU is not told the original address (`LoaderInputs.h:5-23`, `:104-187`, commit `9d3ba122`). The handoff records optional loader-input ranges and excluded memory, not a Data APFS mount (`README.md:17-39`, commit `9d3ba122`).

### 4.3 Root/data resolver consequence

DarwinBoot provides no root/data selection algorithm to reuse. Its contract ends at “selected EFI volume + kernel/ADT + optional RAM disk copied into XNU memory and named in the DT.” A UniXNU Data resolver must therefore be an XNU/storage/userspace policy layer, not an assumption derived from DarwinBoot.

## 5. REF / NONE-FOUND index

### REF (all hits include path, line range, commit)

- `REF /Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/xnu-ios12/repo/bsd/kern/bsd_init.c:925-955 494ffe1c` — kernel root mount loop (`setconf` + `vfs_mountroot`).
- `REF .../bsd/kern/bsd_init.c:957-1025 494ffe1c` — root vnode setup, devfs, and bootstrap before PID 1.
- `REF .../bsd/kern/bsd_init.c:1046-1073 494ffe1c` — `bsdinit_task` calls `load_init_program`.
- `REF .../bsd/kern/bsd_init.c:1099-1124 494ffe1c` — `setconf` calls `IOFindBSDRoot`; non-network root leaves VFS to choose the root mount.
- `REF .../bsd/kern/kern_exec.c:5340-5416 494ffe1c` — launchd path search and exec after BSD initialization.
- `REF .../iokit/bsddev/IOKitBSDInit.cpp:104-110 494ffe1c` — IOBSD resource publication.
- `REF .../iokit/bsddev/IOKitBSDInit.cpp:211-215 494ffe1c` — `IOUUIDMatching` implementation.
- `REF .../iokit/bsddev/IOKitBSDInit.cpp:428-439 494ffe1c` — wait for IOBSD resource before root matching.
- `REF .../iokit/bsddev/IOKitBSDInit.cpp:457-488 494ffe1c` — `/chosen/root-matching` and `/chosen/boot-uuid` paths.
- `REF .../iokit/bsddev/IOKitBSDInit.cpp:550-581 494ffe1c` — `rd=uuid` and `boot-uuid` boot-arg path.
- `REF .../iokit/bsddev/IOKitBSDInit.cpp:610-639 494ffe1c` — wait for `boot-uuid-media`; dereference media property.
- `REF .../iokit/bsddev/IOKitBSDInit.cpp:644-689 494ffe1c` — BSD identity extraction and root device result.
- `REF /Volumes/Mobile/unixnu-research/UniXNU-y35a/refer/IOStorageFamily/IOGUIDPartitionScheme.cpp:468-484 9d3ba122` — GPT disk GUID to scheme `UUID`.
- `REF .../IOGUIDPartitionScheme.cpp:515-550 9d3ba122` — GPT entry scan and child IOMedia creation.
- `REF .../IOGUIDPartitionScheme.cpp:628-704 9d3ba122` — partition `ent_uuid` to child IOMedia `UUID`.
- `REF .../IOGUIDPartitionScheme.h:92-110 9d3ba122` — disk UUID and GPT attribute key definitions.
- `REF /Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/DarwinBoot/repo/DarwinBoot.c:333-341 9d3ba122` — RAMDisk/PackedRAMDisk property parsing.
- `REF .../DarwinBoot.c:375-411 9d3ba122` — ADT path restriction to `/chosen/memory-map`.
- `REF .../DarwinBoot.c:830-905 9d3ba122` — selected EFI volume, kernel/ADT reads, RAM disk slot contract.
- `REF .../DarwinBoot.c:959-1005 9d3ba122` — RAM disk layout/copy and DT address/size write-back.
- `REF .../LoaderInputs.h:5-23,104-187 9d3ba122` — initrd source/verification and final handoff semantics.
- `REF /Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/DarwinBoot/repo/README.md:10-15,17-39 9d3ba122` — loader scope, memory window, and input handoff.

### NONE-FOUND (explicit search scopes)

- `NONE-FOUND mount_apfs query scope: xnu-ios12/repo and xnu-current/repo tracked source files` — no `mount_apfs` implementation or invocation proving the Data mount.
- `NONE-FOUND fstab-consumer query scope: xnu-ios12/repo and xnu-current/repo tracked source files` — only generic fstab man-page references; no fstab parser/consumer for `/private/var`.
- `NONE-FOUND launchd-userspace query scope: supplied upstream-refresh source roots (xnu-ios12, xnu-current, DarwinBoot, ArmCpu, ArmDTPlatform, linux-msm8916, lk2nd-msm8916-mainline)` — no launchd source or launchd mount policy.
- `NONE-FOUND private-var-data-mount query scope: xnu-ios12/repo tracked source files` — `/private/var` consumers exist, but no stock Data APFS mount routine.
- `NONE-FOUND boot-uuid-media-publisher query scope: xnu-ios12/repo tracked source files outside IOKitBSDInit.cpp and supplied storage reference` — no visible in-kernel writer/publisher for the `boot-uuid-media` property in the supplied XNU tree; the pre-launchd resolver cannot assume this property exists without an earlier sanctioned publisher.
- `NONE-FOUND DarwinBoot-root-data-selection query scope: DarwinBoot/repo` — no GPT/APFS UUID matching or separate root/Data volume-selection algorithm.
- `NONE-FOUND iOS12-fstab-contract query scope: supplied repositories and source trees` — no version-matched launchd/fstab contract.

## 6. Resolver design recommendations

1. **Record the current pre-launchd Data mount as a HACK, and do not assume the resource exists.** Keep it opt-in (`XNU_Y35A_STORAGE_FALLBACK` plus an explicit boot argument), name it as a compatibility path, and do not cite it as stock iOS 12 behavior. In the supplied XNU 4903 source, `boot-uuid-media` has no in-kernel writer; a pre-launchd resolver that depends on it needs a separately proven earlier publisher or a different, explicitly documented device-discovery source. Without that, classify the pre-launchd path as **REFUTED-AT-DESIGN** for this resource contract, not merely unverified.
2. **Separate root selection from Data selection.** Reuse the UUID-to-IOMedia identity rules, but do not call the Data volume “root” and do not alter the kernel's `IOFindBSDRoot()` result. Root remains `boot-uuid` -> `boot-uuid-media` -> `vfs_mountroot()`; Data is a second volume policy.
3. **Treat `boot-uuid-media` as a resource handshake, not a mount contract.** A Data resolver must require the exact child IOMedia UUID, `Apple_APFS` content, `Whole == false`, a bounded whole-media ancestor, and complete BSD name/major/minor. Preserve these checks from the candidate, but ensure all object references are released on every failure path before production use.
4. **Match the partition IOMedia UUID.** The GPT source proves that child `IOMedia.UUID` is `gpt_ent.ent_uuid`; never use the GPT disk/scheme `UUID`, GPT type GUID, or a guessed APFS container UUID as the partition identity.
5. **Do not claim fstab compatibility without userspace evidence.** If the target requires launchd/fstab semantics, obtain the iOS 12 launchd/early-boot source or a runtime mount trace. Until then, document the contract as `UNVERIFIED` and keep the kernel mount behind a feature flag.
6. **Make the mount contract explicit.** If retaining the hack, specify: selected Data UUID; expected child IOMedia/BSD device; APFS type; target `/private/var`; read-write requirement; ordering before PID 1 exec; failure policy (panic versus fallback); and idempotence if userspace later attempts the same mount. The current patch panics on failure and does not prove how a later userspace mount reacts.
7. **Do not infer Data from DarwinBoot RAM disk data.** DarwinBoot only transfers the selected boot volume, ADT, and optional RAM disk. It supplies no Data UUID and no mount operation. Keep resolver inputs in XNU/boot-arg/storage policy, not in the RAM-disk handoff assumptions.
8. **Add evidence gates before enabling broadly.** Require linked-source proof of the pre-launchd call, a positive storage-resource match, exact UUID/device correlation, APFS read-write mount verification, and a negative control for a wrong UUID. Without runtime candidate/final evidence, the result remains `UNVERIFIED` under the UniXNU SOP.
9. **Prefer a userspace-compatible design if stock contract is later confirmed.** If matching launchd/fstab evidence shows that launchd owns Data mounting, remove or disable the kernel pre-launchd mount for that profile and instead provide the expected fstab/device/resource inputs. Avoid double-mounting `/private/var`.

## Final status

- Kernel mounts root before launchd: **CONFIRMED**.
- Stock iOS 12 Data APFS `/private/var` owner (kernel versus launchd/fstab): **UNVERIFIED from supplied sources**.
- Current patch performs a kernel pre-launchd Data mount: **CONFIRMED as source text, but REFUTED-AT-DESIGN when it relies on `boot-uuid-media` before any proven publisher**.
- Current patch represents stock behavior: **REFUTED by source absence/order evidence; do not claim equivalence**.
- GPT child IOMedia UUID provenance: **CONFIRMED**.
- DarwinBoot root/Data selection implementation: **NONE-FOUND; loader handoff scope is confirmed instead**.
