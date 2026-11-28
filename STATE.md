# UniXNU Y35A state

Updated: 2026-11-28T20:29:55Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, then interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`, HEAD `8332fc084e48c2a4930d0898fa020d7d61777f4e`.
Repository visibility: PUBLIC, verified by GitHub API.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Local UniXNU build/test/static gates forbidden. `/Volumes/Mobile` forbidden; `/Volumes/Portable` is temporary artifact staging only.

## Latest artifacts

- Native run `46125102281` succeeded on `76304d84a0f8b8eaf10b7fa72b1b75a194444535`; kernel SHA-256 `bfc2eb28c0b7631e715ae2ad17ceffa90bee0ca764dd2c023168e16743049be7`; artifact ID `15255419295`, digest `sha256:efa6c3565398c15df69e603ffc3b1273e13cd0d4b2e520810ccd52f8d9d3fb20`.
- Tracked stock boot: `evidence/y35a-20261102/stock-boot.img`, 67,108,864 bytes, expected full-image SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. TF intermediate run `46171073681` passed QCDT extraction from this exact canonical path; artifact ID `15273349589`, digest `sha256:42a61eb341f50d56c8bf549df498a07524383599b6829a7ea0f7a562b2ed0f52`.
- External-root diagnostic bundle run `46171304984` succeeded; artifact ID `15274281293`, digest `sha256:1bf7de3b519ce84639fdf9efb9f5b5c17d5b5650a12a6ef29f97ab38f55611da`; boot3 SHA-256 `6870b46e94f6aaa5be61592774a5d998508a581aeb9c7ef2ee19f4adfbf7aeb6`. Scope is 58-Mach-O launchd diagnostic; `bootable=false`, runtime unqualified, eMMC fallback unavailable.
- Full-System APFS control run `46173739478` succeeded from System source run `46170560072` / artifact `15273247981` / digest `sha256:ebd79ae055dc2ea0fb18418411aac8e4363367064ee20ea6659dac5df7eb4dd5`. Artifact ID `15276971756`, digest `sha256:ae39f7a198c4a0720acbaba5dc1ae8dc82b318c892c448ab61b23ba3f29bd0cb`; internal image SHA-256 `fffe2679b29abd425ebfb62e2a2298414951822afbd086f4047a473cb655b6e5`, 6 GiB. System tree SHA-256 `b8b9fb2c173f3c29f603e39261de648060406bf3a7bd5bc4623398510d57832e`, 171,048 entries. Nonbootable, no Y35A/QCDT/root-selection/card/fallback qualification.
- Data-seed run `46184569736` succeeded on `8332fc0`, consuming the exact System source artifact above. Data artifact ID `15278883359`, digest `sha256:1e8a07655ed3c8fc8e9b0e8ed5afbdc67eadfe9e9e3a1480cc5739c8f48bc121`; image SHA-256 `b66605c66bf250c080227872e044727529b022b4e313d70c00c9420c69b2207b`, APFS UUID `8B5798E3-8806-4BC1-9002-648B9D2A4D2F`, capacity 2 GiB. `/private/var` tree SHA-256 `6321b6ed4ac98bdd7355c78d8a2e00a6152c9cce8e13355371a92f2604fbe827`, source/target equal; 12,013 entries, 253,789,176 file bytes. It is a separate j96ap-derived seed, not combined or mount-qualified.

## Current next step

Combine System control artifact `15276971756` and Data seed artifact `15278883359` into a single GPT/APFS container with two distinct volumes; prove same-container relation, different UUIDs and both tree hashes in GitHub Actions. Then implement/verify XNU root selection and `/private/var` mount behavior plus eMMC fallback. No combined image or linked Data mount exists yet.

Known gap: XNU root matching requires `boot-uuid-media`; a volume UUID alone does not prove IOMedia publication or `vfs_mountroot()` success. Full System source is iPad5,1/j96ap, not Y35A-qualified. Physical TF binding and all device boot evidence remain absent. Full partition backup/EDL recovery remain unverified; persistent GPT/boot writes prohibited.

Artifact transfer note: a local `gh run download` attempt created a 1.0 GB temp ZIP on the internal SSD despite an external output directory. It was interrupted and its temp ZIP removed; no artifact download remains. Do not repeat locally.
