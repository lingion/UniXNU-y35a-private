# UniXNU Y35A state

Updated: 2026-12-06T04:20:00Z. `device_run_allowed=false`; D1/D2/D3 `NOT_MET`.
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

`IOStartIOKit.cpp:152-155` runs `IOLibInit(); OSlibkernInit(); devsw_init();`.
`OSlibkernInit()` (OSRuntime.cpp:214) runs every built-in C++ static
constructor; `IOMediaBSDClientGlobals::IOMediaBSDClientGlobals()`
(IOStorageFamily `IOMediaBSDClient.cpp:3917`) calls `devsw_add()`, which locks
`devsw_lock_list_mtx` at `bsd_stubs.c:172` before `devsw_init()`
(`bsd_stubs.c:424`) initialises it. On Apple, IOStorageFamily loads as a kext
after `devsw_init()`; here it is statically linked into the kernel.

## Next

exp-09: move `devsw_init()` ahead of `OSlibkernInit()` under `XNU_Y35A_A53`,
after proving offline that its two lock calls need nothing between the two
original statements and that a second call is safe. Pass criterion: `0xF0B0`
reads `0x16` and `0x74` no longer carries `Invalid mutex`.

## Not claimed

No launchd, no SpringBoard, no touch, no drivers.

## Repository

HEAD `20f3008` equals `origin/codex/unixnu-ci-package-v2`. GitHub Actions is
the only build/link/package/hash source.
