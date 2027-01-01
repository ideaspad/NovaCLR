# ADR-0035 R9 受控平台、同步与零泄漏只读环境服务

## 状态

Accepted

2027-01-01 项目负责人基于已推送洁净基线 **`4ff169e`**（`final17b`）正式批准采纳本决策（决策 **A2 + A3**）：严格维持既有 R0 至 R8 默认公开宿主（`seal` / `seal_static`）封闭边界不变（遵循 [ADR-0032](0032-finalization.md) 第 6 条），仅在 **Windows x64** 显式受控配置 **`NCR_ApiR9::seal_profile`** 下，通过独立高位隔离命名空间 **`0x80000400u`**（全部 **27 项**标签 `0x80000401u..0x8000041bu`：7 项支柱核心服务 + 20 项调用方锁定冷异常抛出与辅助守卫）开放三项受控、确定性、零宿主泄漏的平台与同步服务支柱，并同步建设严格增量的 R9 端到端兼容验证矩阵（`--profile r9-c2`）。公开 C ABI（[include/novaclr/api.h](../../include/novaclr/api.h)，`af03ea36...`）**零变更**，唯一公开导出仍为 `ncr_query`；R6 静态 AOT（子方案 B-1）硬拒绝全部 27 项 `0x80000400u` 服务标签；Wasm32 对 `seal_profile` 维持 `NCR_UNSUPPORTED`。

**Wave 15 `final18` 实施验收结论：** 上述三支柱、全部 27 项服务标签（`0x80000401u..0x8000041bu`）及增量 `--profile r9-c2` 双口径验证矩阵已在同源双配置基线 **`final18`**（`E:/nova-sw-integrator/final18`，`415/415` 源码一致，`116` 生产单元 / `114` Win-x64 对象 / `112` Wasm32 对象仅 `ncr_query`，**272/272** CTest D+R，**3/3** 独立对抗复审 `SOUND`、`18/18` 发现全部闭合）完成落地：默认 R0–R8 保持零蔓延（R5 `188/232`、`TEST-050` `1,042/1,436`、`surface` `4,879/8,170`），`--profile r9-c2` 实测 `TEST-050` `five` 跃升至 **`1,268/1,436`（`+226`，C# 14 `79.2%` `640/808`）**、3-batch `surface` 跃升至 **`5,455/8,170`（`+576`）**、Pure-C11 `ADR-0035` 参照 `22/22` 逐位一致且 `7/7` `SR` 入口全清 `0x060000DE`（`0` `DIFFER`、`0` `SR.UsingResourceKeys()` 绕过，完整证据见 [R5–R9 同源基线（final18）](../evidence/kernel-r5.md)）。

## 日期

2027-01-01

## 背景

在 Wave 14 已推送同源基线 `4ff169e`（`final17b`，见 [R5–R9 同源基线](../evidence/kernel-r5.md)）上，默认 R0 至 R8 宿主的零 ADR 立即匹配空间（Tier A1 `112/112`）已全部收口。进一步对 `final17b` 执行纯 C11 R9 C2（`NCR_ApiR9::seal_profile(NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING)`，覆盖已采纳的 [ADR-0032](0032-finalization.md) 与 [ADR-0034](0034-r9-resources.md)）全量实证基线观测（共 9,900+ 行，Debug == Release 零偏差、零 `DIFFER`）后，发现 R9 C2 下的剩余首拒高度收敛于三条明确的平台与同步边界（CoreLib 10.0.14 `MVID 47f87616-cc44-40db-91db-a39140060003`）：

1. **处理器拓扑、线程身份与域堆内存查询（`0x060000DE` 等）：** 全部 **`44/44`**（100%）R5 `installed.py` 拒绝、`334` 条 `TEST-050` `five` 拒绝、`2,448/2,751`（89.0%）3-batch `surface` 从 `060039E8` 推进后的拒绝，以及全部 **`7/7`** R9 C2 `SR` 入口均直接停于 `Interop+Kernel32::GetCurrentProcessorNumberEx`（`0x060000DE`）。其同源闭环还依赖 `ProcessorIdCache::ProcessorNumberSpeedCheck`（`0x0600417D`，含非确定性 `Stopwatch` 墙钟微基准死循环）、`Environment::GetProcessorCount`（`0x06000553`）、`Environment::get_CurrentManagedThreadId`（`0x06000548`）及 `GC::GetMemoryInfo`（`0x060005C6`）。
2. **C# 14 `System.Threading.Lock` 慢路径（`0x0600402E` / `0x06004033`）：** `TEST-050` `five` 中 **`30`** 条 C# 14 `Lock` 拒绝均停于 `Lock::TryEnterSlow`（`0x0600402E`）局部 `[10]` 的 `ThreadBlockingInfo` 原始指针字段（`void*` / `ThreadBlockingInfo*`），且 `Lock::Exit` 静态拉入 `Lock::SignalWaiterIfNecessary`（`0x06004033` -> `EventWaitHandle::Set` -> `SafeWaitHandle`），但无竞争入锁、同线程重入与 `timeoutMs == 0` 非阻塞尝试本身均为纯托管 IL。
3. **只读环境变量查询（`0x0600058A` / `0x0600058B`）：** `TEST-050` `five` 的 **`20`** 条拒绝与 3-batch `surface` 的 **`104`** 条拒绝停于 `Environment::GetEnvironmentVariableCore`（`0x0600058A`），而 `SharedArrayPoolStatics::.cctor` 与 `Lock::.cctor` 同步依赖 `0x0600058B`（`GetEnvironmentVariableCore_NoArrayPool`）及 `0x0600058A`。三支柱合计覆盖 `TEST-050` `five` **`384/394`（97.5%）** 与 3-batch `surface` **`2,552/3,291`（77.5%）** 的 R9 C2 首拒位点。

## 决策目标

1. **严守 R0–R8 默认封闭与零 ABI 破坏**：R0 至 R8 默认宿主、R6 静态 AOT（子方案 B-1）、Wasm32 目标与冻结的 [include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）保持 100% 不变；所有新增能力严格限定为 Windows x64 `NCR_ApiR9::seal_profile` 显式 opt-in。
2. **完全确定性与零宿主环境/OS 秘密泄漏**：不调用 Win32 进程环境、物理核数、系统总内存、OS 线程 ID 暴露或内核等待句柄 API；同一域在同一输入下跨次运行产生确定性结果，绝不向托管代码泄漏宿主 Windows 环境变量或内存拓扑。
3. **严格遵守原版 IL 与反篡改边界**：沿用 [ADR-0008](0008-bcl-il.md) 与 [ADR-0031](0031-runtime-boundaries.md)，仅在经 CoreLib MVID、原始字节、局部签名与 EH 精确核验的受限边界上提供最小投影或服务，绝不借注入虚假环境变量（如 `DOTNET_SYSTEM_GLOBALIZATION_INVARIANT="1"`）绕过原版逻辑。
4. **双口径诚实验证**：建立严格增量的 `--profile r9-c2` 验证矩阵与既有不可变 R0–R8 默认基线并行比对，诚实暴露并保留未获批的下游边界（如 ICU/NLS、`ResourceManager`/`ResourceReader` 裸指针与卫星加载）。

## 备选方案

1. **维持现状（R9 不开放处理器拓扑、`Lock` 慢路径与只读环境）**：风险最小，但 R9 C2 下 `ArrayPool<T>.Shared`、`DefaultInterpolatedStringHandler`、`System.Threading.Lock`、`CultureInfo.InvariantCulture` 与全部 `7/7` `SR` 链路均卡死在首批边界，无法发挥 R9 `seal_profile` 的完整受控验证价值。
2. **直接开放真实 Win32 P/Invoke（`GetCurrentProcessorNumberEx`、`GetEnvironmentVariableW`、`CreateEventExW`、`GlobalMemoryStatusEx`）或向默认 R0–R8 放开**：会向托管代码泄漏宿主环境变量秘密、真实 OS 句柄与物理硬件拓扑，在单执行权 `ExecutionGate` 上制造阻塞式 `WaitOne` 死锁风险，并破坏 R0–R8 冻结基线与 Wasm32/嵌入式隔离契约。
3. **在 Windows x64 `NCR_ApiR9::seal_profile` 下采纳三支柱确定性、零泄漏、非阻塞受控服务，并配套增量 `--profile r9-c2` 验证矩阵（Decisions A2 + A3）**：零修改 `api.h`，零 Win32 OS 秘密/句柄泄漏，以高位隔离命名空间 `0x80000400u` 与 CoreLib 精确字节核验严格守住 R0–R8、R6 B-1 与 Wasm32 边界。

## 最终决策

采纳第三项（**Decisions A2 + A3**），自基线 **`4ff169e`**（`final17b`）起在单内核中按 [DESIGN-037](../design/037-r9-platform-sync.md) 实施以下规则：

### 1. 宿主矩阵、零 ABI 变更与高位隔离门控

[include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）保持逐字节不变，唯一公开 C 导出仍为 `ncr_query`。全部三支柱服务及其调用方锁定冷异常/辅助守卫归入独立高位隔离命名空间 **`0x80000400u`**（`platform_sync_service_tag_base = 0x80000400u`，共 **27 项**标签 `0x80000401u..0x8000041bu`，携带 `lifetime_service_flag = 0x80000000u`，硬编码 `default_authorized = false`），仅在 Windows x64 `NCR_ApiR9::seal_profile` 封闭域（[catalog.cpp](../../src/runtime/catalog.cpp) `allow_platform_sync = profiled`）启用：

| 宿主配置 / 目标 | `0x80000401u..0x8000041bu` 服务行为（27 项） | 必须维持的不变量 |
| --- | --- | --- |
| Windows x64 R0–R8 默认宿主（`seal`） | **严格拒绝**（`NCR_STAGE_PREPARE` 返回 `NCR_UNSUPPORTED`，`steps = 0`，`effects = 0`） | 默认 R0–R8 基线（R5 `188/232`、`TEST-050` `1,042/1,436`、`surface` `4,879/8,170`）零放行蔓延 |
| Windows x64 R6 静态 AOT（`seal_static` / `ncr_aot.exe`） | **严格拒绝**（保持子方案 B-1） | `protocol = 3`、`NCB1` `0u` 非终结见证不变，[mixed_manifest.cpp](../../src/aot/mixed_manifest.cpp) 拒绝全部 27 项 `0x80000400u` 标签 |
| Wasm32（所有模式） | 编译期关闭；`seal_profile` 返回 `NCR_UNSUPPORTED`；普通 `seal` 保持默认拒绝 | 零 Win32/OS 导入，不影响 Wasm32 12/12 全矩阵 |
| Windows x64 R9 显式受控配置（`NCR_ApiR9::seal_profile`） | **受控开放**三支柱确定性服务与 20 项冷异常/辅助守卫（C1 与 C2 按已验证配置生效） | 零 `api.h` 变更、零 OS 秘密/句柄泄漏，沿用 `request_close` + `advance` 确定性排空 |

### 2. 支柱 1 · 确定性单所有者处理器拓扑、逻辑线程身份与域堆内存信息（`0x80000401u..0x80000405u`）

- **`0x80000401u` (`ProcessorNumberEx` — `0x060000DE` `Interop+Kernel32::GetCurrentProcessorNumberEx(out PROCESSOR_NUMBER)`)**：核验 CoreLib MVID、20 字节原 IL、局部签名 `0x1100003A` 与 `PROCESSOR_NUMBER`（`{ushort Group, byte Number, byte Reserved}`）布局后，投影消除 `pinned` 与 `0x06000144` P/Invoke，确定性写入 `{0, 0, 0}` 并返回 `0u`；`Thread::GetCurrentProcessorNumber`（`0x06003EED`）继续执行原版 IL 并返回 `0`。
- **`0x80000402u` (`ProcessorSpeedCheck` — `0x0600417D` `ProcessorIdCache::ProcessorNumberSpeedCheck()`)**：核验 CoreLib MVID 与 261 字节原 IL 后，消除非确定性 `Stopwatch` 墙钟微基准循环，确定性置 `s_processorIdRefreshRate = 0` 并返回 `true`，使 `ProcessorIdCache::GetCurrentProcessorId`（`0x0600417C`）按原版 IL 走快速路径。
- **`0x80000403u` (`ProcessorCount` — `0x06000553` `Environment::GetProcessorCount()`)**：核验 CoreLib MVID 与 QCall 签名 `000008`，确定性返回 **`1`**（与单所有者 `ExecutionGate` 一致，零宿主机核数泄漏），贯通 `Environment::get_ProcessorCount() == 1`、`get_IsSingleProcessor() == true`、`Lock::get_IsSingleProcessor() == true` 与 `SharedArrayPoolStatics::GetPartitionCount() == 1`。
- **`0x80000404u` (`CurrentManagedThreadId` — `0x06000548` `Environment::get_CurrentManagedThreadId()`)**：核验 CoreLib MVID 与 InternalCall 签名 `000008`，确定性返回逻辑域线程编号（域主所有者线程返回 **`1`**，`FinalizerExecutor` 独立工作线程返回 **`2`**），零 Win32 OS 线程 ID 泄漏。
- **`0x80000405u` (`GcGetMemoryInfo` — `0x060005C6` `GC::GetMemoryInfo(GCMemoryInfoData, int)`)**：核验 CoreLib MVID 与 `GCMemoryInfoData` 闭合字段布局、`GCKind` 参数与非空数据校验，仅从当前域 `vm::ManagedHeap` 填充域内堆统计信息，绝不调用 `GlobalMemoryStatusEx` 或泄漏宿主机物理内存。

### 3. 支柱 2 · `System.Threading.Lock` 非阻塞慢路径与竞争安全失败封闭（`0x80000406u`）

- **`0x80000406u` (`FailContendedLockWait`)** 配对两处精确核验的 CoreLib IL 包装投影，其余 `System.Threading.Lock`、`Lock+Scope`、`Lock+State` 与 `Lock+ThreadId` 100% 执行未修改原版 IL：
  1. **`0x0600402E`（`Lock::TryEnterSlow`）**：精确核验 CoreLib MVID、654 字节原始 IL、`0x11000726` 局部签名与 2 条 EH 子句；**原样保留**非阻塞前缀与尾声 IL（首次 `[ThreadStatic] t_threadId` 初始化、`State::TryLock`、同线程重入递增及 `uint32` 溢出抛出 `LockRecursionException`、以及竞争且 `timeoutMs == 0` 返回 `ThreadId(0)` 使 `TryEnter(0)` 返回 `false`），仅将跨线程阻塞自旋/等待尾段（`IL_0059..IL_028D`）替换为调用 `FailContendedLockWait`（抛出 `Failure{Error::Unsupported, "Contended Lock requires a blocking path"}`，与 [monitor_state.cpp](../../src/vm/monitor_state.cpp) 语义对称）。
  2. **`0x06004033`（`Lock::SignalWaiterIfNecessary`）**：精确核验 CoreLib MVID 与 22 字节原始 IL，投影为调用 `FailContendedLockWait`（在无阻塞等待者下不可达，状态被破坏时亦立即失败封闭）。
- **零 OS 句柄、零死锁与真实 T1/T2 隔离**：绝不分配 Win32 `CreateEventExW` / `AutoResetEvent` / `SafeWaitHandle`，在单执行权 `ExecutionGate` 上零死锁；主所有者线程 `T1` 与 `FinalizerExecutor` 线程 `T2` 保持真实独立的 `[ThreadStatic] t_threadId` 隔离，使 `T1` 持锁时 `T2` 观测 `IsHeldByCurrentThread == false`、`TryEnter(0) == false`、阻塞 `Enter()` 经 `FailContendedLockWait` 封闭，且 `T2` 可独立持有与释放自身 `Lock`。

### 4. 支柱 3 · 零泄漏宿主受控只读空环境（`0x80000407u`）

- **`0x80000407u` (`EmptyEnvironmentVariable`)**：同时绑定 **`0x0600058A`**（`Environment::GetEnvironmentVariableCore`，核验 116 字节 IL 与 `0x11000117` 局部）与 **`0x0600058B`**（`Environment::GetEnvironmentVariableCore_NoArrayPool`，核验 81 字节 IL 与 `0x1100011F` 局部），无条件返回 `null`（0 次操作系统调用，0 宿主 Windows 环境变量读取与秘密泄漏）。
- **R9 专属 `FactKind::Null` 静态折叠与原版入口保留**：在 [managed_plan.cpp](../../src/prepare/managed_plan.cpp) 与 [field_facts.cpp](../../src/prepare/field_facts.cpp) 中，仅当 R9 平台同步服务开启时将 `0x0600058A`/`0x0600058B` 返回值折叠为 `FactKind::Null`（默认 R0–R8 绝不折叠）；公开入口 `0x06000559`（`Environment::GetEnvironmentVariable(string)`）100% 执行原版 IL，保证空参数抛出真实 `ArgumentNullException`（`ParamName == "variable"`）。
- **严格红线**：**绝不**注入虚假环境变量（如 `DOTNET_SYSTEM_GLOBALIZATION_INVARIANT="1"`）；`SetEnvironmentVariable*`（`0x0600058C`）、`GetEnvironmentVariables`（`0x0600058D`）、注册表环境读取（`0x06000571–0573`）、环境变量展开（`0x0600057D`）与 `GetFolderPathCore`（`0x06000578`）均维持 100% 严格封闭。

### 4.5 调用方锁定冷异常抛出与辅助守卫（`0x80000408u..0x8000041bu`，20 项）

沿用 [ADR-0034](0034-r9-resources.md)（`0x8000030au..0bu`）先例，为支柱 1–3 覆盖的 CoreLib 方法内部冷抛出与清零辅助边界分配 20 项严格锁定调用方与精确 IL 偏移的服务标签（`0x80000408u..0x8000041bu`，详见 [platform_sync_services.h](../../src/bcl/net10/platform_sync_services.h) 与 [DESIGN-037](../design/037-r9-platform-sync.md) §6.1）：

- **零 `SR::UsingResourceKeys()` 绕过**：保持 `SR.UsingResourceKeys() == false` 不变，仅在精确核验的 CoreLib 冷抛出站点上构造并抛出与 `.NET 10.0.14` 逐字符一致的真实托管异常（完整对齐异常类型、`HResult`、`ParamName` [6 项带参服务强制运行时 `String` 类型检查]、装箱 `ActualValue` 与 22 项 `_message` 文本），避免仅因冷错误格式化就拉入未获批的 ICU/NLS 或 `TextInfo` 固定局部；对无法静默替代的通用 `DefaultInterpolatedStringHandler::AppendCustomFormatter<T>`（`0x060082C7`）以 `0x8000041bu`（`FailCustomFormatter`）在校验签名匹配后失败封闭。
- **步数、分配与反篡改加固**：`ClearArrayPoolBuffer`（`0x80000412u`）按每 16 KiB（`max_batch_bytes`）经 `charge_steps` 扣费；多对象异常分配经 `before_alloc_batch`/`should_collect_batch` 预检并触发压力收集；`validate_platform_sync_wrapper` 在 `compile_lifetime` 阶段二次核验全部投影包装的受检 IR 体；[dispatch_map.cpp](../../src/types/dispatch_map.cpp) 采用两阶段显式 `MethodImpl` 解析与收紧的非别名检查，封堵类 `MethodImpl` 与 `Finalize` 槽别名绕过。

### 5. 严格增量的 R9 端到端兼容验证矩阵（决策 A2）

在 R5 `installed.py`、`TEST-050`、`TEST-078` 与 3-batch `surface` 上增加可选 **`--profile r9-c2`** 模式（默认无参数运行保持 100% 逐字节不变）。`--profile r9-c2` 宿主仅包含已安装公开头 [include/novaclr/api.h](../../include/novaclr/api.h)（`0` 私有头），通过 `NCR_ApiR9::seal_profile(NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING)` 与受控追踪提供方运行并经 `request_close` + `advance` 排空，与默认 R0–R8 基线并列留存证据，绝不以 R9 结果替代默认 R0–R8 验收。

### 6. 显式非目标与持续封闭边界

本决策明确不开放以下能力，任何触及仍须在对应位点诚实拒绝：`PinningRequired`、`ComInteropRequired`、`Interop::GetRandomBytes` / `BCryptGenRandom`、ICU/NLS/全球化平台调用（如 `0x06000024` `LoadICU`、`GetLocaleInfoCore`/`LCMapStringEx`/`GetUserPreferredUILanguages`）、`ResourceManager`/`ResourceReader` 裸指针（`byte*`/`PinnedBufferMemoryStream`）与卫星/磁盘文件加载、用户非安全重解释（Cat B `B7`）、动态反射（`Activator::CreateInstance` / `RuntimeHelpers::RunClassConstructor`）、`Environment::FailFast`、`GetSystemInfo`/`NtQuerySystemInformation`，以及公开头 `include/novaclr/api.h` 任何改动。

## 决策理由

三支柱解决的均是 R9 受控托管路径（`ArrayPool<T>.Shared`、`DefaultInterpolatedStringHandler`、`System.Threading.Lock`、`CultureInfo.InvariantCulture` 与 `Environment::GetEnvironmentVariable`）在单所有者嵌入沙箱中的高频必需依赖，且全部可在不接触宿主机真实 OS 环境变量、内核等待对象或硬件拓扑的前提下给出语义精确、完全确定、零泄漏且不破坏 `api.h` 的实现。与增量 `--profile r9-c2` 矩阵结合，既能完整量化 R9 受控能力收益，又确保 R0–R8 默认封闭基线与 [ADR-0032](0032-finalization.md) 第 6 条承诺丝毫不动摇。

## 正面影响

- 在 Win-x64 R9 `seal_profile` 下完整打通 `ArrayPool<T>.Shared`、`DefaultInterpolatedStringHandler`、`ProcessorIdCache`、非阻塞 `System.Threading.Lock`（含真实 T1/T2 线程静态隔离）、`Environment::GetEnvironmentVariable` 与 `CultureInfo.InvariantCulture` / `Convert::To*(object, InvariantCulture)`。
- 零 `api.h` 变更、零新增 OS 链接库依赖、零宿主机环境/内存/TID 泄漏，且所有新增代码在 Win-x64 与 Wasm32 上零告警编译、零禁用符号导入。
- 双口径验证（默认 R0–R8 与 `--profile r9-c2`）为后续全球化或资源管理评审提供精确、诚实的实测推进数据。

## 负面影响

- 跨线程竞争进入 `System.Threading.Lock` 且 `timeoutMs != 0` 时不提供 OS 阻塞等待，统一通过 `FailContendedLockWait` 失败封闭（与单执行权模型下的 `Monitor` 约束一致）。
- 空只读环境不提供宿主机或自定义键值注入；下游若继续进入 ICU/NLS（`0x06000024`）、`ResourceManager`/`ResourceReader` 裸指针与卫星加载或 `0x1100034B` 固定局部，仍将诚实停止，不得宣称 `SR::GetResourceString` 或完整全球化已闭合。
- 需持续维护 CoreLib 10.0.14 精确字节/签名校验、四门反篡改测试以及默认与 R9 两套验证矩阵。

## 适用范围

仅适用于单内核 Windows x64 的 `NCR_ApiR9::seal_profile` 显式受控配置宿主（C1 与 C2）。R0 至 R8 默认宿主（`seal`）、R6 静态 AOT（`seal_static` 子方案 B-1）、Wasm32 目标，以及第 6 节所列硬封闭边界均严格排除在外。

## 重新评估条件

仅当未来需要开放宿主可注入键值环境表、跨线程真实 OS 阻塞等待与多线程并行执行权、ICU/NLS 全球化提供方、R6 静态包平台服务支持、Wasm32 R9 能力，或向 R0–R8 默认宿主放开本决策任一服务时，必须另立新 ADR 重新评审并同步修订 ABI 与安全契约，不得突破本决策第 1 至 6 条边界。

## 关联文档

[REQ-037](../product/PRD.md) · [BR-037](../domain/business-rules.md) · [REQ-048](../product/PRD.md) · [BR-048](../domain/business-rules.md) · [ADR-0008](0008-bcl-il.md) · [ADR-0024](0024-static-aot.md) · [ADR-0031](0031-runtime-boundaries.md) · [ADR-0032](0032-finalization.md) · [ADR-0034](0034-r9-resources.md) · [DESIGN-035](../design/035-runtime-boundaries.md) · [DESIGN-036](../design/036-weak-lifetime.md) · [DESIGN-037](../design/037-r9-platform-sync.md) · [ABI 契约](../contracts/ABI.md) · [安全边界](../development/SECURITY.md) · [公开头](../../include/novaclr/api.h) · [TASK-037 / TASK-048](../tasks/TASKS.md) · [TEST-037 / TEST-048](../development/acceptance.md) · [R5–R9 同源基线](../evidence/kernel-r5.md)
