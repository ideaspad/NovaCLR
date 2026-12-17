# NovaCLR 文档中心

[项目入口](../README.md) · [AI 总指令](../AGENTS.md) · [变更记录](../CHANGELOG.md) · [Claude 入口](../CLAUDE.md) · [Cursor 入口](../.cursor/rules/novaclr.mdc)

**首次进入**　从[开发者与 Agent 接手指南](development/START_HERE.md)查工作区和可执行命令。用[任务表](tasks/TASKS.md)定位状态，从 [TASK-002 实施单](tasks/002-context.md)查看第一份完整示例。

**长期验收标准**　[脱离聊天历史仍然可以独立开发](development/documentation-quality.md)。按任务和快照核对可执行起点、实施边界、验收与恢复证据，以及下一位能否继续迭代。

## 按任务阅读

| 任务 | 最短阅读路径 |
| --- | --- |
| 接上次开发 | [交接](tasks/HANDOFF.md) → [任务](tasks/TASKS.md) → [对应设计](tasks/TRACEABILITY.md) |
| 做第一个可调用方法 | [M1](product/features/m1.md) → [ABI](contracts/ABI.md) → [加载](design/003-loader.md) → [解释](design/004-interpreter.md) |
| 编写与审查代码 | [编码规范](development/coding-style.md) → [依赖边界](architecture/dependencies.md) → [测试规范](development/TESTING.md) |
| 判断兼容范围 | [PRD](product/PRD.md) → [类库决策](adr/0002-net10.md) → [兼容矩阵](product/compatibility.md) |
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

- [独立运行时设计](architecture/ARCHITECTURE.md)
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

### 接口与数据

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
- [规格驱动开发流程](development/workflow.md)

### 部署与运行

- [配置与环境清单](operations/configuration.md)
- [构建、交付与回滚](operations/DEPLOYMENT.md)
- [排障手册](operations/troubleshooting.md)

### 任务与交接

- [开发交接 · 2026-12-17](tasks/HANDOFF.md)
- [TASK-002 首个可链接上下文实施单](tasks/002-context.md)
- [任务状态与实施清单](tasks/TASKS.md)
- [技术债务与验证缺口](tasks/TECH_DEBT.md)
- [需求到验收追踪](tasks/TRACEABILITY.md)
- [本轮验证记录](tasks/verification.md)

### 模板

- [ADR-NNNN 决策标题](templates/adr-template.md)
- [DESIGN-NNN 功能名称](templates/design-template.md)
- [交接 · YYYY-MM-DD](templates/handoff-template.md)
- [TASK-NNN 行动和结果](templates/task-template.md)

### 研究和依据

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
