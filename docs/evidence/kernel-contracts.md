# 单内核契约取证 · 同补丁下的目标差异与真实访存

2026-12-30（UTC+8） · [架构选择](../architecture/ARCHITECTURE.md) · [目标能力](../design/022-runtime-capabilities.md) · [托管访问](../design/023-managed-memory.md) · [联合验收](../development/kernel-validation.md)

**结论范围**　对两个 Windows 构建和两个 arm64 候选包读取真实元数据和原始 IL。位宽会改变托管方法内的常量，位宽相同也可能采用不同的分配协议。仅在 Windows x64 运行第 1 节原有微软参照和第 6 节新增的独立观测。以下参照不启动移动端程序集、LeanCLR 或 NovaCLR。以下偏移用于复核固定文件，禁止作为匹配方法的规则。

## 1. 现场和输入

Windows x64、PowerShell 7.7.1、独立 SDK 10.0.403、Microsoft.NETCore.App 10.0.14、ILSpyCmd 11.3.0.10298。仓库基线 0368fc2 加单内核设计工作树。复用[两种 Windows 输入](corelib-boundaries.md)前核对文件摘要。独立 SDK 的 dotnet.exe 签名检查有效，csc.dll 的 SHA-256 为 `f9ea6e4b51f4ac07b9005fddf3e5a0022d9d60cf95a1c404809de63ba6d0eb3b`。移动端取公开 NuGet 原包，仅解出指定实现文件供静态读取。

| 目标与来源 | System.Private.CoreLib.dll 的 SHA-256 |
| --- | --- |
| win-x64，SDK 内共享框架 | `69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28` |
| win-x86，官方 runtime ZIP | `d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f` |
| [Android arm64](https://www.nuget.org/packages/Microsoft.NETCore.App.Runtime.android-arm64/10.0.14)，包内 `runtimes/android-arm64/lib/net10.0/System.Private.CoreLib.dll` | `448bf9f40262fe2682fbc4ec3600d04ed536899c198adeed48dea34f7c434ca8` |
| [NativeAOT iOS arm64](https://www.nuget.org/packages/Microsoft.NETCore.App.Runtime.NativeAOT.ios-arm64/10.0.14)，包内 `runtimes/ios-arm64/native/System.Private.CoreLib.dll` | `05f50cdbf52213c0df4ce8ce3da3a3d43c4fb9a64f73b1ef12845ab305cf2692` |

| 原始归档 | 文件字节 / ZIP 条目数 | SHA-256 |
| --- | --- | --- |
| [Android 原包](https://api.nuget.org/v3-flatcontainer/microsoft.netcore.app.runtime.android-arm64/10.0.14/microsoft.netcore.app.runtime.android-arm64.10.0.14.nupkg) | 189,943,305 / 205 | `e3f912d0a35c761055bc6994b6881a83fabff5c00f6c5043187f1882926bd4e0` |
| [iOS 原包](https://api.nuget.org/v3-flatcontainer/microsoft.netcore.app.runtime.nativeaot.ios-arm64/10.0.14/microsoft.netcore.app.runtime.nativeaot.ios-arm64.10.0.14.nupkg) | 24,648,845 / 392 | `1ec79b28497045a108dce8e9293935f6838e0abec0fd836aa01564c86daea7eb` |

先按 [TASK-055](../tasks/055-single-kernel.md) 在新目录运行 [reference.ps1](../examples/kernel/reference.ps1)，指定上述 SDK。2026-12-30 作者隔离复跑退出 0。KernelCases.dll 与[原始摘要](kernel-inputs.md)相同，11 行结果按序为 0、4、10、−2147483648、112、324、37、42、8、13、51。Reference.dll 摘要为 `234b551d0ce7989fe0faa1bd5f6f8bfd08fb0dd420a480e43eb0e2032e0be201`。下文的探针、清零和移动端服务均不在这 11 行中。

## 2. 两个相同宽度的目标为什么不能共用服务表

使用 `ilspycmd -il -t System.Object <实现文件>`，定位 MemberwiseClone。在相同文件上依次改查 System.OperatingSystem、System.Runtime.CompilerServices.RuntimeFeature、System.Runtime.CompilerServices.RuntimeHelpers 或 System.Runtime.RuntimeImports。逐一看声明、调用位置、形参类型和导入标志。下表的平台列按 IsWindows、IsAndroid、IsIOS、IsBrowser 排列，取方法体实际常量。

| 10.0.14 实现 | 平台列 | 动态代码双探针 | 浅复制的分配操作 |
| --- | --- | --- | --- |
| win-x64 | 1、0、0、0 | 读静态字段，第二项调用第一项 | IL_0009 传 ObjectHandleOnStack，分配服务经槽写回 |
| android-arm64 | 0、1、0、0 | 同样读静态字段及转调 | IL_0009 同形。另核实 RuntimeHelpers 上的 QCall 导入 ObjectNative_AllocateUninitializedClone |
| NativeAOT ios-arm64 | 0、0、1、0 | 两项均直接返回 0 | IL_0006 先查是否数组。IL_0013 调 RhNewObject，数组经 IL_0026 读长度，IL_002B 调 RhNewVariableSizeObject。两者均为 InternalCall，直接返回引用 |

iOS 输入的 Object 还声明了指向 Internal.Runtime.MethodTable 的 m_pEEType。与[微软 NativeAOT 源码](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/nativeaot/System.Private.CoreLib/src/System/Object.NativeAot.cs#L19-L41)相符。这改变了目标引用首次出现的位置、根交接和服务签名。不能让返回引用的入口调用一个写槽的包装器。Android 与 Windows 在所查位置一致也不证明全部私有布局和平台服务相同。

**下一次反证**　向 iOS 候选仅提供已审查的 Windows 绑定，应在不匹配的包或服务验证处停止，不应进入分配。若将来接受这一实现族，需要另证必需类型、分配前后唯一根、引用复制与错误顺序。当前保留为研究输入，不指定它为产品交付包。

## 3. 开关、字段和实际调用路径

win-x64 的 RuntimeFeature 标有 BeforeFieldInit。其 .cctor 在 IL_0007 调 TryGetSwitch，未取得值时在 IL_000E 取真，IL_0012 写静态字段。IsDynamicCodeSupported 的 getter 读取该字段，IsDynamicCodeCompiled 转调前者。以实际初始化发生的事件分界，不能只看源码里第一次调用 getter 的位置。IsSupported 对 VirtualStaticsInInterfaces 在 IL_00D5 比名，匹配走 IL_0110 返回真。两个动态名称走 IL_0114 和 IL_011C，未知名走 IL_0124 返回假。

再在同一 win-x64 目录对 System.Linq.Expressions.dll（SHA-256 `eb9139d158b544c11b65cd32c6bfbbc2a11bfe5e9ec61ecc94999843afd5cd2c`）选择 System.Linq.Expressions.LambdaExpression。无参数 Compile 在 IL_0000 读 CanCompileToIL，该属性读取 IsDynamicCodeSupported。IL_0005 分支决定走 IL_0008 的 LambdaCompiler，或从 IL_000E 新建 LightCompiler 并在 IL_0014 调 CompileTop。带布尔参数的重载另有 CanInterpret 判断。因此只用偏好解释的重载成功，不能证明普通重载选择了可用路径。C2、C4 须同时记录配置写入、类型初始化、属性结果、真实分支和委托执行。

## 4. 一次重解释具体写了什么

用同一工具指定类型 ``'System.Span`1'``（PowerShell 单引号保留类型名内的反引号），再看 System.SpanHelpers 与 System.Runtime.InteropServices.MemoryMarshal。对比 Clear 的两个分支。

- win-x64 在 IL_0000 查询 T 是否为引用或含引用。含引用时 IL_000D 把 T 的地址改作 native int 的地址，IL_0019 取 T 大小，IL_001F 加载常数 8，除后乘元素数，IL_0027 传给 ClearWithReferences。另一支 IL_0047 传给 ClearWithoutReferences 的是字节数。
- win-x86 对应 IL_001F 为常数 4，Android arm64 为 8。iOS 候选该处为 sizeof UIntPtr，调用移到 IL_0028。只改 VM 的指针宽度无法更改输入 DLL 已固化的常量。
- 在 win-x64 的 ClearWithReferences 中，给定长度四个指针字，IL_009D 转入 IL_00AA。逐条解释 IL_00B3、00BD、00CE、00DF、00E9、00F9、00FD 的七个 stind.i，零基下标依次是 2、3、1、2、1、3、0。这是手推的未优化路径，不能据此声称机器码一定执行七次写入。
- 同一 DLL 的 MemoryMarshal.Cast 在 IL_0000、0016 分别检查源和目标是否含引用。源大小为 1 且目标大小不等时，IL_0050 作无符号整除。3 字节转 ushort 的新长度应为 1，剩余字节不在新视图内。见[微软源实现](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Runtime/InteropServices/MemoryMarshal.cs#L113-L155)。[LeanCLR 的候选实现](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/intrinsics/system_runtime_interopservices_memorymarshal.cpp#L45-L93)有余数检查。仅比较代码，未断言某个入口实跑时一定命中该路径。

这些事实用于 M2、M3。四个字的场景还应以两个含引用和等宽数值的混合元素复核，区分数据字与引用字。保留原始输入，按独立手算的位置判定范围、权限和可扫描性，不能从生产布局器反向生成期望值。

## 5. 核对办法与限制

原包用 Get-FileHash 的 SHA256 对照上表，再按 ZIP 内相对路径取文件，先核对实现文件摘要后反汇编。工具和微软参照的来源及完整步骤见[已锁定环境](kernel-inputs.md)。各目标的 IL 按方法边界分别计偏移。更换任何输入需重做相应取证，不能沿用偏移。实物与上游代码矛盾时先查目标构建条件、工具及摘要。所有原包、解出文件、IL 和本次复跑的生成物均留在仓库之外。

浏览器另查[历史工具锁定的实验源](../../tools/corelib/wasm32/fetch.py)对应的[版本索引](https://pkgs.dev.azure.com/dnceng/public/_packaging/dotnet-experimental/nuget/v3/flat2/runtime.browser-wasm.microsoft.dotnet.ilcompiler.llvm/index.json)，本次包含 10.0.0-rc.1.26357.1，未列 10.0.14。普通 [browser-wasm](https://api.nuget.org/v3-flatcontainer/microsoft.netcore.app.runtime.browser-wasm/index.json) 和 [ios-arm64](https://api.nuget.org/v3-flatcontainer/microsoft.netcore.app.runtime.ios-arm64/index.json) 索引均未列 10.0.14。结果仅适用于所列源和包名，不能否定其他提供途径。没有以 Mono 包或 Windows x86 的行为代替浏览器验证。

## 6. 从源码判断到独立的微软进程

**复验入口**　Windows x64，PowerShell 7、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。使用[独立驱动](../../tests/kernel/reference/verify.ps1)与[对照程序](../../tests/kernel/reference/Observations.cs)。脚本先按原参数复现 11 行，再单独构建第二份 DLL 和观测程序。用精确版本的 runtimeconfig 运行。以下夹具不调用任何 NovaCLR 代码，结果只用于设计与后续差分。

```powershell
$work = Join-Path $env:TEMP ('nova-observe-' + [guid]::NewGuid())
./tests/kernel/reference/verify.ps1 -Dotnet dotnet -OutDir $work
Get-Content -LiteralPath "$work/observations.txt"
```

2026-12-30 在两个全新目录分别通过，原 11 行完全一致，另有 24 行观测。Probe.dll 用仓库 Program.cs 和显式 csc 参数编译，不与其他工程配置的输出混用。两组输出摘要相同。

| 文件 | SHA-256 |
| --- | --- |
| KernelCases.dll | `8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3` |
| Probe.dll | `414730b3f91719f40df318ca80e2d18c9abe6a8e97d475e565a2ed1c68581c95` |
| Observations.dll | `2343928eb0de0d0fee0586ea06a06a906f50a701e8239be055186dc4c32272bc` |
| observations.txt，Windows 行尾 | `bbdcea23e384e574d7b9c62bd768e93350d1e656db1b8cdb533fe849af6364e3` |

### 两个 Clamp 恰好共用同一 Token、RVA 和文件偏移

使用微软 PEReader 与 MetadataReader 只读解析目标文件，不调用其入口。签名列是方法签名 blob 的内容，不含长度前缀。Token、MethodDef 行文件偏移、RVA 和方法头文件偏移均用十六进制，两个映像的 MethodDef 行宽均为 14 字节。三个方法均为静态，未找到定义类型与模块的 .cctor，实物方法头均隐含 MaxStack 8。

| 文件 / 方法 | 签名 | Token | 行 / RVA / 方法头 | IL 字节，按地址递增 |
| --- | --- | --- | --- | --- |
| KernelCases.dll，Nova.Tests.KernelCases.Clamp | 00010808 | 06000001 | 5EC / 2050 / 250 | `0216320A021F0A3002022A1F0A2A162A` |
| 同文件 Wrap | 00010808 | 06000002 | 5FA / 2061 / 261 | `0217582A` |
| Probe.dll，Probe.Clamp | 0002080808 | 06000001 | 4B2 / 2050 / 250 | `02162F02162A02033102032A022A` |

单参 Clamp 体长含头为 17 字节，双参为 15，Wrap 为 5。方法身份至少需要定义映像与模块内定位，按名查找另需完整签名。R1.1 在同一上下文载入两份映像，先后释放输入并对调注册次序。对两处 Clamp 的 arity 互换均应解析失败，输出未写。不得以第一个同名方法、相同 Token、RVA 或文件偏移复用上次结果。K02、K03 的破坏测试必须先校对输入摘要，不能把表里的位置写入运行库。

### 一次只改一个条件，分别检验 R1.1 和 R1.2

以下是从上表第一份映像读出的坐标和**待验收的预期**。只在测试目录复制本次匹配摘要的 KernelCases.dll，每次从完整原件重新复制。不要让微软进程执行变体。原件长 4,608 字节，元数据起于 0x464，#~ 的 HeapSizes 为 0，#Strings 起于 0x7C0，长度 0x25C。方法头 0x42 后的第一条 IL 位于文件 0x251。短分支以**下一条**指令为基准，IL_0002 原目标为 0004 + 0A = 000E。

| 实验 | 修改或操作 | 最早能确定的事实和通过条件 |
| --- | --- | --- |
| R1.1 读入不完整 | 只提供文件开头 0x250 字节 | 声明的节没有完整文件范围。装载失败，映像输出保持哨兵，随后完整原件可装载 |
| R1.1 方法名索引 | 0x5F4 的 `72 01` 换成 `FF FF` | MethodDef 首行的 Name 超过 #Strings。读取目录时报告坏映像，不能把名字当空串、跳过该行或返回另一份 Clamp |
| R1.1 所有权 | 分别装载两份正确的 DLL，返回成功后立即覆盖并释放各自的输入，再封闭与解析 | 原映像及精确签名仍可定位。交换加载顺序结果相同，错签名不返回旧句柄 |
| R1.2 指令边界 | 0x254 的 `0A` 换成 `02` | 目标 IL_0006 是 IL_0005 的 ldc.i4.s 操作数。即使实际参数不走此边，也须在进入前拒绝 |
| R1.2 栈状态 | 0x254 的 `0A` 换成 `03` | 目标 IL_0007 是合法的 bgt.s 指令头。跳入时栈空，顺序到达时有两个值。验证须拒绝，不能只查指令边界 |

每轮记录失败阶段、文件位置或 IL 位置、是否发布及输出哨兵。后两个变体不改变 PE 结构，方法在验证前可以被定位。它们与运行到预算耗尽的合法循环分开计数。恢复原件后重新验证，避免把坏结果缓存到同 Token 的其他映像。坐标来自本次字节检查，R0 不能装载这些文件。

### C2、C3、C4 的可观察结果

每组另起进程。配置动作完成后在禁止内联的辅助方法内显式请求 RuntimeFeature 初始化，在 late 组等待请求返回后再 SetSwitch。TryGetSwitch 列分开报告是否存在与返回值。两个属性按 Supported、Compiled 排列。委托形状依次对应泛型普通、泛型偏好解释、传 Type 普通、传 Type 偏好解释。D 表示 Delegate.Method 是 DynamicMethod，O 仅表示此检查为假。

| 模式 | 操作 | TryGetSwitch | 两属性 | 委托形状，两轮相同 |
| --- | --- | --- | --- | --- |
| default | 无写入 | 未找到、假 | 真、真 | DODO |
| object | SetData 传入布尔假 | 未找到、假 | 真、真 | DODO |
| string | SetData 传入字符串 false | 找到、假 | 假、假 | OOOO |
| early | 字符串假，显式初始化请求前 SetSwitch 为真 | 找到、真 | 真、真 | DODO |
| late | 字符串假，显式初始化请求后 SetSwitch 为真 | 找到、真 | 假、假 | OOOO |

五组中 ByRefFields、VirtualStaticsInInterfaces 为真，未知名称为假。每组两轮四个委托，40 次输入 41 均得到 42。相同数值不能区分路径。early 与 late 在查询时拥有相同开关值，属性和委托形状却不同。不能用当前配置倒推已初始化的字段。BeforeFieldInit 允许更早触发，本实验没有测得首次隐式读取的准确时刻。委托形状也不能代替 LightCompiler 内部入口计数。

### P02、T2、T3、T5、G3 与访存反例

| 输入 | .NET 10.0.14 实际观察 | 限制 |
| --- | --- | --- |
| 每次把 T 换成 List<T>，仅深度为正才递归 | 传 0 和 2 返回层数 1 和 3 | 说明方法实例可静态扩张而动态有限，不推定微软的预展策略 |
| Int32.m_value、大小、闭合接口 | 反射所见字段类型为 Int32，大小 4，可赋给 IBinaryInteger<Int32> | 验证合法递归关系，不暴露加载锁和顺序 |
| Sequential 的 byte、object、byte | Unsafe.SizeOf 为 16，相邻数组元素间距 16，声明顺序下的实际偏移为 8、0、9，含引用 | 直接反驳托管引用位置取 8 的规则。未测跨平台封送 |
| 同一类型的静态构造器写 1、抛出，finally 写 2 | `12WHWH`。两次外层过滤都看到包装异常及原始内因 W，进入处理器 H，构造器与清理各一次 | 不能据此断言所有失败都能在宿主中继续运行 |
| 内层筛选函数改 ref x 并抛 E2，外层原异常 E1 仍在搜索 | E2 逸出时 `BFfb9/37Y8`，内部捕获时 `BFCfb9/37A` | 两条路径均在 F、B 清理时强制收集。仅验证顺序与结果，未观察内部根图 |
| 带引用混合值的中间切片清空、重叠左右移动、3 字节转 ushort | 两端哨兵保留，左右移动依次为 1,1,2,3 和 1,2,3,3，转换长度 1 | 未证明屏障或批次边界 |
| 单线程浮点 CompareExchange | +0 对 −0 未命中，载荷 0x7fc00037 的同位 NaN 命中 | 只验证比较语义，多线程顺序和 GC 交接仍待 M5、M6 |

G3 中 B 表示下层已进入受保护区，F 为筛选辅助调用，C 为内部捕获，f、b 是两层清理。下层读取改写后的 x=9 和动态块中的 37。A 为首个处理器，Y8 为备用处理器读到 y=8。若在筛选前先弹 B，或用旧局部快照恢复 x，就不能产生这两条轨迹。
