# exp41 基线域绿原始输出凭据

- 命令:python3 -m pytest tests/test_y35a_exp40_binding_backfill.py tests/test_y35a_exp40_boot_capture.py tests/test_y35a_exp40_gates.py tests/test_y35a_exp40_gates_p3_coverage.py -q
- 执行根:/tmp/g8exec,HEAD=697a31c(编排主线 exp41 DESIGN 批,ff 自 3c46dc3)
- 时刻:2026-12-13 14:38 CST,rc=0
- 结果:223 passed, 244 subtests passed in 21.98s
- 原始输出:domain-green-697a31c.out,sha256=63225baf2517e720798da6911f9501397a13aff964b1283a10ec6b85d6e6c48a
- 政策:每批域绿原始 stdout 随批落档(自 38501bf 批起)。

## 可复核性锤定(2026-12-13 14:44 CST 追加,核验方 10.316 建议)
- 执行时 HEAD=697a31c;697a31c^{tree}=8624900f0ba17d6729312a0c8ab35e31d134f980
- tests 子树 id:b01e25bcdfaf9c861208e974630b9cbcfbd9c2a0(697a31c:tests 与 e491a20:tests 同值,git diff --numstat 697a31c e491a20 -- tests/ 空输出)
- 故本凭据对 697a31c 与 e491a20 两笔同时成立;此后域绿凭据一律加记 tree id+tests 子树 id。