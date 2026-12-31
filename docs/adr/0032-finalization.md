# ADR-0032 终结、依赖句柄与延迟执行

## 状态

Accepted

2026-12-31 项目负责人基于 [ADR-0032 评审决策材料](../evidence/adr-0032-decision.md) 正式批准采纳本决策，采用 **Option C（分阶段实施 Phase C1 + Phase C2）**。既有 R0 至 R8 函数表前缀与默认宿主继续保持完全封闭；终结执行与受控平台事件源仅通过新增版本化表尾 **`NCR_ApiR9::seal_profile`** 在封闭期显式不可变启用。`PinningRequired`、`ComInteropRequired`、实验开关（`SR.UsingResourceKeys()` / `com_absent_experiment`）与未获批的 `0x0600058a` 环境变量放行均保持严格封闭。

## 日期

2026-12-31（初稿 2026-12-30，2026-12-31 采纳）

## 背景

默认资源路径的一个冷分支会构造插值处理器并租用数组。共享池实例持有 ConditionalWeakTable。其 [Container](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Runtime/CompilerServices/ConditionalWeakTable.cs#L870-L952) 扩容时转交句柄，终结时可能再次登记自己。值引用键时，若值按普通强根保活，整个键值对就无法回收。简单的弱引用不能表达“只有键存活才持有值”。

另一条依赖是 [EventSource 初始化与注销](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Diagnostics/Tracing/EventSource.cs#L1524-L1715)。构造期间就可能发生外部登记，异常可能早于静态字段发布。虚调用 Dispose(false) 与显式 Dispose(true) 有不同效果。即使对象持有永久强根，仍须处理部分构造、回调、撤销和关闭。

## 决策目标

把对象可达性、终结工作和外部资源所有权分别取证。原版构造、终结、同步及异常语义不变。收集期间不能执行任意托管回调。未完成授权与退出协议时仍在业务写入前报告已知缺件。公开开放必须通过版本化显式配置与受控宿主提供方实现，零破坏既有 R0 至 R8 前缀与默认宿主安全边界。

## 备选方案

1. 永久固定相关对象或省略终结。会掩盖部分构造、复活、依赖释放与资源泄漏。
2. 收集或等待时直接在当前线程执行剩余方法。[LeanCLR 的实现](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/gc/gc_finalizer.cpp#L33-L168) 展示了小型实现的注册、提升、工作根和同步等待。线程静态、监视器重入、回调中再次分配和故障边界均需单独裁决。
3. 非移动精确堆只完成可达性与排队，身份独立的执行者在受控交接后处理可运行的方法。按照 [CoreCLR 的收集次序](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/gc/gc.cpp#L30500-L30696) 和[独立终结执行者](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/finalizerthread.cpp#L364-L459) 设计顺序，保留单个执行者持有运行权的内核约束。

## 最终决策

采纳第三项，并按 **Option C（Phase C1 + Phase C2）** 在 [DESIGN-036](../design/036-weak-lifetime.md) 与版本化 **`NCR_ApiR9`** 协议下分阶段实施。

1. 登记项绑定域、代次、实际闭合类型、最近的有效终结槽和对应计划。对象清零后、构造函数进入前完成登记，包括随后会抛出的构造。浅复制独立登记。缺闭包、运行权或登记容量时在最早可判定点失败。
2. 全量标记包括强根、上轮待处理和正在处理的对象。只要依赖键已标记，就沿对应值的全部引用继续标记，直到不再变化。先清掉不可达的短弱目标，再提升本轮未被抑制的候选、扫描其引用并再次收敛依赖边。此后清除死亡的长弱目标和无键的依赖对，最后清扫。依赖值不能自行使键存活。迭代必须有界，不能在半完成的标记上清扫。
3. 登记、抑制、待执行、执行中、已执行及下轮重登记分别维护。每次移交必须恰有一方负责保活。队列存活不能复原已经清空的短弱目标。可达性以每次真实收集为准。重登记对下一次满足条件的回收生效。
4. 等待者发布可恢复帧、临时根、异常、预算与已提交效果，交出执行权。拥有独立线程身份、线程静态和锁归属的执行者才可取项。回调中收集时同时扫描暂停和运行中的所有根。未证明可恢复的持锁等待、类型初始化器（`.cctor`）期间等待、嵌套等待、跨目标组合不进入。不能假设等待一定成功或在固定时间内完成。独立执行者等待自身时不推进队列。其他等待者要求回执覆盖进入等待前的全量收集，任务出队后继续处理期间的新增工作，直到正常取空。见[重入反例](../design/036-weak-lifetime.md)。
5. 终结抛出未处理异常不得作为等待者可捕获的普通返回。故障封闭域并保留首错（在 `NCR_CloseReport` 中以 `NCR_CALLBACK_FAILED` 交付）。关闭时禁止新登记，撤销未取工作，保活已取项直至回执。外部资源按所有权撤销和排空访问，在最后使用者退出后释放。关闭与故障清理不得代跑用户终结器或自动补偿业务效果。
6. **版本化 R9+ 显式封闭配置与 R0..R8 默认隔离：** 既有 R0 至 R8 表前缀、18 项声明及唯一导出 `ncr_query` 100% 保持不变；`seal` 与 `seal_static` 维持默认封闭（`default_authorized = false`）。新增 `NCR_ApiR9`（`base = NCR_ApiR8`）与封闭期不可变槽位 `seal_profile(context, profile, tracing)`（与 `seal`/`seal_static` 三向互斥），显式协商能力掩码（`NCR_CAP_RUNTIME_LIFETIME = 1`、`NCR_CAP_PLATFORM_EVENT_TRACING = 2` 且后者要求前者；未知能力位在有效打开目录上返回 `NCR_UNSUPPORTED`）与硬上限预算（`max_tickets_per_wait`、`max_worker_steps`、`max_resources`），并复用 R7 `request_close` + `advance` + `NCR_CloseReport` 完成确定性排空。
7. **Phase C1（`RuntimeLifetime` 协作统一）：** 在 `seal_profile(NCR_CAP_RUNTIME_LIFETIME)` 下统一 `CooperativeDriver` 与 `FinalizerExecutor` 为单一 `ExecutionGate` 单执行权协作会话，硬编码零实验开关 `LifetimePlanOptions{false, false}`，在准备期事务性闭合注册并固定终结器执行计划，支持同步调用与可选 R7 定时器协同并在关闭时确定性排空。
8. **Phase C2（受控 `PlatformEventTracing` 与 `TEST-080.4`）：** 在 `seal_profile(NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING)` 下要求宿主显式注入纯原生 `NCR_TracingProvider`（配异步 OS 线程安全、与 `ExecutionGate` 解耦的 `NCR_TracingHostGate`），通过高位隔离（`0x80000200u+`）认证服务将原版 `.NET 10.0.14` CoreLib `EventSource`/`EventProvider` 两层真实对象与终结模型接入 `vm::ResourceOwnershipTable`（早初始化失败回滚、`Dispose(true)` 与 `Dispose(false)` 区分、防重入回调排空、`RequiresExternalConfirmation` 静默确认与单次 `release_source` 释放），并以真实 Win32 ETW / 受控宿主提供方端到端实测闭合 `TEST-080.4`。严禁以静默 `SR.UsingResourceKeys()` 或静默空 `EventSource` 占位体绕过原版 IL。
9. **保留硬封闭边界：** `PinningRequired` 与 `ComInteropRequired` 继续明文拒绝（`NCR_UNSUPPORTED`）；**R6 静态 AOT 采纳子方案 B-1**（`StaticPackage protocol = 3`、`NCB1` `0u` 非终结见证与 `ncr_aot.exe` 保持严格非终结，拒绝终结/追踪静态包及混入）；**Wasm32 目标对 `seal_profile` 生命周期/追踪配置返回 `NCR_UNSUPPORTED`**（沿用 R7 定时器先例，保持普通 `seal` 与同步调用不受影响）；不批准 `0x0600058a` 环境变量静默放行。

## 决策理由

强图决定对象能否正常使用，工作根保证回调前后的寿命，资源登记决定谁有权释放外部对象。三者可以分别失效。托管异常不能替代宿主取消，真实回调结束也不能从方法已经返回推出。通过 `NCR_ApiR9::seal_profile` 与宿主注入提供方显式协商，既可在需要时以 100% 原版 IL 完整验证终结与平台事件源并闭合 `TEST-080.4`，又确保既有 R0..R8 宿主、R6 静态包和 Wasm32 零隐式授权蔓延。

## 正面影响

可以用无平台依赖的堆测试验证环、反向边和二次提升，用独立执行与统一协作测试验证恢复、重入、线程身份与故障关闭，再用受控宿主提供方与真实 Win32 ETW 适配器端到端验证早初始化回滚、回调排空与跨宿主隔离，同时保证 R0..R8 零回归。

## 负面影响

需要队列、计划租用、额外标记、统一门控交接与宿主侧追踪提供方实现。若增量收集在末阶段回到精确全量扫描，须报告 `fell_back = true` 与额外停顿，不能沿用原暂停上限。真实 CoreLib 错误路径中位于 `0x060039e8` 下游的非 ADR-0032 边界（如 `ResourceManager`、`0x06000909`、`0x0600058a`）仍须按各自设计独立评估，不因采纳本决策而被静默跳过。

## 适用范围

单内核 Windows x64 的 `NCR_ApiR9::seal_profile` 显式配置宿主（Phase C1 `RuntimeLifetime` 与 Phase C2 受控 `PlatformEventTracing`）。R0 至 R8 默认宿主、R6 静态包（子方案 B-1）、Wasm32 目标、`PinningRequired` 与 `ComInteropRequired` 维持显式封闭。旧[兼容性设计](../design/013-compatibility.md)中的同步等待经验不作为新内核授权。

## 重新评估条件

仅当未来需要开放 R6 终结静态包（子方案 B-2 独立协议与见证段）、Wasm32 非同步宿主泵送终结契约、无 COM 宿主上的 `WeakReference`/`ComAwareWeakReference` 裁决，或向默认宿主放开任意环境/固定能力时，必须另立新 ADR 重新评审，不得突破本决策第 6 至 9 条边界。
