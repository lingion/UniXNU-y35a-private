# UniXNU Y35A state

Updated: 2026-12-06T06:10:00Z. `device_run_allowed=false`; D1/D2/D3 `NOT_MET`.
Eight RAM-only device runs, zero persistent writes.

## Where the boot stands

`Y35A-EXP-20261206-08` ran `boot3.img` (SHA `08c6b982`, kernel `b216f505`)
once on `efff9d92`. Slot 3 landed for the first time, slots 4..21 landed with
their exact values, slot 22 did not. The page holds a real panic,
`Invalid mutex 0xfffffff0077a8700`, resolving
`_lck_mtx_unlock+0x34` <- `_bdevsw_add+0xec` <- `IOMediaBSDClientGlobals` ctor
`+0xa0` <- `OSRuntimeCallStructorsInSection` <- `_OSRuntimeInitializeCPP+0xd0`
<- `_OSlibkernInit+0x28` <- `_StartIOKit+0xd0` <- `_PE_init_iokit+0x364`.
`0xfffffff0077a8700` is `_devsw_lock_list_mtx`.

## Root cause (source-verified)

`IOStartIOKit.cpp:152-155` runs `IOLibInit(); OSlibkernInit(); devsw_init();`;
`OSlibkernInit()` (OSRuntime.cpp:214) runs every built-in C++ static ctor, and
`IOMediaBSDClientGlobals::IOMediaBSDClientGlobals()`
(IOStorageFamily `IOMediaBSDClient.cpp:3917`) calls `devsw_add()`, which locks
`devsw_lock_list_mtx` at `bsd_stubs.c:172` before `devsw_init()`
(`bsd_stubs.c:424`) initialises it. On Apple, IOStorageFamily loads as a kext
after `devsw_init()`; here it is statically linked into the kernel.

## Next

exp-09: move `devsw_init()` ahead of `OSlibkernInit()` under `XNU_Y35A_A53`.
Done offline: patch order 15 `patches/xnu/native-y35a-devsw-order-v1.patch`
(SHA `c271efab`), pinned in the manifest and source provenance, applies clean
on top of orders 0..14; full test suite is byte-identical to the pre-change
baseline. Not done: the native build, the package, and the device run.

## Not claimed
No launchd, no SpringBoard, no touch, no drivers. GitHub Actions is the only
build/link/package/hash source.
