# 落库接线差异(gates 文件)

1. `.github/workflows/unixnu-validation.yml` 的 `Run focused verifier tests` pytest 清单
   在 `tests/test_y35a_page_decoder.py \` 之后插入一行:

       tests/test_y35a_exp30b_gates.py \

   清单 34 → 35。
2. 夹具目录:`tests/fixtures/exp30b-probe-pages/`(69 个 .bin,4.8 MB,
   加 expected.tsv / probe-matrix.json / SHA256SUMS)。若仓库不接受 4.8 MB 夹具,
   退路=门禁只保留内存合成页(边界/顺序/裁决组),矩阵组改读 evidence/ 真页;
   这条要主线程裁。
3. 运行命令:`python -m pytest -q tests/test_y35a_exp30b_gates.py`
   (依赖解码器经 sys.path 相对导入,不再走绝对 /tmp 路径)。
4. rev6.11 三条交叉核对用例现为 expectedFailure:设计落字并改解码器后,
   删掉三处 @unittest.expectedFailure 与类注释,直接翻绿。
