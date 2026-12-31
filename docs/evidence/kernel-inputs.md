# 单内核选型取证 · .NET 10.0.14 / Windows x64

2026-12-29 · [研究结论](../research/kernel-options.md) · [目标架构](../architecture/ARCHITECTURE.md) · [执行方案](../design/015-single-kernel.md)

**证据边界**　本页记录对微软实现包的静态清点、IL 反汇编和独立微软参照。没有运行 NovaCLR、LeanCLR 或其他候选内核。所有偏移只对本批文件成立，不能把类名、偏移或哈希写成执行器分支。源码解释设计意图，具体方法形状以本批 DLL 为准。

另见[两种 Windows 构建的 CoreLib 对照](corelib-boundaries.md)，逐项复核内部服务数量、私有布局、可写句柄与 Collect 的实际封送。

## 1. 输入与可重建性

Windows x64，.NET SDK 10.0.403，C# 14，Microsoft.NETCore.App 10.0.14，工具 [ILSpyCmd](https://www.nuget.org/packages/ilspycmd/11.3.0.10298) 11.3.0.10298。静态清点用仓库 [IlInventory](../../tools/compat/il/README.txt)，另用 System.Reflection.Metadata 查看 ExportedType。只取工具的元数据和 IL 统计，不使用其特定执行器对照字段。未把外部运行库或反汇编副本加入仓库。

| 对象 | SHA-256 |
| --- | --- |
| 清点工具所报 corpusSha256 | `53ffeafff78b376c0da1519e7baca4b345c577f0944efa0c619dd3fb963721f0` |
| System.Private.CoreLib.dll | `69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28` |
| System.Runtime.dll | `d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445` |
| System.Collections.dll | `78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d` |
| KernelCases.dll | `8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3` |

## 2. 先估计全量准备的成本

清点工具读取的源修订为 `0427b9abbead3fa64c6655eb4290c537397131fa`。目录含 172 个托管和 13 个原生 DLL。下列均为静态数量。各行方法集有交集，不能相加，也不能据此推断热度。

| 观测 | 数量 | 影响哪项设计 |
| --- | ---: | --- |
| MethodDef / 含 IL 的方法体 | 137,880 / 131,802 | 登记方法身份和准备执行体应分离 |
| IL 指令 / 指令字节 | 2,851,785 / 7,297,997 | 全库展开的常驻成本 |
| MethodSpec / TypeSpec 元数据行 | 13,009 / 11,652 | 尚不等于运行期的闭合实例总数 |
| 带异常区的方法体 / 异常区 | 7,331 / 10,608 | 从第一版控制流图就给异常边留位置 |
| call / callvirt / calli | 324,081 / 156,869 / 138 | 指令种类不能直接当成单态、动态或热点统计 |
| constrained. / box | 5,097 / 9,715 | 区分受限调用与装箱，保留实参类型 |
| ldflda / ldelema / stobj | 26,834 / 2,105 / 2,424 | 地址来源、值拷贝和屏障必须在 IR 中可见 |
| endfilter / endfinally | 260 / 6,410 | 正确性不能用出现频率裁剪 |
| 带 P/Invoke 标记 / InternalCall 标记 | 1,211 / 207 | 两项标记不能穷尽需要 VM 提供语义的入口 |

**条件估算**　若每条 CIL 恰好展开为一条 16 字节记录，仅指令区约 43.51 MiB。若每个 IL 方法另有 64 字节描述，另需约 8.04 MiB。原始 IL 指令约 6.96 MiB。这些是用实际输入规模代入假设的算例，未计 EH、根图、泛型复本、映像、临时内存与分配开销。实际指令比例可能大于或小于一。不能把这组数当作内存测量、节省比例或性能指标。

## 3. 一条 Fill 调用决定三个架构边界

[KernelCases.Fill](../examples/kernel/KernelCases.cs) 对含引用字段的结构体数组做区间填充。以参数 41 执行时，微软参照得到 42。只看返回值无法判断数组是否经由原版方法、引用写屏障和正确的类型布局。

| 在哪里看 | 本批 IL 中的可复核事实 | 对实现的约束 |
| --- | --- | --- |
| 入口 IL_0028 | 引用 System.Runtime 中的 Array.Fill，四参数，实参是 `Cell<Node>` | 先依作用域追踪转发，实际定义在 CoreLib。不能按外观程序集与简单名直接匹配 |
| [Array.Fill 四参数体](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Array.cs#L1347-L1374) | 检查参数后 IL_0021 起查询 T，值类型分支从 IL_0030 到 IL_0060。另一路保留逐元素写入 | 不能用“内存填充”替换区间检查、协变数组和异常顺序 |
| IL_0061、0068、006E、0077 | 取得数组数据引用、按元素移动、构造 Span、调用 Span.Fill | VM 需要知道元素步长、内部引用所有者和实际布局 |
| [SpanHelpers.Fill](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/SpanHelpers.T.cs#L14-L40) | 方法带 Intrinsic 标记，有完整 IL，862 个指令字节。IL_0000 查询类型是否含引用，IL_0005 成立时直接抵达 IL_0235 | `Cell<Node>` 含引用，标量写入必须按元素引用图处理。此实例无须执行前面的向量分支 |
| [`MemoryMarshal.GetArrayDataReference<T>`](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/Runtime/InteropServices/MemoryMarshal.CoreCLR.cs#L12-L42) | 泛型重载的本批 IL 在 IL_0001 回调自身，非泛型重载涉及 CoreCLR 的 RawData 与 MethodTable | 需要明确定义数组首址语义。不能从本机对象头推定微软私有偏移 |
| `RuntimeHelpers.IsReferenceOrContainsReferences<T>` | 本批 6 字节方法体调用自身后返回 | 根据已闭合布局产生布尔事实。同一查询还服务于 GC 描述和写屏障判定 |
| [`Unsafe.Add<T>`](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Runtime/CompilerServices/Unsafe.cs#L6-L32) | 这里使用 native int 偏移重载。IL 末尾构造 PlatformNotSupportedException 并抛出 | 必须按锁定身份、签名、目标和类型实参绑定运行时语义。用户自定义的同名、自递归或抛错方法仍按通常规则处理 |

按 ILSpy 输出的指令行计数，SpanHelpers.Fill 共 345 条，含 67 个 call 和 5 个 newobj。从 IL_0235 到末尾有 164 条，其中 15 个 call 均为 Unsafe.Add。IL_0000、0005 之后至 IL_0235 之前有 **179 条指令、56 个 call 或 newobj 位置**。这是该条件直接跳过的静态区间，既不等于实际执行次数，也没有证明所有这些指令可从控制流图删除。优化前须检查其他入边、异常区和保护条件。即使永远不进入向量分支，局部签名中仍有 `Vector<byte>`，必须处理其合法性和布局要求。

由此分开三件事。① 输入的结构和控制流是否有效。② 特定闭合类型和目标下哪些边可能执行。③ 哪些方法需要生成可运行产物。仅凭有无 IL 或 Intrinsic 标记都不能确定方法归属。支持普通算法与必需原语的同一条链，必须分别记录实际来源。

## 4. 再用四个反例检查设计

| 夹具 | 本批静态观测 | 单独比对数值遗漏的断言 |
| --- | --- | --- |
| Statics | IL_0002、000A、0011 分别调用 `Bump<int>`、`Bump<uint>`、`Bump<int>` | 等宽类型不能共享静态字段。第二次调用与销毁后新上下文的初值分开验证 |
| Interior | IL_001F 取元素地址，0024 取字段地址，0029 传递 Node&。被调方法调用 GC.Collect()，CoreLib 经托管包装进入 [GCInterface_Collect](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/GC.CoreCLR.cs#L92-L105) | Node& 指向数组中保存引用的槽，不能仅保活 Node。还需证明数组作为所有者活着。C# 用例不保证其他引用已死 |
| Dispatch | List 定义经 System.Collections 转发，接口经 System.Runtime 转发。入口含 Add、Count、GetEnumerator、Current、MoveNext、Dispose 六处 callvirt。List 的非空泛型接口枚举路径含 box，释放处有 finally | 非空与空集合分开。验证实际接收者、枚举器状态、异常退出清理。原始 IL 出现 box 不能直接推断最终分配次数 |
| Unwind | 有过滤器、嵌套保护区和 finally，IL_0007 调用 Touch，0027 结束过滤器，003C 结束清理 | 只检验当前样本的顺序。尚不能证明下层帧有 finally 时，上层过滤器先于下层清理执行。另需跨帧见证 |

转发核对使用两个外观程序集的 ExportedType 行及其 AssemblyRef。System.Runtime 的 Array、GC、`ICollection<T>`、`IEnumerable<T>`、`IEnumerator<T>`、IDisposable 和 System.Collections 的 `List<T>` 在这批输入均指向 System.Private.CoreLib。未声称仅加载三个文件就可执行所有调用。

## 5. 追加实测 · 三次都返回 2 的跨帧异常

现有 Unwind 夹具未覆盖调用方搜索与被调方清理的先后关系。在同一临时 SDK 中另行编译一次性微软参照，优化开启，入口 A 和下层 B 均标记 NoInlining。此实验独立于 KernelCases 的 11 行，未将临时程序集放入仓库。下面给出可复现的输入顺序。

1. 每次把共享整数清零。A 调用 B。B 在 try 中写 1、记录 try、抛出 InvalidOperationException。B 的 finally 写 2 并记录 finally。仅变体 2 在此处再抛出 ArgumentException。
2. A 的第一项捕获 InvalidOperationException，带过滤器 Check。Check 先记录当前整数并调用 GC.Collect。仅变体 1 在过滤器中抛出 Exception，其余变体返回共享整数是否等于 1。
3. A 的第二项无条件捕获 InvalidOperationException，第三项捕获 ArgumentException。三个处理器分别记录 accepted、fallback、replaced，都返回共享整数。按 0、1、2 各调用 A 一次。
4. 用同版本 ILSpyCmd 核实本批 A 的 IL_0001 调用 B，IL_0018 调用 Check，IL_0020 为 endfilter。B 的 IL_0015 抛出原异常，IL_0017 写入清理值，IL_002F 抛出替代异常，IL_0030 为 endfinally。Check 的 IL_000A 为回收调用。更换编译方式后偏移可能不同。

Windows x64、.NET 10.0.14、禁止自动换补丁，退出码 0。下列为该进程的原始输出。

```text
0 try(1) filter(1) finally(2) accepted(2) => 2
1 try(1) filter(1) finally(2) fallback(2) => 2
2 try(1) filter(1) finally(2) replaced(2) => 2
```

**只比返回值无法区分三条路径。** 过滤器能在下层清理前读到 1。过滤器自身抛错后仍可匹配原异常的下一个处理器。清理抛出新异常时，最先选定的处理器没有进入。对应的 [K08 和 K11](../development/kernel-validation.md) 必须比对顺序、次数与最终处理器。这里调用了 GC，未构造只由待清理帧持有的唯一根，也没有运行任何混合后端。

## 6. 复核方法

在仓库根使用 PowerShell 7。先按[实施单](../tasks/055-single-kernel.md)配置独立的 10.0.403 SDK。以下示例从 PATH 中取 dotnet，可将 $dn 改为对应绝对路径。需要独立临时目录。用 ILSpyCmd 只查看输入，不引入运行时依赖。

```powershell
$dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
$fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
$w = Join-Path $env:TEMP ('nclr-study-' + [guid]::NewGuid())
./docs/examples/kernel/reference.ps1 -Dotnet $dn -OutDir $w
& $dn build tools/compat/il/IlInventory.csproj --artifacts-path "$w/inv" -c Release -p:Platform=AnyCPU
if ($LASTEXITCODE) { throw 'inventory build' }
& $dn "$w/inv/bin/IlInventory/release/IlInventory.dll" --patch 10.0.14 $fx > "$w/report.json"
if ($LASTEXITCODE) { throw 'inventory scan' }
(Get-Content "$w/report.json" -Raw | ConvertFrom-Json).scan
& $dn tool install ilspycmd --version 11.3.0.10298 --tool-path "$w/tools"
if ($LASTEXITCODE) { throw 'ILSpyCmd installation' }
& "$w/tools/ilspycmd" -il "$w/KernelCases.dll"
& "$w/tools/ilspycmd" -il -t System.SpanHelpers "$fx/System.Private.CoreLib.dll"
```

将最后一行的类型替换为 System.Array、``System.Span`1``、System.Runtime.InteropServices.MemoryMarshal、System.Runtime.CompilerServices.Unsafe、System.Runtime.CompilerServices.RuntimeHelpers、``System.Collections.Generic.List`1`` 或 System.GC。含反引号的类型名用单引号包围。计数按方法头至 end of method 的唯一方法体范围取 IL_ 前缀且含冒号的行，按数值偏移分段，分开计 call、callvirt、newobj。工具版本或补丁变化时先核实方法签名与输入，重新记录偏移和结果。

参照输出按序为 Clamp 的 0、4、10，Wrap 的 −2147483648，Statics 的 112、324，Interior 的 37，Fill 的 42，Dispatch 的 8，Unwind 的 13、51。输入值与顺序见[参照驱动](../examples/kernel/Reference.cs)。若更换 SDK，须重新取证。以上不代表新内核性能或完成度。

## 7. 深入选型补充 · 方法分布与指令形态

同一份 10.0.14 实现包，使用第 1 节的摘要和第 6 节的清点命令。另以 PowerShell 7.7.1 只读调用 System.Reflection.Metadata 交叉清点，分别得到相同的 172 个托管 DLL、131,802 个 IL 方法体、7,297,997 个 IL 字节及 10,608 个异常区域。未运行这些框架方法。设计含义见[三项核心机制调研](../research/runtime-core.md)。

| 按含 IL 的方法统计 | 中位数 | P95 | P99 | 最大值 |
| --- | ---: | ---: | ---: | ---: |
| IL 指令字节数 | 17 | 213 | 617 | 7,815 |
| 头部 MaxStack | 8 | 8 | 8 | 66 |
| 局部签名中的变量数 | 0 | 5 | 11 | 87 |

- 65,594 个方法不超过 16 字节，88,622 个不超过 32 字节，106,722 个不超过 64 字节。最长见 System.Private.Xml.dll 的 XmlILMethods 静态构造器。MaxStack 是声明上界，微型方法头还隐含 8。不能把它当成实测栈深，也不能用局部变量个数推断帧字节数。
- 14,246 行 TypeDef 中有 2,063 行声明了泛型参数。137,880 行 MethodDef 中有 4,767 行声明了方法泛型参数。另有 InterfaceImpl 6,795 行、MethodImpl 10,819 行、GenericParamConstraint 2,881 行、ExportedType 8,945 行。这些行没有给出活跃实例数量及调用频率。
- 异常区域按 Kind 分组为 Catch 3,938、Filter 260、Finally 6,329、Fault 81。区域行数与执行次数分开。过滤器及 fault 较少也需要正确处理。

| 静态指令组 | 次数 | 对至少一条设计假设的约束 |
| --- | ---: | --- |
| ldarg / ldloc / stloc / starg 及编号和短形式 | 549,695 / 271,912 / 160,068 / 4,177 | 合计 985,852，占 34.57%。读值时机、别名和控制流决定哪些搬运可消去 |
| ldarga、ldloca、ldflda、ldsflda、ldelema 含短形式 | 111,105 | 不能把所有变量都提升成失去地址身份的临时值 |
| call、callvirt、calli | 481,088 | 调用点需要签名、异常和根信息。不能把所有调用都当成不同目标 |
| 单目标分支与 leave | 231,792 | 其中短形式 204,116，占 88.06%。转换后的跳距还需重新测量 |
| switch | 2,438 | 变长跳表可进入旁表。不得假定输入只有双向分支 |

**复核口径**　对同目录下按文件名排序的 DLL 用 PEReader 跳过无元数据者。每个 TypeDefinition 和 MethodDefinition 的 GetGenericParameters().Count 大于零计一次。取 RelativeVirtualAddress 非零、ImplAttributes 的 CodeTypeMask 为 IL 的每条方法定义，通过 PEReaderExtensions.GetMethodBody 取 GetILReader().Length、MaxStack、ExceptionRegions。LocalSignature 为空记零，否则读取 StandaloneSignature 的 BlobReader，跳过签名头，取第一个压缩无符号整数。三个向量分别升序，以从 1 开始的 ceil(N × p) 取分位。静态指令来自 report.json 的 scan.il.opCodes，各助记符取 count 字段。搬运组按完整名称或名称后接点匹配，排除取址。单目标分支取 br、brtrue、brfalse、beq、bne.un、bge、bgt、ble、blt、leave 以及适用的 .un、.s 变体。按 .s 结尾计短形式。分母为全包 2,851,785 条指令或本组分支数。

## 8. 同一份输入中的三个设计检查点

| 入口及偏移 | 实际形态 | 应从设计中找到的解释 |
| --- | --- | --- |
| Clamp，0002、0007、000A、000D、000F | 两个有符号条件跳转，三条 ret。共 12 条 CIL，16 字节 | [槽位推演](../design/016-slot-interpreter.md)如何消除搬运，保留分支位置和预算 |
| Dispatch，0017、001D、0023、002C、003C、0049 | 通过集合和枚举接口调用。0041 为回边，0043 的 leave 触发 0045 起的 finally，0049 调 Dispose | [接口解析](../design/017-type-system.md)须区分声明槽与实际目标。清理读取的枚举器在回边仍活跃 |
| Interior，0008、000D、0019、001F、0024、0029 | 第一次得到元素地址后创建 Node，写字段。第二次得到地址后经字段把 Node& 传给另一个方法 | [帧与根](../design/018-frame-roots.md)必须处理分配前的地址和调用期间的地址，不能只测后面的显式 GC |

对第 6 节生成的 KernelCases.dll 逐方法读 IL，按指令起点计数，不能把目标标签或注释当作第二条指令。另核对本批 CoreLib 的 `Span<T>` 两个实例字段是 `!T& _reference` 和 `int32 _length`，与[实现源文件](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Span.cs#L20-L36)一致。这约束受管引用的可见形状，不证明任一目标的最终对象头、对齐或字段偏移。
