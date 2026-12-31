# DESIGN-036 弱目标、依赖边与终结工作

[REQ-080](../product/PRD.md) · [ADR-0032](../adr/0032-finalization.md) · [BR-080](../domain/business-rules.md) · [DESIGN-036](../design/036-weak-lifetime.md) · [TASK-080](../tasks/TASKS.md) · [TEST-080](../development/acceptance.md)

## 1. 需求背景

[默认资源链](../research/r5-cli.md)触及共享池、类型缓存和事件源。把依赖值当强根会泄漏，提前清理长弱目标会破坏复活对象的身份。只有强根的堆无法表达这些差异。

## 2. 目标

在单执行权模型下，精确表述由谁持有观察目标、由谁执行以及何时允许释放。按已采纳的 [ADR-0032](../adr/0032-finalization.md)（Option C 分阶段实施），在保持 R0 至 R8 默认封闭与堆内语义独立可证的前提下，通过版本化 `NCR_ApiR9::seal_profile` 交付：

- **Phase C1（`RuntimeLifetime`）**：统一 `CooperativeDriver` 与 `FinalizerExecutor` 为单一 `ExecutionGate` 协作会话、固定预算与确定性 `NCR_CloseReport` 排空；
- **Phase C2（受控 `PlatformEventTracing`）**：通过宿主显式注入的纯原生 `NCR_TracingProvider` 与 `vm::ResourceOwnershipTable` 承接原版 `.NET 10.0.14` CoreLib `EventSource`/`EventProvider` 生命周期与真实 Win32 ETW 排空，端到端闭合 [TEST-080](../development/acceptance.md) 第 4 项。

## 3. 非目标

不改动既有 R0 至 R8 表前缀、不改变默认 `seal`/`seal_static` 的零终结封闭行为、不隐式启用后台线程或进程级环境/事件源。以下能力保持明确拒绝：`PinningRequired`、`ComInteropRequired`、实验开关（`resource_key_experiment` / `com_absent_experiment`）、静默 `SR.UsingResourceKeys()`、静默空 `EventSource` 占位体、未获批的 `0x0600058a` 环境变量放行、R6 终结静态包（子方案 B-2）及 Wasm32 后台终结线程。

## 4. 当前基础

[精确堆](../../src/gc/precise_heap.cpp)负责可达性和屏障，[托管堆](../../src/vm/managed_heap.cpp)连接布局与对象，[调用驱动](../../src/runtime/call_driver.cpp)负责执行。旧研究副本的等待线程同步调用未获本轮许可。

## 5. 总体设计

把短弱、长弱、依赖对分成三类。每个槽记录域和代次，释放后旧视图不能观察到后来复用的对象。短弱只观察普通存活。长弱允许观察已提升进入待终结图的对象。依赖边只有主对象存活时才向从对象传播。读取时先得到稳定对象和临时强根，再允许下一个安全点。

## 6. 详细设计

先标强根及仍在队列或执行的对象。依赖对和普通引用混合迭代，直到不产生新标记。短弱清理后，把本轮不可达且未被抑制的可终结对象转成工作根。重新扫描普通和依赖边，清理长弱及死亡依赖对，再清扫。扫描中不得重新进入托管代码。

登记按次数保存，不能把同一对象重复登记合并。默认构造后再登记两次时，10.0.14 参照可观察到三次回调。此时连续抑制一或两次均余两次。空主对象的依赖对只观察到双空，赋值不能使其自行恢复。区分实例构造抛出与精确类型初始化失败，后者还须沿父类链检查，不能将 BeforeFieldInit 类型的结果照搬。

| 事件 | 保活和状态 | 失败处理 |
| --- | --- | --- |
| 构造、复制 | 清零完毕先登记闭合终结方法。副本拥有独立记录 | 未验证真实槽或无登记容量，禁止交付对象。构造抛出保留登记 |
| 领取与执行 | 票据一次消费，正在执行的对象单独保活。暂停者的帧和根保持可枚举 | 错域、错代、重复领取不执行。托管故障与宿主错误分别保留 |
| 正常完成 | 复活以实际强根为准。再次登记在下一轮满足条件时生效 | 旧票据不能影响新轮次 |
| 关闭 | 禁止新增和领取，撤未领取项，已取项保活到确认返回 | 私有资源按所有者排空，等待期间禁止复用。不得在关闭时跑用户终结器 |

### 6.1 等待期间再次产生工作

独占执行权的初版以“本轮取空且没有在途回调”为等待完成条件。进入等待时记录已完成的全量收集代次，等待对应或更新的一次排空回执。每次回调返回后先提交当前票据，释放工作根，再领取下一项。已取对象在回执前始终有根。重登记与本轮登记互不替代。终结执行者在回调内等待自己时直接返回，不递归推进其他票据。无限重登记或反复创建对象仍共用外层预算。若提前关闭、被取消或预算耗尽，唤醒等待者并保留实际失败与已提交效果，不能报告排空成功。

依据为 [CoreCLR 等待与完成代次](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/finalizerthread.cpp) 中的 `FinalizerThreadWait`、`SignalFinalizationDone` 以及 [CoreLib 的 RunFinalizers 循环](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/GC.CoreCLR.cs)。这套协议依赖每个域只有一方可以执行托管代码。引入并行修改队列的执行者前，必须另证同步、回执顺序、代次回绕与丢失唤醒。

Windows x64 .NET 10.0.14 参照用未内联的工厂丢弃父对象。父终结方法首次进入时重新登记自己，按组构造子对象，主动收集，等待自己，并以 `KeepAlive(this)` 保活到末尾。外层依次收集后等待、直接再等待、再次收集后等待。三个时点观测到的父终结累计次数如下。

| 回调中的新增工作 | 父三次累计 | 第一轮返回时子、孙累计 |
| --- | --- | --- |
| 无 | 1、1、2 | 0、0 |
| 子不主动收集 | 1、1、2 | 1、0 |
| 子另建孙并主动收集 | 2、2、2 | 1、1 |

每组 30 个进程的父自等返回时，子均未执行。第三组的父可在自己的票据回执后、子触发的收集中再次就绪。该次实验足以排除“只处理等待入口时队长”及“每次等待同一对象至多执行一次”两条假设。未承诺其他模式下的线程交错顺序。

### 6.2 Phase C1 · `NCR_ApiR9` 统一协作驱动与终结执行者

1. **封闭期不可变配置（`NCR_ApiR9::seal_profile`）：** `NCR_ApiR9` 在冻结的 `NCR_ApiR8` 之后追加单槽 `seal_profile(context, profile, tracing)`（Windows x64 152 B，Wasm32 80 B，零隐式填充；公开导出仍仅 `ncr_query`）。`NCR_Profile`（双目标 32 B）固定能力掩码（`NCR_CAP_RUNTIME_LIFETIME = 1`、`NCR_CAP_PLATFORM_EVENT_TRACING = 2` 且后者要求前者）与有界额度（`max_tickets_per_wait` 默认 `64` / 上限 `65536`、`max_worker_steps` 默认 `1,000,000` / 上限 `100,000,000`、`max_resources` 仅启用追踪时允许非零，默认 `64` / 上限 `1024`）。结构/参数错误在接入前返回 `NCR_BAD_ARGUMENT`/`NCR_VERSION_MISMATCH`（`health`/`disposition` 为 `UNKNOWN`）；未知能力位须在句柄与打开目录校验后于 `NCR_STAGE_SEAL` 返回 `NCR_UNSUPPORTED`（`HEALTHY`/`CONTINUE`，目录保持未封闭）；`seal_profile` 与 `seal`/`seal_static` 三向互斥。
2. **单一共享 `ExecutionGate` 与无死锁交接：** 解除 `CooperativeDriver` 与 `FinalizerExecutor` 的互斥，由 `CooperativeDriver` 持有唯一 `ExecutionGate`（`RootBatch` 严格为同质 `const gc::ObjectRef*`，禁止混入 `ManagedStop*`），并维持全局单执行权 `status_.executing <= 1`（由 `enter_when_idle`/`resume_when_idle` 在门内强制核验）。空闲期不持有执行租约；同步 `invoke_i32`/`invoke_values` 借用临时 `SyncScope` 租约（且 `SyncScope` 必须完整覆盖 `invoke_values` 返回对象与异常的 `host_publish`，防止发布前被外部回收）；协作续体沿用 `job.lease` 并始终向 `block`/`poll`/`scan_owned` 传入 `active_roots_ = job.roots`，防止 `job.roots` 被清空。`FinalizerExecutor::drain()` 安装统一 `managed_stop` 并保持锁有向无环图顺序（`PausePhase::Scanning -> FinalizerExecutor::mutex_` 仅读 POD 快照 `->` 非阻塞 `ExecutionGate::admission_`，`abort_worker` 释放 `mutex_` 后再调用 `resume_when_idle`）。统一扫描器通过构造期捕获的 `StaticState::RootSource` 遍历静态根，叠加父帧、工作帧、门内 `RootBatch` 与 `ManagedHeap::collect_from`（含 `host_roots_`、`GcNormal` 与监视器根），且在 `managed_stop`/`worker_managed_stop` 保留关闭期 `close_finalizers()` 与扫描故障锁存。
3. **准备期闭合登记、缓存固定与三层分派新鲜度：** `seal_profile` 硬编码 `LifetimePlanOptions{false, false}`（通过 `plan_managed_lifetime` 与 `plan_host_lifetime` 规划，严禁接入实验开关）。`validate_edges` 无条件在准备期拒绝泛型工厂创建可终结对象；`Phase::Prepare` 以有界工作表事务性规划并编译所有直接与传递可终结类型（`NewObject` 与 `clone_finalizable`），失败整批回滚（`steps = 0`、`effects = 0`），成功项计入 `finalizer_bytes` 并对 `evict_programs()` 免疫。分派新鲜度在准备期、等待前（父线程释放 `mutex_` 执行 `RefreshPrograms` 且仅在 `Phase::Parent` 替换计划）及 `drain()` 调用前三级校验，失败即封闭域。
4. **生命周期状态机与 `NCR_CloseReport` 排空：** `seal_profile` 成功后置 `needs_drain() = true`（直接同步 `close()` 返回 `NCR_WRONG_STATE`），但 `timer_mode_active()` 保持 `false` 直至首次 `start_timer` 或 `request_close`，因此同步 `resolve`/`resolve_values`/`invoke_i32`/`invoke_values`/`release_ref` 及可选定时器均可正常使用。`request_close` + `advance` 先校验 `report_capacity >= 32`（短缓冲返回 `NCR_BUFFER_TOO_SMALL` 且可重试），再撤销未领取终结项（绝不代跑用户终结器）、安全退役未释放 R8 `host_roots_`、由统一模式 `FinalizerExecutor::close()` 仅执行撤销/分离/线程汇合，并由 `CooperativeDriver::advance()` 统一收尾 `gate_.try_finish_close()`、监视器退役与 `NCR_EVENT_CLOSED` 交付；终结器未处理异常在 `CompletionQueue::owner_fault` 与 `NCR_CloseReport` 中锁存为 `NCR_CALLBACK_FAILED`（非 `NCR_MANAGED_EXCEPTION`）。`RuntimeSession` 字段按 `driver, registry, finalizers, producer, tracing` 声明，确保严格逆序析构 `tracing -> producer -> finalizers -> registry -> driver`。

### 6.3 Phase C2 · 受控平台事件源与外部所有权排空

1. **原版两层对象模型与高位隔离服务（`0x80000200u+`）：** 完整保留原版 `.NET 10.0.14` CoreLib 两层真实托管对象与终结槽：`ArrayPoolEventSource`/`EventSource`（168 B，终结槽 `0x06009b2e`）与 `OverrideEventProvider`/`EventProvider`（48 B / 36 B，终结槽 `0x06009ac9`）及 `EtwEventProvider`/`EventPipeEventProvider`、`GCHandle<T>` 与 38 字节 RVA `ProviderMetadata`。在独立服务目录 `src/bcl/net10/tracing_services.{h,cpp}` 中定义 24 项高位隔离标签 `0x80000201u..0x80000218u`（含限定于 `0x06009b32`/`0x06009ac8` 的 `EnterEventListenersLock` 与 `ExitEventListenersLock`，与普通 `Service` 及 `LifetimeService` `0x80000100u+` 互斥）及 `prove_tracing_wrapper` / `valid_tracing_service_site`（准备与编译双重校验，含非虚调用与接收者判空校验；`Phase::Prepare` 同步扫描 `TracingService::NewProviderWeakRef` 将 `WeakReference<EventProvider>` 注册进 `FinalizerExecutor`；`allows_lifetime_finalizer_hierarchy` 与 `compile_finalizer` 严格按 `allow_tracing` 门控），从而以原版 IL 执行 `EventSource::.ctor`/`Dispose(true)`/`Dispose(false)`/`Finalize()`、`EventProvider::Register`/`Unregister`/`Finalize()` 与 `ArrayPoolEventSource::.cctor`（`0x060039e8`），同时保持 `ComInteropRequired`、`PinningRequired`、EventPipe 会话 QCall、反射与 `0x0600058a` 严格封闭。
2. **宿主注入提供方与异步安全原生门控：** 启用 `NCR_CAP_PLATFORM_EVENT_TRACING` 时宿主必须在 `seal_profile` 提供非空 `NCR_TracingProvider`（纯 `NCR_CALL` 原生钩子：`register_source`、`set_metadata`、`revoke_source`、`poll_quiescent`、`release_source`、`write_event`；`NCR_TraceEvent` 96 B 零填充并以 `((uint64_t)offset << 32) | length` 传递借用 UTF-8 载荷，禁止暴露托管指针）。运行时在 `TracingSession` 内长期保活不可变 `NCR_TracingHostGate`（`try_enter_callback`、`update_enable_state` 强制同线程有效 `callback_lease`、`exit_callback`、`confirm_quiescent`），该门控绝不访问 `api.cpp` 线程局部诊断、`registry_mutex` 或 `ExecutionGate`，从结构上消除阻塞式 `advapi32!EventUnregister` 在单所有者门控上的死锁。
3. **所有权绑定、早初始化回滚与非死锁排空：** `TracingSession` 将每条外部登记挂入 `vm::ResourceOwnershipTable`（以可终结的 `OverrideEventProvider`/`EventProvider` 为 `ResourceOwner`，按 `CallProgram::Purpose::Finalizer` 与活跃票据区分 `ExplicitClose` 与 `OwnerFinalized`，在创建期预分配免 GC 的 `listeners_lock_`）。`EventSource::Initialize` 的 `InitScope` 按 `(event_source, frame_depth)` 登记，无论命中 `ReportOutOfBandMessage` 还是因预算/OOM/门控撤销提前展开帧，均自动回滚未提交提供方并同时清零托管原生句柄与 `_gcHandle`（外部确认模式下非阻塞进入 `Revoking`，待 `TracingSession` 泵送完成单次 `release_source`，绝不阻塞 VM 线程）。关闭排空期间遵循三态收敛：`poll_quiescent` 返回 `0` 则继续 `NCR_EVENT_PENDING` 且不释放；`poll_quiescent` 返回错误则锁存 `NCR_CALLBACK_FAILED` 且永不释放未静默资源；仅在静默且在途归零后于 NovaCLR 所有者/工作线程调用至多一次 `release_source`（`confirm_quiescent` 在 OS 线程永不直接调用 `release_source`），若返回 `UNKNOWN`/`FAILED` 或错误状态则锁存 `NCR_CALLBACK_FAILED` 至 `NCR_CloseReport` 并完成 `NCR_EVENT_CLOSED` 收尾，永不二次释放或无限自旋。真实 Win32 ETW 宿主适配器通过独立工作项执行 `EventUnregister` -> `confirm_quiescent` -> 置 `quiescent` 标志，并在 `release_source` 中先 `WaitForThreadpoolWorkCallbacks` 再 `CloseThreadpoolWork`，同时保持 `novaclr.lib` 的 `INTERFACE_LINK_LIBRARIES` 零变化。
4. **诚实的下游边界：** 按 `SR.UsingResourceKeys() == false` 的原版 IL 实测，解除 `0x060039e8` 后现有默认错误路径将如实推进至非 ADR-0032 的 CoreLib 边界（如 `SR::InternalGetResourceString` -> `ResourceManager` -> `0x06000909`、`0x0600058a` 等）；本设计严禁为凑数字静默启用 `SR.UsingResourceKeys()` 或提供空 `EventSource` 桩。

## 7. 影响范围

[根契约](018-frame-roots.md)、解释和静态后端、精确堆、核心类型、[域关闭](024-host-lifecycle.md)、`include/novaclr/api.h`（`NCR_ApiR9`）、[ABI 契约](../contracts/ABI.md)及 `scripts/check_docs.py`。**R6 静态 AOT 严格执行子方案 B-1：** `seal_static` 仅允许非终结普通包（`protocol = 3`、`NCB1` `0u` 见证与 `ncr_aot.exe` 保持不变），与 `seal_profile` 互斥，且 `mixed_manifest.cpp` 与 `call_driver.cpp` 均硬拒绝 `0x80000200u+` 标签、`plan.tracing_enabled` 及活跃/锁存的生命周期或追踪状态，绝不借解释执行补入未授权终结方法。**Wasm32** 保持 `NCR_ApiR9`（80 B）表结构，对 `seal_profile` 生命周期/追踪请求在 `NCR_STAGE_SEAL` 返回 `NCR_UNSUPPORTED` 且保持目录打开可用。

## 8. 风险与应对

紧急中止时只允许确定的原生撤销。预算不足、标记中断、帧展开中止或根不完整时不能部分清扫或泄漏未提交追踪资源。增量模式在存在终结器或弱引用时回退至精确全量末阶段，须经 `fell_back = true` 显式上报额外停顿，不能沿用原暂停上限。`NCR_Profile` 全部额度须在 `NCR_STAGE_SEAL` 执行硬上限校验。保留先前的未知组合、固定句柄、COM 弱引用与 R6/Wasm32 拒绝。

## 9. 测试方案

1. **堆与重复登记：** 反序登记 A→B、B→C，只保留 A 验证三者，再撤 A 且让 C 引回 A，验证全灭；A 转为待终结对象后验证第二轮依赖仍存活、短弱已清空、长弱观察复活与最终回收；核对重复登记/抑制计数与全量/增量一致。
2. **Phase C1 统一协作与 R9 契约：** 覆盖 `NCR_ApiR9` 双目标布局与 C11/C++17 声明、R0..R8 旧目标文件重链与默认 12/12 零步拒绝、`seal_profile` 与 `seal`/`seal_static` 三向互斥、统一 `ExecutionGate` 并发暂停与 `job.roots`/`host_roots_` 保活、增量 `fell_back = true`、终结未处理异常经 `NCR_CloseReport` 交付 `NCR_CALLBACK_FAILED`、关闭不代跑用户终结器及 Wasm32 `NCR_UNSUPPORTED` 回归。
3. **Phase C2 受控追踪与 `TEST-080.4`：** 覆盖 24 项 `TracingService` 站点篡改负控、`ArrayPoolEventSource::.cctor` 与自定义 `EventSource` 原版 IL 端到端执行、`set_metadata` 失败与预算/OOM 中止触发的 `EarlyInitRollback`、`Dispose(true)` vs `Dispose(false)` 行为对照、OS 线程 `NCR_TracingHostGate` 回调并发与 `poll_quiescent`/`release_source` 三态排空（含 `UNKNOWN`/`FAILED` 单次释放）、真实 Win32 ETW `advapi32!EventRegister`/`EventUnregister` 宿主端到端验证及 R6 B-1 `0x80000200u+` 拒绝。

## 10. 迁移与回滚

按“治理与设计文档（Stage 8.1A）→ `NCR_ApiR9` 头文件与 ABI 契约同步（Stage 8.1B）→ Phase C1 统一协作与生命周期 → Phase C2 受控追踪与真实 Win32 ETW 适配器 → 双配置与 Wasm32 全量复验（Stage 8.1C）”顺序推进。任一步未通过时保留旧 R0..R8 行为不变；失败后先停止新准入并按 `request_close` + `advance` 排空在途使用，再整包回退至 `final10` 冻结基线。

## 11. 实施顺序

ABI 与主机组落实 `NCR_ApiR9`、检查器与 R0..R8 重链；线程与 VM 组实现 Phase C1 `CooperativeDriver` + `FinalizerExecutor` 统一与目录状态机；资源与 BCL 组实现 Phase C2 `TracingService`、`TracingSession`、`vm::ResourceOwnershipTable` 桥接与真实 Win32 ETW 宿主适配器；审计组与集成组按双配置 Debug/Release、R6 B-1 与 Wasm32 独立复验并留档。

## 12. 验收

按 [TEST-080](../development/acceptance.md) 全部四项条款逐项核验，明确区分 R0..R8 默认封闭拒绝、Phase C1 `RuntimeLifetime` 显式配置与 Phase C2 真实平台提供方（`TEST-080.4`）三类同源证据。实际通过范围只以[证据记录](../evidence/kernel-r5.md)为准。
