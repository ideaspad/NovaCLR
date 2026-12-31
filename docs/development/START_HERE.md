# 第一次接手 NovaCLR

**当前实施重点**　先查[交接](../tasks/HANDOFF.md)、[实测首拒与设计取舍](../research/r5-cli.md)及[默认 R5 的实施单](../tasks/077-r5-closure.md)。TASK-077 至 079 补齐通用能力并共同支撑 TASK-071。按[任务表](../tasks/TASKS.md)核对全局状态。后续阶段已保留开发包和失败记录，依序重验 R6、R7 和 R8。

评审单内核时，先看[指令、类型与帧的选择](../research/runtime-core.md)，再沿[浅复制的对象、调用与引导边界](../research/runtime-boundaries.md)核对[实物输入](../evidence/corelib-boundaries.md)和[联合验证](kernel-validation.md)。专项提案与实际运行时进度分开，状态见[任务表](../tasks/TASKS.md)。

**开展单内核重构时**，先看[目标架构](../architecture/ARCHITECTURE.md)、[重构范围](../adr/0009-single-kernel.md)和[实施基线](../adr/0020-kernel-baseline.md)。按 [TASK-055](../tasks/055-single-kernel.md) 重建参照与设计判断，从 [TASK-066](../tasks/TASKS.md) 和 [R0 独立安装包](../design/025-kernel-host.md) 核对首个开发单元。

适用于第一次打开仓库的开发者、AI Agent 和代码审查者。只需仓库和任务目标，无需聊天记录。Windows x64 单内核按[宿主 ABI](../contracts/ABI.md)协商表长。没有装载入口的 R0 仍可用于重链验证。历史标量结果见[重构前的设计](../design/013-compatibility.md)。[任务表](../tasks/TASKS.md)是判断实际进度的唯一入口。

## 1. 找到能独立交付的工作

1. 先读[根指令](../../AGENTS.md)，再检查工作区和[交接](../tasks/HANDOFF.md)。确认已有修改与任务的关系，不覆盖别人留下的内容。
2. 有指定任务就查对应编号。没有指定时从[任务表](../tasks/TASKS.md)选择依赖已满足的 READY 任务。没有 READY 时按[交接](../tasks/HANDOFF.md)核对 ACTIVE 的负责人和已完成步骤，选择前置满足且尚未完成的工作，避免重复改同一处。TODO 先补缺失的前置能力或规格，BLOCKED 查具体解除条件。
3. 从任务正文进入实施单，写代码前核对[编码规范](coding-style.md)和所在目录指令，按需查对应设计、契约和测试。无需先通读全库。复验历史标量链路时使用相应修订并阅读 [TASK-003](../tasks/003-loader.md) 和 [TASK-004](../tasks/004-interpreter.md)。
4. 先跑已有检查，记录起始结果。按实施单先建立最小可观察断言，再实现和扩展反例。区分准备期、实现后和发布期的命令。

## 2. 从仓库根复核现场

以下为 Windows PowerShell 的起点。Python 3.11 可跑基础检查。完整环境与安装见[开发指南](DEVELOPMENT.md)。

```powershell
if (Test-Path -LiteralPath .git) {
    git status --short --branch
    git diff --stat
    git diff --cached --stat
} else {
    Get-ChildItem -Force
}
python scripts/check_docs.py
```

- 基础检查应退出 0 并打印 `Docs OK`。若只拿到源码快照，先确认目录与文件清单，Git 状态无法复核时记录来源。
- `python scripts/check_docs.py --native` 只检查公开声明和 C 样例能否编译。`--all` 还包括契约、Benchmark 回放、微软 .NET 与协议向量。两者均不提供自研库链接或运行证据。
- 只缺后续工具时，先完成当前能验证的部分，记录缺项。在 x64 Developer PowerShell 运行 `python -B tests/kernel/verify_install.py --toolchain msvc` 可复验原生库。声明检查按[工具链说明](DEVELOPMENT.md)选择编译器。

## 3. 按工作类型进入

| 目标 | 第一份材料 | 验收依据 |
| --- | --- | --- |
| 扩展或审计 .NET 10 BCL | [TASK-054 实施单](../tasks/054-bcl-audit.md) → [原版 IL 执行设计](../design/014-bcl-execution.md) | 同补丁实现包、实际调用路径、原生边界依据和[共享阻塞清单](../evidence/bcl-blockers.md) |
| 复验上下文静态库 | [TASK-066](../tasks/TASKS.md) 和 [R0 宿主](../design/025-kernel-host.md) | 纯 C 调用方独立链接、诊断、跨线程和旧句柄拒绝 |
| 复核历史 M1 加载或解释执行 | [M1 路径](../product/features/m1.md) → [加载器](../design/003-loader.md) → [解释器](../design/004-interpreter.md) | 释放输入后按签名查找，C01 三个结果和变体，非法输入无副作用 |
| 修改方法身份、IR、AOT 或 DHE | [方法契约](../contracts/method-routing.md) | [逐阶段验证](dhe-validation.md)，不能只看最终数值 |
| 扩展 GC 或线程 | [精确根](../design/006-gc.md) → [执行权](../design/009-threads.md) | 唯一强根、回收、异常与关闭顺序 |
| 排查跑分或复现旧结论 | [基准手册](benchmark-suite.md) | 先对齐执行主体和工作量，再复核样本 |
| 修复已有缺陷 | [排障](../operations/troubleshooting.md) → [验收](acceptance.md) | 先保留失败输入，修复后同输入通过，邻近路径无回退 |
| 改需求或接口 | [规格流程](workflow.md) → [追踪矩阵](../tasks/TRACEABILITY.md) | 同步调用方、正反例、兼容影响与状态 |

## 4. 哪些事情可以自行决定

| 现场 | 行动 |
| --- | --- |
| 内部文件名、局部算法、容器布局未指定 | 遵循[编码规范](coding-style.md)和[依赖方向](../architecture/dependencies.md)，实现最小可测方案，记录原因 |
| 设计目标与当前实现不同 | 先看任务状态和已采纳决策，用测试固定期望与现状。不能把未实现的目标当作已存在接口 |
| 头文件和文字描述冲突 | 头文件定义现有签名，契约定义语义。先定位冲突，保留现有调用者，明确变更影响后同步更新 |
| 选择会改变已接受的 ABI、对象布局、项目范围或外部行为 | 查对应 ADR、用户要求和测试，记录不可兼容点。只有必须由负责人取舍且现有资料无法裁决时，列出选项与影响，继续独立部分 |
| 依赖未到或工具不可用 | 写明具体缺件、已尝试的复现、影响及解除方法。不可把未运行记成通过 |

## 5. 任务什么程度才可以交给下一人

依据[文档质量验收标准](documentation-quality.md)，**READY** 要求一位未参与讨论的开发者能只凭[实施单模板](../templates/task-template.md)对应的内容回答下列问题。可以引用权威契约，不需要复制另一套规则。

- 做完后调用方能多做什么？本轮明确不做什么？
- 前置能力在哪里，怎样验证它确实存在？缺少哪个工具才会影响哪一步？
- 从哪些文件或符号入手，哪些要新建，哪些不能改？数据由谁拥有？
- 如何准备输入、观察初始失败、逐步实现？第一条验证命令现在能运行吗？
- 正常、边界、失败与恢复分别看到什么？错误码、输出、状态和副作用如何检查？
- 另一人如何在干净目录重复验证？需保留何种证据？失败怎样撤回本轮修改？
- 完成后谁接手、消费什么、哪些仍未验证？

**DONE** 要求实现与验收对应，逐项交付证据，必要检查通过。实现后应把计划命令替换为已验证命令。更新[任务表](../tasks/TASKS.md)、[验收目录](acceptance.md)及[交接](../tasks/HANDOFF.md)。未达成的必验项必须保留原状态或说明阻塞。范围外的平台和计划明确列为未测。

## 6. 独立复核

审查者只看任务号和仓库，按实施单还原目标、前置、第一条命令和失败预期。实施前能准确指出将触及的模块、首个测试及停止条件，实施后能在干净目录复跑正例和至少一个拒绝用例。凡是仍需原作者解释的关键事实，就补到对应契约、实施单或环境指南。新任务进入 READY 前用同样的方法检查。

独立抽验只提供仓库和任务号，按[抽验步骤与失败处理](documentation-quality.md)记录执行者是否参与过原工作。自己换目录复跑时如实标注。未获得实现授权时只做复核。

结构检查能发现断链、缺段和追踪脱节。只有实际重放才证明命令可执行。交付记录用[交接模板](../templates/handoff-template.md)，明确列出未测项和下一条能执行的动作。
