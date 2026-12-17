# 性能证据契约 v1

[数据模型](DATABASE.md) · [JSON Schema](benchmark.schema.json) · [已采集样本](../evidence/benchmark-20261217/reference-a.json) · [回放工具](../../scripts/benchmark.py)

## 文件及边界

一份 UTF-8 JSON 对应一组完整测量，格式号 `format=1`，工作量 `suite=scalar-game-v1`。本格式只接收 `microsoft-dotnet` 与 `jit-tiering-off`，不接受改写执行器名称的报告。它与功能差分的 [CaseRecord](case.schema.json) 各有用途，不向功能验收写入 PASS。归档以原始计数为准，汇总表可重建。

| 层次 | 必需字段 | 校验与含义 |
| --- | --- | --- |
| 组 | format、suite、series_id、created_utc、mode | 生成端使用独立 UUID 和 UTC 时间。smoke 与 reference 的轮数不同 |
| 条件 | runtime、backend、sdk、os、cpu、logical_cpus、host_label | 匿名标签用于区分机器与供电条件。系统枚举信息不一定包含商品型号 |
| 构建 | source_sha256、runner_sha256、dll_sha256、build、launch | 源文件按 Kernels.cs、Program.cs、Reference.csproj 的原始字节以单个 NUL 分隔后求摘要。另两项分别对采集脚本与 DLL 原始字节求摘要 |
| 计划 | seed、rounds、warmups、batches、processes | 固定种子 37，按规定轮数、批次和打乱后的启动顺序校验。processes 长度是轮数 × 5 |
| 进程 | round、run_id、case_id、ops、framework、rid、arch、server_gc、frequency、samples | 轮次从 1 开始，run_id 为逻辑运行 ID。ops 固定为每批操作数，frequency 为每秒计时刻度数，禁止混用环境 |
| 批次 | ticks、bytes、checksum | 正计时刻度、当前线程分配字节非负、返回有符号 i32。前 warmups 个元素只做正确性检查，后 batches 个用于统计 |

## 读取与拒绝

1. Schema 检查必填项、类型、常量及未知字段。[脚本](../../scripts/benchmark.py)进一步检查计划、命令、进程唯一性、批次完整性、环境一致性与每批预期结果。失败拒绝整份报告。
2. 比较要求两份 reference 的组 ID 不同且运行 ID 无交集。除时间、组 ID 和进程明细外，顶层字段完全相同，进程的框架、架构、RID 和时钟频率匹配。[统计规程](../development/benchmark-suite.md)定义告警优先级。
3. 哈希用于标识和比对。离线回放不会从文件外重建 DLL 或证明采集者身份。不同换行符也会改变源码摘要。不得手改 ID、标签或哈希使两组通过。正式归档另附硬件、供电、环境偏差与结果解释。
4. 采集失败保留命令、退出码及脱敏诊断，不填虚构样本。报告写入新路径，禁止覆盖。禁止从 JSON 执行命令，build 和 launch 仅为记录。原始证据随报告保留，临时构建由采集器释放。

## 版本演进

v1 为首版，无需迁移旧表。跨后端实验新增执行器、实际路径、构建修订、目标与依赖摘要、成对组 ID、配对顺序和能力缺失说明。另建格式与正反样例，保留 v1 读取器。不得将历史批次均值转换为逐事件延迟。格式或负载定义变化后以新旧工具分别回放，无法对齐时重测。回滚时恢复旧工具和对应 Schema，保留新数据只读。
