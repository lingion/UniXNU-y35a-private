# 本机加速编译运行契约

## 目标

本文件规定用户授权后的本机 UniXNU 加速编译边界。它不改变 GitHub Actions 的正式证据地位，也不自动授权设备。

## 固定输出根

所有本机编译临时目录、日志、中间物和最终产物必须在：

```text
/Volumes/Mobile/UniXNU-build/
```

推荐每次 run 使用唯一 UTC 目录：

```text
/Volumes/Mobile/UniXNU-build/runs/<UTC-run-id>/
```

禁止把最终产物写入仓库工作树、`/tmp`、Desktop 或系统盘。

## 强制元数据

每次 run 需要保存：

- `source-commit.txt`
- `manifest-sha256.txt`
- `command.txt`
- `environment.txt`
- `stdout.log`
- `stderr.log`
- `provenance.json`
- `artifacts.json`

`provenance.json` 必须包含：

```json
{
  "local_only_diagnostic": true,
  "ci_evidence": false,
  "device_run_allowed": false
}
```

每个最终产物必须记录路径、大小和 SHA-256。

## 证据规则

本机成功只能说明本机输入在本机工具链下完成了一个诊断构建。它不能替代：

- Actions source gate
- Actions linked gate
- Actions package gate
- Actions probe gate
- D1/D2/D3 runtime evidence

## 安全规则

- 不写 GPT、分区、RPMB、eFuse、QFPROM 或防回滚计数。
- 设备操作仍需要独立 RUN-PLAN 和 G0。
- 不覆盖已有备份、LKG、raw、账本或 CI 输入。
- 构建失败时保存日志和 provenance，不伪造成功状态。
