# 文档整改验证记录

2026-12-17 · Windows x64 · [检查器](../../scripts/check_docs.py) · [测试规程](../development/TESTING.md)

## 正向检查

在项目根目录运行 `python scripts/check_docs.py --all`。工具为 Python 3.11.0、jsonschema 4.26.0、PyYAML 6.0.3、GCC/G++ 15.1.0、.NET SDK 10.0.302 和 Microsoft.NETCore.App 10.0.10。

| 检查 | 本轮观察 | 结论 |
| --- | --- | --- |
| 本地资料 | Markdown 入口、链接、表格、设计 12 节、ADR 状态、10 条需求追踪和反向引用 | PASS |
| 数据契约 | JSON Schema 定义、OpenAPI 类型引用、2 个有效样本与 6 个预期拒绝 | PASS |
| C 头与调用方 | 7 项声明和说明表一致，C11 与 C++17 在警告视作错误下通过编译期检查 | PASS |
| 微软参考 | 临时目录编译 `net10.0`，六行依次为 0、4、10、10、0、7 | PASS |
| 游戏协议 | 四步均为 64 B 输入、128 B 输出，重新计算完整 SHA-256 并与表格前缀比对 | PASS |

## 参考制品复现

首次多次隔离构建的输出值一致，DLL 内容哈希却随临时目录变化。为 Probe 启用确定性编译并将源目录映射到 `/_/Probe` 后，在两个不同临时目录分别执行 `python scripts/check_docs.py --probe`，输出与 DLL SHA-256 均相同。

`623b210fa1e343065ec77921d530849d398e3bf6e51aff3db7f9dd2d6c014639`

该哈希只适用于本次源码与工具链组合。换平台、SDK 或输入后重新记录，不将它设为跨版本常量。

## 检查器负例

在临时副本逐项改变一处输入，每次恢复后再测下一项。以下 7 个负例均得到非零退出及对应诊断。没有改变工作区原件。

| 注入差异 | 被捕获的信号 |
| --- | --- |
| 项目入口指向不存在的文件 | 缺失的文件名 |
| 追踪行换成另一条 BR | 设计与矩阵不匹配 |
| 任务正文指向错误 DESIGN | 反向引用不一致 |
| 契约表更改 create 名称 | 声明和表不匹配 |
| 第一步哈希换为全零前缀 | 向量不匹配 |
| 参考输出首项预期改为 1 | 六行比较失败 |
| 子进程不提供 dotnet 搜索路径 | 失败退出，不会将缺失工具记为通过 |

## 边界

未运行 NovaCLR、LeanCLR、原生库链接、真实引擎、浏览器、设备或远端 CI。未批量验证外网可用性、渲染 Mermaid 图或做完整 OpenAPI 认证。此次没有任何 SDK 发布。后续进度按[任务表](TASKS.md)更新。

## 同日追加 · TASK-011 基准验证

新增[参考基准归档](../evidence/benchmark-20261217/report.md)后，再次执行 `python scripts/check_docs.py --all`。本地页面与链接、11 条追踪、功能及性能证据契约、C/C++ 声明、微软参考和协议向量全部通过。`python -B tests/test_benchmark.py` 通过 12 项。归档内的采集脚本和参考项目源码摘要与工作区原始字节一致。

分别执行 verify 和 compare，重建五项测量，未触发漂移告警。在临时 JSON 副本增加 BM-002 首批校验和，verify 以 1 拒收。恢复校验和后将该进程最后一个正式批改为 1 个时钟刻度，compare 对该项返回 REMEASURE 并退出 3。向已有路径执行 reference 被拒绝，退出 1，原内容不变。异常注入未修改归档。

本次实时采样仅使用微软 .NET。后续自研执行器和外部对照仍需按[阶段用例](../development/benchmark-cases.md)单独完成。
