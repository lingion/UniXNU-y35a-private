# exp41 PROBE-GATE 页阵(离线派生,staging)

写于 2026-12-13。本目录为 exp41 页阵暂存产物,主线集成时落
`tests/fixtures/exp41-probe-pages/` 并重钉契约测试路径。

路径变更登记:原定 /Volumes/Portable/unixnu-exp41-probe-staging/,
19:01 实测 Portable 卷从设备列表消失(非未挂载),主线令改落内置盘
/Users/lingion_k/unixnu-exp41-probe-staging/。旧路径产物已在掉盘前
全量验证(selftest 31/31),本目录为同内容全量重建+复验。生成确定
(同模板同 payload 同前缀),页 sha 按构造应与旧路径落盘值一致;
旧卷已不可达,无法逐件比对,此为推断非实测,主线复核以本目录
SHA256SUMS 为准。

## 谱系

- 母本:`tests/fixtures/exp40-probe-pages/`(派生时真仓 HEAD 183193d,
  只读),57 页主阵 + gen_probe_pages.py + expected.tsv + probe-matrix.json。
  注:母本目录实数 63 entries 含文本/缓存件,页数真值 57
  (test_y35a_exp40_gates.py 计数锁钉 57)。
- 判读真源:`evidence/device-runs/Y35A-EXP-20261213-41/DESIGN.md`
  预注册九行表 + 三条勘误注 + 不可判定节;expected.tsv 每行期望分支
  从该表逐行推出,禁现场发明。exp40 保留族行沿用 m0-m6-criteria.md v2
  + compare-plan §2(经母本 classify() 独立转录交叉核验)。
- 字节母本:exp40 真实候选页
  `evidence/device-runs/Y35A-EXP-20261212-40/captures/candidate-page.bin`
  sha256=76649042c6a32a36540f1ec28e24bef4c8a483ee6ffa89a8e8670550ed56453c
  (69632 B,只读,fail-closed 判等)。母本 exp40 用 exp-31 捕获做模板,
  exp41 同构延伸改用 exp40 捕获;模板槽值全部被 payload 覆盖。
- 几何参照:`tests/test_y35a_exp41_gates.py` base41()/sr()/make_page()
  (exp30b 16 槽 + bsd 锚 + exp40 八槽 + exp41 四新槽;页 header
  Y35ACIN2@0x100 / Y35ATL06@0xF000 / Y35AXNU2@0x10000 / prefix@0x10008)。
- 前缀:468a4f48f01ea4e2(解码器单点常量 EXP41_KERNEL_PREFIX,CI native
  run 49086810539 实测回填)。exp41 无草案哨兵,全部页生而 final;
  30B 9d63edf8680cdc46 与 exp40 6e4dc340cd2e8f48 值禁用为矩阵前缀。

## 页阵覆盖表(31 页)

| 页 | DESIGN 行 / 口径 | 期望 rc | 期望分支 |
| --- | --- | --- | --- |
| 01-sr-insert-spin-k3 | 行1(C5=3 D0=3 CE=3) | 0 | SR-INSERT-SPIN |
| 02-sr-maxscan-spin-k2 | 行2(C5=3 D0=2 CE=2) | 0 | SR-MAXSCAN-SPIN |
| 03-sr-lock-wait-k1 | 行3(C5=3 D0=1 CE=1) | 0 | SR-LOCK-WAIT |
| 04-sr-pre-stage1-k4 | 行4+勘误注2(k=4 残值5系第3个终值) | 0 | SR-PRE-STAGE1 |
| 05-sr-pre-stage1-k1-early | 行4+勘误注3(k=1 残值5系 early 终值) | 0 | SR-PRE-STAGE1 |
| 06-sr-unlock-hang-k6 | 行5(C5=3 D0=4) | 0 | SR-UNLOCK-HANG |
| 07-sr-walk-gap-k3 | 行6(CE=RET\|3 D0=5,k<8) | 0 | SR-WALK-GAP |
| 08-sr-walk-tail-all-returned | 行7(CE=RET\|8 D0=5) | 0 | SR-WALK-TAIL |
| 09-registration-passed | 行8(C5=4→exp40 M1-GAP-SEGMENT-A 映射) | 0 | REGISTRATION-PASSED |
| 10-sr-row9-d0-zero-defensive | 行9 防御条目+勘误注3(结构性不可达,登记不可实构页) | 0 | INCONCLUSIVE-UNLISTED |
| 11-sr-chain-empty | 行9 等价证据(D0=5 CE=0) | 0 | SR-CHAIN-EMPTY |
| 12-sr-unlisted-ce0-d03 | 行10(sr(0,3) 未列组合) | 0 | INCONCLUSIVE-UNLISTED |
| 20-m1-register-hang-1 | exp40 M1 保留(C5=1,EARLY 几何) | 0 | M1-REGISTER-HANG |
| 21-m1-register-hang-2 | exp40 M1 保留(C5=2,EARLY 几何) | 0 | M1-REGISTER-HANG |
| 22-m1-fsadd-failed | exp40 M1 保留(C5=0xE5+0x68=ENODEV) | 0 | M1-FSADD-FAILED |
| 23-h1-pinned | exp40 §2 行1 保留(H1 三条件+REGDONE 几何) | 0 | H1-PINNED |
| 24-post-flush-hang | exp40 §2 行3 保留(POST+REGDONE 几何) | 0 | POST-FLUSH-HANG |
| 30-neg-sr-not-effective | 不可判定节(四新槽全零且 C5=3) | 3 | -(defect-branch: SR-NOT-EFFECTIVE) |
| 40-neg-ce-illegal | M0-exp41 锁1(CE=9 越界) | 3 | - |
| 41-neg-d0-illegal | M0-exp41 锁2(D0=6 越界) | 3 | - |
| 42-neg-cf-va-out | M0-exp41 锁3(CF=0x1234 出 VA 窗) | 3 | - |
| 43-neg-ret-mark-no-d0-5 | M0-exp41 锁4(返回标记而 D0=2) | 3 | - |
| 44-neg-ce-no-cf | M0-exp41 锁5(CE 非零 CF=0) | 3 | - |
| 45-neg-d0-no-d1 | M0-exp41 锁6(D0 非零 D1=0) | 3 | - |
| 60-neg-canary-c0 | 保留槽金丝雀(0xC0=0xDEAD) | 2 | RESERVED_SLOT_VIOLATION |
| 61-neg-bad-size | 69631 字节长度拒 | 1 | - |
| 62-neg-tail-magic | 尾标 Y35ATL06 破坏 | 1 | - |
| 63-neg-xnu-magic | xnu 标 Y35AXNU2 破坏 | 1 | - |
| 64-neg-wrong-prefix-exp40 | 页前缀=exp40,期望=exp41,validate 拒 | 1 | - |
| 65-neg-unmapped-prefix | 契约表外前缀,fail-closed | 1 | - |
| 66-neg-old-contract-0x83 | 旧页代 exp-30 前缀 0x83 保留槽污染 | 2 | RESERVED_SLOT_VIOLATION |

RET=0x8000000000000000。REGDONE={CE:RET|8, CF:OIDP, D0:5, D1:OIDP}
(注册全过几何);EARLY={CE:0, CF:0, D0:5, D1:OIDP}(early 注册终值,
勘误注3);OIDP=0xFFFFFFF0079AB120(exp41 gates 夹具锚)。

## 与母本结构差异及理由

1. 页数 57→31,数量按覆盖需要定:九行 SR 表每行至少一页(行4 两页
   覆盖勘误注 2/3 两种残值来源,行9 防御+等价证据两页)+行8 一页+
   exp40 保留族五页(M1 1/2、FSADD、H1-PINNED、POST-FLUSH-HANG)+
   仪器未生效一页+M0-exp41 六锁红控六页+reserved/结构七页。
   母本 M2/M3/M4/M5/ENODEV 细分族与 exp40 M0/M6 红控不重复搬运:
   exp41 单变量只细分 C5=3 族,其余判读逐字复用 exp40(已有
   test_y35a_exp40_gates.py 57 页锁),重复造页只增维护面。
2. 无草案哨兵与 pending 态:exp40 母本 G4 期前缀 PENDING-CI 用哨兵
   0000000000000040;exp41 前缀已实测回填,生而 final,生成器拒绝
   30B/exp40 前缀,--prefix 自定义值标 custom(仅诊断用)。
3. 母本 10-m1-register-hang-3(C5=3 四零→M1-REGISTER-HANG)在 exp41
   键下语义即「仪器未生效」rc3,由 30-neg-sr-not-effective 承接,
   不再作为 rc0 保留族页。
4. 母本 12-m1-gap-segment-a 在 exp41 键下按 DESIGN 行8 映射
   REGISTRATION-PASSED,由 09 承接。
5. panic 红控页(母本 51)不搬运:panic 检测属 exp40 M0-2 共享路径,
   exp41 判读序在其之前仅插仪器未生效/四槽合法两层,母本锁已覆盖;
   如需 exp41 键下 panic 锁,集成时可在契约测试加 in-memory 注入用例。
6. 字节模板换 exp40 捕获(母本用 exp-31 捕获),sha 单点钉死 fail-closed。
7. probe-matrix.tsv 照母本一并产出(任务清单未列,结构对齐母本)。
8. 登记不可实构页一枚:10-sr-row9-d0-zero-defensive(勘误注3 结构性
   不可达,DESIGN 保留作防御条目),hygiene F7 锁其必违反、且违反集
   恰等于登记集(母本 IMPOSSIBLE_REGISTERED 纪律同型)。
9. 生成器/契约草案设 sys.dont_write_bytecode=True:向真仓 import
   母本与解码器时不在真仓留新 .pyc,只读约束贯彻到字节码缓存层。

## 文件

- `*.bin` 31 页;`expected.tsv` 列=page/exp_rc/primary_token/aux_or_note/prefix_state(照母本)
- `probe-matrix.json` 行结构照母本(page/rc/branch/sha256/size/page_prefix/note/prefix_state)
- `SHA256SUMS` 逐件实算(gen 脚本落盘时计算)
- 生成器:`../scripts/gen_probe_pages_exp41.py`(--check 交叉核验 0 失败)
- 契约草案:`../scripts/test_y35a_exp41_probe_contract.py`(STAGING-DRAFT)
- selftest:`../scripts/selftest_exp41.py`(31 pass / 0 fail)
- RED 锚:`../scripts/decoder_pre_exp41_red_anchor.py`(去 exp41 段的
  修前解码器副本;selftest rc1 行为红,契约草案 58 failed 行为红,无 ImportError)