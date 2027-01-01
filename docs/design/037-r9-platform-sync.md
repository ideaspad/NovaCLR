# DESIGN-037 R9 受控平台、同步与零泄漏只读环境服务

[REQ-037](../product/PRD.md) · [BR-037](../domain/business-rules.md) · [REQ-048](../product/PRD.md) · [BR-048](../domain/business-rules.md) · [ADR-0035](../adr/0035-r9-platform-sync.md) · [DESIGN-037](037-r9-platform-sync.md) · [TASK-037](../tasks/TASKS.md) · [TEST-037](../development/acceptance.md) · [TASK-048](../tasks/TASKS.md) · [TEST-048](../development/acceptance.md) · 阶段：Wave 15（已在同源基线 `final18` 落地并通过 3/3 独立对抗复审，基于 `4ff169e` `final17b`）

## 1. 需求背景

在 `4ff169e`（`final17b`）的纯 C11 R9 C2 实证基线（`#1308`）上，[ADR-0032](../adr/0032-finalization.md) 与 [ADR-0034](../adr/0034-r9-resources.md) 落地后，R9 受控宿主下三类高频 CoreLib 路径集中停滞在相同入口：`44/44` R5 `installed.py`、`334` 条 `TEST-050`、`2,448` 条 `surface` 与 `7/7` `SR` 入口停于 `0x060000DE`（处理器拓扑），`30` 条 `TEST-050` C# 14 同步用例停于 `0x0600402E`（`System.Threading.Lock::TryEnterSlow`），`20` 条 `TEST-050` 与 `104` 条 `surface` 停于 `0x0600058A`（`Environment::GetEnvironmentVariableCore`）。同时，按项目负责人决策 A2，既有 R0 至 R8 默认宿主必须保持严格封闭，而 R9 需要独立的端到端兼容验证矩阵与默认基线并列取证。

## 2. 目标

按已采纳的 [ADR-0035](../adr/0035-r9-platform-sync.md)，在**零修改 [include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）**且**零放宽 R0–R8 默认封闭、R6 静态包 B-1 与 Wasm32 边界**的前提下：

1. 通过独立模块 [platform_sync_services.{h,cpp}](../../src/bcl/net10/platform_sync_services.h) 与高位隔离标签段 **`0x80000401u..0x8000041bu`（共 27 项：7 项支柱服务 + 20 项调用方锁定冷异常抛出与辅助守卫）**，为 Windows x64 `NCR_ApiR9::seal_profile` 提供确定性单所有者处理器拓扑、逻辑线程身份、域内堆内存统计、非阻塞 `System.Threading.Lock` 慢路径与零泄漏只读空环境服务。
2. 对每一项核心方法体包装投影与内建服务实施 CoreLib 10.0.14（`MVID 47f87616-cc44-40db-91db-a39140060003`）精确元数据/字节核验与四门反篡改门控，防止任何伪造程序集、篡改 IL、R0–R8 计划或 R6 静态包越权调用。
3. 为 R5 `installed.py`、`TEST-050`、`TEST-078` 与 3-batch `surface` 提供严格增量的 **`--profile r9-c2`** 纯 C11 公开 ABI 验证矩阵，保持无参数默认运行 100% 逐字节不变。

## 3. 非目标

- 不修改 [include/novaclr/api.h](../../include/novaclr/api.h) 或公开导出符号（仅 `ncr_query`）；不改变 R0–R8 默认宿主、R6 子方案 B-1 或 Wasm32 `seal_profile -> NCR_UNSUPPORTED` 行为。
- 不实现真实 OS 阻塞等待（`CreateEventExW`/`WaitOne`/`Sleep`）、多线程并行托管执行权或 `ThreadBlockingInfo` 原始指针存储。
- 不读取宿主机真实 Windows 环境变量、系统内存或物理核数；不注入虚假 `DOTNET_SYSTEM_GLOBALIZATION_INVARIANT="1"`；不开放 `SetEnvironmentVariable*`、`GetEnvironmentVariables`、注册表或 `GetFolderPathCore`。
- 不开放 `PinningRequired`、`ComInteropRequired`、`Interop::GetRandomBytes`、ICU/NLS/全球化（`0x06000024`）、`ResourceManager`/`ResourceReader` 裸指针与卫星加载、用户 `Unsafe`（Cat B `B7`）、动态反射或 `GetSystemInfo`/`NtQuerySystemInformation`。

## 4. 当前基础

- **R9 封闭门控与生命周期基线**：[catalog.cpp](../../src/runtime/catalog.cpp) 已实现 Win-x64 `NCR_ApiR9::seal_profile` 门控（Wasm32 编译期返回 `NCR_UNSUPPORTED`），[resource_services.h](../../src/bcl/net10/resource_services.h) 已确立高位隔离标签范式（`0x80000100u` 生命周期、`0x80000200u` 追踪、`0x80000300u` R9 资源，均含 `lifetime_service_flag = 0x80000000u`）。
- **同步与堆原语**：[monitor_state.cpp](../../src/vm/monitor_state.cpp) 已建立单执行权竞争失败封闭模式（`Error::Unsupported`），[managed_heap.cpp](../../src/vm/managed_heap.cpp) 已追踪域内堆对象与字节统计，`[ThreadStatic]` 与 `Service::WindowsThreadId` 在 `Lock` 快速路径与 `StaticState::resume_owner(..., swap_thread_statics=true)` 中已就绪。
- **反篡改与 AOT 门控**：[mixed_manifest.cpp](../../src/aot/mixed_manifest.cpp) 已按高位隔离标志拒绝 R9 静态包；[call_driver.cpp](../../src/runtime/call_driver.cpp) 与 `bcl::net10::validate_restricted_method` 已覆盖四门校验。

## 5. 总体设计

```text
Win-x64 NCR_ApiR9::seal_profile (catalog.cpp: allow_platform_sync = profiled)
  │  (R0-R8 seal / R6 seal_static / Wasm32 => allow_platform_sync = false)
  ▼
src/prepare/{managed_plan.cpp, field_facts.cpp}
  ├─ 仅在 allow_platform_sync == true 时调用 platform_sync_services 认证与投影
  ├─ 0x0600058A / 0x0600058B => R9 专属 FactKind::Null 静态折叠
  └─ 全部 27 项标签 0x80000401u..0x8000041bu 携带 0x80000000u 高位隔离标志
  ▼
src/bcl/net10/platform_sync_services.{h,cpp}  (零 Win32/OS 头与导入, Win-x64 + Wasm32 零告警)
  ├─ MVID + 精确原 IL/签名/LocalSig/EH 校验 + validate_platform_sync_wrapper 二次核验
  ├─ 7 项支柱核心服务 (0x80000401u..0x80000407u) + 20 项调用方锁定冷抛出/辅助守卫 (0x80000408u..0x8000041bu)
  └─ 确定性纯托管/域内执行 (CallDriver logical_thread_id 1/2, charge_steps, before_alloc_batch, vm::ManagedHeap)
  ▼
四门强制校验 + 分派隔离:
  G1 Prepare (validate_obligations) · G2 validate_restricted_site/method + validate_platform_sync_wrapper
  G3 R6 AOT (aot::describe_mixed / mixed_manifest.cpp 硬拒绝全部 27 项 0x80000400u+)
  G4 CallDriver::service_available + !plan.instances 拒绝表 + dispatch_map.cpp 两阶段显式 MethodImpl 非别名检查
```

独立增量验证层在 [coverage/csharp/host.c](../../tests/kernel/coverage/csharp/host.c)、[novel/novel.c](../../tests/kernel/novel/novel.c) 与 [surface/host.c](../../tests/kernel/surface/host.c) 中通过条件编译宏 `NOVA_PROFILE_R9_C2` 消费已安装公开头 `include/novaclr/api.h`（`0` 私有头），并由 `--profile r9-c2` 触发，默认无参数路径保持 100% 逐字节不变。

## 6. 详细设计

### 6.1 完整 27 项标签分配与 CoreLib 10.0.14 精确核验表

模块 [platform_sync_services.h](../../src/bcl/net10/platform_sync_services.h)（[实现](../../src/bcl/net10/platform_sync_services.cpp)）保留独立命名空间 **`platform_sync_service_tag_base = 0x80000400u`**（与 `0x80000100u`/`0x80000200u`/`0x80000300u` 互斥，`default_authorized = false`）。全部 27 项绑定均强制核验目标程序集为经认证的 `.NET 10.0.14` `System.Private.CoreLib`（`MVID 47f87616-cc44-40db-91db-a39140060003`）：

| 标签 | 服务枚举名 | 目标 CoreLib Token / 锁定调用站点 | 精确静态核验要素（MVID 之外） | 运行时行为与不变量 |
| --- | --- | --- | --- | --- |
| `0x80000401u` | `ProcessorNumberEx` | `0x060000DE` `Interop+Kernel32::GetCurrentProcessorNumberEx(out PROCESSOR_NUMBER)` | `sig=000109101180b8`、精确 20 B 原 IL、`LocalSig 0x1100003A`、`PROCESSOR_NUMBER`（`0x0200002E`: `Group:u16`, `Number:u8`, `Reserved:u8`）布局 | 写 `{0, 0, 0}` 至受检可写 `out` 址并返回 `0u`；`0x06003EED` 原版 IL 返回 `0` |
| `0x80000402u` | `ProcessorSpeedCheck` | `0x0600417D` `ProcessorIdCache::ProcessorNumberSpeedCheck()` | `sig=000002`、精确 261 B 原 IL、静态字段 `s_processorIdRefreshRate`（`0x04000d94`）存在与类型校验 | 置 `s_processorIdRefreshRate = 0` 并返回 `true`，消除 `Stopwatch` 循环 |
| `0x80000403u` | `ProcessorCount` | `0x06000553` `Environment::GetProcessorCount()` | `[PInvoke QCall]` 标志、`sig=000008` | 确定性返回 `1`（零宿主机核数泄漏） |
| `0x80000404u` | `CurrentManagedThreadId` | `0x06000548` `Environment::get_CurrentManagedThreadId()` | `[InternalCall]` 标志、`sig=000008` | 域主线程返回 `1`，`FinalizerExecutor` 线程返回 `2`（零 Win32 TID 泄漏） |
| `0x80000405u` | `GcGetMemoryInfo` | `0x060005C6` `GC::GetMemoryInfo(GCMemoryInfoData, int)` | 签名、闭合 `GCMemoryInfoData` 精确字段布局与偏移 | 校验 `data != null` 与 `GCKind`，仅填充 `vm::ManagedHeap` 域内统计并按有符号 `INT64_MAX` 钳位（零 `GlobalMemoryStatusEx`） |
| `0x80000406u` | `FailContendedLockWait` | `0x0600402E` `Lock::TryEnterSlow` 与 `0x06004033` `Lock::SignalWaiterIfNecessary` | `0x0600402E`: 精确 654 B 原 IL、`LocalSig 0x11000726`、2 EH；`0x06004033`: 精确 22 B 原 IL | 投影保留非阻塞/重入/溢出/`timeoutMs==0` 原版 IL，阻塞竞争尾段与唤醒路径抛出 `Error::Unsupported` |
| `0x80000407u` | `EmptyEnvironmentVariable` | `0x0600058A` `GetEnvironmentVariableCore` 与 `0x0600058B` `GetEnvironmentVariableCore_NoArrayPool` | `0x0600058A`: 116 B 原 IL、`0x11000117`；`0x0600058B`: 81 B 原 IL、`0x1100011F`、`sig=00010E0E` | 无条件返回 `null`（0 OS 调用、0 环境读取）；`0x06000559` 原版 IL 负责空参抛出 `ArgumentNullException` |
| `0x80000408u` | `ThrowLockRecursion` | `0x0600402E@0x44`（`Lock::TryEnterSlow`） | 锁定调用方与精确 IL 偏移、原 IL 校验 | 抛出真实 `LockRecursionException`（`_message` 精确匹配 `.NET 10.0.14`） |
| `0x80000409u` | `ThrowLockExitUnowned` | `0x0600402A@0x2C` 与 `0x0600402B@0x0F`（`Lock::Exit`） | 锁定调用方与精确 IL 偏移、原 IL 校验 | 抛出真实 `SynchronizationLockException`（`_message` 精确匹配 `.NET 10.0.14`） |
| `0x8000040au` | `ThrowIfNullPlatformArg` | `0x06000559@0x06`（`Environment::GetEnvironmentVariable`） | 锁定调用方与精确 IL 偏移、`param_name_ref` 运行时 `String` 检查 | 空参抛出 `ArgumentNullException(ParamName="variable")`，非空跳过 |
| `0x8000040bu` | `ThrowArrayPoolNull` | `0x06003A17@0x04`（`SharedArrayPool<T>::Return`）与 `CWT::Add` 空键 | 锁定调用方与枚举值白名单（拒绝非法枚举 `Error::BadArgument`） | 按合法参数枚举抛出 `ArgumentNullException(ParamName="array"\|"key")` |
| `0x8000040cu` | `ThrowArrayPoolNotFromPool` | `0x06003A17@0x42`（`SharedArrayPool<T>::Return`） | 锁定调用方与精确 IL 偏移、`before_alloc_batch` 预检 | 抛出 `ArgumentException(ParamName="array")` 精确 `.NET 10.0.14` `_message` |
| `0x8000040du` | `ThrowIfNegativeInt32` | `0x06003A16@0xC0`（`SharedArrayPool<T>::Rent`） | 锁定调用方、`param_name_ref` `String` 检查、`before_alloc_batch` | 负数抛出 `ArgumentOutOfRangeException` 含装箱 `Int32` `ActualValue` 与 `ParamName` |
| `0x8000040eu` | `ThrowIfLessThanInt32` | `0x06004026@0x07`（`Lock::TryEnter(int)`） | 锁定调用方、`param_name_ref` `String` 检查、`before_alloc_batch` | 越界抛出 `ArgumentOutOfRangeException` 含装箱 `Int32` `ActualValue` 与 `ParamName` |
| `0x8000040fu` | `ThrowIfLessThanInt64` | `0x06003F19@0x10`（`TimeoutHelper`/`Lock::TryEnter(TimeSpan)`） | 锁定调用方、`param_name_ref` `String` 检查、`before_alloc_batch` | 越界抛出 `ArgumentOutOfRangeException` 含装箱 `Int64` `ActualValue` 与 `ParamName` |
| `0x80000410u` | `ThrowIfGreaterThanInt64` | `0x06003F19@0x21`（`TimeoutHelper`/`Lock::TryEnter(TimeSpan)`） | 锁定调用方、`param_name_ref` `String` 检查、`before_alloc_batch` | 越界抛出 `ArgumentOutOfRangeException` 含装箱 `Int64` `ActualValue` 与 `ParamName` |
| `0x80000411u` | `ThrowGcKindOutOfRange` | `0x060005C8@0x0D`（`GC::GetGCMemoryInfo(GCKind)`） | 锁定调用方、`param_name_ref` `String` 检查 | 抛出 `ArgumentOutOfRangeException(ActualValue=null)` 与精确 `.NET 10.0.14` `_message` |
| `0x80000412u` | `ClearArrayPoolBuffer` | `0x06003A17@0x32`（`SharedArrayPool<T>::Return`）与 `0x06003A18@0x80`（`Trim`） | 锁定调用方、精确数组/元素布局与写屏障核验 | 按每 16 KiB（`max_batch_bytes`）经 `charge_steps` 扣费并安全清零值/引用/含函数指针数组 |
| `0x80000413u` | `ThrowMathMinMaxUInt32` | `0x0600065C@0x06`（`Math::Clamp(uint,uint,uint)`） | 锁定调用方与精确 IL 偏移 | 抛出 `ArgumentException` 与精确 `.NET 10.0.14` `_message` |
| `0x80000414u` | `ThrowDestinationTooShort` | `String`/`ReadOnlySpan`/`Span::CopyTo @0x29` | 锁定调用方与精确 IL 偏移 | 抛出 `ArgumentException(HR=0x80070057, ParamName="destination")` |
| `0x80000415u` | `ThrowNeedSingleChar` | `0x06000F20@0x14`（`Convert::ToChar(string,IFormatProvider)`） | 锁定调用方与精确 IL 偏移 | 抛出 `FormatException` 与精确 `.NET 10.0.14` `_message` |
| `0x80000416u` | `ThrowArgumentOutOfRangeArg` | `0x06001951@0x0B,0x2A`（`MemoryExtensions::AsSpan`） | 锁定调用方与精确 IL 偏移 | 抛出 `ArgumentOutOfRangeException` 与精确 `.NET 10.0.14` `ParamName`/`_message` |
| `0x80000417u` | `ThrowArgumentResource` | `0x06003E36@0x04`（`Monitor::Enter`）与 `0x06008231@0x34`（`CWT::Add`） | 锁定调用方与精确 IL 偏移 | 抛出 `ArgumentException` 与精确 `.NET 10.0.14` `_message` |
| `0x80000418u` | `ThrowInvalidOperation` | `CWT Enumerator::get_Current` 与 `Container::VerifyIntegrity` | 锁定调用方与精确 IL 偏移（含 `0x06002496` `EnumOpCantHappen`） | 抛出 `InvalidOperationException` 与精确 `.NET 10.0.14` `_message` |
| `0x80000419u` | `ThrowOverflow` | `Decimal::ToInt32 0x060003C8@0x37` 与 `Convert::Throw*Overflow 0x06000EF8..0F00` | 锁定调用方与精确 IL 偏移 | 抛出 `OverflowException` 与精确 `.NET 10.0.14` `_message` |
| `0x8000041au` | `ThrowIndexOutOfRange` | `0x06002449`（`ThrowHelper::ThrowIndexOutOfRangeException`） | 锁定调用方与精确 IL 偏移 | 抛出 `IndexOutOfRangeException` 与精确 `.NET 10.0.14` `_message` |
| `0x8000041bu` | `FailCustomFormatter` | `0x060082C7`（`DefaultInterpolatedStringHandler::AppendCustomFormatter<T>`） | 锁定调用方并强制核验 `sink_info.arguments == caller_info.arguments` | 失败封闭拒绝自定义 `ICustomFormatter` 路径（零静默绕过） |

### 6.2 三支柱关键状态与生命周期细节

1. **支柱 1 线程身份与堆统计**：[call_driver.cpp](../../src/runtime/call_driver.cpp) 按当前执行来源区分逻辑线程身份（普通/协作主所有者执行为 `logical_thread_id = 1`，`CallProgram::Purpose::Finalizer` 在 `FinalizerExecutor` 上执行为 `logical_thread_id = 2`），不读取或暴露 Win32 `GetCurrentThreadId()` 给 `0x80000404u`。`GcGetMemoryInfo`（`0x80000405u`）写入托管对象前遵循普通写屏障与 `wrote_heap` 记账，且仅上报当前域 `vm::ManagedHeap` 的存活/预算/收集计数。
2. **支柱 2 `Lock` 包装投影与 T1/T2 隔离**：`0x0600402E` 投影采用 `replace_locals = true`（仅保留单个 `uint32` 局部 `[0]` 保存 `newCount`，彻底消除 `ThreadBlockingInfo` `0x0F` 指针局部）、`strip_regions = true`、`min_max_stack = 3`；其 `IL_0000..IL_0058` 与 `IL_0135..IL_0143` 严格保持原版 CoreLib 逻辑，使单线程重入、深度溢出（`LockRecursionException`）、异常展开 `Scope::Dispose` 与跨线程 `TryEnter(0) == false` 行为与 `.NET 10.0.14` 一致。跨线程阻塞竞争（持锁方为另一线程且 `timeoutMs != 0`）或异常调用 `0x06004033` 立即进入 `FailContendedLockWait`，若发生在终结器线程 `T2` 上则按 [DESIGN-036](036-weak-lifetime.md) 经 `NCR_CloseReport` 锁存故障。
3. **支柱 3 `FactKind::Null` 折叠与防绕过**：在 [managed_plan.cpp](../../src/prepare/managed_plan.cpp)（`input.fold_call`）与 [field_facts.cpp](../../src/prepare/field_facts.cpp)（`NormalFields::call`）中，仅当 `allow_platform_sync == true` 且被调目标已认证为 `0x0600058A` 或 `0x0600058B` 时折叠为 `FactKind::Null`，从而在准备期无副作用地剪枝 `AppContextConfigHelper` 与 `SharedArrayPoolStatics` 的环境变量解析分支，同时在默认 R0–R8 下保持完全未折叠与拒绝。

### 6.3 四门反篡改不变量与两阶段显式分派加固

- **门 1（准备期 `Prepare` / `validate_obligations`）**：`allow_platform_sync == false` 时，全部 27 项 `0x80000401u..0x8000041bu` 服务与投影均不可见；开启时强制核对精确 MVID、Token、签名、原始 IL 字节、局部签名与 EH 数量，任一字节偏差、用户同名冒充或非受信程序集立即以 `Error::Unsupported` 在 Stage 8 零步拒绝。
- **门 2（受限方法与包装体核验 `validate_restricted_site` / `validate_restricted_method` / `validate_platform_sync_wrapper`）**：校验调用点 `CheckedInstruction` 形状、操作数、根集合与无 `unaligned`/`constrained`/`vararg` 篡改；`validate_platform_sync_wrapper` 在 `compile_lifetime` 二次核验投影方法体的每一条指令与站点，阻止剥离 `ProcessorNumberSpeedCheck` 的 `StoreStatic 0x04000d94`、篡改 `LoadString` 令牌、注入 `NewArray`、留置死重复站点或伪造 `FailCustomFormatter` 实参列表。
- **门 3（R6 静态 AOT `aot::describe_mixed` / [mixed_manifest.cpp](../../src/aot/mixed_manifest.cpp)）**：强制拒绝任何 `allow_platform_sync == true` 计划以及全部 27 项 `0x80000401u..0x8000041bu` 标签（含高位标志 `0x80000000u`），`ncr_aot.exe` 在 R6 B-1 下 100% 拒绝并零输出。
- **门 4（发布与执行期 `CallDriver::service_available` + `!plan.instances` + 堆/步数/分派加固）**：全部 27 项标签登记至 `!plan.instances` 拒绝表并在发布期按原始表定义二次重验；6 项带 `param_name_ref` 服务强制校验运行时 `String` 类型；`ClearArrayPoolBuffer`（`0x80000412u`）经 `charge_steps` 按 16 KiB 批量扣费；多对象异常分配经 [precise_heap.h](../../src/gc/precise_heap.h) `before_alloc_batch`/`should_collect_batch` 统一预检与触发压力 GC；[dispatch_map.cpp](../../src/types/dispatch_map.cpp) 落地两阶段显式 `MethodImpl` 解析与收紧的非别名检查（`!is_static && slot.arguments.empty() && slot_method.arguments.empty() && (slot_method.flags & fresh) == fresh && is_strict_base(...) && body != declaration`），封堵类 `MethodImpl` 与 `Finalize` 别名绕过。

### 6.4 严格增量的 `--profile r9-c2` 验证矩阵架构

1. **`TEST-050` 与 `TEST-078`**：[coverage/csharp/host.c](../../tests/kernel/coverage/csharp/host.c) 在 `#if defined(NOVA_PROFILE_R9_C2)` 下协商 `NCR_ApiR9`、调用 `seal_profile(C2)` 与 `request_close`/`advance` 排空，保留原 15 列 TSV 协议；`observe.py` 及调用方新增 `--profile {default,r9-c2}`（默认 `default` 逐字节不变），仅在 `r9-c2` 模式写入 `"profile": "r9-c2"`。
2. **R5 `installed.py`**：[novel/novel.c](../../tests/kernel/novel/novel.c) 与 [fill/trace.cpp](../../tests/kernel/fill/trace.cpp) 在 `NOVA_PROFILE_R9_C2` 下以 R9 C2 配置运行完整 232 行分母，`installed.py`/`joint.py`/`run.ps1` 增加可选 `--profile r9-c2` / `-Profile R9C2`，保持默认模式与默认负控不变。
3. **3-Batch `surface`**：[surface/host.c](../../tests/kernel/surface/host.c) 与 [surface/trace.cpp](../../tests/kernel/surface/trace.cpp) 在 `NOVA_PROFILE_R9_C2` 下支持 R9 C2 执行与高位服务标签安全识别（`service & 0x80000000u`），`run.py`/`clients.py`/`recheck.py` 增加 `--profile {default,r9-c2}`，在 `r9-c2` 下同样强制 `host == trace` 与 12/12 负控通过。

## 7. 影响范围

- **新增生产与测试单元**：`src/bcl/net10/platform_sync_services.{h,cpp}`（注册至 `CMakeLists.txt` 与 `tests/kernel/dependencies/rules.py`，生产单元 +1、Win-x64 与 Wasm32 对象各 +1）及 `tests/kernel/bcl/wave15_r9_platform_sync_test.cpp`（CTest +1）。
- **核心接线文件**：`src/prepare/managed_plan.{h,cpp}`、`src/prepare/field_facts.cpp`、`src/runtime/catalog.cpp`、`src/runtime/call_driver.cpp`、`src/aot/mixed_manifest.cpp`、`src/bcl/net10/restricted_site.cpp`。
- **增量验证脚本**：`tests/kernel/coverage/csharp/{host.c,observe.py}`、`tests/kernel/novel/novel.c`、`tests/kernel/fill/{trace.cpp,run.ps1}`、`tests/kernel/r5/{installed.py,joint.py}`、`tests/kernel/surface/{host.c,trace.cpp,run.py,clients.py,recheck.py}`。
- **不变契约**：[include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）、公开导出 `ncr_query`、`Threads::Threads;bcrypt` 链接接口、Wasm32 零禁用导入与 [ADR-0032](../adr/0032-finalization.md) 均零变更。

## 8. 风险与应对

- **风险 1（R0–R8 权限泄漏或静态折叠外溢）**：若 `FactKind::Null` 或包装投影未严格绑定 `allow_platform_sync == true`，会污染默认宿主基线。应对：所有分支以显式布尔参数与高位标签双重门控，并在 CI/验证阶段同时跑通默认 R0–R8 全矩阵验证零增量与零回退。
- **风险 2（`Lock` 竞争导致 `ExecutionGate` 死锁或孤儿锁）**：在单执行权模型中调用 OS 等待会永久卡死。应对：`0x0600402E` 阻塞尾与 `0x06004033` 统一导向无阻塞 `FailContendedLockWait`，`Lock` 状态全存托管字段且零原生句柄。
- **风险 3（CoreLib 补丁漂移或 IL 篡改）**：若仅按方法名/Token 替换，未来补丁或恶意 DLL 会静默错跑。应对：锁定 `.NET 10.0.14` MVID + 精确原 IL/签名/局部/EH 核验，失配即 Stage 8 失败封闭。
- **风险 4（R9 下游过度宣称）**：清理 `0x060000DE`/`0x0600402E`/`0x0600058A` 后，`SR`/`ResourceManager`/全球化仍会停于 ICU/NLS、`byte*` 或 `0x1100034B`。应对：文档与矩阵诚实记录真实下游首拒分布，绝不以假环境变量凑通过率。

## 9. 测试方案

1. **核心单元与集成 CTest（`wave15_r9_platform_sync_test.cpp`，D+R）**：覆盖三支柱全部正例（含 `ArrayPool<char>.Shared`、`DefaultInterpolatedStringHandler`、`Lock` 重入/异常展开/`TryEnter(0)`、T1 与 `FinalizerExecutor` T2 跨线程竞争与独立锁、`Environment::GetEnvironmentVariable` 空返回与 `ArgumentNullException`、`CultureInfo.InvariantCulture` + `Convert::To*`）、压力 GC、R0–R8 零步拒检、R6 B-1 拒检、篡改 IL/伪造程序集四门拒检与禁用环境 API 拒检。
2. **外部纯 C11 SDK 参照套件（`0` 私有头，D+R）**：在全新目录消费已安装 `api.h` + `novaclr.lib`，逐项比对 `.NET 10.0.14` 参照与 ADR-0035 确定性契约，并验证 R8×R9 强根撤销与 `ncr_aot.exe` B-1 拒检。
3. **双口径全量矩阵与跨目标审计**：并行执行默认 R0–R8 与 `--profile r9-c2` 的 R5 `installed.py`、`TEST-050`、`TEST-078` 与 3-batch `surface`（D == R、0 `DIFFER`），叠加 Wasm32 12/12 编译与 `llvm-nm -u` 零禁用符号审计及 Win-x64 `dumpbin /symbols` 审计。

## 10. 迁移与回滚

- **兼容窗口**：不改变公开 C ABI 版本或结构布局；旧 R0–R9 客户端重链零影响；`pack.py` R9 归档同步收纳新模块与文档，R8 归档保持隔离。
- **回滚策略**：因三支柱均隔离于 `platform_sync_services.{h,cpp}` 与 `allow_platform_sync` 开关，且无持久化格式或 ABI 变更，回退只需整包切回 `4ff169e`（`final17b`）或关闭 `catalog.cpp` 的 `allow_platform_sync`，即可 100% 恢复至 Wave 14 状态，零遗留状态。

## 11. 实施顺序

1. **Stage 15.1A（文档与契约）**：完成 [ADR-0035](../adr/0035-r9-platform-sync.md) 与本设计文档（[DESIGN-037](037-r9-platform-sync.md)），过 `scripts/check_docs.py`。
2. **Stage 15.1B（内核三支柱实现）**：实现 `src/bcl/net10/platform_sync_services.{h,cpp}`、接入 `managed_plan`/`field_facts`/`catalog`/`call_driver`/`mixed_manifest` 与 `wave15_r9_platform_sync_test.cpp`，双配 CTest 与 Wasm32 零告警通过。
3. **Stage 15.1C–E（增量矩阵与外部参照）**：并行落地 R5/`TEST-050`/`TEST-078` 与 `surface` 的 `--profile r9-c2` 增量支持以及独立纯 C11 外部 SDK 参照套件。
4. **Stage 15.2–15.4（对抗复审、全量双口径验证与结案同步）**：完成独立只读对抗审计、同源双配全阶段验证与文档/证据收口，关联 [TASK-037](../tasks/TASKS.md) 与 [TASK-048](../tasks/TASKS.md)。

## 12. 验收

1. **Given** 已安装 Windows x64 `novaclr.lib` 与默认 R0–R8 `seal` 宿主，**When** 调用任一支柱 1–3 入口，**Then** 全部在 `NCR_STAGE_PREPARE` 返回 `NCR_UNSUPPORTED`、`steps = 0`、`effects = 0`，默认 R5 `188/232`、`TEST-050` `1,042/1,436` 与 `surface` `4,879/8,170` 保持零增量、零回退。
2. **Given** 已安装 `ncr_aot.exe`（R6 B-1）或 Wasm32 目标，**When** 生成含 `0x80000400u` 服务的静态包或在 Wasm32 上调用 `seal_profile`，**Then** 分别明确拒绝（`rc = 1`, `emitted = False`）与返回 `NCR_UNSUPPORTED`，Wasm32 `platform_sync_services.cpp.o` 零警告且零禁用导入。
3. **Given** Windows x64 纯 C11 `NCR_ApiR9::seal_profile` 宿主（`0` 私有头），**When** 在 C1/C2 下执行三支柱正例，**Then** `Thread.GetCurrentProcessorNumber() == 0`、`Environment.ProcessorCount == 1`、`Environment.CurrentManagedThreadId` 在主线程为 `1` 且在 `FinalizerExecutor` 为 `2`、`ArrayPool<char>.Shared` 与 `DefaultInterpolatedStringHandler` 正常执行、`System.Threading.Lock` 完整通过非阻塞入锁/重入/溢出/跨线程 `TryEnter(0)==false` 与阻塞竞争 `FailContendedLockWait`、`Environment.GetEnvironmentVariable("PATH") == null` 且 `GetEnvironmentVariable(null)` 抛出 `ArgumentNullException("variable")`、`CultureInfo.InvariantCulture` 与 `Convert.To*(object, InvariantCulture)` 与 `.NET 10.0.14` 逐位一致。
4. **Given** 经篡改的 CoreLib IL 字节/局部签名、伪造同名用户程序集或禁用环境 API（`SetEnvironmentVariable` / `GetEnvironmentVariables`），**When** 经过四门任一入口提交，**Then** 全部在准备或发布期零步拒绝，且 `dumpbin /symbols` 证实 `platform_sync_services.cpp.obj` 零禁用 OS 导入、`include/novaclr/api.h` 维持 `af03ea36...` 不变。
5. **Given** 增量 `--profile r9-c2` 与默认无参数模式，**When** 运行 R5 `installed.py`、`TEST-050`、`TEST-078` 与 3-batch `surface`（D+R），**Then** 默认模式与 `final17b` 逐字节一致，`--profile r9-c2` 全程 `D == R`、`0 DIFFER`、`recheck.py` 12/12 负控通过，按 [TEST-037](../development/acceptance.md) 与 [TEST-048](../development/acceptance.md) 诚实记录通过项与下游拒绝分布。

**`final18` 实测验收摘要（D == R，3/3 独立对抗复审 `SOUND`、`18/18` 发现全部闭合）：** `E:/nova-sw-integrator/final18`（116 生产单元 / 114 Win-x64 对象 / 112 Wasm32 对象仅 `ncr_query`，272/272 CTest）全部满足第 1–5 项判据——默认 R0–R8 保持零蔓延（R5 `188/232`、`TEST-050` `1,042/1,436`、`surface` `4,879/8,170`），R6 `ncr_aot.exe` B-1 拒绝 `38/38`、Wasm32 12/12 零警告且 `seal_profile -> NCR_UNSUPPORTED`，`--profile r9-c2` 实测 `TEST-050` `five` **`1,268/1,436`（`+226`，C# 14 `79.2%`）**、`trio` `1,238/1,436`（`+196`）、3-batch `surface` **`5,455/8,170`（`+576`） / `2,056` `behavior.MATCH` / `1,954` `direct_all_match`**、Pure-C11 `ADR-0035` 参照 `22/22` 逐位一致且 `7/7` `SR` 入口清除 `0x060000DE`（`2/7 PLANNED_OK`、`5/7 -> 0x110005D0`），完整证据见 [R5–R9 同源基线（final18）](../evidence/kernel-r5.md)。
