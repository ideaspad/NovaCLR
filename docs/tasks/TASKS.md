# 任务状态与实施清单

[交接](HANDOFF.md) · [需求追踪](TRACEABILITY.md) · [路线图](../product/ROADMAP.md) · [债务](TECH_DEBT.md)

**当前里程碑 M1，下一项 TASK-002。** 这里是进度唯一来源。状态为 DONE、ACTIVE、READY、TODO 或 BLOCKED。新任务先查依赖，BLOCKED 需填具体原因。运行时尚未开始，实现工作没有正在进行项。微软参考组已首测，LeanCLR 外部基准见债务表，独立于 M1。

首次接手看[开发入口](../development/START_HERE.md)。READY 与 ACTIVE 需要满足[实施单](../templates/task-template.md)七项内容。TODO 代表规划，先验证本任务所需的前置产物，再补齐实施单。按[文档质量验收标准](../development/documentation-quality.md)复核接手路径。DONE 须在对应正文用文字为“复验证据”的相对链接指向仓库内的记录，并核对全部必验项。将阶段内已交付子集作为前置时，注明子集与测试证据，无须等待同任务中更晚的阶段。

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
| TASK-008 | 选择性 AOT 与混调 | TODO | 标量原型依赖 P1，完整验收依赖 TASK-007 与 P2 根协议 |
| TASK-009 | 线程协作和执行权 | TODO | TASK-006 的 P2 全量回收 |
| TASK-010 | 独立分发与证据 | TODO | TASK-008、TASK-009 |
| TASK-011 | 微软参考基准与证据回放 | DONE | TASK-001 |
| TASK-012 | 单基线差分混合执行与评审 | TODO | TASK-008 标量双向桥和依赖证据，独立于 M1 |

## TASK-000 文档治理

- [x] 迁移原有资料、保留链接，建立完整规范与任务图。
- [x] 编写检查工具，复跑声明、Schema、参考输出和游戏字节向量。
- [x] 将脱离聊天历史的开发要求纳入文档标准、模板和任务检查。

[复验证据](verification.md)见正向检查、检查器负例与文档质量验收记录。完成仅覆盖资料、工具与示例。

## TASK-001 参考语料与差分

[REQ-001](../product/PRD.md) · [ADR-0003](../adr/0003-baseline.md) · [BR-001](../domain/business-rules.md) · [DESIGN-001](../design/001-reference.md) · P0

- [x] 固定 SDK
- [x] 构建样例
- [x] 核对六值与主体

验收见 [TEST-001](../development/acceptance.md)。[复验证据](verification.md)见正向检查与参考制品复现。本项完成范围为正向参考值。其他编译环境和外部引擎不计入本项。

## TASK-002 上下文和 C 宿主

[实施单](002-context.md) · 首个改动从 [C11 上下文样例](../examples/context_consumer.c)和库构建开始。本轮只验收四个符号，按 H01–H08 复验。

[REQ-002](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-002](../domain/business-rules.md) · [DESIGN-002](../design/002-host.md) · P1

- [ ] 按 C++17 和 CMake 建立独立库与构建，提供干净目录纯 C 消费测试
- [ ] 实现创建、诊断、销毁
- [ ] H01–H05 验证 ABI、诊断容量、失败哨兵、生命周期和代次耗尽
- [ ] H06–H07 验证线程局部诊断、错误线程拒绝、内部执行态和并发创建
- [ ] H08 在独立目录用安装后的头和库链接并运行 C 程序，留存 Debug、Release 记录
- [ ] 写回实际构建和测试命令，准备 TASK-003 的交接与实施单

验收见 [TEST-002](../development/acceptance.md)。拟建 src/host、公开头和纯 C 消费测试。导出符号变化需复核 ABI。

## TASK-003 PE 与 CLI 解析

[REQ-003](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-003](../domain/business-rules.md) · [DESIGN-003](../design/003-loader.md) · P1

- [ ] 实现有界视图与节映射
- [ ] 解码元数据与签名
- [ ] 分离模块内定位、完整符号和句柄。用独立元数据读取结果核对重载、方法重排、签名和原始 IL 偏移
- [ ] 对照方法体并验证拒绝路径

验收见 [TEST-003](../development/acceptance.md)。src/metadata、src/vm 与测试映像。VM 不依赖文件系统路径。

## TASK-004 标量校验与解释

[REQ-004](../product/PRD.md) · [ADR-0005](../adr/0005-execution.md) · [BR-004](../domain/business-rules.md) · [DESIGN-004](../design/004-interpreter.md) · P1

- [ ] 校验块与栈
- [ ] 生成寄存器 IR
- [ ] 执行 C01 与同构方法
- [ ] 联合 TEST-002 在真实执行栈上验证拒绝重入和执行中销毁，确认原方法仍能结束
- [ ] 加入 C02 静态调用
- [ ] C02 记录每个调用点和真实绑定，复核 MOVE、REBIND。对照不优化 IR 与单项优化的结果、首次错误位置和预算
- [ ] 扩展后端证据格式，C01 通过后接入 BM-101，P1 补 BM-102/103，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-004](../development/acceptance.md)。src/ir、src/interp、runner 和差分测试，保留验证失败位置。

## TASK-005 CoreLib 引导与对象布局

先交付布局与绑定描述供 TASK-006 开始，双方在 P2 联合完成 C03。P5 增量能力不阻塞 P3。

[REQ-005](../product/PRD.md) · [ADR-0002](../adr/0002-net10.md) · [BR-005](../domain/business-rules.md) · [DESIGN-005](../design/005-corelib.md) · P2

- [ ] 锁类库输入
- [ ] 建立类型描述
- [ ] 保存目标位宽、基类、字段布局、引用图和初始化条件，构造同名异布局拒绝样本
- [ ] 校验签名与偏移
- [ ] 联合 GC 执行 C03

验收见 [TEST-005](../development/acceptance.md)。src/bcl/net10、类型加载器和构造测试。C03 需与 GC 联合验证。

## TASK-006 精确根与回收

[REQ-006](../product/PRD.md) · [ADR-0006](../adr/0006-gc.md) · [BR-006](../domain/business-rules.md) · [DESIGN-006](../design/006-gc.md) · P2 / P5

- [ ] 登记根与引用图
- [ ] 在 IR 保留可能回收的分配、调用、回边、类型初始化与引用写入语义。与 TASK-008 联验显式根帧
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
- [ ] 核对闭合类型和方法实参、字典身份、内部引用所属对象及 EH，未知共享实例不得用于跨版本复用
- [ ] 按能力分组执行 BM-301 至 BM-303，复核错误路径，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-007](../development/acceptance.md)。类型系统、GC、验证器、解释器与兼容清单，现有 i32 接口不传数组地址。

## TASK-008 选择性 AOT 与混调

[REQ-008](../product/PRD.md) · [ADR-0005](../adr/0005-execution.md) · [BR-008](../domain/business-rules.md) · [DESIGN-008](../design/008-aot.md) · P4

- [ ] 从已验证的共享 IR 生成 C++ 标量入口，保留关闭优化的解释对照
- [ ] 生成双向桥，按目标位宽、参数和返回协议验证。无内联构建核对进入次数
- [ ] 记录原始调用点和最终链接后的直接、稳定间接、内联及折叠依赖，交付给 TASK-012
- [ ] 含引用路径使用显式根帧，覆盖临时值、byref、静态初始化、异常展开和帧平衡
- [ ] 用 Emscripten 验证 Wasm32 桥签名与表项，分别留存优化前、最终产物和 Node 结果。浏览器另列
- [ ] 统计真实命中与回退原因，记录链接优化、裁剪、代码增量及普通 AOT 成本
- [ ] BM-401 核对真实命中、回退与代价，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-008](../development/acceptance.md)。tools/aot、调用桥、包清单、性能采样与错误映射。

## TASK-009 线程协作和执行权

[REQ-009](../product/PRD.md) · [ADR-0006](../adr/0006-gc.md) · [BR-009](../domain/business-rules.md) · [DESIGN-009](../design/009-threads.md) · P5

- [ ] 登记与让出
- [ ] 跨线程枚举根
- [ ] 协作暂停
- [ ] 并行冲突与关闭测试
- [ ] 核对执行后不能重新准备路由，关闭时排空，单线程差分结果不能用于多线程能力声明
- [ ] BM-502 对照单线程并核对存活根，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-009](../development/acceptance.md)。平台线程、运行时调度、GC 根和生命周期，单线程回归始终保留。

## TASK-010 独立分发与证据

[REQ-010](../product/PRD.md) · [ADR-0001](../adr/0001-independence.md) · [BR-010](../domain/business-rules.md) · [DESIGN-010](../design/010-sdk.md) · P6

- [ ] 组包与许可核对
- [ ] 独立链接
- [ ] 跨版本拒绝
- [ ] 回滚演练
- [ ] 按声明能力复测最终包。DHE 按目标单独审核，未启用时验证独立宿主可用普通完整包启动
- [ ] BM-601/602 对照完整包、空宿主和批处理，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-010](../development/acceptance.md)。发布工具、配置、变更日志、符号归档和外部消费样例。

## TASK-011 微软参考基准与证据回放

[REQ-011](../product/PRD.md) · [ADR-0003](../adr/0003-baseline.md) · [BR-011](../domain/business-rules.md) · [DESIGN-011](../design/011-benchmark.md) · P0

- [x] 复核上游方法，确定五项工作量的操作单位、输入生成和独立预期。
- [x] 实现参考工程、隔离采集、JSON 契约、校验和比较。
- [x] 完成同机双组复测，归档原始数据与[实测报告](../evidence/benchmark-20261217/report.md)。
- [x] 将归档回放和拒绝测试纳入契约检查。

验收见 [TEST-011](../development/acceptance.md)。[复验证据](../evidence/benchmark-20261217/report.md)对应同机双组复测，拒绝路径见[归档验证](verification.md)。完成范围限微软 .NET 基准工具。自研后端接入由上面的阶段任务跟进，外部对照见 [DEBT-002](TECH_DEBT.md)。

## TASK-012 单基线差分混合执行与评审

[REQ-012](../product/PRD.md) · [ADR-0007](../adr/0007-method-versions.md) · [BR-012](../domain/business-rules.md) · [DESIGN-012](../design/012-dhe.md) · P4

离线工具维护者负责绑定和失效分析，VM 维护者负责完整提交，独立宿主测试负责记录路径和成本。P1–P3 准备工作分别列在 TASK-003 至 TASK-007。没有实际执行证据前不能宣称差分能力可用。

- [x] 完成[八个项目复核](../research/dhe-review.md)和[两组参考实验](../research/dhe-experiments.md)，明确执行主体。
- [ ] 读取 TASK-008 的基线制品、桥与最终调用依赖。验证逻辑键、签名、体版本、基线及候选绑定
- [ ] 按[方法契约](../contracts/method-routing.md)计算失效闭包，输出首个原因和传播路径，核对混合多边与调用环
- [ ] 在首个业务句柄发布前核对全部可达入口，覆盖错误基线、末项失败及已执行后拒绝
- [ ] 独立宿主按[验收手册](../development/dhe-validation.md)复跑 V01–V11，完成基线 → 候选 → 基线三次干净启动
- [ ] 计数构建和最终优化构建分别验证。用 [BM-402](../development/benchmark-cases.md) 比较未改、冷改、热改，提交逐目标证据和评审结论

验收见 [TEST-012](../development/acceptance.md)。结果可以是满足约定语义但成本过高，选择保留普通 AOT。行为错误或缺证据不能按完成处理。运行中替换、整程序集卸载与业务状态迁移不属于本任务。
