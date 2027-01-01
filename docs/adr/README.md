# 架构决策索引

Accepted 为项目确定方向，Proposed 是等待实验证据的方案。Rejected 表示未采纳，Deprecated 表示停止推荐，Superseded 需要链接替代记录。决策状态不能代替实现状态。涉及核心依赖、ABI、类库路线、对象布局、内存模型或跨模块职责时使用[模板](../templates/adr-template.md)。变更已采纳决策时新建编号并双向链接，保留旧理由。

| 决策 | 状态 |
| --- | --- |
| [ADR-0001 独立开发与宿主隔离](0001-independence.md) | Accepted |
| [ADR-0002 唯一兼容路线](0002-net10.md) | Accepted |
| [ADR-0003 判定语义与对标对象](0003-baseline.md) | Accepted |
| [ADR-0004 C++ 内核和版本化 C 接口](0004-native-abi.md) | Accepted |
| [ADR-0005 验证后的寄存器 IR 和选择性 AOT](0005-execution.md) | Accepted |
| [ADR-0006 精确根与回收扩展顺序](0006-gc.md) | Accepted |
| [ADR-0007 方法版本与启动时差分选路](0007-method-versions.md) | Accepted |
| [ADR-0008 优先执行微软 .NET 10 BCL 原版托管 IL](0008-bcl-il.md) | Accepted |
| [ADR-0009 从零构建单一运行时内核](0009-single-kernel.md) | Accepted |
| [ADR-0010 按入口准备方法，分开语义、执行表示与运行状态](0010-method-preparation.md) | Proposed |
| [ADR-0011 类型化槽位指令与位置映射](0011-slot-interpreter.md) | Proposed |
| [ADR-0012 按作用域驻留精确类型与分阶段布局](0012-type-system.md) | Proposed |
| [ADR-0013 在可停顿位置发布精确根，保留跨帧异常现场](0013-frame-roots.md) | Proposed |
| [ADR-0014 对象引用基点、载荷和身份状态](0014-object-model.md) | Proposed |
| [ADR-0015 受管调用形状与跨后端交接](0015-managed-abi.md) | Proposed |
| [ADR-0016 分阶段引导 CoreLib 与按契约绑定服务](0016-corelib-bootstrap.md) | Proposed |
| [ADR-0017 在封闭输入时固定运行时能力与探针依据](0017-runtime-capabilities.md) | Proposed |
| [ADR-0018 托管内存访问、引用写入与并发顺序](0018-managed-memory.md) | Proposed |
| [ADR-0019 宿主失败快照、准入与分阶段关闭](0019-host-lifecycle.md) | Proposed |
| [ADR-0020 单内核的实施基线和首个宿主交付](0020-kernel-baseline.md) | Accepted |
| [ADR-0021 首批受检标量入口和前缀兼容](0021-scalar-entry.md) | Accepted |
| [ADR-0022 有限调用区、闭合实例与静态状态的寿命](0022-closed-calls.md) | Accepted |
| [ADR-0023 封闭目录内的托管对象、异常与框架调用](0023-managed-execution.md) | Accepted |
| [ADR-0024 受信静态链接的选择性 AOT 与可恢复混调](0024-static-aot.md) | Accepted |
| [ADR-0025 协作暂停、外部生产者与独占增量标记](0025-cooperative-gc.md) | Accepted |
| [ADR-0026 按制品核验 R8 证据和发布资格](0026-release-evidence.md) | Accepted |
| [ADR-0027 开放定宽值、强引用与一次调用内的宿主回调](0027-host-values.md) | Accepted |
| [ADR-0028 按目标认证框架实现包与执行语义](0028-target-execution.md) | Accepted |
| [ADR-0029 区分静态依赖、运行时分派与代码生成](0029-call-obligations.md) | Accepted |
| [ADR-0030 从闭合 IL 证明写入、借用与逃逸](0030-cli-summaries.md) | Accepted |
| [ADR-0031 分离通用 CLI 语义与框架服务授权](0031-runtime-boundaries.md) | Accepted |
| [ADR-0032 终结、依赖句柄与延迟执行](0032-finalization.md) | Accepted |
| [ADR-0033 确定性纯软件 SIMD 与 System.Numerics 数值语义](0033-simd-software.md) | Accepted |
| [ADR-0034 R9 受控内存嵌入清单资源只读访问](0034-r9-resources.md) | Accepted |
| [ADR-0035 R9 受控平台、同步与零泄漏只读环境服务](0035-r9-platform-sync.md) | Accepted |

## 采纳范围

[ADR-0035](0035-r9-platform-sync.md) 已于 2027-01-01 基于 `4ff169e`（`final17b`）采纳（决策 **A2 + A3**），并在 `final18` 通过 3/3 独立对抗复审（`SOUND`）落地：仅在 Windows x64 显式受控配置 `NCR_ApiR9::seal_profile` 下，通过独立高位隔离命名空间 `0x80000400u`（全部 **27 项**标签 `0x80000401u..0x8000041bu`：7 项支柱服务 + 20 项调用方锁定冷异常抛出与辅助守卫，零 `SR.UsingResourceKeys()` 绕过）开放三项零泄漏确定性支柱——单所有者处理器拓扑/逻辑线程身份/域堆内存统计（`0x060000DE`/`0x0600417D`/`0x06000553`/`0x06000548`/`0x060005C6`）、非阻塞 `System.Threading.Lock` 慢路径与竞争失败封闭（`0x0600402E`/`0x06004033`）、零泄漏只读空环境（`0x0600058A`/`0x0600058B` 与 R9 专属 `FactKind::Null` 折叠，绝不注入虚假 `DOTNET_SYSTEM_GLOBALIZATION_INVARIANT`）——并建设严格增量的 `--profile r9-c2` 验证矩阵；严格保持 R0 至 R8 默认宿主零步拒绝、R6 静态包子方案 B-1、Wasm32 R9 `NCR_UNSUPPORTED` 与公开头 `api.h`（`af03ea36...`）零变更。详见 [DESIGN-037](../design/037-r9-platform-sync.md)。

[ADR-0033](0033-simd-software.md) 已于 2027-01-01 基于 `b428688`（`final15b`）采纳 **Option A**：在 Windows x64 与 Wasm32 上为 `Vector64<T>`、`Vector128<T>` 与 `System.Numerics`（`Vector2`/`Vector3`/`Vector4`/`Quaternion`/`Plane`/`Matrix3x2`/`Matrix4x4`）提供确定性纯软件 IEEE-754 数值语义，保持 `IsHardwareAccelerated == false`、x64 MXCSR `FloatingEnvironment` 隔离、零 OS 依赖、公开头 `api.h`（`af03ea36...`）零变更，并作为普通非终结值类型兼容 R0 至 R9 与 R6 静态 AOT（子方案 B-1）。

[ADR-0034](0034-r9-resources.md) 已于 2027-01-01 基于 `b428688`（`final15b`）采纳 **Option B**：仅在 Windows x64 的显式受控配置 `NCR_ApiR9::seal_profile` 下，为已装载且已封闭的程序集 PE 映像开放纯内存只读嵌入 `ManifestResource` 与 CLI Resources 表访问（覆盖 `RuntimeAssembly::GetManifestResourceStream` `0x060085E6` 及同类有界只读元数据查询）；严格保持 R0 至 R8 默认宿主零步拒绝、R6 静态包子方案 B-1、Wasm32 R9 `NCR_UNSUPPORTED`、公开头 `api.h`（`af03ea36...`）零变更，以及零文件系统 I/O、零网络 I/O、零卫星程序集加载与零 `0x0600058A` 环境变量绕过。

[ADR-0032](0032-finalization.md) 已于 2026-12-31 采纳 **Option C（分阶段 Phase C1 + Phase C2）**：仅通过版本化 `NCR_ApiR9::seal_profile` 在 Windows x64 显式启用 `RuntimeLifetime` 与宿主注入的受控 `PlatformEventTracing`（以 100% 原版 `.NET 10.0.14` IL 闭合 `TEST-080.4`），严格保持 R0 至 R8 前缀与默认宿主封闭、R6 静态包非终结（子方案 B-1）、Wasm32 返回 `NCR_UNSUPPORTED`，并保持 `PinningRequired`、`ComInteropRequired`、实验开关与 `0x0600058a` 环境变量封闭。详见 [ADR-0032 评审决策材料](../evidence/adr-0032-decision.md) 与 [DESIGN-036](../design/036-weak-lifetime.md)。

[ADR-0029](0029-call-obligations.md)、[ADR-0030](0030-cli-summaries.md) 与 [ADR-0031](0031-runtime-boundaries.md) 约束默认 R5 的验证时机、通用摘要和真实服务边界。不得由这三项推断已实施开放分派、严格凭证或任意启动配置。具体实施见 [TASK-077 至 079](../tasks/077-r5-closure.md)。

[ADR-0020](0020-kernel-baseline.md) 确定六项工程约束及 R0 实现，逐项列出留待实验证明的选择。对专项 ADR 的采用仅限该页明列的范围。R0 的精确接口与验收见[独立安装包](../design/025-kernel-host.md)。

[ADR-0021](0021-scalar-entry.md) 只采纳 [R1 标量路径](../design/026-scalar-entry.md)所需的表尾扩展、独立映像身份、受检槽指令和单帧预算。跨方法调用、公开准备凭证和后续后端仍按专项决策评审。

[六项架构取舍](../architecture/ARCHITECTURE.md)按可观察的失败分别评审。0010 重新划定普通直调验证、预热与严格持有的范围。0012、0016 约定原语、约束环与引导。0013、0015 约定异常和后端如何交还现场。新增的 0017、0018、0019 各自约束可用能力、实际存储和宿主寿命，与 0011 的指令效果、0014 的布局共同验证。三者都不能从已有架构决策直接推定为已批准。参见[锁定实现包的复核](../evidence/kernel-contracts.md)和[验收矩阵](../development/kernel-validation.md)。

[对象、调用和引导](../research/runtime-boundaries.md)对应 ADR-0014 至 ADR-0016。三项均为评审提案。用[实际 DLL 的私有约束](../evidence/corelib-boundaries.md)复核设计，分别以对象账本、跨后端轨迹与引导故障证据决定是否采纳。

[三项机制调研](../research/runtime-core.md)分别对应 ADR-0011 至 ADR-0013。按独立的证据和代价评审。即使不公开严格准备凭证，普通调用仍需正确的类型、控制流与根。

从零构建单内核的范围由 ADR-0009 确定。ADR-0010 的普通调用边界按实施基线处理，具体算法和可选宿主能力仍待实测。下列旧修订的结果不计入新内核。

2026-12-17 将 ADR-0004 至 ADR-0007 从 Proposed 转为 Accepted。研发采用 C++17、版本化 C 接口、共享寄存器 IR、选择性 AOT、精确根及分阶段方法版本设计。详见[阶段交付表](../product/ROADMAP.md)。

[静态库与独立宿主](../tasks/010-sdk.md)已有 Windows x64 标量包复验记录。[非移动 GC](../tasks/006-gc.md)、[选择性 AOT](../tasks/008-aot.md) 与[启动时差分选路](../tasks/012-dhe.md)各有自研子集的作者自检，具体输入与未测项见相应实施单。旧版 Wasm32 标量桥已在 Node、Chrome 和 Edge 验证，新增 IR v2 的跨目标验证范围见[复验记录](../tasks/verification.md)。ADR-0007 采纳方法身份规则和 P4 启动实验，产品启用仍需逐目标评审。
