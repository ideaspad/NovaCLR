# 需求到验收追踪

[产品需求](../product/PRD.md) · [不变量](../domain/business-rules.md) · [任务状态](TASKS.md) · [用例目录](../development/acceptance.md)

每行指向同一能力的权威定义。ADR 列表示主决策。决策状态见[决策索引](../adr/README.md)，完成范围见[任务表](TASKS.md)。TASK-000 是文档治理任务，无运行时能力声明。

| 需求 | 决策 | 规则 | 设计 | 任务 | 验收 |
| --- | --- | --- | --- | --- | --- |
| [REQ-001](../product/PRD.md) | [ADR-0003](../adr/0003-baseline.md) | [BR-001](../domain/business-rules.md) | [DESIGN-001 参考语料与差分](../design/001-reference.md) | [TASK-001](TASKS.md) | [TEST-001](../development/acceptance.md) |
| [REQ-002](../product/PRD.md) | [ADR-0004](../adr/0004-native-abi.md) | [BR-002](../domain/business-rules.md) | [DESIGN-002 上下文和 C 宿主](../design/002-host.md) | [TASK-002](TASKS.md) | [TEST-002](../development/acceptance.md) |
| [REQ-003](../product/PRD.md) | [ADR-0004](../adr/0004-native-abi.md) | [BR-003](../domain/business-rules.md) | [DESIGN-003 PE 与 CLI 解析](../design/003-loader.md) | [TASK-003](TASKS.md) | [TEST-003](../development/acceptance.md) |
| [REQ-004](../product/PRD.md) | [ADR-0005](../adr/0005-execution.md) | [BR-004](../domain/business-rules.md) | [DESIGN-004 标量校验与解释](../design/004-interpreter.md) | [TASK-004](TASKS.md) | [TEST-004](../development/acceptance.md) |
| [REQ-005](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-005](../domain/business-rules.md) | [DESIGN-005 CoreLib 引导与对象布局](../design/005-corelib.md) | [TASK-005](TASKS.md) | [TEST-005](../development/acceptance.md) |
| [REQ-006](../product/PRD.md) | [ADR-0006](../adr/0006-gc.md) | [BR-006](../domain/business-rules.md) | [DESIGN-006 精确根与回收](../design/006-gc.md) | [TASK-006](TASKS.md) | [TEST-006](../development/acceptance.md) |
| [REQ-007](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-007](../domain/business-rules.md) | [DESIGN-007 泛型、内部引用与异常](../design/007-semantics.md) | [TASK-007](TASKS.md) | [TEST-007](../development/acceptance.md) |
| [REQ-008](../product/PRD.md) | [ADR-0005](../adr/0005-execution.md) | [BR-008](../domain/business-rules.md) | [DESIGN-008 选择性 AOT 与混调](../design/008-aot.md) | [TASK-008](TASKS.md) | [TEST-008](../development/acceptance.md) |
| [REQ-009](../product/PRD.md) | [ADR-0006](../adr/0006-gc.md) | [BR-009](../domain/business-rules.md) | [DESIGN-009 线程协作和执行权](../design/009-threads.md) | [TASK-009](TASKS.md) | [TEST-009](../development/acceptance.md) |
| [REQ-010](../product/PRD.md) | [ADR-0001](../adr/0001-independence.md) | [BR-010](../domain/business-rules.md) | [DESIGN-010 独立分发与证据](../design/010-sdk.md) | [TASK-010](TASKS.md) | [TEST-010](../development/acceptance.md) |
| [REQ-011](../product/PRD.md) | [ADR-0003](../adr/0003-baseline.md) | [BR-011](../domain/business-rules.md) | [DESIGN-011 性能基准](../design/011-benchmark.md) | [TASK-011](TASKS.md) | [TEST-011](../development/acceptance.md) |
| [REQ-012](../product/PRD.md) | [ADR-0007](../adr/0007-method-versions.md) | [BR-012](../domain/business-rules.md) | [DESIGN-012 方法版本与差分执行](../design/012-dhe.md) | [TASK-012](TASKS.md) | [TEST-012](../development/acceptance.md) |

## REQ-012 的阶段依赖

下表只描述先后关系，不复制任务状态。每一项均回到上表的对应设计与验收。具体动作见[分项验收手册](../development/dhe-validation.md)。

| 阶段 | 前置任务 | 向下游提供的证据 |
| --- | --- | --- |
| P1 | TASK-003、TASK-004 | 方法定位、完整符号、调用点、无优化参照 |
| P2/P3 | TASK-005、TASK-006、TASK-007 | 布局及引用图、实例、内部引用和展开条件 |
| P4 | TASK-008、TASK-011 | 链接后依赖、双向桥、实际路径及可复测的统计方法 |
| P4 → P6 | TASK-012 → TASK-010 | 分目标实验与成本结论。只有拟声明差分能力的制品需要差分发布验收 |
