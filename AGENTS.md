# NovaCLR 工作指南

NovaCLR 是独立的可嵌入运行时，唯一兼容目标为 .NET 10 BCL 与 C# 14。当前为设计与参考验证阶段。M1 是标准 DLL 的标量方法独立执行。C++17、CMake 和 C ABI 是拟议方案，实施状态查[任务](docs/tasks/TASKS.md)。不要将参考环境的结果写成 NovaCLR 的能力。

## 按任务取上下文

先读最近的目录指令和[交接](docs/tasks/HANDOFF.md)，按[追踪矩阵](docs/tasks/TRACEABILITY.md)定位相关行，无需全量加载资料。任务涉及多个目录时分别核对适用的 AGENTS.md。

| 要做什么 | 读什么 |
| --- | --- |
| 需求与功能 | [PRD](docs/product/PRD.md) → [规则](docs/domain/business-rules.md) → 对应 DESIGN |
| 修改 ABI、错误或数据 | [契约](docs/contracts/ABI.md) · [数据](docs/contracts/DATABASE.md) · [开发指南](docs/development/DEVELOPMENT.md) |
| 改内核、依赖或重构 | [架构](docs/architecture/ARCHITECTURE.md) · [ADR](docs/adr/README.md) · [模块约束](docs/architecture/dependencies.md) |
| 修复错误或做验证 | [测试](docs/development/TESTING.md) · [验收集](docs/development/acceptance.md) · [安全边界](docs/development/SECURITY.md) |
| 采集或评审性能 | [操作手册](docs/development/benchmark-suite.md) · [负载定义](docs/development/benchmark-cases.md) · [证据契约](docs/contracts/benchmark.md) |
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

安装和各命令覆盖范围见[开发指南](docs/development/DEVELOPMENT.md)。没有运行时构建入口时不得编造构建结果。验收逐项有证据、相关检查通过、无新增规范问题、变更经过自审才能标记完成。未运行项写明理由和风险。

## 同步清单

需求改 PRD 与验收，规则改 BR 与测试，架构改架构图和 ADR，ABI 改头文件、契约和调用样例，数据改 Schema、样本与迁移说明，事件改事件表，环境变量改配置与无秘密示例，任务改 TASKS 与交接，发布改 CHANGELOG。新增页面更新索引。
