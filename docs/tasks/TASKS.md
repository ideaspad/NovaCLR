# 任务状态与实施清单

[交接](HANDOFF.md) · [需求追踪](TRACEABILITY.md) · [路线图](../product/ROADMAP.md) · [债务](TECH_DEBT.md)

**当前里程碑 M1，下一项 TASK-002。** 这里是进度唯一来源。状态为 DONE、ACTIVE、READY、TODO 或 BLOCKED。新任务先查依赖，BLOCKED 需填具体原因。运行时尚未开始，实现工作没有正在进行项。微软参考组已首测，LeanCLR 外部基准见债务表，独立于 M1。

| 编号 | 内容 | 状态 | 依赖 |
| --- | --- | --- | --- |
| TASK-000 | 完整文档与本地检查工具 | DONE | 无 |
| TASK-001 | 参考语料与差分 | DONE | 无 |
| TASK-002 | 上下文和 C 宿主 | READY | 无 |
| TASK-003 | PE 与 CLI 解析 | TODO | TASK-002 |
| TASK-004 | 标量校验与解释 | TODO | TASK-001、TASK-003 |
| TASK-005 | CoreLib 引导与对象布局 | TODO | TASK-004 |
| TASK-006 | 精确根与回收 | TODO | TASK-005 的布局描述 |
| TASK-007 | 泛型、内部引用与异常 | TODO | TASK-006 的 P2 全量回收 |
| TASK-008 | 选择性 AOT 与混调 | TODO | TASK-007 |
| TASK-009 | 线程协作和执行权 | TODO | TASK-006 的 P2 全量回收 |
| TASK-010 | 独立分发与证据 | TODO | TASK-008、TASK-009 |
| TASK-011 | 微软参考基准与证据回放 | DONE | TASK-001 |

## TASK-000 文档治理

- [x] 迁移原有资料、保留链接，建立完整规范与任务图。
- [x] 编写检查工具，复跑声明、Schema、参考输出和游戏字节向量。

证据见[交接](HANDOFF.md)。完成仅覆盖资料与示例。

## TASK-001 参考语料与差分

[REQ-001](../product/PRD.md) · [ADR-0003](../adr/0003-baseline.md) · [BR-001](../domain/business-rules.md) · [DESIGN-001](../design/001-reference.md) · P0

- [x] 固定 SDK
- [x] 构建样例
- [x] 核对六值与主体

验收见 [TEST-001](../development/acceptance.md)。本项完成范围为正向参考值。其他编译环境和外部引擎不计入本项。

## TASK-002 上下文和 C 宿主

[REQ-002](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-002](../domain/business-rules.md) · [DESIGN-002](../design/002-host.md) · P1

- [ ] 建立独立库与构建
- [ ] 实现创建、诊断、销毁
- [ ] 用 C 程序链接并检查句柄

验收见 [TEST-002](../development/acceptance.md)。拟建 src/host、公开头和纯 C 消费测试。导出符号变化需复核 ABI。

## TASK-003 PE 与 CLI 解析

[REQ-003](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-003](../domain/business-rules.md) · [DESIGN-003](../design/003-loader.md) · P1

- [ ] 实现有界视图与节映射
- [ ] 解码元数据与签名
- [ ] 对照方法体并验证拒绝路径

验收见 [TEST-003](../development/acceptance.md)。src/metadata、src/vm 与测试映像。VM 不依赖文件系统路径。

## TASK-004 标量校验与解释

[REQ-004](../product/PRD.md) · [ADR-0005](../adr/0005-execution.md) · [BR-004](../domain/business-rules.md) · [DESIGN-004](../design/004-interpreter.md) · P1

- [ ] 校验块与栈
- [ ] 生成寄存器 IR
- [ ] 执行 C01 与同构方法
- [ ] 加入 C02 静态调用
- [ ] 扩展后端证据格式，C01 通过后接入 BM-101，P1 补 BM-102/103，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-004](../development/acceptance.md)。src/ir、src/interp、runner 和差分测试，保留验证失败位置。

## TASK-005 CoreLib 引导与对象布局

先交付布局与绑定描述供 TASK-006 开始，双方在 P2 联合完成 C03。P5 增量能力不阻塞 P3。

[REQ-005](../product/PRD.md) · [ADR-0002](../adr/0002-net10.md) · [BR-005](../domain/business-rules.md) · [DESIGN-005](../design/005-corelib.md) · P2

- [ ] 锁类库输入
- [ ] 建立类型描述
- [ ] 校验签名与偏移
- [ ] 联合 GC 执行 C03

验收见 [TEST-005](../development/acceptance.md)。src/bcl/net10、类型加载器和构造测试。C03 需与 GC 联合验证。

## TASK-006 精确根与回收

[REQ-006](../product/PRD.md) · [ADR-0006](../adr/0006-gc.md) · [BR-006](../domain/business-rules.md) · [DESIGN-006](../design/006-gc.md) · P2 / P5

- [ ] 登记根与引用图
- [ ] 完成全量回收
- [ ] 联合验证 C03
- [ ] P5 加入增量和回退
- [ ] P2 执行 BM-201/202，P5 增量路径复测 BM-501，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-006](../development/acceptance.md)。src/gc、帧布局、宿主根与 AOT 根图，关联跨线程测试。

## TASK-007 泛型、内部引用与异常

[REQ-007](../product/PRD.md) · [ADR-0002](../adr/0002-net10.md) · [BR-007](../domain/business-rules.md) · [DESIGN-007](../design/007-semantics.md) · P3

- [ ] 增加托管包装器
- [ ] 实现实例与内部引用
- [ ] 扩充 EH 负例
- [ ] 差分
- [ ] 按能力分组执行 BM-301 至 BM-303，复核错误路径，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-007](../development/acceptance.md)。类型系统、GC、验证器、解释器与兼容清单，现有 i32 接口不传数组地址。

## TASK-008 选择性 AOT 与混调

[REQ-008](../product/PRD.md) · [ADR-0005](../adr/0005-execution.md) · [BR-008](../domain/business-rules.md) · [DESIGN-008](../design/008-aot.md) · P4

- [ ] 生成标量入口
- [ ] 双向桥接
- [ ] 根与异常验证
- [ ] 统计真实覆盖和成本
- [ ] BM-401 核对真实命中、回退与代价，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-008](../development/acceptance.md)。tools/aot、调用桥、包清单、性能采样与错误映射。

## TASK-009 线程协作和执行权

[REQ-009](../product/PRD.md) · [ADR-0006](../adr/0006-gc.md) · [BR-009](../domain/business-rules.md) · [DESIGN-009](../design/009-threads.md) · P5

- [ ] 登记与让出
- [ ] 跨线程枚举根
- [ ] 协作暂停
- [ ] 并行冲突与关闭测试
- [ ] BM-502 对照单线程并核对存活根，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-009](../development/acceptance.md)。平台线程、运行时调度、GC 根和生命周期，单线程回归始终保留。

## TASK-010 独立分发与证据

[REQ-010](../product/PRD.md) · [ADR-0001](../adr/0001-independence.md) · [BR-010](../domain/business-rules.md) · [DESIGN-010](../design/010-sdk.md) · P6

- [ ] 组包与许可核对
- [ ] 独立链接
- [ ] 跨版本拒绝
- [ ] 回滚演练
- [ ] BM-601/602 对照完整包、空宿主和批处理，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-010](../development/acceptance.md)。发布工具、配置、变更日志、符号归档和外部消费样例。

## TASK-011 微软参考基准与证据回放

[REQ-011](../product/PRD.md) · [ADR-0003](../adr/0003-baseline.md) · [BR-011](../domain/business-rules.md) · [DESIGN-011](../design/011-benchmark.md) · P0

- [x] 复核上游方法，确定五项工作量的操作单位、输入生成和独立预期。
- [x] 实现参考工程、隔离采集、JSON 契约、校验和比较。
- [x] 完成同机双组复测，归档原始数据与[实测报告](../evidence/benchmark-20261217/report.md)。
- [x] 将归档回放和拒绝测试纳入契约检查。

验收见 [TEST-011](../development/acceptance.md)。完成范围限微软 .NET 基准工具。自研后端接入由上面的阶段任务跟进，外部对照见 [DEBT-002](TECH_DEBT.md)。
