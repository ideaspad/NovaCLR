# ADR-0034 R9 受控内存嵌入清单资源只读访问

## 状态

Accepted

2027-01-01 项目负责人基于同源冻结基线 **`b428688`**（`final15b`）正式批准采纳本决策（**Option B**）：仅在 **Windows x64** 的显式受控配置 **`NCR_ApiR9::seal_profile`** 下，为当前域中已装载且已封闭的程序集 PE 映像开放只读、纯内存的嵌入 `ManifestResource` 与 CLI Resources 表访问（覆盖 `RuntimeAssembly::GetManifestResourceStream(string)` `0x060085E6` 及同类有界只读资源流与名称/元数据查询）。R0 至 R8 默认公开宿主（`seal` 与 `seal_static`）继续 100% 封闭并保持准备期零步零效果 `NCR_UNSUPPORTED` 拒绝；R6 静态 AOT 保持子方案 B-1 不变；Wasm32 对 `seal_profile` 维持 `NCR_UNSUPPORTED`；公开 C ABI（[include/novaclr/api.h](../../include/novaclr/api.h)，`af03ea36...`）零变更；严禁任何文件系统 I/O、网络 I/O、卫星程序集加载或 `0x0600058A` 环境变量绕过。

## 日期

2027-01-01

## 背景

在 [ADR-0032](0032-finalization.md) 按 Option C 采纳并落地后（`final11` 至 `final15b` / `b428688`，见 [R5–R9 同源基线](../evidence/kernel-r5.md)），Windows x64 纯 C11 R9 C2 受控配置（`NCR_ApiR9::seal_profile(NCR_CAP_RUNTIME_LIFETIME | NCR_CAP_PLATFORM_EVENT_TRACING)`）已在保持 `SR.UsingResourceKeys() == false`（100% 原版 `.NET 10.0.14` IL）的前提下清除了 `0x060039E8`、`0x06000909`、`0x06003E16` 与 `0x06000265` 等前置阻塞；其中 7 条真实 `SR` / `ResourceManager` 错误路径现均诚实推进至 **`RuntimeAssembly::GetManifestResourceStream(string)`（`0x060085E6`）**。

与此同时，单内核已在只读元数据与托管堆层具备纯内存、能力隔离的基础构件：不可变 PE 元数据解析器 [ManifestResource](../../src/metadata/manifest_resource.h)、堆所有的能力句柄 [ResourceWindow / ResourceWindows](../../src/vm/resource_windows.h)（非原始指针、随域关闭与清扫撤销）以及受认证站点适配器 [ResourceAccess](../../src/bcl/net10/resource_access.h) 与 [ResourceIndex](../../src/bcl/net10/resource_reader.h)。然而，在缺乏专项架构决策前，公开宿主（含 R9）对 `0x060085E6` 及其配套嵌入清单资源查询保持全面封闭，亟需明确其准入边界、宿主矩阵与不可逾越的隔离红线。

## 决策目标

1. **严格限定为 R9 显式 opt-in 能力**：绝不向 R0 至 R8 默认宿主（`seal`/`seal_static`）或 Wasm32 隐式蔓延任何资源流访问授权。
2. **纯内存、只读、能力化访问**：只允许读取当前域已封闭、已认证程序集 PE 映像内部嵌入的 `ManifestResource` 载荷，不暴露原始本机指针，不越界，不产生宿主文件系统或网络副作用。
3. **零 ABI 破坏与原版 IL 一致性**：保持 [include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）与唯一导出 `ncr_query` 100% 不变；继续执行原版 `.NET 10.0.14` CoreLib IL（严禁借静默 `SR.UsingResourceKeys()` 或伪造空流绕过）。
4. **诚实保留非本决策下游边界**：若 `ResourceManager` 或调用方在取得嵌入资源流后继续触及未获批的 OS/同步边界（如 `0x0600058A` 环境变量或 `0x0600402E` `Lock::TryEnterSlow`），必须如实报告对应拒绝，严禁静默绕过。

## 备选方案

1. **维持全面封闭（含 R9）**：风险最低，但 R9 受控宿主上已投入验证的原版 `SR`/`ResourceManager` 路径及用户程序集嵌入清单资源读取长期停滞在 `0x060085E6`，无法验证单内核纯内存 PE 资源流闭环。
2. **向 R0 至 R8 默认宿主全局开放嵌入资源流**：虽然数据来自内存 PE，但清单资源流与 `UnmanagedMemoryStream`/`ResourceManager`/`RuntimeAssembly` 托管资源生命周期深度耦合，直接向默认 `seal` 宿主开放会打破 R0–R8 冻结行为基线并引发隐式能力蔓延。
3. **仅在 Windows x64 `NCR_ApiR9::seal_profile` 下按能力模型开放纯内存只读嵌入资源访问（Option B）**：零修改 `api.h`，严格复用 R9 显式受控配置门控与现有 `ManifestResource`/`ResourceWindow` 能力边界，对 R0–R8、R6 静态包与 Wasm32 保持 100% 原封闭不变，同时以硬红线排除磁盘、网络、卫星探测与环境变量绕过。

## 最终决策

采纳第三项（**Option B**），自基线 **`b428688`**（`final15b`）起在单内核中实施以下规则：

1. **严格的宿主与目标准入矩阵（零 `api.h` 变更）**：

| 宿主配置 / 目标 | `0x060085E6` 及同类 R9 嵌入资源查询行为 | 必须维持的不变量 |
| --- | --- | --- |
| Windows x64 R0–R8 默认宿主（`seal`） | **严格拒绝**（`NCR_STAGE_PREPARE` 返回 `NCR_UNSUPPORTED`，`steps = 0`，`effects = 0`） | 默认宿主零授权蔓延，既有 R5 / `TEST-050` / `surface` 行为基线不变 |
| Windows x64 R6 静态 AOT（`seal_static` / `ncr_aot.exe`） | **严格拒绝**（保持子方案 B-1） | `protocol = 3`、`NCB1` `0u` 非终结见证与静态包拒检不变，绝不静默回退解释器 |
| Wasm32（所有模式） | `seal_profile` 返回 `NCR_UNSUPPORTED`；普通 `seal` 保持默认拒绝 | 不向 Wasm32 开放 R9 配置，不影响普通 `seal` 同步执行与 11/11 矩阵 |
| Windows x64 R9 显式受控配置（`NCR_ApiR9::seal_profile`） | **受控开放**纯内存只读嵌入清单资源访问 | 保持 [include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）零变更、公开导出仅 `ncr_query` |

2. **精确功能范围（仅限已装载 PE 映像内的嵌入清单资源）**：仅覆盖当前已封闭域中已装载且经身份验证的程序集 PE 映像（含认证框架实现映像与宿主经 `load` 提交的用户程序集）的只读嵌入 `ManifestResource` 与 CLI Resources 目录访问，包括 `RuntimeAssembly::GetManifestResourceStream(string)`（`0x060085E6`）及同类有界只读嵌入资源流、资源名称列表与资源信息元数据查询（如嵌入流构造、名称枚举、`ManifestResourceInfo` 只读元数据及受检 `UnmanagedMemoryStream` / `ResourceReader` 对只读窗口的消费）。资源名缺失时须按 .NET 10.0.14 契约正常返回 `null`，非法空参数或状态异常须按原版托管语义抛出对应异常。
3. **只读能力模型与生命周期隔离**：所有资源读取必须经由不可变 [ManifestResource](../../src/metadata/manifest_resource.h) 与堆所有 [ResourceWindow / ResourceWindows](../../src/vm/resource_windows.h) 能力句柄完成。只接受 `Implementation == 0` 的**同映像嵌入**清单资源行，并在读取前完整核对 CLI Resources 目录偏移、4 字节长度前缀及无溢出区间边界；指向外部 `File` 表（`0x26`）或外部 `AssemblyRef` 表（`0x23`）的资源行必须明确拒绝，绝不尝试打开外部文件或跨映像探测。`ResourceWindow` 严禁退化为原始本机指针、严禁写入、严禁跨 C ABI 暴露，并随拥有者流释放、GC 清扫、域故障或 `request_close` + `advance` 关闭确定性撤销；每次读取受既有步数、内存与对象预算约束。
4. **高位隔离门控与双重校验**：全部 R9 嵌入资源服务在规划器与服务目录中必须硬编码 `default_authorized = false`（仅由 R9 `seal_profile` 规划路径按已验证配置开启），采用与普通默认服务互斥的高位隔离标签，并在准备期（`Prepare`）、发布期（`CallDriver::service_available`）、`!plan.instances` 拒绝表与 R6 `mixed_manifest.cpp` 中强制双重核验，防止 R0–R8 计划、静态包或篡改计划走私调用。
5. **不可逾越的硬排除项**：
   - **零文件系统 I/O**：严禁调用任何操作系统文件打开/路径探测/磁盘加载 API，严禁读取外部链接资源文件。
   - **零网络 I/O**：严禁发起任何网络或 URI 资源拉取。
   - **零卫星程序集加载与动态探测**：严禁触发卫星程序集磁盘/目录搜索、动态 `AssemblyLoadContext` 加载或执行任意 `AppDomain.ResourceResolve` 补载；不存在的嵌入资源只能按原版语义返回 `null`。
   - **零 `0x0600058A` 环境变量绕过**：绝不借本决策静默放行 `Environment::GetEnvironmentVariableCore`（`0x0600058A`）；若下游 `ResourceManager`/`CultureInfo` 链在读取资源流后触及 `0x0600058A`、`0x0600402E`（`Lock::TryEnterSlow`）或其他未获批边界，必须如实停在对应位点。
   - **零禁止能力与实验捷径**：`PinningRequired`、`ComInteropRequired`、实验开关（`resource_key_experiment` / `com_absent_experiment`）与静默 `SR.UsingResourceKeys()` 均继续严格封闭；公开头 [include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）零改动。

## 决策理由

嵌入清单资源字节本就位于宿主显式传入并已通过加载校验的不可变内存 PE 映像内，不依赖外部磁盘或网络。将其严格限定在 Windows x64 `NCR_ApiR9::seal_profile` 与能力句柄 `ResourceWindow` 之内，既可在 R9 受控环境下以 100% 原版 `.NET 10.0.14` IL 贯通用户与框架嵌入资源流读取并推进 `SR`/`ResourceManager` 实测诊断，又能保证 R0 至 R8 默认宿主、R6 静态包与 Wasm32 零回归、零隐式权限扩散，且无需破坏冻结的 `NCR_ApiR9` C ABI。

## 正面影响

- 复用内核既有不可变 `ManifestResource` 与能力隔离 `ResourceWindow`，最小化攻击面并消除原始指针与悬垂窗口风险。
- Windows x64 R9 宿主可在纯内存沙箱边界内读取已加载程序集的嵌入清单资源，真实检验 `0x060085E6` 及 `ResourceReader` 原版 IL 行为，同时保持 R0–R8、R6 B-1 与 Wasm32 100% 原封不动。
- 为后续诚实定位 `ResourceManager` 下游（文化、资源解码或 `0x0600058A`）提供可复现的端到端证据，无需任何实验捷径。

## 负面影响

- 默认 R0–R8 宿主与 Wasm32 仍无法读取清单资源流（须由显式 R9 Win-x64 宿主启用）。
- 即使 `0x060085E6` 畅通，CoreLib `SR` 错误格式化链路下游若继续触及未获批的 `0x0600058A` 环境变量、卫星区域回退或锁慢路径，仍将诚实受阻，需按各自专项决策独立评审，不能将 `ADR-0034` 误述为完整全球化或 `ResourceManager` 全量闭合。

## 适用范围

仅适用于单内核 Windows x64 的 `NCR_ApiR9::seal_profile` 显式受控配置宿主，且仅限同一封闭域内已装载 PE 映像的只读嵌入清单资源。R0 至 R8 默认宿主（`seal`）、R6 静态 AOT（`seal_static` 子方案 B-1）、Wasm32 目标、外部文件/链接资源、卫星程序集加载、文件系统/网络 I/O、环境变量放行、`PinningRequired` 与 `ComInteropRequired` 均严格排除在外。

## 重新评估条件

仅当未来需要向 R0–R8 默认宿主开放嵌入资源流、向 Wasm32 开放 R9 受控配置、支持外部文件/卫星程序集清单资源加载、开放 `0x0600058A` 受控环境查询，或新增公开 C ABI 能力位与钩子时，必须另立新 ADR 重新评审并同步更新 ABI 契约与安全边界，不得突破本决策第 1 至 5 条边界。

## 关联文档

[REQ-036](../product/PRD.md) · [BR-036](../domain/business-rules.md) · [ADR-0008](0008-bcl-il.md) · [ADR-0024](0024-static-aot.md) · [ADR-0031](0031-runtime-boundaries.md) · [ADR-0032](0032-finalization.md) · [DESIGN-013](../design/013-compatibility.md) · [DESIGN-035](../design/035-runtime-boundaries.md) · [DESIGN-036](../design/036-weak-lifetime.md) · [ABI 契约](../contracts/ABI.md) · [安全边界](../development/SECURITY.md) · [ManifestResource](../../src/metadata/manifest_resource.h) · [ResourceWindows](../../src/vm/resource_windows.h) · [ResourceAccess](../../src/bcl/net10/resource_access.h) · [ResourceIndex](../../src/bcl/net10/resource_reader.h) · [公开头](../../include/novaclr/api.h) · [TASK-036](../tasks/TASKS.md) · [TEST-036](../development/acceptance.md) · [R5–R9 同源基线](../evidence/kernel-r5.md)
