# Y35A-EXP-20261206-08 captures

Experiment `Y35A-EXP-20261206-08`, serial `efff9d92`, lk2nd-msm8916 0.5.
One RAM-only boot at 2026-12-05T20:01:09Z of `boot3.img`
(56,086,528 B, SHA-256
`08c6b98219c6fb835ec9dd5fe9a5b0176ae0ee35f9323b849091ae991c3e9516`).
No persistent write. `.device.lock` created 2026-12-05T20:00:10Z, removed
after capture.

| file | bytes | sha256 |
| --- | --- | --- |
| `baseline-transcript.txt` | 1,466 | `70c9da71fbc4d4b7b3a9195efe15219070d6f8b6f5dfef5b999c621c29c4edee` |
| `boot-transcript.txt` | 298 | `80ebef2a7758cd73a5c8528a93f2738b01d8c312a1af330bde40b3b54d17c955` |
| `exp08-baseline-raw.bin` | 69,632 | `53ea2e126e3c83e05413ffd39848f0022c5b5a2a2036901586a65736e6097154` |
| `exp08-candidate-raw.bin` | 69,632 | `ec6e65a4a4e8d1cb14d57c8ba7d2c0c2d98a43371752f49c65d22e3bae3a51b2` |
| `g0-transcript.txt` | 604 | `0ee561f6ecc5e6df2c60d9eebf169453ac616d23b12a5eb83e4d6281dc21730f` |
| `post-run-oem-log.bin` | 1,194 | `62c572bbc7535964959f9ce395efd743cb5b4ca834ff806042709ea19ed4f2bf` |
| `run-transcript.txt` | 26,241 | `f4ebae04d2d6f0c4bc617b49091d0687e10a2c7c31512846ee464f9aa4b358e9` |

## Reading order

1. `g0-transcript.txt` — read-only preflight, ends `G0 RESULT: PASS`.
2. `baseline-transcript.txt` — the pre-boot staged read, recorded as text
   before the download.
3. `exp08-baseline-raw.bin` — that same pre-boot window. It is byte-identical
   to the exp-07 candidate page, which is the expected carry-over: the panic
   region survives a RAM boot, so exp-07's records were still present.
4. `boot-transcript.txt` — download length, download and boot acknowledgements.
5. `run-transcript.txt` — the post-boot read, its diff against the baseline,
   and the decoded slot map and identity words.
6. `exp08-candidate-raw.bin` — the same window after the boot.
7. `post-run-oem-log.bin` — this run `oem log` returned lk2nd's own text
   instead of a copy of the panic page, so it is not a second view of the same
   bytes and is kept only as a transcript of what that command returned.

## What the two raw pages are

`exp08-baseline-raw.bin` (SHA `53ea2e12...7154`) is exp-07's candidate page
byte for byte: slot 0 = `Y35ATL06`, slots 1 and 2 = `1` and `2`, slots 3..22
zero.

`exp08-candidate-raw.bin` (SHA `ec6e65a4...51b2`) differs from it in 3,032
bytes. The differences that matter:

- Slots 3 through 21 at `0xF018..0xF0A8` now read `3..0x15`, each exactly its
  own slot value. Slot 3 landing is the first observation in this series of
  `cpu_machine_idle_init(TRUE)` returning.
- Slot 22 at `0xF0B0` is still zero: `PE_init_iokit()` did not return.
- Slot `0x40` at `0xF200` reads `0x40`, so the S2R prologue was reached.
- `0x74` onward is a real panic body, `Invalid mutex 0xfffffff0077a8700`,
  with the frame list resolved in the result document.
- `0x10008` reads `b216f50563f7a9f6`, this run's kernel SHA-256 prefix, so the
  page belongs to this image and not to a carried-over one.
- Known limitation: `0x100`, `0x108` and `0x110` are overwritten by the panic
  text, which starts at `0x74`. Kernel identity must be read from `0x10008`,
  not from the console marker words.
