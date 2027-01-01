# 需求到验收追踪

[产品需求](../product/PRD.md) · [不变量](../domain/business-rules.md) · [任务状态](TASKS.md) · [用例目录](../development/acceptance.md)

每行指向同一能力的权威定义。ADR 列表示主决策。决策状态见[决策索引](../adr/README.md)，完成范围见[任务表](TASKS.md)。TASK-000 是文档治理任务，无运行时能力声明。

R5 的 [TEST-078 判空和实际解引用](../development/acceptance.md)同时依赖 [ADR-0029](../adr/0029-call-obligations.md) 的全部入口验证和 [ADR-0030](../adr/0030-cli-summaries.md) 的借用摘要。按[同源命令](077-r5-closure.md)关联至 [TEST-071 联验记录](../evidence/kernel-r5.md)，两类输入分开计数。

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
| [REQ-013](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-013](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-013](TASKS.md) | [TEST-013](../development/acceptance.md) |
| [REQ-014](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-014](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-014](TASKS.md) | [TEST-014](../development/acceptance.md) |
| [REQ-015](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-015](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-015](TASKS.md) | [TEST-015](../development/acceptance.md) |
| [REQ-016](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-016](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-016](TASKS.md) | [TEST-016](../development/acceptance.md) |
| [REQ-017](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-017](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-017](TASKS.md) | [TEST-017](../development/acceptance.md) |
| [REQ-018](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-018](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-018](TASKS.md) | [TEST-018](../development/acceptance.md) |
| [REQ-019](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-019](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-019](TASKS.md) | [TEST-019](../development/acceptance.md) |
| [REQ-020](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-020](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-020](TASKS.md) | [TEST-020](../development/acceptance.md) |
| [REQ-021](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-021](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-021](TASKS.md) | [TEST-021](../development/acceptance.md) |
| [REQ-022](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-022](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-022](TASKS.md) | [TEST-022](../development/acceptance.md) |
| [REQ-023](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-023](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-023](TASKS.md) | [TEST-023](../development/acceptance.md) |
| [REQ-024](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-024](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-024](TASKS.md) | [TEST-024](../development/acceptance.md) |
| [REQ-025](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-025](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-025](TASKS.md) | [TEST-025](../development/acceptance.md) |
| [REQ-026](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-026](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-026](TASKS.md) | [TEST-026](../development/acceptance.md) |
| [REQ-027](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-027](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-027](TASKS.md) | [TEST-027](../development/acceptance.md) |
| [REQ-028](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-028](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-028](TASKS.md) | [TEST-028](../development/acceptance.md) |
| [REQ-029](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-029](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-029](TASKS.md) | [TEST-029](../development/acceptance.md) |
| [REQ-030](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-030](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-030](TASKS.md) | [TEST-030](../development/acceptance.md) |
| [REQ-031](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-031](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-031](TASKS.md) | [TEST-031](../development/acceptance.md) |
| [REQ-032](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-032](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-032](TASKS.md) | [TEST-032](../development/acceptance.md) |
| [REQ-033](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-033](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-033](TASKS.md) | [TEST-033](../development/acceptance.md) |
| [REQ-034](../product/PRD.md) | [ADR-0033](../adr/0033-simd-software.md) | [BR-034](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-034](TASKS.md) | [TEST-034](../development/acceptance.md) |
| [REQ-035](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-035](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-035](TASKS.md) | [TEST-035](../development/acceptance.md) |
| [REQ-036](../product/PRD.md) | [ADR-0034](../adr/0034-r9-resources.md) | [BR-036](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-036](TASKS.md) | [TEST-036](../development/acceptance.md) |
| [REQ-037](../product/PRD.md) | [ADR-0035](../adr/0035-r9-platform-sync.md) | [BR-037](../domain/business-rules.md) | [DESIGN-037 R9 受控平台与同步服务](../design/037-r9-platform-sync.md) | [TASK-037](TASKS.md) | [TEST-037](../development/acceptance.md) |
| [REQ-038](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-038](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-038](TASKS.md) | [TEST-038](../development/acceptance.md) |
| [REQ-039](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-039](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-039](TASKS.md) | [TEST-039](../development/acceptance.md) |
| [REQ-040](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-040](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-040](TASKS.md) | [TEST-040](../development/acceptance.md) |
| [REQ-041](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-041](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-041](TASKS.md) | [TEST-041](../development/acceptance.md) |
| [REQ-042](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-042](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-042](TASKS.md) | [TEST-042](../development/acceptance.md) |
| [REQ-043](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-043](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-043](TASKS.md) | [TEST-043](../development/acceptance.md) |
| [REQ-044](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-044](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-044](TASKS.md) | [TEST-044](../development/acceptance.md) |
| [REQ-045](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-045](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-045](TASKS.md) | [TEST-045](../development/acceptance.md) |
| [REQ-046](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-046](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-046](TASKS.md) | [TEST-046](../development/acceptance.md) |
| [REQ-047](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-047](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-047](TASKS.md) | [TEST-047](../development/acceptance.md) |
| [REQ-048](../product/PRD.md) | [ADR-0035](../adr/0035-r9-platform-sync.md) | [BR-048](../domain/business-rules.md) | [DESIGN-037 R9 受控平台与同步服务](../design/037-r9-platform-sync.md) | [TASK-048](TASKS.md) | [TEST-048](../development/acceptance.md) |
| [REQ-049](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-049](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-049](TASKS.md) | [TEST-049](../development/acceptance.md) |
| [REQ-050](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-050](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-050](TASKS.md) | [TEST-050](../development/acceptance.md) |
| [REQ-051](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-051](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-051](TASKS.md) | [TEST-051](../development/acceptance.md) |
| [REQ-052](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-052](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-052](TASKS.md) | [TEST-052](../development/acceptance.md) |
| [REQ-053](../product/PRD.md) | [ADR-0002](../adr/0002-net10.md) | [BR-053](../domain/business-rules.md) | [DESIGN-013 兼容性](../design/013-compatibility.md) | [TASK-053](TASKS.md) | [TEST-053](../development/acceptance.md) |
| [REQ-054](../product/PRD.md) | [ADR-0008](../adr/0008-bcl-il.md) | [BR-054](../domain/business-rules.md) | [DESIGN-014 原版 IL 与审计](../design/014-bcl-execution.md) | [TASK-054](TASKS.md) | [TEST-054](../development/acceptance.md) |
| [REQ-055](../product/PRD.md) | [ADR-0009](../adr/0009-single-kernel.md) | [BR-055](../domain/business-rules.md) | [DESIGN-015 单内核](../design/015-single-kernel.md) | [TASK-055](TASKS.md) | [TEST-055](../development/acceptance.md) |
| [REQ-056](../product/PRD.md) | [ADR-0010](../adr/0010-method-preparation.md) | [BR-056](../domain/business-rules.md) | [DESIGN-015 单内核](../design/015-single-kernel.md) | [TASK-056](TASKS.md) | [TEST-056](../development/acceptance.md) |
| [REQ-057](../product/PRD.md) | [ADR-0011](../adr/0011-slot-interpreter.md) | [BR-057](../domain/business-rules.md) | [DESIGN-016](../design/016-slot-interpreter.md) | [TASK-057](TASKS.md) | [TEST-057](../development/acceptance.md) |
| [REQ-058](../product/PRD.md) | [ADR-0012](../adr/0012-type-system.md) | [BR-058](../domain/business-rules.md) | [DESIGN-017](../design/017-type-system.md) | [TASK-058](TASKS.md) | [TEST-058](../development/acceptance.md) |
| [REQ-059](../product/PRD.md) | [ADR-0013](../adr/0013-frame-roots.md) | [BR-059](../domain/business-rules.md) | [DESIGN-018](../design/018-frame-roots.md) | [TASK-059](TASKS.md) | [TEST-059](../development/acceptance.md) |
| [REQ-060](../product/PRD.md) | [ADR-0014](../adr/0014-object-model.md) | [BR-060](../domain/business-rules.md) | [DESIGN-019](../design/019-object-model.md) | [TASK-060](TASKS.md) | [TEST-060](../development/acceptance.md) |
| [REQ-061](../product/PRD.md) | [ADR-0015](../adr/0015-managed-abi.md) | [BR-061](../domain/business-rules.md) | [DESIGN-020](../design/020-managed-abi.md) | [TASK-061](TASKS.md) | [TEST-061](../development/acceptance.md) |
| [REQ-062](../product/PRD.md) | [ADR-0016](../adr/0016-corelib-bootstrap.md) | [BR-062](../domain/business-rules.md) | [DESIGN-021](../design/021-corelib-bootstrap.md) | [TASK-062](TASKS.md) | [TEST-062](../development/acceptance.md) |
| [REQ-063](../product/PRD.md) | [ADR-0017](../adr/0017-runtime-capabilities.md) | [BR-063](../domain/business-rules.md) | [DESIGN-022](../design/022-runtime-capabilities.md) | [TASK-063](TASKS.md) | [TEST-063](../development/acceptance.md) |
| [REQ-064](../product/PRD.md) | [ADR-0018](../adr/0018-managed-memory.md) | [BR-064](../domain/business-rules.md) | [DESIGN-023](../design/023-managed-memory.md) | [TASK-064](TASKS.md) | [TEST-064](../development/acceptance.md) |
| [REQ-065](../product/PRD.md) | [ADR-0019](../adr/0019-host-lifecycle.md) | [BR-065](../domain/business-rules.md) | [DESIGN-024](../design/024-host-lifecycle.md) | [TASK-065](TASKS.md) | [TEST-065](../development/acceptance.md) |
| [REQ-066](../product/PRD.md) | [ADR-0020](../adr/0020-kernel-baseline.md) | [BR-066](../domain/business-rules.md) | [DESIGN-025](../design/025-kernel-host.md) | [TASK-066](TASKS.md) | [TEST-066](../development/acceptance.md) |
| [REQ-067](../product/PRD.md) | [ADR-0021](../adr/0021-scalar-entry.md) | [BR-067](../domain/business-rules.md) | [DESIGN-026](../design/026-scalar-entry.md) | [TASK-067](TASKS.md) | [TEST-067](../development/acceptance.md) |
| [REQ-068](../product/PRD.md) | [ADR-0022](../adr/0022-closed-calls.md) | [BR-068](../domain/business-rules.md) | [DESIGN-026](../design/026-scalar-entry.md) | [TASK-068](TASKS.md) | [TEST-068](../development/acceptance.md) |
| [REQ-069](../product/PRD.md) | [ADR-0023](../adr/0023-managed-execution.md) | [BR-069](../domain/business-rules.md) | [DESIGN-027](../design/027-managed-execution.md) | [TASK-069](TASKS.md) | [TEST-069](../development/acceptance.md) |
| [REQ-070](../product/PRD.md) | [ADR-0023](../adr/0023-managed-execution.md) | [BR-070](../domain/business-rules.md) | [DESIGN-027](../design/027-managed-execution.md) | [TASK-070](TASKS.md) | [TEST-070](../development/acceptance.md) |
| [REQ-071](../product/PRD.md) | [ADR-0023](../adr/0023-managed-execution.md) | [BR-071](../domain/business-rules.md) | [DESIGN-027](../design/027-managed-execution.md) | [TASK-071](TASKS.md) | [TEST-071](../development/acceptance.md) |
| [REQ-072](../product/PRD.md) | [ADR-0024](../adr/0024-static-aot.md) | [BR-072](../domain/business-rules.md) | [DESIGN-028](../design/028-static-aot.md) | [TASK-072](TASKS.md) | [TEST-072](../development/acceptance.md) |
| [REQ-073](../product/PRD.md) | [ADR-0025](../adr/0025-cooperative-gc.md) | [BR-073](../domain/business-rules.md) | [DESIGN-029](../design/029-cooperative-gc.md) | [TASK-073](TASKS.md) | [TEST-073](../development/acceptance.md) |
| [REQ-074](../product/PRD.md) | [ADR-0026](../adr/0026-release-evidence.md) | [BR-074](../domain/business-rules.md) | [DESIGN-030](../design/030-release-evidence.md) | [TASK-074](TASKS.md) | [TEST-074](../development/acceptance.md) |
| [REQ-075](../product/PRD.md) | [ADR-0027](../adr/0027-host-values.md) | [BR-075](../domain/business-rules.md) | [DESIGN-031](../design/031-host-values.md) | [TASK-075](TASKS.md) | [TEST-075](../development/acceptance.md) |
| [REQ-076](../product/PRD.md) | [ADR-0028](../adr/0028-target-execution.md) | [BR-076](../domain/business-rules.md) | [DESIGN-032](../design/032-target-execution.md) | [TASK-076](TASKS.md) | [TEST-076](../development/acceptance.md) |
| [REQ-077](../product/PRD.md) | [ADR-0029](../adr/0029-call-obligations.md) | [BR-077](../domain/business-rules.md) | [DESIGN-033](../design/033-call-obligations.md) | [TASK-077](TASKS.md) | [TEST-077](../development/acceptance.md) |
| [REQ-078](../product/PRD.md) | [ADR-0030](../adr/0030-cli-summaries.md) | [BR-078](../domain/business-rules.md) | [DESIGN-034](../design/034-cli-summaries.md) | [TASK-078](TASKS.md) | [TEST-078](../development/acceptance.md) |
| [REQ-079](../product/PRD.md) | [ADR-0031](../adr/0031-runtime-boundaries.md) | [BR-079](../domain/business-rules.md) | [DESIGN-035](../design/035-runtime-boundaries.md) | [TASK-079](TASKS.md) | [TEST-079](../development/acceptance.md) |
| [REQ-080](../product/PRD.md) | [ADR-0032](../adr/0032-finalization.md) | [BR-080](../domain/business-rules.md) | [DESIGN-036](../design/036-weak-lifetime.md) | [TASK-080](TASKS.md) | [TEST-080](../development/acceptance.md) |

## REQ-012 的阶段依赖

下表只描述先后关系，不复制任务状态。每一项均回到上表的对应设计与验收。具体动作见[分项验收手册](../development/dhe-validation.md)。

| 阶段 | 前置任务 | 向下游提供的证据 |
| --- | --- | --- |
| P1 | TASK-003、TASK-004 | 方法定位、完整符号、调用点、无优化参照 |
| P2/P3 | TASK-005、TASK-006、TASK-007 | 布局及引用图、实例、内部引用和展开条件 |
| P4 | TASK-008、TASK-011 | 链接后依赖、双向桥、实际路径及可复测的统计方法 |
| P4 → P6 | TASK-012 → TASK-010 | 分目标实验与成本结论。只有拟声明差分能力的制品需要差分发布验收 |
