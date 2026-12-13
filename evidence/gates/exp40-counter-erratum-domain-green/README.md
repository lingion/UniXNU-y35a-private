# exp40 计数器勘误批域绿原始输出凭据

- 命令:python3 -m pytest tests/test_y35a_exp40_binding_backfill.py tests/test_y35a_exp40_boot_capture.py tests/test_y35a_exp40_gates.py tests/test_y35a_exp40_gates_p3_coverage.py -q
- 执行根:/tmp/g8exec,HEAD=b7afe66(计数器+四分支勘误批,父 9ae8c1a)
- 时刻:2026-12-13 15:07 CST,rc=0
- 结果:223 passed, 244 subtests passed(见 out 末行)
- 原始输出:domain-green-b7afe66.out,sha256=232c256157c38a38c468c344157a220e2279f6b4d751c823c2945cfa327cfe66
- 树 id 锤定:b7afe66^{tree}=22c0f1daab87ff345640c8b2bbd7d68d714fb310;tests 子树 id=df8b65ea54a0ef98b623a57f2c854d376d55b65d
- 政策:每批域绿原始 stdout 随批落档+tree/tests 子树 id 锤定。
