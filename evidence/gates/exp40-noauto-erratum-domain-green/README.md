# exp40 NOAUTO 掩码勘误批域绿原始输出凭据

- 命令:python3 -m pytest tests/test_y35a_exp40_binding_backfill.py tests/test_y35a_exp40_boot_capture.py tests/test_y35a_exp40_gates.py tests/test_y35a_exp40_gates_p3_coverage.py -q
- 执行根:/tmp/g8exec,HEAD=7581729(掩码勘误批,父 93b5931)
- 时刻:2026-12-13 14:51 CST,rc=0
- 结果:223 passed, 244 subtests passed in 25.84s
- 原始输出:domain-green-7581729.out,sha256=57b14a10e68552347c0605da69b022735188c28aa2737c684cf16ed973132beb
- 树 id 锤定:7581729^{tree}=dd0407b6a3e5ca0a362e201b6cb6d8f485512f47;tests 子树 id=182357fbffdb7a859649f858f7d8eb3636e11684(backfill 三钉本批重钉,tests 子树与 697a31c 的 b01e25bc 不同值属预期)
- 政策:每批域绿原始 stdout 随批落档+tree/tests 子树 id 锤定(自 93b5931 批起)。