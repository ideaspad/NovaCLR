TASK-024 流装载与可回收上下文

用 .NET 10 SDK 分别生成两个名为 StreamPayload 的标准 DLL。版本、类型和资源
名称相同。两份 Neutral.bin 分别是 23 98 E4 和 6A 47 9A 三个十六进制字节。
verify.py 把两个 DLL 和另加九字节前缀的一份 DLL 展开成 C# 14 数组赋值，
再编译独立调用方。Cases.cs 是输入模板，生成结果在 caller/Source.cs。
调用方没有对两个载荷项目的程序集引用。宿主只通过公开 ABI 接收调用方 DLL。

独立复跑

在仓库根指定已有 priority_plain.exe，输出目录须尚未创建。省略 --output 时，
程序自动新建目录，成功后清理，失败时输出保留路径。只验微软参照时用
--reference-only 代替 --native 和宿主路径。

    $out = Join-Path $env:TEMP ("nova-streams-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/stream_contexts/verify.py --native $hostPath --output $out
    & $hostPath "$out/StreamCases.dll" "$out/cases.tsv"

根构建需要 BUILD_TESTING 和 NOVACLR_COMPAT_TESTS。编译 priority_plain 后运行

    ctest --test-dir $build -R "^load_context_streams$" --no-tests=error -j 1 -V --output-on-failure

如需单独复核 NovaCLR 的实时映像限额，保留上面 verify.py 的输出，再执行

    python -B tests/compat/stream_contexts/live_limit.py --native $hostPath --inputs $out --output "$out-limit"

该手工检查复用已生成的左侧载荷，另建一个调用方。先在 255 个不可回收的
上下文中分别装入同一 DLL，再换用 Boundary 入口，每次先回收再尝试装入。
微软参照在 260 次装载和最终回收后仍能枚举 260 个实例。NovaCLR 应保留
第 256 次成功，对第 257 至 260 次返回 7 且输出哨兵不变。这里检查的是本机
策略。脚本逐条核对拒绝发生在哪个输入上，不把普通消费者的非零退出视作
充分证据。此项不计入 load_context_streams 的正向差分。

先用独立的 Microsoft.NETCore.App 10.0.14 进程执行全部入口。每个入口依次传入
0、1、-1、Int32.MinValue、Int32.MaxValue。结果是实测标志与输入按位异或。
Python 逐行核对固定断言，成功后才写出微软结果 cases.tsv 并调用原生进程。
复用 tests/compat/priority/consumer.c 的普通 C11 宿主，逐项检查状态、输出值
和两侧哨兵。某入口拒绝后继续核对其余入口，任何拒绝或错值都使整组失败。

判据

ReadInput 单独从位置 9 读取 MZ。Basic 使用真实 MemoryStream(byte[]) 加载。
Position 从位置 9 开始，返回时流仍可读并已到末尾。NullSymbols 使用
LoadFromStream(stream, null) 并核对单参数重载命中同一实例。

Identity 核对 FullName、IsCollectible、IsDynamic、Location 和 GetLoadContext。
SameBytes 与 DifferentBytes 各用两个可回收上下文，分别共享同一输入数组和
装入两个等名不同内容的映像。比较两个托管 Assembly、Assemblies.Contains
和列表长度，卸载左侧后再核对右侧。ByName 同时按简单名和完整名称查询。
Reuse 在单个上下文重复装入同一映像，遇到同名不同映像时捕获 FileLoadException，
再核对原实例仍可用且没有重复列表项。Resources 从两份定义交替读取中性
嵌入流，各核对三个字节和 EOF。此处不触发资源管理器或卫星程序集回退。

NullArguments 检查两个重载都报告 ArgumentNullException，参数名为 assembly。
InvalidImage 用 01 02 03 04 触发 BadImageFormatException，检查流位置和失败后
的目录。随后成功装入并再次传坏输入，已有程序集继续存在。EmptyInput 覆盖
空流、正好位于末尾和超出末尾一个字节，均报告 BadImageFormatException。
ClosedInput 在卸载前后都要求 ObjectDisposedException。AfterUnload 对有效流
和损坏流都要求先消耗剩余字节再报告 InvalidOperationException。空引用仍须
报告参数名 assembly。保留原 Assembly 时还能从卸载中的上下文找到该实例。

Unloading 检查反复调用 Unload 只触发一次通知。Lifetime 的独立方法返回已通知
卸载的 Assembly。Snapshot 在另一个方法中取得 AppDomain.GetAssemblies()，
在加载方卸载后只把数组传回调用方。分别保留单个 Assembly 和包含它的快照，
对每个作用域执行两轮 GC.Collect 与 GC.WaitForPendingFinalizers。由完整名称
过滤当前域，持有引用时计数比进入前多一个，离开禁止内联的方法后回到基线。
先前取得的快照不随加载变化。LocalSnapshot 将数组留在同一方法内作为对照。
ArrayArgument 与 ArrayReturn 不加载任何载荷，分别把 Assembly[] 用作方法
参数和返回值，要求恰好出现一份正在执行的程序集。

OpenAcrossUnload 在卸载前先读一个字节，卸载后继续读，回收后读至 EOF，
并通过仍持有的 Assembly 再次打开资源。StreamOnly 的加载方法在触发卸载后
只返回 Stream，离开该方法再回收。此时仍能查询到一份新增的程序集，并能
读完全部资源。Disposed 先调用 Dispose，再执行相同的回收。此时流的
CanRead 为 false，ReadByte 抛出 ObjectDisposedException。只要流对象仍被
引用，新增程序集就仍可见。两个入口都在离开持有流的方法后再回收并确认
计数回落。两项把能否继续读取和定义程序集是否存活分开核对。

Churn 每次调用只建立一份有效的 DLL 字节数组。LoadOnce 接收该数组，创建
独立的可回收上下文和输入流，验证定义的所有者及 FullName，触发卸载后只
返回一个整数。输入为 0 时先执行 288 次，每 32 次在外层回收两轮并核对
程序集计数。随后在同一调用内再次装入并卸载，最终计数须回落。其余四个
输入各先执行一次，再补装一次。本项验证累计装载超过 256 后仍能复用容量，
不验证同时持有超过 256 个映像，也不依据运行时间作性能判断。

这里观测的是域中仍然可见的程序集以及事件和身份。测试没有测量进程内存
释放量，也未覆盖自定义流、真实调试符号、任意依赖解析或从载荷执行用户 IL。

2026-12-26 首批 21 项作者自检和修复前基线

Windows x64，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14，Release。
21 个入口共 105 次观察均满足断言，随后在三个新的微软运行时进程逐行复核
同一输入，三次均与初次输出相同。用 PEReader 独立检查两份载荷，均为
3584 字节、1.0.0.0、单个嵌入资源 Neutral.bin，仅引用 System.Runtime。
两份 MVID 分别为 e8828db5-5da4-4b8c-961c-e50b320275cd 和
d97c6440-f0d9-4cae-b7f4-dd53621e02a5。调用方只引用 System.Runtime、
System.Runtime.Loader、System.Linq 和 System.Console。

旧版 NovaCLR 普通 C11 宿主只通过 ReadInput 和 NullArguments 的 10 行。
75 行在 LoadFromStream 的 callvirt 处报告状态 3。Basic 首错为 MethodDef
06000005 的 IL_0016，单参数 MemberRef 0A000012。双参数 NullSymbols 则为
06000017 的 IL_001A，MemberRef 0A000035。其余 20 行状态 5，各有五个输入。
Resources 在 0600000D 的 IL_0049 无法绑定 GetManifestResourceStream。
Snapshot 和 ArrayArgument 分别在 06000021 的 IL_0010 及 06000025 的
IL_000B 拒绝 Assembly[] 形参，ArrayReturn 在 06000027 的 IL_0000 拒绝
返回 Assembly[] 的方法。所有拒绝均保留调用方哨兵。这组失败只用于定位
修复前的执行路径。正式测试要求当前全部入口通过，不把历史拒绝作为预期值。

当次输入与原始库的 SHA-256

left/bin/Release/net10.0/StreamPayload.dll CFDF89A6D414406D5D6522E9DE8F2E0182334C0B596D4BF405B73A5E623992B8
right/bin/Release/net10.0/StreamPayload.dll D80D275735C8AC42F472A8A63C8392E5D48B65AAB186E31DA23360D07BDBC92E
StreamCases.dll 2AB8DCAA8766421860556C04489E947094222EA0EA412C8466F260441EE8CCF6
cases.tsv 010AA2115C730324D4CCC68FB2C6A079B32E3090BBB6661120D90DA5DD003530
novaclr.lib 31FBF0B887B74568E2FD935CAB15297EBE2FC9687E44113278AC738E63789121
priority_plain.exe 224223313BB2C669D1D066EFE03A5FCC46DB0695BC1FE315EA3F1C0095E4C057

2026-12-26 资源流与累计装载增量

补充 OpenAcrossUnload、StreamOnly 和 Disposed 后共 24 个入口。再补充
Churn 后共 25 个入口、125 次标量调用。两个版本均以新的微软运行时进程
重放三次，各次都与相应的原始参照逐行一致。三个资源入口在输入 0 时
分别返回 15、13、29，Churn 返回 31。每轮 Churn 的五个输入合计创建
297 个可回收上下文，其中第一个输入创建 289 个。

第一轮修正后的普通宿主通过全部前 21 个入口和 OpenAcrossUnload。
24 项时为 110/120，25 项时为 110/125。StreamOnly、Disposed 在 IL_0000
调用 AcquireResource 返回 Stream 时报告状态 5。Churn 在 LoadOnce 的
IL_0013 调用 LoadFromStream 时报告状态 7。以下是本次快照的 SHA-256。

24 项 StreamCases.dll 7243FD3244DFFD1053FC1BF1F94D3C3FD518490CAFF4C5EF359E59E172C4698E
24 项 cases.tsv F235AE356BBCFC411EC19DF85679C56265B0378529E0723C81CB91B518144D11
25 项 StreamCases.dll 1EF095DBAE18AD00A020C06A6ED3BFF9025E024D6022A8F1C5AE6B3ACEED3BC1
25 项 cases.tsv CC959A1E2637E32DD1D6541A0F5AE79F1D54E9CEEB1C5CB5EA80B8DA3E5E7381
novaclr.lib 6BB15C401CA1DFD7092AEE7C945199BDC92D2B34611F9144BE6943CB9C94E244
priority_plain.exe 09908FCAB3A68B4AA5A7D5C32C7A47D28B8E1884CAEC3821ECCFD315896EDE45

2026-12-26 资源流保活与按实时映像计费后的复验

Windows x64 Release，使用上面的 verify.py 命令在新目录重新生成输入并运行
普通 C11 宿主，25 个入口、125 行全部与微软结果一致。载荷和调用方摘要与
上一轮相同。再单独重放先前的 11、18、21、24、25 项输入，分别通过
55、90、105、120、125 行。各批包含旧入口，不能相加作为新增覆盖。

按 Basic、Churn、Basic、ReadInput 的顺序从 cases.tsv 各取对应行，写入
同一文件后在一次宿主进程中重放。上轮 Churn 和随后的 Basic 报告状态 7，
最后 ReadInput 仍可执行。本轮 20 行均成功。另对 Churn、StreamOnly、
Disposed、OpenAcrossUnload 和 Snapshot 各用独立进程复跑，每项均 5/5 通过。

手工 live_limit.py 检查通过。微软参照最终保留 260 个映像。普通宿主完成
前 51 组共 255 行，随后 Boundary 的首个输入成功，余下四个输入 1、-1、
Int32.MinValue 和 Int32.MaxValue 分别返回 7，诊断为 embedded assembly limit。
每次均保留原输出和两侧哨兵。该控制单独生成的调用方 LiveScope.dll 的
SHA-256 为 AB4EFFA23435A4C9E6CDEE1482B3CD49658EE104616769A3CA31F7B466B7DF35。

本轮静态库与普通宿主的 SHA-256

novaclr.lib B95BC4EC363819E75C7269A283EC4DDAF0135FD2869550E0077020143ACFBA20
priority_plain.exe C53BA50464CBB3CCE3ECFA135A8F0A0BD2D8753DA2C3D16C41C1F603D9C2D653

TASK-024 自有流映像的版本绑定

versions.py 复用本目录的 C# 14 编译、数组生成和普通 C11 宿主。两份未签名的
StreamVersionPayload.dll 都有 Marker 和嵌入的 Neutral.bin。高版本是
2.10.20.30，资源首字节为 42。低版本是 2.9.999.999，首字节为 25。编译时
用 AssemblyVersion 指定四段版本。宿主只接收 StreamVersions.dll 和 cases.tsv。
调用方只从内存流装入载荷，没有静态引用，也没有 novaclr_load 显式登记的载荷。

在仓库根使用 Python 3.11 或更高版本、.NET SDK 10.0.403 和运行时 10.0.14。
在启用 NOVACLR_COMPAT_TESTS 的根构建中使用 priority_plain.exe。每次传入新的
输出目录。省略 --output 时只在失败后保留临时文件。

    $v = Join-Path $env:TEMP ("nova-stream-versions-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/stream_contexts/versions.py --reference-only --output "$v-ref"
    python -B tests/compat/stream_contexts/versions.py --native $hostPath --output $v
    & $hostPath "$v/StreamVersions.dll" "$v/cases.tsv"
    ctest --test-dir $build -R "^load_context_stream_versions$" --no-tests=error -V --output-on-failure

version-reference.tsv 保留独立 .NET 进程的原始输出。首行是运行时补丁，其余各行
为类型、方法和 0、1、-1、Int32.MinValue、Int32.MaxValue 五个输入的实际返回值。
每次先在新目录重建并执行 .NET 参照，分别核对固定行为和归档原文。去除首行后
才交给 C11 宿主。脚本不更新归档。全部符合预期时退出 0，参照差异、调用失败、
错误值、顺序或数量不符时退出非零，参数错误退出 2。

ByContext 使用 owner.LoadFromAssemblyName。ByText 和 ByName 在该上下文内进入
EnterContextualReflection，分别调用 Assembly.Load(string) 和
Assembly.Load(AssemblyName)。三条路径各 21 项。每项都重新创建可回收上下文。
ByContext 直接使用接收者，不借助环境上下文。两条静态路径用 finally 退出作用域。

每个入口把实测标志与输入按位异或。查询返回原对象为 1，返回另一对象为 2，
捕获 FileNotFoundException 为 4，捕获 FileLoadException 为 8。查询后核对
原始 FullName、再次用简单名命中原对象、仅有一个枚举项、原资源值和上下文归属
及作用域恢复，分别记 16、32、64、128、256。Resolving 收到正确请求时返回 null。
恰好通知一次记 512，其他非零计数或错误请求记 1024。

三条路径的成功标志为 497，覆盖简单名、大小写、等版、零版本、四段各自低于
已装版本以及另一份低版本映像。首次不同的数值分量决定顺序。2.9.999.999
小于 2.10.20.30。高于已装版本或区域性为 fr、fr-FR 时，参照通知一次后报告
缺件，简单名仍能复用原定义，标志为 1012。给未签名载荷请求附加不同的公钥
标记时，等版和低版仍命中，高版仍缺件。这些是 .NET 10.0.14 的实测行为。
不涉及已签名定义、静态调用许可或宿主登记目录的严格身份规则，后者在
../registered_identity/README.txt 单独复验。

RepeatHigh 与 RepeatLow 分别用相同内容再次装入，标志为 497。HighThenLow
和 LowThenHigh 在已有定义的上下文再次传入另一版的流。两种顺序均要求捕获
FileLoadException，不通知 Resolving，原对象及其资源仍可用，标志为 504。
Paired 同时保留两个同名定义，以同一低版请求分别取得各自的对象。再嵌套
上下文反射，退出内层并请求卸载后继续从外层取得高版，标志为 63。共 68 个
入口，340 行。每次进入测试都显式请求回收，以便累计装载数超过实时
限额。该项不声称验证实际内存归还、文件探测或载荷方法执行。

首次取证与失败复现

Windows x64、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14、Release。
在修正版本比较和 Resolving 通知前，用同一调用方与同一 cases.tsv 执行。
原宿主通过 19 个入口共 95 行。24 个入口、120 行应命中却报告缺件，另有
24 个入口、120 行确实缺件但未通知 Resolving。这两组在输入 0 时都取得 500，
参照分别为 497 和 1012。Paired 的五个输入均在 06000005 的 IL_007F 发生
未捕获的 FileNotFoundException，状态 6，调用方的哨兵未改写。

首批输入、参照和宿主 SHA-256

high/bin/Release/net10.0/StreamVersionPayload.dll d725bfff4046e19bba5458c6a4c921810cf1736c66c2f3348bd4e00efd6fe479
low/bin/Release/net10.0/StreamVersionPayload.dll ff2983ac8f3ef2fd6b50636574db0033859333625a4a6f685127e8d88e8b0b27
StreamVersions.dll e237703d64dd6e0c9238bd31a33f5e9c79b52b33304daf8cc984c6ddc70e990c
version-reference.tsv (UTF-8 LF) bc7e6d69b77be5da7a8c40b5a35e545e2009ab1b4bd8c131282c234a25004e0d
priority_plain.exe fbb47839b5a12265bd9a8a4d72bc1d30615b7843cceb40cf918c26273486ecf8

两次重建的高低版本、调用方和 .NET 原始输出摘要均相同。修正自有流映像
版本比较及通知逻辑后，使用独立副本的普通宿主重放原调用方，340 行通过。
另在追加版本上限组之前通过隔离 CTest 重建并执行原流组和版本绑定组，分别
通过 125 行和 340 行。手工 live_limit.py 继续在第 257 至 260 个映像拒绝。
该次增量宿主 SHA-256 为 2aacff6d324c400fe7979aa191bb882016d91355dd1517cf2ca97ce3dbb1bf77。
随后在完整重建的另一份普通宿主上复用两组调用方，125 行及 340 行均通过。
后者 SHA-256 为 0e0a9d27c8b471ef3559c623bac5b40e03d33c70f297a1bde0602f7397778b24。

TASK-024 版本分量上限和完整名称

versions.py --limits 使用同一高版本载荷和独立调用方 StreamVersionLimits.dll。
比较三条路径各 26 种请求，共 78 个入口和 390 行。VersionLimits.cs 明确区分
构造 AssemblyName、读取 FullName 和查找程序集三个阶段。静态字符串重载直接
传原始请求，不先由调用方构造 AssemblyName。复跑方式如下。

    $limits = Join-Path $env:TEMP ("nova-version-limits-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/stream_contexts/versions.py --limits --reference-only --output "$limits-ref"
    python -B tests/compat/stream_contexts/versions.py --limits --native $hostPath --output $limits
    & $hostPath "$limits/StreamVersionLimits.dll" "$limits/cases.tsv"
    ctest --test-dir $build -R "^load_context_stream_version_limits$" --no-tests=error -V --output-on-failure

原始 version-limits-reference.tsv 首行为运行时补丁。后续每行在类型、方法、
五个实测结果后附加最后一次调用读取的 FullName 和 Resolving 事件的 FullName。
未观察到该值记为 -。逐行核对参照及归档后，前七列写入 cases.tsv。C11 宿主
通过每次调用的返回位核验相同名称和次数。输出或退出码判定与上一组相同。

各入口返回实测标志与输入的按位异或。原对象为 1，其他对象为 2，装载时捕获
FileNotFoundException 为 4。捕获 FileLoadException 时按三个阶段分别记
8、16 和 32。显式读取正确 FullName 为 64。无事件为 128，单次事件名称正确
为 256。重查简单名仍中原对象为 512，环境恢复且原定义完整身份和归属正确
为 1024。所有请求都向已装有 2.10.20.30 的新建上下文发起。

.NET 10.0.14 参照中，65534 在四段均为普通数值。主版本或次版本为 65535
会在构造时抛出 FileLoadException。第三段为 65535 时从此处截断，包括随后
给出的合法第四段。第四段为 65535 时仅去除第四段。2.10.65535.65534 的
FullName 中版本为 2.10，2.10.20.65535 的版本为 2.10.20。对照两段与三段
原始请求。2.11.65535.0 和 2.10.21.65535 的版本为 2.11 和 2.10.21，均在
Resolving 中收到相同的短版本，随后捕获 FileNotFoundException。

任一分量为 65536、第三段为 x、第四段为 bad 均报告 FileLoadException，
2.10.65535.65536 也须检查末段。传入 AssemblyName 的调用在构造时抛出，
直接传入字符串的调用在 Assembly.Load 内抛出。这些路径均不触发 Resolving。
只核对上述版本文本。没有据此放宽显示名称的其他语法或宿主登记规则。

首次 Microsoft.NETCore.App 10.0.14 参照满足上述固定断言。使用上述增量宿主
在修正版本语法前运行，70 行符合参照。155 行状态为 0 但结果不同。165 行
状态为 5，均保留哨兵。首个分歧是 ByContextMajorSentinel 在输入 0 时应为
1672，实际为 1540。第一处不支持的版本诊断是 Probe 的 06000003 IL_005C。

StreamVersionLimits.dll 955d0bc8c7e1a86e5791fa64ef93c57952adaa2b684b0941c02ac93c90649a71
version-limits-reference.tsv (UTF-8 LF) 53d767b009fb922837786fefee195c1c2f59a793512fbe4fa69a176d780eb9c5

修正版本语法后，在隔离目录中重放上面的 390 行及上一组 340 行，均符合
原始参照。另用导入同一普通宿主的隔离 CTest 重新生成三个调用方，原流组
125 行、版本绑定组 340 行、分量上限组 390 行全部通过。增量宿主 SHA-256
为 88b6ab8858eddf803cc5c4412b379e83b46d4f5ebf29c35d111381bc092fc48e。

TASK-024 名称属性与解析事件

versions.py --names 使用 VersionNames.cs 生成 StreamVersionNames.dll。
先读取 new AssemblyName()、调用方、内存流载荷及其唯一的 System.Runtime
引用。另对 21 种文本分别执行构造、ByContext、ByText 和 ByName。最后三种
路径使用新的可回收上下文预装高版本。总计 88 个入口、440 行。还原完整输入
需要本目录的 Python 文件和 C# 模板，不依赖其他组的生成目录。

    $names = Join-Path $env:TEMP ("nova-version-names-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/stream_contexts/versions.py --names --reference-only --output "$names-ref"
    python -B tests/compat/stream_contexts/versions.py --names --native $hostPath --output $names
    & $hostPath "$names/StreamVersionNames.dll" "$names/cases.tsv"
    ctest --test-dir $build -R "^load_context_stream_version_names$" --no-tests=error -V --output-on-failure

version-names-reference.tsv 保留 Microsoft.NETCore.App 10.0.14 原始输出。首行
记录补丁。后续各行的七列基础字段后，依次追加最后一次调用观察到的 Name、
FullName、CultureName 以及 Version 的 Major、Minor、Build、Revision 四个值。
<null> 表示空引用，<empty> 表示空字符串。真实 Version 对象的未提供分量
为 -1。普通 C11 宿主使用相同的调用方和前七列。每个输入都逐项核对属性。

每项返回输入与标志的异或。构造记 1，实际映像记 2，AssemblyRef 记 4，
装载复用记 8，捕获 FileNotFoundException 记 16。持有载荷时还检查退出
反射作用域后环境恢复、简单名仍能命中原始对象，成功记 32。仅观察一次
记 64，简单名和完整名称均正确记 128，区域名正确记 256，版本各分量正确
记 512。加载成功时观察已选映像的 GetName()。缺件时只在 Resolving 回调中
读取请求属性，要求恰好一次。观察次数不对时先前步骤留下的值不能导致成功。

不带参数的 AssemblyName 的 Name、Version、CultureName 为空引用，FullName
为空字符串。省略 Culture 时 CultureName 为空引用。显式 neutral、已加载定义、
本例的 AssemblyRef 以及缺省区域的解析事件均返回空字符串。fr-FR 和 zh-Hans
则保留区域名。省略 Version 时 Version 为空引用，两段版本的 Build 与 Revision
为 -1，三段版本仅 Revision 为 -1。四段版本还对照前导零、65535 截断、未写
公钥标记和混合大小写的十六进制标记。构造器保留缺省属性的省略形式，解析
事件补充 neutral 和 null。范围为只读属性，不覆盖设置器或任意显示名语法。

使用尚未接入上述属性的增量宿主复现首错。全部 440 行在 Observe 方法的
06000002 IL_0023 拒绝未绑定调用，返回 5，输出哨兵不变。宿主 SHA-256 见
分量上限组的修正后结果。

StreamVersionNames.dll 7d7282ef27d6ae99464cd5bd4711587a3be4c956c87ad24e4503e197b9dbd7c1
version-names-reference.tsv (UTF-8 LF) cc326a775331bcc3d334c069b81284b45ba3bf45bf24724d712c1217e90e4dfa

第二轮宿主已能绑定 06000002 的 IL_0023（0A00000F，get_CultureName），
在 IL_002E（0A000010，get_Version）拒绝将返回值存入方法局部，仍有
440 行状态为 5，诊断 local handle escapes via call result。该次普通宿主
SHA-256 为 1b099a2078e04f66e11fcaea0e0d6f0d6efad290de54bcf7393818a671ddc52c。

修正后用增量宿主的独立副本重放原有四个 DLL，125、340、390 和 440 行
均通过。再从 CMake 用同一普通宿主和本目录的 CTest 入口分别重新编译
四个调用方，全部 1295 行通过，DLL 摘要与上面一致。live_limit.py 单独
复验仍在第 257 至 260 个映像返回 7，输入与首轮一致。另在隔离目录把
属性参照 ParseNeutral 的 <empty> 改为 <null>，脚本退出 1，未写入 cases.tsv。
增量宿主 SHA-256 为 4e4b94e475c9bc31e21359781cff602b68482880f4fe01fbc84eb20bcf12f7ca。

TASK-024 解析回调返回的定义与卸载顺序

版本组增加独立的 VersionResolving.cs 和 version-resolving-reference.tsv。
按前面的环境要求在新目录重建。测试不读其他组的原始输出。

    $resolve = Join-Path $env:TEMP ("nova-version-resolve-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/stream_contexts/versions.py --resolving --reference-only --output "$resolve-ref"
    python -B tests/compat/stream_contexts/versions.py --resolving --native $hostPath --output $resolve
    & $hostPath "$resolve/StreamVersionResolving.dll" "$resolve/cases.tsv"
    ctest --test-dir $build -R "^load_context_stream_version_resolving$" --no-tests=error -V --output-on-failure

三条按名查询路径各验证 20 种顺序，共 60 个入口和 300 行。返回值与输入
按位异或后，十进制从个位起依次记录第一次请求、第二次请求、请求卸载前、
Unloading 内查简单名、请求卸载后、解除订阅后、最后再次按简单名查询的结果。
第八位为 Resolving 通知总数。仅 ExternalActive 保留订阅直到卸载后第一次
查找完成，其余方法均在第二次请求后先取消订阅。重复 Unload 只通知一次。
上下文反射作用域未恢复、通知对象或次数不符均使测试失败。

结果 1、2 分别表示请求者持有的高版、低版。3 对应另一可回收上下文的
同一高版本定义，4 对应默认上下文中的调用方，5 为其他定义。6、7、8 分别
表示 FileNotFoundException、FileLoadException、InvalidOperationException。
遇到其他未捕获异常时普通宿主应报告失败。

独立 .NET 10.0.14 对照显示，回调返回本上下文的定义可满足较高版本或
不同区域性请求。重复相同请求只需一次回调，改用不同请求须重新匹配。
大小写不同的同一简单名可接受，返回另一简单名仍抛 FileLoadException。
回调返回其他可回收上下文的定义或默认上下文的入口时，同一请求须再次
回调，取消订阅后仍缺件。外部定义不会替换本地已装的低版本。
请求卸载后仍持有可回收上下文时，按名查找已装定义和已订阅回调仍有效，
未找到的请求仍报告 FileNotFoundException。这与 AfterUnload 的流装载
拒绝语义分别核对，不能据此声称任意程序集执行或重新装载。

在上一组完成后的增量宿主上新增 300 行均返回状态 0 但值不同。首个
ByContextLocalHigh 输入 0 的期待值是 1111111，实际为 8881111，末三次
查找均收到 InvalidOperationException。修正后用同一 DLL 重放 300 行通过。

StreamVersionResolving.dll 7605d864ceab7c2ac5bbd2e8a828093db08facc319f87248c2a976b267b7a05f
version-resolving-reference.tsv (UTF-8 LF) a53d1a235819f84b59d7045a5d385ef65741ae719c3db58cb4cf3588ffa681fc
priority_plain.exe c90176cc4926caf8f80009023824f270bc83dd6fe47f52b63ca5d375572990e1

该宿主独立重建本目录当时已有的五组，分别通过 125、340、390、440 和
300 行。重放保留的五个 DLL 和复跑时重新生成的结果分开检查，合计 1595 行，
未重复计数。以上为 Windows x64 增量宿主复验。版本组均使用 C# 14 与
Microsoft.NETCore.App 10.0.14。

TASK-024 负查找记录与返回定义的归属

正式微软行为参照使用 ResolverReference.cs。这里仅在 .NET 10.0.14 进程内
查询程序集。输出目录需要不存在，省略时沿用前述临时目录策略。每个初始顺序
和每种事件请求均从新进程开始，最后在另一进程检查九个提供者组合。只用本地
SDK、当前 .NET 运行时的 System.Console 和现场生成的未签名 DLL。

    $order = Join-Path $env:TEMP ("nova-order-reference-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/stream_contexts/resolver_reference.py --output $order
    ctest --test-dir $build -R "^loading_stream_resolution_oracle$" --no-tests=error -V --output-on-failure

首批输出 resolver-reference.tsv 共 101 行。脚本检查固定断言和本目录归档，
任一不符时非零退出。顺序部分每行先列装载目标、首次查找位置和请求文本
组成的场景，接着列首查结果、实际观察者和查找结果。首查为 - 表示直接装入。
own 是可回收上下文，peer 指名为 old 的另一可回收上下文，fresh 在装载后
新建，Default 是默认上下文。两个目标各有十一种前置顺序，每种顺序核对
四个观察者。依次查询简单名、全小写、全大写、
完整名、较低版本、较高版本和原始简单名。h 表示命中那一个对象，m 表示
FileNotFoundException。版本 2.10.20.30 可以满足 2.9.999.999，不能满足
3.0.0.0。包括 Default 在内的四个观察者均复核这项差异。

在装入目标之前，若最先按简单名查找失败，同一上下文即使从流中装入对应
定义，简单名的三种大小写也都未命中。此时完整名和较低版本仍能选中它。
另一上下文首先查找失败，不影响后来由新建可回收上下文自己装入的定义。
当映像装入 Default 时，任何一个上下文预先按简单名查找失败都会影响默认
回退。没有预先失败或预先使用完整名失败时，简单名可以命中。

四行 supply 记录当前上下文通过 Resolving 按流补入高版本。首次请求须命中，
只通知一次。处理器移除后依次查规范简单名、首次请求、全小写、全大写、
完整名和规范简单名。简单名查找留下的失败状态忽略大小写，成功回调却仅使
原请求的准确拼写恢复。首个请求为完整名时，后续六次查询全部成功。

最后九行依次记录载荷、所属上下文、实际完整名称、初次命中、再次请求、
卸载请求后仍订阅、最后撤订的结果。命中后的数字为累计回调次数。使用
GetName() 得到真实身份，再请求版本 64000.0.0.0 以确保触发事件。同一上下文
供应时仅第一次调用处理器。其他可回收上下文、不可回收上下文或 Default
供应时，前三次均触发回调，撤订后查找失败。带公钥标记的 System.Console 和
未签名组结果相同。另有一项直接返回默认上下文中的调用程序集。这里的文件
读取和框架程序集观测属于独立 .NET 参照，不授予 NovaCLR 文件系统访问。

ResolverReference.dll ac0aca147263da351e945049fae1078bb1689b6e68302a40c3c8a780ab198b16
resolver-reference.tsv (UTF-8 LF) fdcf71695f53572ab40ac225376df4da5d9fdcd267497e65abbb237f444699f6

TASK-024 按查找顺序复跑公开标量入口

version_order.py 与 VersionOrder.cs 使用同一高版本 DLL，生成独立的
StreamVersionOrder.dll。每种顺序各启动一个微软进程和一个 NovaCLR 普通
宿主进程。不得把全部记录拼成一个输入文件交给单一宿主进程。一个入口在
同一进程执行五次，首次装入的 Default 映像及查找历史仍能影响后四次。

    $history = Join-Path $env:TEMP ("nova-lookup-order-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/stream_contexts/version_order.py --reference-only --output "$history-ref"
    python -B tests/compat/stream_contexts/version_order.py --native $hostPath --output $history
    & $hostPath "$history/StreamVersionOrder.dll" "$history/ContextPrivateOwnSimple.tsv"
    ctest --test-dir $build -R "^load_context_stream_version_order$" --no-tests=error -V --output-on-failure

各微软进程先报告补丁 10.0.14。version-order-reference.tsv 按入口顺序保留
去掉补丁行的五列实测结果及类型名、方法名。脚本先检查每个进程的完整结果和
归档，再写出同名入口的独立 TSV。失败时保留对应入口的错误文件并报告首个
失败入口的宿主输出。退出码 0 表示各项满足判据，非零表示编译、参照或
执行失败。命令行参数错误为 2。

Context 前缀为 LoadFromAssemblyName，Text 和 Name 两组在调用前进入目标
上下文的反射作用域，分别调用 Assembly.Load(string) 和 Assembly.Load(AssemblyName)。
Context 覆盖全部 22 种装载与初始查找组合，其余两条路径各覆盖 8 种。Private
把高版本流装入自定义上下文，Default 把它装入默认上下文。Clean 不预查。
Own、Peer 和 Default 分别表示当前自定义上下文、另一个自定义上下文及默认
上下文执行初查。后缀为简单名、完整名、不同大小写或较高版本的完整名。

各行先将返回值与输入按位异或。位 0 到 27 按每七位一组，依次为装载测试用的
自定义上下文、另一上下文、流装入后新建的上下文和默认上下文。每组的位顺序
与上面的七种查询 h/m 顺序一致。95 表示仅较高版本查找失败，24 表示只有
完整名及较低版本命中。命中时核对实际完整名称和流装入后取得的程序集快照。
位 28 到 29 为 0 表示未预查，1 表示 FileNotFoundException，2 表示预查已
命中。首次请求失败且随后装入 Default 时，再次按完整名预查可以命中。
同一场景中的简单名缺件记录则保留。反射作用域须始终恢复。

每条路径另有四个 Supply 入口。前三个首次按原始、小写和大写的简单名请求，
第四个首次按更改大小写的完整名请求。处理器必须只调用一次，首次按流补载后
移除处理器。六次查询顺序与上面的 supply 记录一致。得到的位掩码依次为
51、22、26、63，与首个请求和规范名能否命中分别相关。总计 50 个入口，
每个入口在独立进程使用 0、1、-1、Int32.MinValue 和 Int32.MaxValue 执行。
本项只检验动态流装入和名称查找，不能用于推断显式 novaclr_load 登记策略。

首次适配中旧宿主先后拒绝静态 bool 标志和直接传递 Assembly 形参。改为
Int32 标志和 Assembly[] 快照后，继续核对名称和原始映像身份，没有改变
托管请求或期待值。三轮 .NET 进程组的 250 行原始输出一致。

首次独立复验在 Windows x64 上使用本机 SDK 10.0.403、Microsoft.NETCore.App
10.0.14 与最终的 C# 14 入口。修正前的增量宿主与同一输入比较，50 个入口中
17 个全部命中期待值，其余 33 个入口的 165 行均收到状态 0，但返回值不同。
例如 ContextPrivateOwnSimple 输入 0 时，期待值为 268435480，实测值为
268435551。ContextDefaultClean 期待值为 200798175，实测值为 199229440。
ContextSupplyLower 期待值为 22，实测值为 63。

StreamVersionOrder.dll 232fcf20532b96ef794620d1e46ce633c4e14cb0e4a69a2d9e05695e166d6e86
version-order-reference.tsv (UTF-8 LF) 0b7ba6d5ba85d946b7045b140399fb24f8413f9967dd530bacdd15e22f2c2160
priority_plain.exe 56c9f4958653a7fcbe7624dde083987b07b75b295653c288faed299c977ff37d

用相同增量宿主接入独立 CTest 再生成 DLL 和 50 个独立输入文件，得到相同的
DLL 摘要、参照摘要和 33 项差异。load_context_stream_version_order 按预期
失败，CTest 退出码为 8，保留 33 份 .err 文件。单独重建微软参照测试
loading_stream_resolution_oracle 时，固定断言和 101 行归档均通过。

同名上下文卸载后重新装载不同版本

    python -B tests/compat/stream_contexts/versions.py --reload --native $hostExe

使用上文的高低版本及资源，--reference-only 可单独复核微软输出。
version-reload-reference.tsv 取自 .NET 10.0.14。Context、Text、Name 分别
通过 LoadFromAssemblyName、上下文反射中的 Assembly.Load(string) 和
Assembly.Load(AssemblyName) 查询。两个同名可回收上下文各载入一个版本。
HighToLow 等后缀依次指定请求卸载的版本及新建同名上下文所装的版本。
另一上下文始终保留与首个版本不同的定义。也覆盖新旧版本相同的情况。

结果与输入异或后，低 25 位每五位一组，依次为原上下文、另一上下文、
新上下文、复查另一上下文、复查原上下文。后三组在强制回收后读取。
组内位 0 检查唯一程序集、快照、完整名称、归属与资源字节，位 1 和 2
检查简单名、低版本完整名是否命中原对象。位 3 和 4 分别表示高版本请求
命中原对象或抛出 FileNotFoundException，故高版本组为 15，低版本组为 23。
位 25 检查请求卸载后再次按流装载抛 InvalidOperationException，位 26 检查
新上下文装入冲突版本抛 FileLoadException，位 27 检查三份定义两两不同
且仍与各自快照一致。反射作用域未还原则返回 -1。旧对象有强引用，此项
不证明最终回收或跨线程并发。共 12 个入口，每个入口五行。

按流补载后的版本查找与回调恢复

    python -B tests/compat/stream_contexts/versions.py --recovery --native $hostExe

用 --reference-only 替换 --native 及其参数可单独复核 .NET 10.0.14 的
version-recovery-reference.tsv。每次调用新建可回收私有上下文。Context、
Text、Name 分别使用 LoadFromAssemblyName、上下文反射内的 Assembly.Load
字符串重载和 AssemblyName 重载。每个入口使用上文五个输入，共 96 个入口。

Miss 先查缺件再按流装入 2.10.20.30。Supply、Decline、Throw 在 Resolving
内装入同一映像，分别返回程序集、返回 null、抛 InvalidOperationException。
RetryDecline、RetryThrow 在首次回调失败后保留订阅并重试，第二次处理器
从当前上下文取回已装入的定义。移除订阅后按同一条调用路径进行 16 次查询。
各次命中均核对定义完整名、归属与唯一程序集，另查上下文反射作用域恢复。
简单名或低版本请求失败后补入较高版本，先前失败的请求仍可触发回调。
补入与请求完全匹配的定义可直接命中。成功回调对省略和显式 null 的令牌
复用授权，简单名大小写与是否显式写出中性文化仍有区别。

将返回值与输入异或得到观测位。低 16 位从低到高分别记录以下命中。
0 至 4 为简单名、加空令牌、加中性文化、两者都加、小写简单名。
5 至 9 为相同五种形式并指定 2.9.999.999。10、11 为 2.10 和 2.10.0。
12 为实际高版本完整名。13 为低版本附加非空令牌 aaaabbbbccccdddd。
14 为 3.0.0.0，15 为带前导零的 02.009.0999.0999。
16 至 17 为首次结果，0 表示 FileNotFoundException，1 表示命中，
2 表示 FileLoadException。18 为重试命中，19 至 20 为回调次数。
移除订阅后的未命中都要求 FileNotFoundException。计数或对象检查异常
时返回 -1。本组只覆盖无签名流映像，未改宿主显式登记的匹配策略。

流装入后的程序集显示名与区域标记

    python -B tests/compat/stream_contexts/versions.py --display --native $hostExe

以 --reference-only 替换 --native 及其参数可仅复核微软侧记录。
version-display-reference.tsv 由 Microsoft.NETCore.App 10.0.14 生成。
在新建私有上下文中按流装入 2.10.20.30，然后分别用 LoadFromAssemblyName
以及上下文反射中的 Assembly.Load(string) 和 Assembly.Load(AssemblyName)
查询。每条路径各有 14 种有效请求和 15 种无效请求，共 87 个入口、435 行。
每行在五个输入的结果之后依次保留调用方构造的 AssemblyName.FullName、
CultureName 和 Resolving 事件中的 FullName。- 表示 null，<empty> 表示
空字符串。Text 路径不预先构造 AssemblyName，前两列属性应均为 null。

结果与输入异或，低五位若为 1 表示命中原程序集，2 或 4 分别表示构造或
装入处捕获 FileLoadException，8 表示装入时捕获 FileNotFoundException。
属性读取失败记 16，不算构造失败。位 5 核对规范显示名和区域，位 6 核对
事件参数及次数，位 7 检查按简单名仍取得原定义且上下文正确。回调或构造
的简单名错误、上下文反射作用域未还原则返回 -1。

有效用例覆盖属性换序、空白、大小写、前导零、省略字段、中性文化、语言、
文字与地区标记、不同令牌、过高版本及区域不符。无效用例覆盖重复属性、
缺失值、错误令牌长度、逗号和等号错误。仅针对 ASCII 简单名和 Version、
Culture、PublicKeyToken 三个已支持字段。未覆盖带引号或转义的名称、
未知属性、完整区域数据库、卫星资源和强签名验证。

带引号的程序集显示名与转义

    python -B tests/compat/stream_contexts/versions.py --quoted --native $hostExe

以 --reference-only 替换 --native 及其参数可仅复核微软对照。固定参照
version-quoted-reference.tsv 由 Microsoft.NETCore.App 10.0.14 生成。
输入使用普通 StreamVersionPayload 以及由同一无签名 DLL 得到的第二个映像。
生成器要求原始字节中恰有一个前后均为 NUL 的同名条目，并在等长条件下
将该条目改为 Stream,Name=Identity。模块名和自定义属性字符串保持原样。
两种映像各自仅在新的私有上下文中使用，不参与宿主显式注册或跨库联编。

三条路径同上，每条 42 个入口。前 11 项使用带引号的简单名、属性名或值，
包括引号内的空区域和空令牌、大小写混合及不同文字和地区标记。再用 10 项
验证未命中的转义名，包括逗号、等号、反斜杠、两种引号、空白和制表换行符。
简单名内形似版本的文字必须仍是名称数据。另有 14 项错误输入检查引号截断、
尾随字符、未知转义、重复和错误版本等。最后 7 项使用第二个映像检查
'Stream,Name=Identity' 和 Stream\,Name\=Identity 都能命中原定义，只有前缀
的请求不能命中。完整运行共 126 个入口、630 行。

五个结果之后依次记录调用方读到的 FullName、Resolving 的 FullName 以及
实际流映像的 FullName。- 代表未读取。与输入异或后的低五位沿用上一组的
命中、失败阶段和未命中编码。位 5 核对调用方读到的显示名，位 6 核对事件
次数与名称，位 7 核对定义名、GetName 结果和重新查找后的对象身份。解析
得到的简单名或 CultureName 有误、重新解析显示名不一致、作用域未还原均
返回 -1。未覆盖任意 Unicode 名称、强签名、带转义的 AssemblyRef 联编、
未知属性或完整文化数据库。此项不放宽宿主显式登记所用的简单名范围。

在包含本目录的构建中复核全部十二项

    ctest --test-dir $build -R "^(load_context_stream.*|loading_stream_resolution_oracle)$" --no-tests=error -j 1 -V --output-on-failure

十一项公开标量差分共 3570 行，其中同名卫星资源新增 120 行。另有 15 行仅核对
NovaCLR 登记策略。一项独立微软参照共 101 行。
手工 live_limit.py 的 260 次装载检查单独判定。

同名卫星资源与区域性

从仓库根目录复验，使用 10.0.14 x64 的独立进程。第三条命令也可单独运行。
--output 可选，目录须尚不存在。只执行微软参考组时用 --reference-only。

    python -B tests/compat/stream_contexts/satellites.py --reference-only
    python -B tests/compat/stream_contexts/satellites.py --native $hostPath --output "$out-satellites"
    ctest --test-dir $build -R "^load_context_stream_satellites$" --no-tests=error --output-on-failure

satellites.py 编译五个同名 Probe.resources.dll，版本均为 2.1.0.0。各程序集
仅含元数据和资源。Neutral.bin 的三字节内容依次为区域标记、0、255。
fr 的两份载荷内容标记为 42 和 31，de 为 27，fr-CA 为 75，中性为 8。
调用方以资源方式嵌入五份 DLL。各项目引用只用于安排构建顺序。
只将入口 DLL 与 runtimeconfig.json 复制到独立目录。若将 de 载荷放在同级
de 子目录，参照进程可能自动探测该文件，使缺件测试失效。

每组均启动新进程，以本目录的五个标量输入对照。无预装组的九个方法验证
同一可回收上下文中不同区域的载荷可以共存。相同区域和相同字节复用对象。
同一区域的另一份内容触发 FileLoadException，原有资源仍可读取。测试
包括中性包与卫星包的两种次序、不同上下文的同名替换、具体区域和语言
各自的查询、缺件后补载、版本差异，以及卸载后再收集时仍存活的两条流。

另五组显式提供 fr、fr/de、de/fr、de/中性/fr、以及中性/fr/de。参照进程
在 Default 中按序 LoadFromStream，NovaCLR 由 C11 宿主逐一 --load 相同 DLL。
每组另测三个方法，检查四段版本省略空令牌时的查询、按区域查找、同名流
装载和缺失中性定义。六组共 120 行。省略 Culture 时只查中性槽位，不得
选中任意卫星程序集。Culture 的大小写不区分，fr-CA 不自动回退到 fr。

另外 15 行单独验证 NovaCLR 的登记策略。严格组拒绝低版本、不同公钥标记
或缺少的区域。其余两组倒序登记同身份的两份 fr。完整身份、按区域请求
和按流补载均不能消除这项歧义，de 和中性包仍可独立读取。微软默认上下文
不允许以这种方式预装两个同身份定义，未计入跨运行时对照。

这里只验证显式映像、程序集身份和资源流。未验收文件系统探测、按父文化
回退、GetSatelliteAssembly 托管方法体或 ResourceManager 的完整全球化路径。
这些观测不单列为原版 BCL IL 新增命中。

资源流运行时类型与名称边界

    python -B tests/compat/stream_contexts/stream_types.py --reference-only
    python -B tests/compat/stream_contexts/stream_types.py --native $hostPath --output "$out-types"
    ctest --test-dir $build -R "^load_context_stream_types$" --no-tests=error --output-on-failure

stream_types.py 复用五份同名载荷，在入口另外嵌入两个同名不同命名空间的
Label.bin、一份带重音的 Unicode 名称及一份含 U+FFFD 的名称。参考进程
固定使用 .NET 10.0.14，先检查全部 18 个方法、每个五个输入的结果。
Windows x64 原生组显式登记由 docs/evidence/bcl-signed/icall-inputs.sha256
锁定的 System.Private.CoreLib.dll。其余依赖不由宿主隐式探测。

登记组对照 17 个方法的 85 行。验证入口和不同可回收上下文取得的清单流
共用 CoreLib 类型，独立游标可在卸载后继续读取。对照 MemoryStream、
Stream.Null 和同步包装流的类型、定义令牌、命名空间、可见性、继承关系
及所属程序集。跨区域组还检查 fr、fr-CA 和 de 通过同一资源名得到各自数据。
嵌套标签的命名空间由用户 DLL 的 typeof(...).Namespace 提供。
CoreSources 以 Stream、清单流、同步流、空流和入口自定义类型分别构造
ResourceManager，核对类型所属的程序集和 BaseName。它不读取 CoreLib
内部字符串表，也不把微软 VM 的流对象布局投射到 NovaCLR。

名称检查包含大小写、组合字符、首个 U+0000、非法 UTF-16 代理项以及
ResourceResolve 回调实际收到的名称。空名称、首字符为零和空引用的异常
均应保持空 ParamName。未登记 CoreLib 时复跑其中 20 行，验证名称查找和
空引用异常不依赖反射类型元数据。该组与登记组有重复输入。

另外 15 行单独检查 NovaCLR 拒绝路径。缺少 CoreLib 的非空流类型查询返回
状态 5，重复登记同一 CoreLib 返回状态 4。ZIP 条目使用独立的外部流类型，
这里未登记该类型，不能把底层字节存储误报为 MemoryStream。该项要求状态 5。
三组均检查五个结果哨兵、拒绝位置和原因，不计为托管差分通过。

另一个独立 SDK 程序 ResourceNamespaces.dll 从三个 .resx 生成
Warehouse.Locale.Item.resources、Warehouse.Other.Item.resources 和
Item.resources。三个同名资源中的 Origin 字符串各不相同。嵌套一层或
两层的 Item 在 TypeDef 上不带命名空间，索引要沿 NestedClass 找最外层
声明，用最外层的命名空间和最内层的简单名称。缺少 Warehouse.Absent.Item
时应抛 MissingManifestResourceException，不能得到全局 Item 中的值。
这项使用 3 个方法、15 行独立对照，还检查显式基名和释放后重读。
它校正已有资源索引的 TypeDef 取值，不新增 ResourceManager 绑定。

以私有程序集中的类型查找资源

    python -B tests/compat/stream_contexts/private_resources.py --reference-only
    python -B tests/compat/stream_contexts/private_resources.py --native $hostPath
    ctest --test-dir $build -R "^load_context_private_resources$" --no-tests=error --output-on-failure

private_resources.py 用 SDK 构建四份 Parcel.resources.dll 和一个入口 DLL。
入口嵌入四份载荷，单独复制到只含 DLL 和 runtimeconfig 的目录运行。
两份中性载荷的程序集标识、嵌套类型全名和资源名一致，Origin 值不同。
将它们装入两个可回收上下文，再分别用 Assembly.GetType 返回的类型构造
ResourceManager，读取结果必须来自声明该类型的映像。入口中同名类型
必须读到入口的值。另两份载荷具有 fr 和 de 区域，在同一上下文按程序集
名称和区域选取，再从各自映像读取中性资源。这里只核对绑定，没有测试
ResourceManager 对父区域的回退。

八个方法各五行。Explicit 用基名和程序集显式构造，提供对照。Dynamic、
Nested、Distinct、Culture 检查嵌套和全局类型、两个上下文与两种区域。
OwnerLifetime 在请求卸载后只保留管理器，经过 GC、GetResourceSet 和
ReleaseAllResources 仍应能重新读取。Missing 检查空类型参数名和缺失
清单异常。Resolver 检查 ResourceResolve 的请求者、资源名、缓存命中和
释放后再次缺失。此组无需登记 CoreLib，不能据此推断所有外部类型都能解析。

本组覆盖 VM 的运行时类型和资源查找边界。该版 CoreLib 中 Object.GetType
的 MethodDef 060006EB 通过 RuntimeHelpers.GetMethodTable 取得 MethodTable*
并调用 RuntimeTypeHandle.GetRuntimeType。NovaCLR 中流引用是私有记录句柄，
不能按微软 VM 的对象内存布局进行解引用。现有 ObjectGetType 内建使用
已登记映像的 TypeDef 提供运行时类型身份。GetResource 的 060085E4 将
固定的 UTF-16 名称传给 06008621，查表和回调共用其有效前缀转换出的键。
上述类型与资源键差分独立于以下清单流分派测试，不计作普通 BCL 托管
方法体迁移。

清单流两个重载和类型命名空间的真实虚调用

    python -B tests/compat/stream_contexts/manifest_dispatch.py --reference-only
    python -B tests/compat/stream_contexts/manifest_dispatch.py --native $hostPath --output "$out-dispatch"
    ctest --test-dir $build -R "^load_context_manifest_dispatch$" --no-tests=error --output-on-failure

若另行构建了 bcl_audit_host，可指定该可执行文件并保留每一条调用事件。

    python -B tests/compat/stream_contexts/manifest_dispatch.py --audit $auditHost --output "$out-dispatch-audit"

Windows x64 的此组使用同一套 SDK 夹具，调用方为 ManifestDispatch.dll。
参考进程先以 .NET 10.0.14 断言 9 个方法、每个 5 行的结果。原生宿主显式
登记由 docs/evidence/bcl-signed/icall-inputs.sha256 固定的 System.Runtime.dll
及 System.Private.CoreLib.dll。缺少其中任一个或两者都没有时，Local 方法
各 5 行必须拒绝，检查状态 5、原始方法位置、错误原因与结果哨兵。
两种重复登记各 5 行均须在规划时以身份歧义拒绝，状态 5。另倒序登记两份
正确映像，复测 Local 的 5 行结果。此处验证规划阶段的 MemberRef 选择，
区别于 stream_types.py 在运行中获取流类型时才遇到的重复登记错误。

Local 检查嵌套类型、大小写、重复命名空间和独立游标。Cross 让两个可回收
上下文的同名程序集交换类型。Assembly.GetManifestResourceStream(Type, string)
只从传入类型取得命名空间，从接收程序集打开流。ResourceManager(Type)
则在声明该类型的程序集上查找。Global 和 Nulls 覆盖没有命名空间、空类型、
空字符串、零字符及空参数异常名。Culture 检查 fr 和 de 的交叉选择。
Lifetime 在请求卸载后仅保留流，强制回收再读取，并验证管理器释放后的重读。
Resolver 在 ResourceResolve 中触发 GC，检查请求者、名称及返回映像。
Direct 直接调用单参重载，检查 null、空名称、查无资源以及名称首个零字符后
的截断。Namespaces 覆盖中文嵌套类型、全局类型、CoreLib 的字符串与流，
并在触发收集后通过私有类型继续查询命名空间。

同一脚本另编译 ManifestScopes.dll，显式登记 Foreign.dll。Imported 通过类，
Registered 通过结构体取得声明映像中的命名空间，资源均从调用方读取。
Framework 检查从 System.Runtime 转发的 StringComparison。三个方法各 5 行，
结果和入口审计与主夹具分开核对，以下固定计数只对应 ManifestDispatch.dll。

虚槽经真实转发和签名解析至 Assembly 的 060083DB，再按密封的 RuntimeAssembly
选择 060085E5。审计过程核对调用方原始 MemberRef、模块摘要、IL 偏移、被调
MethodDef 与进入、返回和异常展开顺序。该重载每轮 125 次进入，110 次返回，
15 次异常展开。另检查 MemoryExtensions.AsSpan、String.GetRawStringData、
String.get_Length、两个 ReadOnlySpan<char> 构造器、ArgumentNullException.ThrowIfNull
和 Throw 的实际 IL 调用。具体偏移和计数只适用于上面固定的运行库。

Type.Delimiter 从只读字段的原始初始化指令取得，不代表整个 Type 静态构造器
已运行。IL_0029 的 String.Concat(string, string) 进入原版 IL 共 30 次，
此处只经过空值或空字符串的提前返回分支。IL_0043 的三段只读字符跨度重载
进入 90 次。每次由原版 IL 计算长度，分配后执行三次 CopyTo 和两次 Slice。
Buffer.Memmove<char> 和 SpanHelpers.Memmove 各进入 270 次，沿用有范围
检查的字节移动执行器。审计检查每个调用点的原始操作数，包含 Type 虚槽
06000B0D 到 RuntimeType 重写 060008C0，以及 MethodSpec 2B0004B7
到 Buffer.Memmove 的 0600036B。两个原生拼接分派均须为零。

FastAllocateString(IntPtr) 的 90 次调用进入托管方法。它取得的类型句柄在
受检栈中以类型标识表示，最终由 FastAllocateString(MethodTable*, IntPtr)
的 InternalCall 分配存储。待初始化字符仅能写入本次分配的对象，返回时才向
字符串池发布。该 InternalCall、Unsafe 投射、字符存储和异常载体均不计作
托管方法。

双参数重载 IL_0015 通过 06000A85 分派至 RuntimeType.get_Namespace
的 0600087B，共 105 次。另有直接调用 30 次。原版 RuntimeTypeCache
遍历声明类型，95 次经 RuntimeModule 和 MetadataImport 查询实际定义，
其余复用按映像隔离的缓存。MdUtf8String.ToString 由 constrained. 解析。
String.strlen 进入原版 SpanHelpers.IndexOfNullByte 的标量路径，解码沿用
既有 Encoding.GetString(ReadOnlySpan<byte>) 服务。元数据 InternalCall、
SIMD 特性测试和解码服务只核对真实调用点，不计入托管方法统计。

双参数重载 IL_004B 通过 060083DA 进入 060085E6 共 120 次，另有直接
单参调用 95 次。QCallAssembly 构造及 GetResource、Utf16StringMarshaller
由原版 IL 执行，215 次到达受检的 06008621 导入点。查表、ResourceResolve
及资源区域校验属于运行时。160 次进入 ManifestResourceStream 构造器和
UnmanagedMemoryStream.Initialize 后才发布各自的只读流。空名称等异常
须保留完整展开顺序。上述两处旧原生分派必须均为零。

这些约束只覆盖已验证的具体调用链。通用 UTF-8 编码器、SIMD 指令路径、
任意自定义 Assembly 派生类、磁盘探测和完整文化回退仍需独立验证。
