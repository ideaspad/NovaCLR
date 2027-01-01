# NovaCLR 文档中心

**当前先闭合默认 R5**　[实测首拒与 LeanCLR、CoreCLR 对照](research/r5-cli.md) · [调用义务](design/033-call-obligations.md) · [跨方法写入与借用](design/034-cli-summaries.md) · [通用能力与运行时服务](design/035-runtime-boundaries.md) · [决策索引](adr/README.md) · [并行分工与复验](tasks/077-r5-closure.md) · [弱目标与终结工作](design/036-weak-lifetime.md)

**R5 实施决策**　[ADR-0029 静态依赖和真实分派](adr/0029-call-obligations.md) · [ADR-0030 写入与返回来源](adr/0030-cli-summaries.md) · [ADR-0031 框架服务边界](adr/0031-runtime-boundaries.md) · [ADR-0032 终结与依赖句柄决策](adr/0032-finalization.md) · [ADR-0032 评审决策材料](evidence/adr-0032-decision.md)

**Wave 13 实施决策**　[ADR-0033 确定性纯软件 SIMD 与 System.Numerics 数值语义](adr/0033-simd-software.md) · [ADR-0034 R9 受控内存嵌入清单资源只读访问](adr/0034-r9-resources.md)

**Wave 15 实施决策**　[ADR-0035 R9 受控平台、同步与零泄漏只读环境服务](adr/0035-r9-platform-sync.md) · [DESIGN-037 R9 受控平台、同步与零泄漏只读环境服务设计](design/037-r9-platform-sync.md)

**R8 宿主和框架执行**　[多值决策](adr/0027-host-values.md) · [强根与同步回调](design/031-host-values.md) · [调用契约](contracts/host-values.md) · [目标决策](adr/0028-target-execution.md) · [框架清单与执行语义](design/032-target-execution.md) · [安装后运行的 C11 值示例](examples/kernel/values.md)

**R7 协作暂停和 R8 产品验收**　[线程与回收决策](adr/0025-cooperative-gc.md) · [协作关闭与根图](design/029-cooperative-gc.md) · [证据和发布资格决策](adr/0026-release-evidence.md) · [产品复核](design/030-release-evidence.md) · [TASK-073 与 TASK-074](tasks/TASKS.md)

**R6 静态混调**　[受信链接和发布](adr/0024-static-aot.md) · [离线生成与可恢复回交](design/028-static-aot.md) · [TASK-072](tasks/TASKS.md) · [测试判据](development/acceptance.md)

**R3 至 R5 托管执行**　[托管边界决策](adr/0023-managed-execution.md) · [对象、展开和原版调用](design/027-managed-execution.md) · [复验与交接](tasks/HANDOFF.md) · [逐阶段状态](tasks/TASKS.md) · [R3 复跑](evidence/kernel-r3.md)

**R4 分派与异常**　[源程序、调用轨迹、异常与失败恢复](evidence/kernel-r4.md) · [判据](development/acceptance.md) · [TASK-070](tasks/TASKS.md)

**R5 至 R8 复验**　[集合与原版填充](evidence/kernel-r5.md) · [混调与静态链接](evidence/kernel-r6.md) · [暂停、排空与恢复](evidence/kernel-r7.md) · [R8 开发包与差分结果](evidence/kernel-r8.md) · [实施范围与状态](tasks/TASKS.md) · [TEST-074 至 076](development/acceptance.md)

**R2 静态调用**　[有限调用区和状态寿命](adr/0022-closed-calls.md) · [准备与运行](design/026-scalar-entry.md) · [实物、归档与重建](evidence/kernel-r2.md) · [TASK-068](tasks/TASKS.md)

**六项架构取舍**　从[目标架构的决策表](architecture/ARCHITECTURE.md)进入[方法准备](design/015-single-kernel.md)、[类型引导](design/017-type-system.md)和[可恢复执行](design/018-frame-roots.md)。三项跨模块提案见下表。按[实物取证](evidence/kernel-contracts.md)与[联合实验](development/kernel-validation.md)分别检查推导与实测。

| 需要回答的问题 | 取舍与适用范围 | 实施设计 |
| --- | --- | --- |
| 宿主宣告的能力能否与原版框架的选择一致 | [ADR-0017](adr/0017-runtime-capabilities.md) | [目标能力和探针](design/022-runtime-capabilities.md) |
| 改变访问类型后如何找回真实的存储和写入权限 | [ADR-0018](adr/0018-managed-memory.md) | [托管内存访问](design/023-managed-memory.md) |
| 调用失败后能做什么，何时可以销毁上下文 | [ADR-0019](adr/0019-host-lifecycle.md) | [宿主失败与关闭](design/024-host-lifecycle.md) |

**对象与服务边界评审**　[从一次浅复制看三项设计](research/runtime-boundaries.md) → [对象模型](design/019-object-model.md) · [方法调用 ABI](design/020-managed-abi.md) · [CoreLib 引导](design/021-corelib-bootstrap.md) → [两种构建的证据](evidence/corelib-boundaries.md)与[联合验收](development/kernel-validation.md)

**三项核心机制评审**　[从真实 IL 到三项取舍](research/runtime-core.md) → [指令与位置](design/016-slot-interpreter.md) · [类型与布局](design/017-type-system.md) · [帧与根](design/018-frame-roots.md) → [联合验证](development/kernel-validation.md)

**单内核重构**　[ADR-0009](adr/0009-single-kernel.md) → [目标架构](architecture/ARCHITECTURE.md) → [DESIGN-015 实现方案](design/015-single-kernel.md) → [内核协议](contracts/kernel.md) → [TASK-055 实施单](tasks/055-single-kernel.md)

**架构评审**　[选型研究](research/kernel-options.md) · [实现包与 IL 实证](evidence/kernel-inputs.md) · [ADR-0010 方法准备提案](adr/0010-method-preparation.md) · [验收矩阵](development/kernel-validation.md) · [独立参照](examples/kernel/reference.ps1)

[R0.0 评审结论与实施基线](adr/0020-kernel-baseline.md) → [首个安装包与宿主生命周期](design/025-kernel-host.md) → [R0 独立验证与拒绝证据](evidence/kernel-r0.md)。[NY23 历史架构](architecture/architecture-ny23.md)与各次联编记录仅供查阅，独立实现无需重建这些快照。

**R1 首条标量调用**　[前缀兼容与受检执行决策](adr/0021-scalar-entry.md) → [目录、验证和解释路径](design/026-scalar-entry.md) → [同 Token 的两份输入](evidence/kernel-contracts.md) → [TASK-067](tasks/TASKS.md)与[TEST-067 判据](development/acceptance.md) → [R1 双配置复验与边界](evidence/kernel-r1.md)及[原始成本记录](evidence/kernel-r1-cost.json)。

[项目入口](../README.md) · [AI 总指令](../AGENTS.md) · [变更记录](../CHANGELOG.md) · [Claude 入口](../CLAUDE.md) · [Cursor 入口](../.cursor/rules/novaclr.mdc)

**首次进入**　从[开发者与 Agent 接手指南](development/START_HERE.md)查工作区和可执行命令。用[任务表](tasks/TASKS.md)定位状态，从 [TASK-002 实施单](tasks/002-context.md)查看第一份完整示例。

**长期验收标准**　[脱离聊天历史仍然可以独立开发](development/documentation-quality.md)。按任务和快照核对可执行起点、实施边界、验收与恢复证据，以及下一位能否继续迭代。

## 按任务阅读

[NY2 安装和制包实测](evidence/runtime-ny2-sdk.json)、[NY2 交付预检](evidence/runtime-joint-preflight.json)与[U 版预检](evidence/runtime-u-preflight.json)的差异和复验步骤见[联合记录](evidence/runtime-joint.md)。

[NY2 的 Windows 回归](evidence/runtime-ny2-ctest.txt)保留首次失败及单项复跑。[整数转换的证据摘要](evidence/bcl-joint-integer/summary.json)和[原始增量清单](evidence/bcl-joint-integer/contents.sha256)配合[联合复验](evidence/runtime-joint.md)中的命令使用。

[第四十六批 Half 和 NFloat 分类](evidence/bcl-wrapped-classifiers/by-task.csv)、[第四十七批 宽整数转换](evidence/bcl-wide-create/by-task.csv)、[第四十八批 Half 目标转换](evidence/bcl-half-destination/by-task.csv)。三批的来源、[插值分派](evidence/bcl-interpolation/attribution.csv)和[后续执行路径](evidence/bcl-execution-paths/sources.csv)见[联合记录](evidence/runtime-joint.md)。

[第四十四批 整数 Create 与内部转换](evidence/bcl-integer-graph/README.txt)、[第四十五批 Decimal 泛型整数转换](evidence/bcl-decimal-create/README.txt)。

[第四十三批 Decimal 整数隐式转换](evidence/bcl-decimal-integer/README.txt)。

[第四十批 Span 单元素构造](evidence/bcl-span-elements/README.txt)、[第四十一批 Half 与 NFloat 的符号判定](evidence/bcl-wrapped-signs/README.txt)、[第四十二批 INumber<Int32> 的静态接口分派](evidence/bcl-constrained-order/README.txt)。

[第三十七批 Decimal 的对象比较和小数位数](evidence/bcl-decimal-object/README.txt)、[第三十八批 Char 的六项分类谓词](evidence/bcl-char-predicates/README.txt)、[第三十九批 指针宽度整数与 BitOperations](evidence/bcl-integer-power/README.txt)。

[U 版 CTest 全表](evidence/runtime-u-ctest.txt)和 [R、U 两版 SDK 比对](evidence/runtime-ru-sdk.json)的环境、命令和限制见[联合复验](evidence/runtime-joint.md)。

[第三十六批 Span 可写下标返回](evidence/bcl-writable-span/README.txt)。

[第二十七批 浮点步进、角度和偶数判定](evidence/bcl-float-steps/README.txt)、[第二十八批 整数最值和符号](evidence/bcl-integer-extrema/README.txt)、[第二十九批 浮点 IsPow2 及内部 PopCount](evidence/bcl-float-powers/README.txt)、[第三十批 Decimal 的绝对值极值](evidence/bcl-decimal-magnitude/README.txt)、[第三十一批 Char 数字和大小写分类](evidence/bcl-char-categories/README.txt)、[第三十二批 整数位计数和旋转](evidence/bcl-integer-bits/README.txt)、[第三十三批 Span 取长与判空](evidence/bcl-span-getters/README.txt)、[第三十四批 浮点符号判定](evidence/bcl-float-signs/README.txt)、[第三十五批 可写与只读 Span 切片](evidence/bcl-span-slices/README.txt)。

[只读跨度闭合实例复核](evidence/bcl-span-history/README.txt)列出第 19 至 26 批的[总数更正](evidence/bcl-span-history/totals.csv)、[逐项对照](evidence/bcl-span-history/corrections.csv)和[子帧](evidence/bcl-span-history/nested.csv)。

[第二十二批 有符号整数的绝对值极值](evidence/bcl-int-magnitude/README.txt)、[第二十三批 浮点绝对值极值](evidence/bcl-magnitude/README.txt)、[第二十四批 只读跨度索引的其余七种闭合实例](evidence/bcl-readonly-remaining/README.txt)、[第二十五批 Char.IsWhiteSpace(Char)](evidence/bcl-whitespace/README.txt)、[第二十六批 Decimal 和 Math 的符号与极值](evidence/bcl-decimal-sign/README.txt)。

固定优先集的[第二十一批](evidence/bcl-number/README.txt)覆盖四个浮点数值极值方法，附[汇总](evidence/bcl-number/by-task.csv)和[轨迹变化](evidence/bcl-number/changes.csv)。[第二十批](evidence/bcl-bit-operations/README.txt)记录位运算重载的[汇总](evidence/bcl-bit-operations/by-task.csv)和[轨迹变化](evidence/bcl-bit-operations/changes.csv)。

[联合构建与双宿主复验](evidence/runtime-joint.md)列出可移植、AVX2 及缺少依赖的对照。[第十九批](evidence/bcl-readonly/README.txt)附只读跨度的[按任务汇总](evidence/bcl-readonly/by-task.csv)与[调用位置](evidence/bcl-readonly/changes.csv)。

固定优先集的[第十八批复验](evidence/bcl-extrema/README.txt)覆盖四个浮点极值重载，附[按任务汇总](evidence/bcl-extrema/by-task.csv)和[调用位置](evidence/bcl-extrema/changes.csv)。[第十七批](evidence/bcl-rotate/README.txt)包含十四个整数旋转入口及四个内部声明的[计数](evidence/bcl-rotate/by-task.csv)和[子调用](evidence/bcl-rotate/changes.csv)。

固定优先集的[第十六批复验](evidence/bcl-char-compare/README.txt)覆盖两个 Char 重载。查阅[按任务汇总](evidence/bcl-char-compare/by-task.csv)和[调用位置](evidence/bcl-char-compare/changes.csv)。[第十五批](evidence/bcl-product/README.txt)包含两个 BigMul 包装方法的[计数](evidence/bcl-product/by-task.csv)和[子调用](evidence/bcl-product/changes.csv)。

继续 TASK-024 至 TASK-031 时先看[跨程序集运行时增量与复验](evidence/runtime-2431.md)，区分声明解析、隔离运行、集成执行与历史归档。

第十四批原版执行的[复验命令和摘要](evidence/bcl-signed-bigmul/README.txt)说明如何分辨共享处理编号的 Math 与 Int32 方法。查看[各任务统计](evidence/bcl-signed-bigmul/by-task.csv)及[本批变化](evidence/bcl-signed-bigmul/changes.csv)。

| 任务 | 最短阅读路径 |
| --- | --- |
| 接上次开发 | [交接](tasks/HANDOFF.md) → [任务](tasks/TASKS.md) → [对应设计](tasks/TRACEABILITY.md) |
| 做新内核第一个可调用方法 | [R0 至 R1](tasks/055-single-kernel.md) → [接口和调用](contracts/kernel.md) → [设计](design/015-single-kernel.md) → [K01 至 K03](development/kernel-validation.md) |
| 查已检入的标量路径 | [M1](product/features/m1.md) → [ABI](contracts/ABI.md) → [加载](design/003-loader.md) → [解释](design/004-interpreter.md) |
| 编写与审查代码 | [编码规范](development/coding-style.md) → [依赖边界](architecture/dependencies.md) → [测试规范](development/TESTING.md) |
| 判断兼容范围 | [PRD](product/PRD.md) → [类库决策](adr/0002-net10.md) → [兼容矩阵](product/compatibility.md) |
| 新增或审计 BCL 调用 | [原版 IL 决策](adr/0008-bcl-il.md) → [路径判定](design/014-bcl-execution.md) → [审计实施单](tasks/054-bcl-audit.md) |
| 改接口与存储 | [契约头](contracts/novaclr.h) → [数据模型](contracts/DATABASE.md) → [测试](development/TESTING.md) |
| 重构或修复 | [模块依赖](architecture/dependencies.md) → [业务规则](domain/business-rules.md) → [验收](development/acceptance.md) |
| 验证性能 | [操作手册](development/benchmark-suite.md) → [用例](development/benchmark-cases.md) → [微软参考组实测](evidence/benchmark-20261217/report.md) |
| 实现方法版本与差分执行 | [方法契约](contracts/method-routing.md) → [实施设计](design/012-dhe.md) → [验收手册](development/dhe-validation.md) |
| 发布与回退 | [SDK 故事](product/features/sdk.md) → [部署](operations/DEPLOYMENT.md) → [排障](operations/troubleshooting.md) |

## 八层资料与唯一事实来源

| 层 | 权威定义 | 同步规则 |
| --- | --- | --- |
| 1 工作指令 | 根 AGENTS 与目录指令 | 多工具入口只引导，不另订政策 |
| 2 项目与产品 | README 描述定位，PRD 定义 REQ，ROADMAP 排阶段 | 需求变化联动验收，阶段不能代替进度 |
| 3 领域 | DOMAIN 定义实体，BR 定义不变量，状态机定义迁移 | 对应负例必须可观察 |
| 4 架构与选择 | ARCHITECTURE 定义边界，ADR 记录原因和采纳状态 | 提案与现有行为分列，历史记录保留 |
| 5 功能与接口 | DESIGN 说明实现，公开头定义签名，Schema 定义记录 | ABI 变更联动调用方、版本和错误码 |
| 6 开发与质量 | DEVELOPMENT、TESTING、SECURITY 及实际检查脚本 | 依赖以项目配置和依赖文件为准 |
| 7 交付与演进 | DEPLOYMENT、配置、排障、CHANGELOG | 交付证据与已知限制一起记录 |
| 8 进度与交接 | TASKS 管状态，HANDOFF 管会话交接，TECH_DEBT 管风险 | 追踪表只做关联，避免维护多份状态 |

冲突时先查最新明确需求与已采纳决策，再查源码和可重复实验。期望与当前实现不一致时保留双方证据并登记任务。历史研究、部署目标和外部跑分均不能证明自研运行时现状。

## 完整版 18 类资料核对

下表中的 P0、P1、P2 仅表示资料建设优先级。三组均已建立，项目研发阶段另见路线图。

| 类别 | 优先级 | 主入口 | 适用说明 |
| --- | --- | --- | --- |
| AI 开发指南 | P0 | [AGENTS](../AGENTS.md) | 总指令与模块级工作边界 |
| 项目概览 | P0 | [README](../README.md) | 当前能运行的命令和状态 |
| 产品需求 | P0 | [PRD](product/PRD.md) | 范围、角色、故事、非目标、验收 |
| 系统架构 | P0 | [ARCHITECTURE](architecture/ARCHITECTURE.md) | 组件、数据流、依赖方向和禁区 |
| 开发规范 | P0 | [DEVELOPMENT](development/DEVELOPMENT.md) | 环境、命令、样例与变更流程 |
| 领域模型 | P1 | [DOMAIN](domain/DOMAIN.md) | 身份、状态迁移与所有权 |
| 术语 | P1 | [GLOSSARY](domain/GLOSSARY.md) | 缩写与状态语义 |
| 技术决策 | P1 | [ADR](adr/README.md) | 决策原因、状态与复审条件 |
| 技术方案 | P1 | [设计追踪](tasks/TRACEABILITY.md) | 一项能力一份方案 |
| 接口设计 | P1 | [ABI](contracts/ABI.md) · [OpenAPI](contracts/openapi.yaml) | C 头定义函数，OpenAPI 仅索引数据类型 |
| 数据设计 | P1 | [DATABASE](contracts/DATABASE.md) | 文件、关联、版本、迁移与清理 |
| 测试 | P1 | [TESTING](development/TESTING.md) | 当前复核与未来运行时测试分开 |
| 任务 | P1 | [TASKS](tasks/TASKS.md) | 状态、依赖、步骤和完成依据 |
| 安全 | P1 | [SECURITY](development/SECURITY.md) | 信任边界、输入与制品 |
| 部署 | P2 | [DEPLOYMENT](operations/DEPLOYMENT.md) | 发布条件、配置与回滚 |
| 变更记录 | P2 | [CHANGELOG](../CHANGELOG.md) | 资料演进和未发布变更 |
| 技术债务 | P2 | [TECH_DEBT](tasks/TECH_DEBT.md) | 后续风险与关闭条件 |
| 开发交接 | P2 | [HANDOFF](tasks/HANDOFF.md) | 证据、关键路径与接手顺序 |

## 全量目录

### 产品和需求

- [.NET 10 与 C# 14 兼容计划](product/compatibility.md)
- [M1 · 独立 C 宿主调用标量方法](product/features/m1.md)
- [独立 SDK 消费与升级](product/features/sdk.md)
- [NovaCLR 产品需求](product/PRD.md)
- [NovaCLR 独立研发路线](product/ROADMAP.md)

### 领域和规则

- [运行时不变量](domain/business-rules.md)
- [运行时领域模型](domain/DOMAIN.md)
- [术语表](domain/GLOSSARY.md)
- [上下文与方法状态机](domain/state-machines.md)

### 系统架构

- [单内核目标架构](architecture/ARCHITECTURE.md) · [NY23 架构存档](architecture/architecture-ny23.md)
- [依赖方向与评审规则](architecture/dependencies.md)
- [加载与调用的交互](architecture/diagrams/execution.md)
- [模块职责与变更影响面](architecture/modules.md)

### 技术决策

- [ADR-0001 独立开发与宿主隔离](adr/0001-independence.md)
- [ADR-0002 唯一兼容路线](adr/0002-net10.md)
- [ADR-0003 判定语义与对标对象](adr/0003-baseline.md)
- [ADR-0004 C++ 内核和版本化 C 接口](adr/0004-native-abi.md)
- [ADR-0005 验证后的寄存器 IR 和选择性 AOT](adr/0005-execution.md)
- [ADR-0006 精确根与回收扩展顺序](adr/0006-gc.md)
- [ADR-0007 方法版本与启动时差分选路](adr/0007-method-versions.md)
- [ADR-0008 优先执行微软 .NET 10 BCL 原版托管 IL](adr/0008-bcl-il.md)
- [ADR-0009 从零构建单一运行时内核](adr/0009-single-kernel.md)
- [ADR-0010 按入口准备方法的提案](adr/0010-method-preparation.md)
- [ADR-0011 类型化槽位指令与位置映射（提案）](adr/0011-slot-interpreter.md)
- [ADR-0012 按作用域驻留精确类型与分阶段布局（提案）](adr/0012-type-system.md)
- [ADR-0013 在可停顿位置发布精确根，保留跨帧异常现场（提案）](adr/0013-frame-roots.md)
- [ADR-0014 对象引用基点、载荷和身份状态（提案）](adr/0014-object-model.md)
- [ADR-0015 受管调用形状与跨后端交接（提案）](adr/0015-managed-abi.md)
- [ADR-0016 分阶段引导 CoreLib 与按契约绑定服务（提案）](adr/0016-corelib-bootstrap.md)
- [架构决策索引](adr/README.md)

### 功能方案

- [DESIGN-001 参考语料与差分](design/001-reference.md)
- [DESIGN-002 上下文和 C 宿主](design/002-host.md)
- [DESIGN-003 PE 与 CLI 解析](design/003-loader.md)
- [DESIGN-004 标量校验与解释](design/004-interpreter.md)
- [DESIGN-005 CoreLib 引导与对象布局](design/005-corelib.md)
- [DESIGN-006 精确根与回收](design/006-gc.md)
- [DESIGN-007 泛型、内部引用与异常](design/007-semantics.md)
- [DESIGN-008 选择性 AOT 与混调](design/008-aot.md)
- [DESIGN-009 线程协作和执行权](design/009-threads.md)
- [DESIGN-010 独立分发与证据](design/010-sdk.md)
- [DESIGN-011 独立性能基准与证据回放](design/011-benchmark.md)
- [DESIGN-012 方法身份与差分混合执行实验](design/012-dhe.md)
- [DESIGN-013 .NET 10 与 C# 14 兼容性](design/013-compatibility.md)
- [DESIGN-014 BCL 原版 IL 执行与路径审计](design/014-bcl-execution.md)
- [DESIGN-015 单内核技术架构与实现方案](design/015-single-kernel.md)
- [DESIGN-016 指令表示与解释执行](design/016-slot-interpreter.md)
- [DESIGN-017 元数据、类型系统与接口分派](design/017-type-system.md)
- [DESIGN-018 执行帧、精确根与异常](design/018-frame-roots.md)
- [DESIGN-019 运行时对象模型与存储布局](design/019-object-model.md)
- [DESIGN-020 方法调用 ABI 与桥接](design/020-managed-abi.md)
- [DESIGN-021 CoreLib 引导与内部服务边界](design/021-corelib-bootstrap.md)
- [TASK-054 Windows x64 首批冻结审计、装载首错与隔离移除实验](evidence/bcl-054.md)
- [原版 BCL 迁移第一阶段与跨程序集调用复验](evidence/bcl-phase1.md)
- [第二阶段方法选择、跨程序集调用链与 CoreLib 标量迁移](evidence/bcl-phase2.md)
- [第三阶段跨程序集异常传播与 Abs、Clamp、CopySign 的 48 个标量重载](evidence/bcl-phase3.md)
- [第三阶段增量，Decimal 按值传参与私有构造器](evidence/bcl-values.md)
- [第三阶段增量，Decimal.Clamp 的缩放、只读数据与原版抛出](evidence/bcl-scale.md)
- [原版迁移候选、静态依赖与四个真实调用的首错](evidence/bcl-candidates.md)
- [第七批，17 个混合声明的浮点、位转换与宽乘法入口](evidence/bcl-mixed.md)
- [第八批，符号位判断和有符号位转换的直接调用](evidence/bcl-signed.md)
- [共享依赖、实测阻塞与下一步开发顺序](evidence/bcl-blockers.md)
- [TASK-024 至 TASK-026 的程序集装载、签名与调用帧复验](evidence/loading-frames.md)

### 接口与数据

- [单内核接口与执行协议草案](contracts/kernel.md)

- [宿主 C ABI v1 草案](contracts/ABI.md)
- [性能证据契约](contracts/benchmark.md) · [Schema](contracts/benchmark.schema.json)
- [方法身份、调用依赖与版本选择契约](contracts/method-routing.md)
- [数据设计与迁移](contracts/DATABASE.md)
- [C ABI v1 状态码草案](contracts/error-codes.md)
- [诊断事件与观测](contracts/events.md)

### 开发和验证

- [Benchmark 操作手册](development/benchmark-suite.md) · [负载与阶段计划](development/benchmark-cases.md) · [参考基线](evidence/benchmark-20261217/report.md)
- [验收用例目录](development/acceptance.md)
- [方法版本、差分执行及最终制品验收手册](development/dhe-validation.md)
- [NovaCLR 独立验证与对标规程](development/benchmarks.md)
- [NovaCLR 编码与文件规范](development/coding-style.md)
- [开发指南](development/DEVELOPMENT.md)
- [第一次接手 NovaCLR](development/START_HERE.md)
- [文档质量验收标准](development/documentation-quality.md) · 文档 L1–L5、独立接手抽验与复杂模块 22 项审查
- [Git 与审查](development/git-workflow.md)
- [信任边界与安全开发](development/SECURITY.md)
- [测试规范](development/TESTING.md)
- [单内核验收矩阵与实验判定](development/kernel-validation.md)
- [规格驱动开发流程](development/workflow.md)

### 部署与运行

- [配置与环境清单](operations/configuration.md)
- [构建、交付与回滚](operations/DEPLOYMENT.md)
- [排障手册](operations/troubleshooting.md)

### 任务与交接

- [开发交接](tasks/HANDOFF.md)
- [TASK-002 首个可链接上下文实施单](tasks/002-context.md)
- [TASK-003 PE 与 CLI 加载和方法解析实施单](tasks/003-loader.md)
- [TASK-004 · 从受检方法到独立 C 宿主的标量结果](tasks/004-interpreter.md)
- [TASK-004 原生标量基准证据](contracts/native-benchmark.md)
- [TASK-005 · CoreLib 引导、字段与绑定](tasks/005-corelib.md)
- [TASK-006 · 精确根与回收](tasks/006-gc.md)
- [TASK-007 · 泛型实例、内部引用与异常展开](tasks/007-semantics.md)
- [TASK-008 · 选择性 AOT 与混调](tasks/008-aot.md)
- [TASK-009 · 协作线程与全量回收联验](tasks/009-threads.md)
- [TASK-010 · 本地标量包与整包回退](tasks/010-sdk.md)
- [TASK-012 · 单基线标量差分选路](tasks/012-dhe.md)
- [TASK-054 · BCL 执行来源与共享依赖审计](tasks/054-bcl-audit.md)
- [TASK-055 · 单内核实施单](tasks/055-single-kernel.md) · [TASK-056 · 入口准备提案](tasks/TASKS.md#task-056-入口准备范围与可选严格凭证提案)
- [TASK-057 至 TASK-059 · 三项核心机制复核](tasks/TASKS.md) · [分阶段实施位置](tasks/055-single-kernel.md)
- [TASK-060 至 TASK-062 · 对象、调用与引导](tasks/TASKS.md) · [联合验收](development/kernel-validation.md)
- [任务状态与实施清单](tasks/TASKS.md)
- [Wave 7 实施计划 · 默认 R5 决策与 R8 首拒复核](tasks/076-surface-plan.md)
- [技术债务与验证缺口](tasks/TECH_DEBT.md)
- [需求到验收追踪](tasks/TRACEABILITY.md)
- [本轮验证记录](tasks/verification.md)

### 模板

- [ADR-NNNN 决策标题](templates/adr-template.md)
- [DESIGN-NNN 功能名称](templates/design-template.md)
- [交接 · YYYY-MM-DD](templates/handoff-template.md)
- [TASK-NNN 行动和结果](templates/task-template.md)

### 研究和依据

- [单内核选型比较](research/kernel-options.md) · [实现包、IL 与跨帧异常实验](evidence/kernel-inputs.md)
- [解释器、类型与根的选型研究](research/runtime-core.md) · [联合验证](development/kernel-validation.md)
- [对象模型、调用 ABI 与 CoreLib 引导研究](research/runtime-boundaries.md) · [两种 Windows 构建的元数据与 IL 核对](evidence/corelib-boundaries.md)

- [CLR 基准方法与取舍](research/benchmark-methods.md)
- [轻量 CLR 报告与八个项目复核](research/dhe-review.md) · [方法差分与 Wasm 入口实验](research/dhe-experiments.md)
- [LeanCLR 四分支源码对比](research/leanclr.md)
- [调研复核与选型依据](research/runtime-review.md)

### 可选引擎适配

- [NovaEngine 接入验收规程](integrations/novaengine-validation.md)
- [NovaEngine 接入提案](integrations/novaengine.md)

### 可运行资料与契约文件

- [性能采集器](../scripts/benchmark.py) · [参考负载](../benchmarks/reference/Kernels.cs) · [计时入口](../benchmarks/reference/Program.cs) · [回放测试](../tests/test_benchmark.py)
- [四版 DLL 驱动](examples/DheStudy/run.py) · [方法体检查](examples/DheStudy/Program.cs) · [Wasm 表项测试](examples/DheStudy/table.mjs)
- [检查器](../scripts/check_docs.py) · [任务交接回归测试](../tests/test_task_docs.py) · [检查依赖](development/requirements.txt) · [C 调用方](examples/consumer.c)
- [TASK-002 纯 C 上下文消费样例](examples/context_consumer.c)
- [ABI 草案](contracts/novaclr.h) · [OpenAPI 类型引用](contracts/openapi.yaml) · [Schema](contracts/case.schema.json) · [样本](contracts/case.example.json)
- [参考工程](examples/Probe/Probe.csproj) · [C# 源码](examples/Probe/Program.cs) · [游戏协议向量](examples/rules_vectors.py)

### 目录级工作指南

[内核](../src/AGENTS.md) · [宿主](../src/host/AGENTS.md) · [加载器](../src/metadata/AGENTS.md) · [解释器](../src/interp/AGENTS.md) · [GC](../src/gc/AGENTS.md) · [BCL](../src/bcl/net10/AGENTS.md) · [测试](../tests/AGENTS.md) · [工具](../scripts/AGENTS.md)

### 旧地址兼容入口

以下路径只保留跳转，新增引用指向上面正式页面。

[01](01-review.md) · [02](02-design.md) · [03](03-validation.md) · [04](04-roadmap.md) · [05](05-leanclr.md) · [06](06-compatibility.md)
