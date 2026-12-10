# probe-pages

exp-30b PROBE-GATE 合成页矩阵草稿区。只读产物,仓库零写入。当前口径 rev6.10,页数 69。

先读 `../probe-gate-matrix.md`(矩阵结论、红基准、残余冲突登记)。

- `gen_probe_pages.py` — 生成器。`--check` 只自检落盘前谓词;`--prefix <16hex>` 用真实 30b 内核前缀重生成。
- `*.bin` — 69 页,页长 69632 B。
- `probe-matrix.tsv` / `probe-matrix.json` — 每页期望 rc、期望分支注记、实算比值、sha256、prefix 状态、note。
- `SHA256SUMS` — 69 行,已逐行复算判等。
- `red-baseline.tsv` — 现行解码器逐页 rc 与 status,红侧基准。
- `table.md` — 机器生成的对照表。
- `expected.tsv` — 69 行契约期望表:rc、primary token、aux/注记、prefix 状态。搬库素材。

契约核对(接现行解码器工作区版本,只读):

```
python3 -I ../contract/check_68.py --json ../contract/contract-delta.json
python3 -I ../contract/test_probe_gate_68.py
```

现跑 69 页 rc 与 primary token 全对(mismatch 0),契约测试 5 组全绿,门禁草稿 27 组全绿(rev6.10 口径)。20 页载荷补 0xBD=2、55 页期望改 UNLISTED、新增 73 页单零豁免 C5 正例;生成器谓词已加顺序排他。

重生成:

```
python3 -I gen_probe_pages.py --prefix <16hex>
python3 -I gen_probe_pages.py --check
```

全部 30b 页的 prefix 为占位 `0000000000000000`(`prefix_state=pending`);真实前缀回填前,30b 正例期望不可执行,gate 记绿条件未成立。回填后一条命令重生成,页字节与 sha 全部更换。

载荷口径(rev6.5/6.6):16 槽,`0xC3` 存等待入口 `0x86` 基值+1(每次 wait 覆盖,辅助量),`0xC4` 存 `0x69` 同拍 write-once 基值+1(复制已偏置值);判据速率一律 `rate_window=(0x69-(0xC4-1))/1s`;`rate_storm=0x69/1s` 只作标注输出。读回零即缺失;`0x69=0` 短 boot 时 rate 无定义。

分支列中 `RC3-*` 是矩阵注记(rc 层结构分类),非解码器 token。claim 页 token 只取 run plan Rulings 16 冻结表:C1、C1-M、C2、C2-NA、C3、C4、C5-DISAPPEARED、C5-DURATION-SHORTENED、C6-LONG-SLEEP、C6-NOT-LONG-SLEEP、C6-MIDBAND、INCONCLUSIVE-SAMPLE、INCONCLUSIVE-ATTRIBUTION、INCONCLUSIVE-SHORT-BOOT、INCONCLUSIVE-UNLISTED、RESERVED_SLOT_VIOLATION。