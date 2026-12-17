# 开发交接 · 2026-12-17

[当前进度](TASKS.md) · [全量导航](../README.md) · [任务追踪](TRACEABILITY.md)

## 本次目标与结果

已将早期研究与设计迁移至分层文档，保留原编号链接，建立 C ABI 草案、证据 Schema、可重建的参考样例和检查工具。已确定独立项目、面向 .NET 10 / C# 14 的单一技术路线和 LeanCLR 对标。Git 分支按需要使用。编程语言与执行架构提案状态见[决策表](../adr/README.md)。

TASK-011 已完成微软参考基准。见[操作手册](../development/benchmark-suite.md)与[复测报告](../evidence/benchmark-20261217/report.md)。`python -B tests/test_benchmark.py` 离线验证历史样本。新采样需单独执行，日常检查只做回放。TASK-004 通过后先扩展证据格式并接入 BM-101，不要把参考程序改名为自研后端。

## 接手顺序

1. 先核对 TASK-002、[上下文设计](../design/002-host.md)、[状态机](../domain/state-machines.md)与[头文件](../contracts/novaclr.h)。
2. 复跑 `python scripts/check_docs.py --all`。在真正开始实现时先建独立库和最小 C 调用方，验证创建、错误查询、销毁和旧句柄拒绝。把实际构建与测试命令写回开发指南。
3. TASK-003 完成加载和签名后，TASK-004 再按 C01 分支样例建立自主解释链。不要执行整个 Main 来替代选定入口。

## 证据与限制

本轮检查项、命令与结果见[验证记录](verification.md)。没有 NovaCLR 运行库、真实符号链接、LeanCLR 运行结果、移动设备测试或 SDK 发布。上游研究固定提交见[对标报告](../research/leanclr.md)，临时研究目录无需随项目复制。工作区起始未初始化 Git，未创建仓库或提交。当前缺口见[债务表](TECH_DEBT.md)。

下一次更新只记录本次变化、关键路径、命令和剩余问题，任务勾选仍以 TASKS 为准。
