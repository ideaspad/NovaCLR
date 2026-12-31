# CoreLib 私有契约取证 · .NET 10.0.14 的两种 Windows 构建

2026-12-29 · [设计取舍](../research/runtime-boundaries.md) · [引导与服务](../design/021-corelib-bootstrap.md) · [验收矩阵](../development/kernel-validation.md)

**范围**　对微软发行的实现 DLL 读取元数据与反汇编。偏移、常量、计数均只适用于这里的文件。未执行 NovaCLR 或 LeanCLR，未测量分配器、寄存器或 GC 动态行为。x86 仅作为同补丁的 32 位对照，Wasm32 仍需独立输入和执行证据。

## 1. 两份实际输入

| 文件 | SHA-256 |
| --- | --- |
| win-x64 System.Private.CoreLib.dll | `69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28` |
| win-x86 System.Private.CoreLib.dll | `d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f` |

x64 复用[既有参照输入](kernel-inputs.md)的 SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。x86 对照取自[微软发布目录](https://dotnetcli.blob.core.windows.net/dotnet/release-metadata/10.0/releases.json)中 runtime 10.0.14、win-x86 的 [ZIP](https://builds.dotnet.microsoft.com/dotnet/Runtime/10.0.14/dotnet-runtime-10.0.14-win-x86.zip)。已核对归档 SHA-512 为 `6cc6e89aa79d6830edc0891adda3bf3f911fc46b123aeafcd95d549cca0c358efb28bfb426e71ddbbd0c8f60d3b3907572b8f3650b45102b83c9552ca95155dc`。两者读取同一相对路径 `shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll`。

用相同的 [Reference](../examples/kernel/Reference.cs) 及 KernelCases.dll 在独立 x64 进程重跑，退出码 0，11 行数据和表头与现有参照一致。x86 启动该参照程序在平台守卫处以 `Expected Windows x64 .NET 10.0.14` 拒绝。保留原守卫，未产生 x86 行为基准。以下浅复制是静态逐边核对，未包含在 11 行中。

## 2. 方法声明与内建标记

使用 System.Reflection.Metadata 的 PEReader 逐个遍历 MethodDefinitions。按表自上而下取**第一个匹配项**，每个定义只计一次。RVA 与标志用于清点，执行前仍需读取和验证体。无方法体的行不自动推定为 VM 服务。

| 判定顺序 | win-x64 | win-x86 |
| --- | ---: | ---: |
| 非零 RVA 且 CodeType 为 IL | 40,087 | 40,088 |
| Abstract | 1,135 | 1,135 |
| PInvokeImpl，导入模块为精确的 QCall | 390 | 390 |
| 其他 PInvokeImpl | 262 | 263 |
| ImplAttributes 包含 InternalCall | 207 | 218 |
| CodeType 为 Runtime | 278 | 278 |
| 其他，需单独核对 | 17 | 17 |
| **MethodDef 总数** | **42,376** | **42,389** |

另找本模块 `System.Runtime.CompilerServices.IntrinsicAttribute` 的构造方法定义，按 MethodDef 自身的 CustomAttribute 构造器句柄匹配。两份输入各 2,877 个，分布为 2,830 个 IL、46 个 InternalCall、1 个 Abstract。此计数不含类型上的标记，不含按约定识别但未直接标记的方法，更不能加到上表总数。

对两个 InternalCall 集合按声明类型和方法名做初筛，x86 多出的 11 项中有 Math 的八个整数除法与取模辅助方法，以及 Interlocked 的 Exchange64、CompareExchange64、ExchangeAdd64。初筛只定位差异，绑定仍需逐签名比较。未分类行如 `ResourceReader.Deserialize` 要求单独检查可达性与来源。**相同的补丁号和相同的 QCall 总数都不能证明可共用清单。**

## 3. 读取位置的约束强于方法名称

| 取证点 | win-x64 | win-x86 |
| --- | --- | --- |
| `IntPtr.get_Size` 的返回常量 | 8 | 4 |
| `RuntimeHelpers.get_OffsetToStringData` 的返回常量 | 12 | 8 |
| `RawArrayData` 声明字段顺序 | uint32 Length、uint32 Padding、byte Data | uint32 Length、byte Data |
| `MethodTable` 的 Flags / BaseSize / InterfaceCount / ParentMethodTable 显式偏移 | 0 / 4 / 14 / 16 | 0 / 4 / 14 / 16 |
| AuxiliaryData / ElementType 与 PerInstInfo 共址 / InterfaceMap | 32 / 48 / 56 | 24 / 32 / 36 |
| Nullable 字段 | 偏移 56 和 60 分别存 uint32 偏移与大小 | 偏移 36 重叠 byte 偏移和 uint32 编码大小 |

`RawArrayData` 是顺序证据，表中没有臆测它的实际对象地址。MethodTable 数字来自 FieldLayout，**相对私有表起点**。该表存在合法的非托管指针和数值联合布局，不能把这些位置误报成托管引用。两份输入的 `get_ContainsGCPointers` 都读取 Flags 并测试 `0x01000000`，并未与类型描述的其余偏移一起等比缩放。

`RuntimeHelpers.GetMethodTable(object)` 带 Intrinsic，7 字节方法体回调自身。`Object.GetType` 将这个结果传给 `RuntimeTypeHandle.GetRuntimeType`，之后显式 KeepAlive。`GetRawData` 经 `Unsafe.As<RawData>` 取 Data 字段地址。`GetRawObjectDataSize` 读取 BaseSize，减去两个目标指针宽度，有组件时再加长度与 ComponentSize 的乘积，保活对象后返回。两份反汇编的此方法在 IL_000F 分别装入 8 和 4。参看[运行时辅助方法](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/Runtime/CompilerServices/RuntimeHelpers.CoreCLR.cs#L390-L414)与[字符串偏移](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/Runtime/CompilerServices/RuntimeHelpers.CoreCLR.cs#L291-L304)。

## 4. 从 Array.Clone 追到可写句柄和两个复制分支

两份输入的 `Array.Clone` 均有 7 字节 IL，IL_0001 调用 `Object.MemberwiseClone`。后者有 68 字节 IL，两种输入反汇编的 29 条指令及符号操作数逐项相同。对照[托管源码](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/Object.CoreCLR.cs#L24-L45)和[导入声明](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/Runtime/CompilerServices/RuntimeHelpers.CoreCLR.cs#L348-L350)。

| MemberwiseClone 的 IL 偏移，十六进制 | 观测到的动作 | 实施时需要验证 |
| --- | --- | --- |
| 0000、0001、0002、0004 | 把 this 存到局部 0，取槽地址，再构造 `ObjectHandleOnStack` | Create 实际调用 Unsafe.AsPointer，包装结构内为 void*。槽的生命周期与当前对象都要被追踪 |
| 0009 | `AllocateUninitializedClone` 返回 void，导入 `QCall!ObjectNative_AllocateUninitializedClone` | 经槽回写新对象。this 仍是源，不能只保存槽最初的值 |
| 000E、000F | 从更新后的局部 0 取目标数据大小 | 服务、对象布局与复制范围必须相容 |
| 0016、001D | 分别取源与目标的 `byte&` | 两个借用保留各自所有者。源与目标不可颠倒 |
| 0024、0029、002E | 查询目标类型表和 ContainsGCPointers 后分支 | 私有查询有真实消费者，必须验证整个使用范围 |
| 0033 或 003D | 带引用走 `Buffer.BulkMoveWithWriteBarrier`，另一边走 `SpanHelpers.Memmove` | 前者也有 IL。x64 小块路径在内部移动后调用 FastPollGC，大块路径分批处理 |
| 0042、0043 | 返回局部 0 | 返回的是新对象，引用成员仍共享所指对象 |

只验证 QCall 成功不能证明这条方法已通。还需要覆盖按引用回写、对象大小、私有表消费、两条复制路径、轮询和结果交接。仅按 Intrinsic 跳过整个方法又会丢失原版 IL 的执行来源。

### 一次轮询可能发生在元素内部

两份 DLL 的 `Buffer.BulkMoveWithWriteBarrier` 都在 IL_0001 装入 16,384，并在小块内部移动后调用 `Thread.FastPollGC`。大块路径先比较源、目标和偏移，再按方向把范围交给 [InternalCall](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/Buffer.CoreCLR.cs#L14-L20)。批处理方法的 IL_002B、007A、0090 分别是正向、反向和余段的轮询点。x64 的 [FastPollGC](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Threading/Thread.cs#L385-L395) 有 6 字节自调用占位体。微软[批量移动源码](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Buffer.cs#L172-L228)还区分不同构建的块大小。16,384 只用于复核这批输入。

**设计推演**　假设 x64 元素是两个连续引用，步长 16。按[对象模型](../design/019-object-model.md)复制 1,024 个元素的数组，从实例数据起点算有 8 字节长度区和 16,384 字节元素数据。首批 16,384 字节只覆盖 2,047 个引用，最后一个元素的第二个引用留到下一批。此时托管算法允许轮询。验证单位必须细到实际引用槽，不能要求每批都结束在元素边界。

### 同一个方法名连接两种 ABI

另查 x64 的 `System.SpanHelpers.Memmove`。它直接标有 Intrinsic，但有 489 字节 IL。IL_01E3 的调用目标是 `Buffer.MemmoveInternal(byte&, byte&, nuint)`。这个[托管重载](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Buffer.cs#L127-L135)有 23 字节 IL，局部 0 和 2 都是 pinned byte&。它在 IL_000B 调用[指针重载](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/Buffer.CoreCLR.cs#L14-L19)，后者导入 [QCall!Buffer_MemMove](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/qcallentrypoints.cpp#L311-L316)。两者的名字、参数数量、机器字节数都一样，只有完整签名和实现来源能区分。该边静态存在，不能推断小块复制必达。

## 5. 从无参数 Collect 到三个原生参数

在 x64 输入复核[已有 Interior 路径](kernel-inputs.md)。`GC.Collect()` 的 9 字节 IL 传入 −1、2、false。`GC._Collect(int32,int32,bool)` 仍有 15 字节 IL，在 IL_0002 与零比较并执行 `conv.u1`，于 IL_0009 调用生成的 `<_Collect>g____PInvoke|8_0`。后者才携带 `QCall!GCInterface_Collect`，参数为 int32、int32、uint8。对照[CoreCLR 内部表](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/qcallentrypoints.cpp#L320-L328)。生成的方法名可能随输入变化，不能作为跨补丁绑定键。

## 6. 复核顺序

1. 核对两份文件摘要，在各自目录对同一 DLL 读取 MethodDef，按第 2 节互斥分类，再以自定义特性做交集。每列和须等于该表行数。
2. 使用 [ILSpyCmd 11.3.0.10298](https://www.nuget.org/packages/ilspycmd/11.3.0.10298) 的 `-il -t` 分别选择 System.Object、System.Array、System.IntPtr、System.GC、System.Buffer、System.SpanHelpers、System.Threading.Thread，以及 System.Runtime.CompilerServices 下的 RuntimeHelpers、MethodTable、RawArrayData、ObjectHandleOnStack。记录方法声明、导入信息、显式字段偏移与 IL 偏移。不能从反编译 C# 猜测 ABI。
3. 对照两个目标的符号操作数时忽略 RVA 和本地元数据行号，保留实际常量、分支位置、封送和签名。按[联合验收](../development/kernel-validation.md)将差异转换为拒绝样本。原始 DLL 与反汇编留在研究环境，文档仅记录可重建的观察。
