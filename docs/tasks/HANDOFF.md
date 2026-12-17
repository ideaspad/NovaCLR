# 开发交接 · 2026-12-17

[当前进度](TASKS.md) · [全量导航](../README.md) · [任务追踪](TRACEABILITY.md)

## 接手第一步

在仓库根核对 `git status --short --branch`，无 Git 元数据的快照改查文件清单。然后运行 `python scripts/check_docs.py --native`，再按 [TASK-002 实施单](002-context.md)编译[上下文样例](../examples/context_consumer.c)并核对四个待链接符号。声明检查应成功。初始现场没有根 CMakeLists.txt 和 NovaCLR 库，首项实现是独立建库和四个接口。若现场已经变化，先复核现有测试。后续完整 DLL 消费者依赖 TASK-003 和 TASK-004。

本轮以 d96a817 为调研起点。移交时使用包含本页、实施单、参考实验及样例的完整修订，记录实际检出的提交号。仅检出 d96a817 会缺少这些新增资料。复验无需先前的临时构建目录。

## 本次目标与结果

本轮按[文档质量验收标准](../development/documentation-quality.md)核对接手入口。见[验证记录](verification.md)的文档质量验收部分。目前仅有作者复跑证据。下一位接手 TASK-002 时请从仓库和任务号开始，按[交接模板](../templates/handoff-template.md)记录起点、改动、正反例及任何需额外解释的地方。

已将早期研究与设计迁移至分层文档，保留原编号链接，建立 C ABI 草案、证据 Schema、可重建的参考样例和检查工具。已确定独立项目、面向 .NET 10 / C# 14 的单一技术路线和 LeanCLR 对标。Git 分支按需要使用。[ADR-0004 至 ADR-0007](../adr/README.md) 已采纳。C++17、CMake、共享寄存器 IR、精确根和方法版本均为研发约束。

TASK-011 已完成微软参考基准。见[操作手册](../development/benchmark-suite.md)与[复测报告](../evidence/benchmark-20261217/report.md)。`python -B tests/test_benchmark.py` 离线验证历史样本。新采样需单独执行，日常检查只做回放。TASK-004 内 C01 通过后扩展证据格式并接入 BM-101，不要把参考程序改名为自研后端。

新增[轻量 CLR 报告复核](../research/dhe-review.md)及[独立实验](../research/dhe-experiments.md)。四份真实 DLL 和 Node Wasm 样本已验证。P1 从[模块内定位与方法身份](../contracts/method-routing.md)开始，C02 再记录调用边。P4 的 TASK-012 包含[分项验收](../development/dhe-validation.md)与 BM-402。NovaCLR 尚未执行这些用例，没有开放差分部署、运行中更新或新公共 API。

## 接手顺序

1. 下一项仍是 TASK-002。核对 C++17 与 CMake 的独立建库边界、[上下文设计](../design/002-host.md)、[状态机](../domain/state-machines.md)与[头文件](../contracts/novaclr.h)。
2. 复跑 `python scripts/check_docs.py --all`。在真正开始实现时先建独立库和最小 C 调用方，验证创建、错误查询、销毁和旧句柄拒绝。把实际构建与测试命令写回开发指南。
3. TASK-003 完成加载和签名后，TASK-004 再按 C01 分支样例建立自主解释链。不要执行整个 Main 来替代选定入口。

## 证据与限制

本轮检查项、命令与结果见[验证记录](verification.md)。没有 NovaCLR 运行库、真实符号链接、LeanCLR 运行结果、移动设备测试或 SDK 发布。上游研究固定提交见[对标报告](../research/leanclr.md)，临时研究目录无需随项目复制。当前缺口见[债务表](TECH_DEBT.md)。

下一次更新只记录本次变化、关键路径、命令和剩余问题，任务勾选仍以 TASKS 为准。
