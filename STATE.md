# UniXNU Y35A state

Updated: 2026-12-01T16:04:25Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; SHA `d678550bdd071c9dcbf824c66de5366b2edb5012`.
Repository: PUBLIC by user instruction. All UniXNU build/test/gate/package only in GitHub Actions.
Device: not operated; `device_run_allowed=false`; persistent writes: none.
Stock boot exact path is retained and hash-matched: 67,108,864 bytes, SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010` from run `46323458287`.
Native run `46638587329` passed; kernel artifact `15484243103`, digest `sha256:fc2b8de3448648b0c910dbeebec425ab654ab11d30a0334367eefe5482886d20`.
Consumer run `46672896909`: validate/package/combined-system-data/combined-root-control all passed. RAM artifact `15503625342`, digest `sha256:f89a1b0aca7814a8d4d65eda7137073e73571ca715c342606e042438fd16ae1a`.
Combined APFS artifact `15508591133`, digest `sha256:1dae829161d222e3e8771e7da536f1ba7d0d38b0fa4d2367f5610e040e452cb2`; image SHA `653206f925feacab2df11900091adc7dbaaaeec54fbbf6cace9fd0a10586d6d7`, System UUID `854EC834-DB2D-4251-8373-1AF0182327B7`, Data UUID `20E9BD3C-EEE9-4F2F-956E-90DF547B25E7`.
Combined root-control artifact `15510021047`, digest `sha256:d3beb93a62957822808a9921da6f90e58a57411d58d901610fa4d8b31f213ea5`; qualification remains offline-only: bootable/root_mount/emmc/card/device all false or pending.
Current blocker: no linked/runtime Data UUID to BSD/GPT/APFS parent mapping, no launchd-before-Data-mount proof, no real eMMC APFS UUID/fallback, no physical TF binding.
Next: add the narrowly scoped Data resolver/mount source candidate and its CI-only exact-source/linked negative gates; then rebuild the exact SHA before any device plan.
