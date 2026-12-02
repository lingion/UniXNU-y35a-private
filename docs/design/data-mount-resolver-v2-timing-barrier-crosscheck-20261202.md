# IOBSD timing-barrier independent cross-check

Date: 2026-12-02

## Verdict

**FAIL: the stock resolver read-path claims are substantially supported, but the source note's NONE-FOUND claim is incorrect.** The missing IOMedia BSD-property publisher is present in the referenced local IOStorageFamily tree. This establishes that the source note's stated search scope/result was incomplete; it does not by itself establish the ordering between IOMedia publication/visibility and `IOFindBSDRoot()` reads.

## Repository and revision checked

- XNU reference tree: `/Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/xnu-ios12/repo`
- XNU repository HEAD: `494ffe1c29d37ca720c37328feb83069c9641b67` (`xnu-4903.270.47`, 2021-10-06).
- The relevant cited XNU files are tracked at that revision, and each cited XNU `REF` path and line range resolves.
- Caution: the cited XNU paths are dirty in the working tree, but `git diff` shows only file-mode changes (100644 to 100755), not content edits, for the four source files checked. The line claims were independently checked both against the working files and `git show HEAD:<path>`.
- IOStorageFamily reference tree: `/Volumes/Mobile/unixnu-research/UniXNU-y35a/refer/IOStorageFamily`, within repository `/Volumes/Mobile/unixnu-research/UniXNU-y35a` at HEAD `9d3ba12296319ac7d37923e633a7ea8ef3e74e64` (`fix(ci): make private validation workflows reproducible`, 2026-11-26). `IOMediaBSDClient.cpp` exists and its queried contents are present in the checked tree. It is **not tracked by that Git repository** (`refer/` is ignored), so the setter evidence has a local-file/hash provenance (`sha256: 5da53cac98a62faa48320e01955129a4da3004e1cfba7a08c3b89f1d10d39c53`) rather than a commit-backed provenance.

## REF-by-REF verification

| Source note reference | Check | Result |
|---|---|---|
| `iokit/IOKit/IOBSD.h:36-39` | Lines 36, 38, 39 define `kIOBSDNameKey` = `"BSD Name"` (OSString), `kIOBSDMajorKey` = `"BSD Major"` (OSNumber), and `kIOBSDMinorKey` = `"BSD Minor"` (OSNumber). Line 37 is `kIOBSDNamesKey`, not one of those three. | Accurate for the three named identities; the range also includes a distinct key. |
| `iokit/Kernel/IOPolledInterface.cpp:466,472` | `matching->setObject(kIOBSDMajorKey, num)` / `matching->setObject(kIOBSDMinorKey, num)` populate a matching dictionary in `IOCopyMediaForDev`, not the IOMedia object's properties. | Accurate. |
| `iokit/Kernel/IOService.cpp:360-362` | Initializes cached OSSymbols for the BSD name/major/minor keys. | Accurate. |
| `iokit/bsddev/IOKitBSDInit.cpp:195` | Sets `kIOBSDNameKey` on `dict`, a service-matching dictionary built by the network interface registration helper; it does not set the target service's property. | Accurate. |
| `iokit/bsddev/IOKitBSDInit.cpp:659,663,667` | After `IOService::waitForService()` returns, root resolver gets name, major and minor properties. Null name leaves `rootName` unchanged; `mjr` and `mnr` were initialized to zero at lines 641-642 and remain so on null. There is no intervening retry/barrier for these reads. | Accurate, with a boundary: this verifies the consumer behavior, not what synchronization is provided elsewhere. |
| `iokit/bsddev/IOKitBSDInit.cpp:959` | `OpenKernelCoreMedia` reads the BSD name property and breaks if absent. | Accurate. |
| `iokit/bsddev/IOKitBSDInit.cpp:640-672` | This range covers the post-match name/major/minor reads and subsequent network-interface flag handling. | Accurate. |

The citation paths for XNU use the actual tree layout (`iokit/IOKit/IOBSD.h`, not `iokit/IOBSD.h`). The long absolute citation to `.../repo/iokit/IOKit/IOBSD.h:36-39` is valid. No XNU commit hash is printed alongside individual REF citations in the source note; the checked repository snapshot is at HEAD shown above. The `.upstream_base_commits` file was dirty and not relied on to infer a per-file provenance commit.

## Omitted publisher: IOMedia BSD identity properties

The source note states that the IOStorageFamily directory did not contain a locatable `IOMedia.cpp`/`IOBSDDev` implementation and records `NONE-FOUND` for that search scope. The checked tree actually contains both `IOMedia.cpp` and `IOMediaBSDClient.cpp`; the precise BSD property writes are in the latter:

- `IOMediaBSDClient.cpp:506` begins `IOMediaBSDClient::createNodes(IOMedia * media)`.
- `IOMediaBSDClient.cpp:595-598` sets all four identity properties directly on the `media` object:
  - `media->setProperty(kIOBSDNameKey, ...)`
  - `media->setProperty(kIOBSDUnitKey, ...)`
  - `media->setProperty(kIOBSDMajorKey, ...)`
  - `media->setProperty(kIOBSDMinorKey, ...)`
- `IOMediaBSDClient.cpp:328-364` shows the caller lifecycle: `IOMediaBSDClient::start()` validates the provider is an `IOMedia`, calls `createNodes(media)` at line 351, then `registerService()` at line 362.

Thus `NONE-FOUND` is **not honest for the full local reference tree / stated `refer/IOStorageFamily` directory scope**. A narrower statement limited to the XNU `iokit/` subtree would be true, and the XNU-tree search did find no direct setter there. The source note also says it did not check the version subdirectories; however, this does not account for the omission because the direct `refer/IOStorageFamily/IOMediaBSDClient.cpp` file already contains the setter.

## What this evidence does and does not establish

The publisher is in a separate local IOStorageFamily reference tree and at a different repository revision from the XNU snapshot. The publisher file is ignored/untracked in that repository, so this is local-file evidence, not a commit-backed source citation. `IOMediaBSDClient::start()` establishes an order within that source path: it assigns the BSD properties before it registers the BSD client service. It does **not**, without a version/provenance relationship and the relevant IOKit matching/publication contract, prove that a root resolver wait for an IOMedia service necessarily returns only after these property writes, nor that the two source trees constitute one exact build. So the correction invalidates the claimed inability to locate the writer, but the core negative claim—no barrier or retry at the XNU root resolver's property-read site—remains directly supported. More work is required before making a definitive end-to-end timing guarantee.

## Scope and execution

Read-only source inspection and text searches only. No build, tests, or git write operations were run. No source files were modified by this cross-check; this report is the sole newly created file.
