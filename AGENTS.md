# NovaCLR 工作指南

NovaCLR 是独立的可嵌入运行时，唯一兼容目标为 .NET 10 BCL 与 C# 14。采用 C++17、CMake 和版本化 C ABI。单内核静态库只公开 ncr_query。按 [C ABI](docs/contracts/ABI.md) 协商表前缀。R6 静态包、R7 定时器、R8 定宽值与强根各有条件，不能假设可任意组合。历史八符号及标量结果仅适用于原修订。实施状态查[任务](docs/tasks/TASKS.md)。不要将参考环境的结果写成 NovaCLR 的能力。

## 按任务取上下文

首次接手先读[开发入口](docs/development/START_HERE.md)，按[任务表](docs/tasks/TASKS.md)和[交接](docs/tasks/HANDOFF.md)定位实施单与最近证据。按[追踪矩阵](docs/tasks/TRACEABILITY.md)定位相关行，无需全量加载资料。任务涉及多个目录时分别核对适用的 AGENTS.md。

按[文档质量验收标准](docs/development/documentation-quality.md)确保脱离聊天历史仍然可以独立开发。凡是影响实施或判定的私有上下文，都要写回对应事实来源。交接区分作者自检、隔离复跑和独立接手。不得由检查器通过推断文档层级。

| 要做什么 | 读什么 |
| --- | --- |
| 需求与功能 | [PRD](docs/product/PRD.md) → [规则](docs/domain/business-rules.md) → 对应 DESIGN |
| 扩展、优化或审计 BCL | [原版 IL 决策](docs/adr/0008-bcl-il.md) · [执行路径设计](docs/design/014-bcl-execution.md) · [审计实施单](docs/tasks/054-bcl-audit.md) |
| 写代码、补测试或做代码审查 | [编码规范](docs/development/coding-style.md) · [依赖方向](docs/architecture/dependencies.md) · [审查流程](docs/development/git-workflow.md) |
| 修改 ABI、错误或数据 | [契约](docs/contracts/ABI.md) · [数据](docs/contracts/DATABASE.md) · [开发指南](docs/development/DEVELOPMENT.md) |
| 改内核、依赖或重构 | [架构](docs/architecture/ARCHITECTURE.md) · [ADR](docs/adr/README.md) · [模块约束](docs/architecture/dependencies.md) |
| 修复错误或做验证 | [测试](docs/development/TESTING.md) · [验收集](docs/development/acceptance.md) · [安全边界](docs/development/SECURITY.md) |
| 采集或评审性能 | [操作手册](docs/development/benchmark-suite.md) · [负载定义](docs/development/benchmark-cases.md) · [证据契约](docs/contracts/benchmark.md) |
| 改方法、IR、AOT 或版本选择 | [架构决策](docs/adr/README.md) · [方法契约](docs/contracts/method-routing.md) · [验收](docs/development/acceptance.md) |
| 修改文档体系 | [索引与事实来源](docs/README.md) · [规格流程](docs/development/workflow.md) |

## 工作与约束

1. 核对现有文件、未提交改动和相关测试。先读源码和失败证据，有冲突时标清期望与现状。保留他人改动，按任务范围修改，复用现有实现。
2. 核对需求编号、验收和决策状态。复杂任务先写设计并拆分，重要选型记录 ADR。提案不能当作已批准的限制。Git 分支数量不限。
3. 引擎、LeanCLR 或微软 VM 都不能代替自主执行。保持宿主协议隔离，不引入 Mono BCL。跨 ABI 不暴露 VM 指针，不用样例特判，不随意增加依赖。
4. 先复现问题或明确预期，再实现与补测。记录命令、环境、证据和缺口。只在用户要求时提交或发布。

## 常用命令与完成条件

```powershell
python scripts/check_docs.py
python scripts/check_docs.py --contracts --native
python scripts/check_docs.py --probe --vectors
python scripts/check_docs.py --all
```

MSVC 在 x64 开发环境下给 `--native` 或 `--all` 加 `--toolchain msvc`。单内核独立复验用 `python -B tests/kernel/verify_install.py --toolchain msvc`。MinGW-w64 可给文档声明检查用 `--toolchain gcc`，不替代 MSVC 制品审计。安装和各命令覆盖范围见[开发指南](docs/development/DEVELOPMENT.md)。没有运行时构建入口时不得编造构建结果。验收逐项有证据、相关检查通过、无新增规范问题、变更经过自审才能标记完成。未运行项写明理由和风险。

准备 READY 或 ACTIVE 任务时参考[实施单模板](docs/templates/task-template.md)，写出第一条可执行命令、边界、失败断言和下一次交接。已指定任务缺少说明时，先从代码、已采纳决策和测试补齐，再继续实施。示例见 [TASK-002](docs/tasks/002-context.md)。不要把计划中的构建命令当作已验证的入口。

## 同步清单

需求改 PRD 与验收，规则改 BR 与测试，架构改架构图和 ADR，ABI 改头文件、契约和调用样例，数据改 Schema、样本与迁移说明，事件改事件表，环境变量改配置与无秘密示例，任务改 TASKS 与交接，发布改 CHANGELOG。新增页面更新索引。
