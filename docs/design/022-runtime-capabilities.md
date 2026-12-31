# DESIGN-022 运行时能力、托管探针与目标输入

[REQ-063](../product/PRD.md) · [ADR-0017](../adr/0017-runtime-capabilities.md) · [BR-063](../domain/business-rules.md) · [TASK-063](../tasks/TASKS.md) · [TEST-063](../development/acceptance.md)

**评审提案**　[单内核设计](015-single-kernel.md) · [引导与内部服务](021-corelib-bootstrap.md) · [内核契约](../contracts/kernel.md) · [联合验证 C1 至 C6](../development/kernel-validation.md)

## 1. 需求背景

游戏宿主传入使用表达式树的 DLL。构建中没有在线编译器，发布包带有离线 AOT。能否调用 `Compile()` 取决于类库看到的动态代码能力、按此选择的分支和分支的实际依赖。仅凭“有 AOT”或者“能解释 IL”不能作答。如果准备时认定不会生成动态方法，运行时探针却返回真，原本可以在业务入口前报告的缺件就会迟到。

## 2. 目标

每个目标能解释四个可观察结果。宿主可以使用哪些功能，托管程序为何得到某个探针值，验证后为何能排除一条调用边，离线制品为何仍适用于本次运行。任何冲突都能定位到输入、调用点和判定依据。

## 3. 非目标

不拆分产品线，不提供新 C API，不引入 Mono BCL，不在封闭时执行托管代码。首期不承诺动态装载、动态方法、Reflection.Emit、在线机器码生成或完整表达式树。宿主授权只限制经运行时提供的操作，不构成不可信代码沙箱。

## 4. 当前基础

以下为 2026-12-30 静态源码、包目录和[指定实现文件的 IL 核对](../evidence/kernel-contracts.md)。移动端没有执行。第 6.2 至 6.3 节的开关与委托已另用 Windows x64 的独立微软进程复核，未运行 LeanCLR 或 NovaCLR 托管路径。源码描述须对照所选补丁的实际 DLL，不能代替特定编译条件下的调用证据。

| 核对对象 | 观察及其约束 |
| --- | --- |
| LeanCLR [Minimal f8cd639](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/CMakeLists.txt#L36-L41) 与 [Full 56ca067](https://github.com/focus-creative-games/leanclr/blob/56ca06788ac0e5f45e7c648798e33de9e8a9e7b9/src/runtime/CMakeLists.txt#L36-L56) | 前者单线程。后者默认仍是 MINIMAL，FULL 要求 .NET 10 适配、原生宿主且排除 Emscripten。记录实际构建组合，不能把分支名当成执行能力 |
| LeanCLR [Minimal 注册](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/registrations.cpp#L179-L182)与 [Full 注册](https://github.com/focus-creative-games/leanclr/blob/56ca06788ac0e5f45e7c648798e33de9e8a9e7b9/src/runtime/bcl/coreclr-net10/registrations.cpp#L179-L182) | 两分支均将两个动态代码属性注册到[固定返回假](https://github.com/focus-creative-games/leanclr/blob/56ca06788ac0e5f45e7c648798e33de9e8a9e7b9/src/runtime/bcl/coreclr-net10/runtime_features.h#L6-L9)的内建操作。[Full 的加载上下文](https://github.com/focus-creative-games/leanclr/blob/56ca06788ac0e5f45e7c648798e33de9e8a9e7b9/src/runtime/bcl/coreclr-net10/assembly_load_context.cpp#L121-L133)也拒绝非默认及可收集实例。两项能力须独立审查。NovaCLR 受 [ADR-0008](../adr/0008-bcl-il.md) 约束，不能照搬替代 |
| dotnet/runtime v10.0.14 [普通实现](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Runtime/CompilerServices/RuntimeFeature.NonNativeAot.cs#L10-L25)与 [NativeAOT 实现](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/nativeaot/System.Private.CoreLib/src/System/Runtime/CompilerServices/RuntimeFeature.NativeAot.cs#L10-L14) | 普通 CoreCLR 的动态支持值由静态初始化读取配置，缺省为真。编译属性读取支持属性。NativeAOT 构建中两者均为假。同版本不同构建有不同语义来源 |

## 5. 总体设计

由 runtime 在作用域完成 `seal` 时一次性发布只读 `RuntimeCapabilities`。它固定可供判断的事实。具体方法是否通过验证、某个服务是否已经绑定、一次系统调用是否成功，仍按请求和运行情况决定。

| 来源和所有者 | 进入快照的内容 | 不可据此推出 |
| --- | --- | --- |
| 构建、loader 与 pal | 目标系统、运行环境、指令集、指针宽度、字节序、ABI、实现包种类、补丁、文件摘要和绑定规则 | 开发机的系统和编译器功能适用于目标 |
| VM、后端与 bcl/net10 | 具体操作支持的签名和语义范围、解释与 AOT 组合、服务清单版本、必需布局、效果与探针依据 | 有方法声明就有全部实现 |
| 宿主策略 | 允许的操作、资源范围和配额。首期使用明确的构建策略，未授予的外部操作禁止 | 被禁用的操作能通过改变 OS 身份绕开，或被授权的操作一定成功 |
| 验证及发布工具 | 对应输入、目标、后端、形态和测试的证据标识及状态 | 一个样例可代表整类 API，或者未测等于托管探针应返回假 |

每项操作以稳定的语义标识、适用形态和版本定位。实现状态分为已提供、明确不支持、未知，另记授权与证据。已提供且获准的操作仍需在准备时验证本次所用签名、布局和服务。未测的候选可参与验证，不能列入已通过范围。证据来自候选的独立记录，不要求首次实验先拿到自己的通过结果。

## 6. 详细设计

### 6.1 封闭、消费和失效

1. Loading 内复制输入。宿主只提交允许范围。核对目标描述、包来源和服务清单，拒绝矛盾值、重复定义和超限的数目或长度。对只要求标量的作用域允许没有 CoreLib，不能据此授予任何依赖对象布局的操作。
2. 按固定版本和稳定键顺序编码目标、输入、语义、提供者、授权、探针规则和配置初值，生成可重建的语义摘要。证据清单另记版本及所覆盖的语义摘要，追加复验记录不改变执行语义。上下文持有全部不可变数据，发布前无消费者可见。失败保留 Loading，不发布半份结果。已登记的冲突输入需要换上下文。
3. Preparing 只查询该快照和受检输入。对真实调用边逐一查操作资格和[服务记录](021-corelib-bootstrap.md)，保存方法、原 IL 偏移、探针来源、依赖项及所需效果。已知必需项缺失不得以动态守卫掩盖。无关的未使用功能保持未验证。准备拒绝时入口和输出不提交。
4. Running 执行已核准的原 IL 与服务。在操作提交前核对实际资源仍在授权范围内。文件消失、系统临时拒绝或句柄失效按该服务的错误语义处理。不得动态升级授权、修改平台身份或重放入口。授权范围须改变时停止准入，按关闭协议排空在用资源，再以新策略创建上下文。
5. 解释产物、准备凭证和 AOT 清单均携带语义摘要及实际依赖。输入有变化时，在新作用域封闭时整批重验假设，即使仅有未使用的服务版本改变也要重验。普通路径失配时不发布旧绑定，重建或按既定后端策略重新准备。DHE 可选。启用时按[方法版本契约](../contracts/method-routing.md)沿基线最终制品的反向依赖传播失效。对复验后假设仍成立的旧方法，在独立差分计划中记录其原制品、原摘要与新语义摘要的关联。不得改写原制品及旧摘要。候选入口表全部通过才可整体发布，缺证时拒绝差分计划。禁止在已执行后换后端重试。关闭时先排空帧、凭证和服务租用，再释放快照。

### 6.2 判定探针和裁剪

**平台身份**　[OperatingSystem.IsBrowser](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/OperatingSystem.cs#L151-L157)、[IsIOS](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/OperatingSystem.cs#L219-L225)及 [ProcessArchitecture](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Runtime/InteropServices/RuntimeInformation.cs#L28-L42)受类库构建条件影响。IsIOS 也包含 Mac Catalyst。检查目标的实际方法体和常量，分开记录系统、进程架构和宿主授权。Windows 禁用文件访问时仍应报告 Windows。Wasm 指令集不能决定是否为浏览器。

**VM 语义**　[RuntimeFeature.IsSupported](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Runtime/CompilerServices/RuntimeFeature.cs#L53-L69)对八项已知名称直接返回真，包括 ByRefFields、ByRefLikeGenerics 和 VirtualStaticsInInterfaces。对未识别名称返回假。后者是该 API 的约定，与 NovaCLR 尚不清楚某项实现状态分开。若恒真项缺少对应实现，不宣布该能力。常量参数逐项核验，未知参数应覆盖全部可能结果。无法保证探针契约时拒绝依赖该探针的入口，不修改返回值，不放行后续缺失操作。

**配置与初始化**　对支持原版配置路径且不提供动态代码的目标，建议在全新作用域为 `System.Runtime.CompilerServices.RuntimeFeature.IsDynamicCodeSupported` 提供字符串 `"false"`。配置准备只记录意图。在 Running 的受控引导中建立配置，必须早于属性对应的静态字段初始化，且不得依赖该初始化才能完成。[win-x64 实物](../evidence/kernel-contracts.md)中的 RuntimeFeature 标有 BeforeFieldInit，静态初始化器调用 TryGetSwitch，未取得值时写入真。按实际初始化时点取证，不假定源码中首次调用属性才会触发初始化。

以该配置名为 `key`，按 [AppContext 的查询顺序](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/AppContext.cs#L125-L165)推演。分别在无显式开关的新作用域中，于字段初始化前调用 `SetData(key, false)` 与 `SetData(key, "false")`。前者传入布尔对象，查询忽略它，双探针预计均为真。后者提供可解析字符串，预计均为假。在字符串组增加对照，初始化前调用 `SetSwitch(key, true)` 时显式开关优先。若改在初始化完成后调用，直接查询开关应为真，已写入的静态字段仍为假。探针与能力冲突的场景只用于反证，不能据此放行动态代码。[五个进程的交叉观测](../evidence/kernel-contracts.md)与上述推演一致。early、late 查询的显式开关同为真，实际双属性值相反。

**证明义务**　只有在完整解码和验证后，能从锁定方法体、实参和不可变事实证明不可能进入的边才可省去执行代码。必须保留可观察的参数求值、初始化、异常、读写与同步。可变开关需要证明所有可能写入和读取顺序，包括模块初始化、反射和回调。单次读取结果或一次运行轨迹均不够。若仅无法证明裁剪，保留两边。若必需分支缺实现或探针本身可能错报，拒绝相关入口。需要 VM 接管的主张须逐方法按 [原版执行规则](014-bcl-execution.md)另审。

### 6.3 手推表达式树

| 运行时实际语义 | 期望 Supported / Compiled | 准备结论 |
| --- | --- | --- |
| 仅解释已有 DLL，可含选择性离线 AOT | 假 / 假 | 核实配置和初始化。不能推定未编译 DLL 的存在允许动态生成新代码 |
| 将来可生成动态 IL 并仅解释 | 真 / 假 | 普通实现的两个属性同值，单一开关表达不了。须先评审适配及动态方法的身份、寿命和验证协议 |
| 将来可动态生成并编译代码 | 真 / 真 | 另验动态代码和编译服务。不能以离线 AOT 成功替代 |

令 `Func<int,int>` 对参数加一。分别通过泛型和传入委托类型的重载构造表达式树。普通 [Compile()](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Linq.Expressions/src/System/Linq/Expressions/LambdaExpression.cs#L137-L163) 根据[动态支持值](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Linq.Expressions/src/System/Linq/Expressions/LambdaExpression.cs#L27-L32)进入生成 [DynamicMethod](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Linq.Expressions/src/System/Linq/Expressions/Compiler/LambdaCompiler.cs#L74) 的编译路径或类库自身的 LightCompiler 路径。后者仍由 NovaCLR 执行原版类库 IL。`Compile(true)` 可直接偏好解释，不能替普通重载作证。

两种构造路径都先调用 [ValidateLambdaArgs](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Linq.Expressions/src/System/Linq/Expressions/LambdaExpression.cs#L887-L938)。冷缓存下须经 GetInvokeMethod 和 GetParametersCached 查询委托签名。通过后，[泛型构造路径](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Linq.Expressions/src/System/Linq/Expressions/LambdaExpression.cs#L716-L729)可以直接调用工厂。[非泛型构造路径](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Linq.Expressions/src/System/Linq/Expressions/LambdaExpression.cs#L612-L642)在工厂缓存未命中时另需 MakeGenericType、GetMethod 和委托创建或反射调用。分别验证两种路径的首次和重复调用，区分委托元数据查询、工厂创建和[普通 Compile 的分支](../evidence/kernel-contracts.md)。能力齐全时输入 41 应得 42。缺反射支持时应给出首个受阻调用点，不能把关闭动态代码当作全部依赖已解决。

### 6.4 平台输入先于后端承诺

2026-12-30 查 NuGet 的 [Runtime.browser-wasm](https://api.nuget.org/v3-flatcontainer/microsoft.netcore.app.runtime.browser-wasm/index.json) 和 [Runtime.ios-arm64](https://api.nuget.org/v3-flatcontainer/microsoft.netcore.app.runtime.ios-arm64/index.json) 两个普通包索引，均未列出 10.0.14。该观察限于这两个包名。[Mono 浏览器包](https://www.nuget.org/packages/Microsoft.NETCore.App.Runtime.Mono.browser-wasm/10.0.14)及 [Mono iOS 包](https://www.nuget.org/packages/Microsoft.NETCore.App.Runtime.Mono.ios-arm64/10.0.14)不能作为当前方案的替代输入。

- **Wasm32**　LeanCLR [Wasm 工作流](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/.github/workflows/net10-platforms.yml#L127-L143)指定 win-x86 框架目录和 Node。[TASK-008](../tasks/008-aot.md)曾使用 NativeAOT LLVM browser-wasm 10.0.0-rc.1.26357.1 实验包，[历史运行记录](../tasks/verification.md)不适用于本次补丁和新内核。可先在真实 Wasm 上执行不依赖 CoreLib 的标量闭包。x86 只作静态布局夹具，不能充当浏览器实现包。缺少匹配输入时保留受阻状态。
- **iOS arm64**　[NativeAOT 官方包](https://www.nuget.org/packages/Microsoft.NETCore.App.Runtime.NativeAOT.ios-arm64/10.0.14)是候选输入。原包及文件摘要见[双目标 arm64 取证](../evidence/kernel-contracts.md)。以 `runtimes/ios-arm64/` 为根，ZIP 目录中的 `native/System.Private.CoreLib.dll` 未压缩长度为 5,715,240 字节，`lib/net10.0/System.Linq.Expressions.dll` 为 575,272 字节。静态读取该 CoreLib 的指定方法体，两个动态代码属性均直接返回假，不读取上述 AppContext 开关。[NativeAOT 的 Object](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/nativeaot/System.Private.CoreLib/src/System/Object.NativeAot.cs#L19-L41)在浅复制时按是否为数组调用 RhNewVariableSizeObject 或 RhNewObject，直接取得引用。win-x64 和 Android arm64 候选则经 ObjectHandleOnStack 写槽。必须分开核对分配签名和根交接。尚未验证 iOS 表达式树路径、完整私有布局、服务、发布约束或真机行为，不能套用 CoreCLR 清单或依赖另一 VM。

## 7. 影响范围

runtime 管理快照，loader 与 pal 校验输入，bcl/net10 维护探针和服务证据，prepare 持有调用点判定，interp 和 aot 只消费已验证结果。首期由安装清单及测试轨迹呈现宿主视角。若需要运行时查询，再独立协商 C 表扩展。不得持久化进程指针或向外导出私有表。

## 8. 风险与应对

未知、已知不支持、未授权及探针冲突在诊断中分别说明。合法调用因能力不足被拒沿用 Unsupported。损坏映像、缺唯一绑定、资源超限分别按[内核协议](../contracts/kernel.md)处理。若目标要求可捕获的平台异常，须按原顺序执行已验证的异常路径。提前拒绝只能算兼容缺口。报告目标、摘要、调用位置、期望与实际值、证据缺项，避免记录敏感配置和地址。

## 9. 测试方案

先按[联合验证 C1 至 C6](../development/kernel-validation.md)手推上述例子。以新作用域隔离开关、缓存和类型初始化。分别记录微软对照和新内核的实际分支、首次写入、异常、服务及返回值。优化开关、解释与 AOT 必须使用同一输入。按[基准规程](../development/benchmarks.md)分开计量封闭耗时、常驻字节、准备展开数和制品重建量。

## 10. 迁移与回滚

无旧内核格式迁移。版本、目标、配置或服务变化时重建快照，按 6.1 第 5 项重验并确定需要重建的制品。失败保留首个分歧和原输入，撤下相应声明，回到同一新内核经验证的完整组合。禁止原地改写已运行上下文。

## 11. 实施顺序

R0 先核对目标输入和反例。R1 只交付标量目标描述。R3 随引导加入包与服务核验。R4、R5 验证探针、配置和分支，缺依赖的表达式用例保留阻塞记录。R6 检查制品假设。R7、R8 在真实宿主与目标上重验授权、平台与发布范围。各项状态查 [TASK-063](../tasks/TASKS.md)。

## 12. 验收

对一份封闭输入，能从宿主声明追到托管探针、执行分支、首个服务和制品依据。只改变一项关键前提时，要么按预期改变结果并解释原因，要么在发布前明确拒绝。未测项、明确拒绝和实测通过分列。仅有包目录、源码或一条相同的数值输出不算运行通过。
