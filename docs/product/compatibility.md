# .NET 10 与 C# 14 兼容计划

[文档索引](../README.md) · [对标分支](../research/leanclr.md) · [独立验收](../development/benchmarks.md)

**目标**　由标准 .NET 10 SDK 的 Roslyn 将 C# 14 源码编译为 `net10.0` 程序集。NovaCLR 逐步实现这些程序集需要的 CLI 语义、基础类库与运行时服务。长期以微软 .NET 10 为行为参照，LeanCLR 为能力、体积和性能参照。首版只公布实测子集。

**适配范围**　唯一目标为 .NET 10 BCL 与 C# 14。不同 .NET 10 补丁、位宽和平台在同一条路线内验证。Mono 及其他 BCL 不在支持范围内。遇到只能由其他 BCL 满足的依赖时，报告具体的程序集或成员，不静默回退。

**执行来源**　依照 [ADR-0008](../adr/0008-bcl-il.md) 复用官方实现程序集的托管方法体。按[路径审计设计](../design/014-bcl-execution.md)分别报告声明索引、行为结果和实际执行路径。原始 IL 经 NovaCLR AOT 编译仍属托管来源，手写原生替代另列，未取证的历史记录保留未知。

[微软语言版本说明](https://learn.microsoft.com/en-us/dotnet/csharp/language-reference/language-versioning)和 [C# 14 特性清单](https://learn.microsoft.com/en-us/dotnet/csharp/whats-new/csharp-14)用来确定输入。编译期使用[引用程序集](https://learn.microsoft.com/en-us/dotnet/standard/assembly/reference-assemblies)，执行期需要对应实现及运行时内部支持。两者分开记录来源、版本和哈希。

## 1. 分层验收

| 层次 | 首批验证 | 通过后能声明什么 |
| --- | --- | --- |
| L0 编译 | 固定 SDK、`net10.0` 和 `LangVersion=14.0`，标准 Roslyn 构建 | 语料可编译，得到参考结果 |
| L1 加载 | PE/CLI、表、签名、程序集引用、TypeRef 与转发、方法体、入口解析 | 可读取此程序集的指定入口 |
| L2 标量执行 | 有符号分支、局部量、直接调用、返回与错误定位 | 指定方法和输入在解释器通过 |
| L3 对象与 CoreLib | 核心类型身份、布局、构造、字段、数组、字符串、根、GC | 指定类型与成员可用，缺失 API 可诊断 |
| L4 语言与库组合 | 泛型、装箱、接口、委托、异常、Span、反射、集合、异步状态机 | 通过的语义组合在指定平台可用 |
| L5 后端与宿主 | AOT、混合调用、嵌入、线程与回收、平台服务 | 分别公布解释、编译、混合、平台实测矩阵 |
| L5 子项 · 差分执行 | 单基线、静态标量、完整入口表、真实后端与回滚 | 仅可声明通过验证的程序集范围、目标与构建，不能推导在线热替换或任意代码变更 |

每条记录至少包含 `case_id / SDK / TFM / 语言版本 / 业务 DLL 哈希 / CoreLib 来源与哈希 / 位宽 / 运行时修订 / 后端 / 方法签名 / 期望 / 实际 / 证据`。状态使用 PASS、FAIL、UNSUPPORTED、BLOCKED、NOT_RUN。解释回退通过时另记实际后端，AOT 命中仍计未命中。公开 API 统计须固定程序集集合、完整成员签名和分母，不能用测试通过数代替。

## 2. 首个参考程序集

将下列两个文件复制到同一空目录后在那里执行命令，或从根目录运行 `python scripts/check_docs.py --probe` 自动在临时目录复测。此样例同时包含未来阶段的代码，首个里程碑仅解析并执行 `Probe.Clamp`。运行时要检查程序集结构，对方法能力按可达入口判断。不能因未调用的 `Console.WriteLine` 或编译器生成的辅助方法而拒绝可执行的纯标量入口。

[Probe.csproj · 项目配置](../examples/Probe/Probe.csproj)

[Program.cs · 完整样例](../examples/Probe/Program.cs)

```powershell
dotnet --version
dotnet build -c Release
dotnet bin/Release/net10.0/Probe.dll
```

本机参考结果（SDK 10.0.302、Windows x64、微软 .NET 10.0.10、Release）为逐行 `0、4、10、10、0、7`，构建 0 警告、0 错误。改为 C# 13 作为编译负例，扩展声明未通过。此处只运行了微软 .NET，NovaCLR 和 LeanCLR 均为 NOT_RUN。

| 编号 | 直接调用目标与预期 | 本次读取的 Release IL 与后续工作 |
| --- | --- | --- |
| C01 | `Probe.Clamp(-1,10) → 0`、`(4,10) → 4`、`(11,10) → 10` | `ldarg.0 / ldc.i4.0 / bge.s / ret / ldarg.1 / ble.s` 六种指令，先实现这条路径 |
| C02 | `Probe.ViaExtension(12) → 10` | 调用 `Limits.get_Capped`，再调用 Clamp。需要解析静态调用与 `ldc.i4.s` |
| C03 | `Probe.ViaField(-2) → 0` | `newobj / dup / callvirt`，属性方法使用 `ldfld / stfld`。需要对象、构造链、字段布局和精确根 |
| C04 | `Probe.ViaSpan([7,8]) → 7` | 入口调用转换和辅助方法，`First` 内有 `ldarga.s / call / ldind.i4`。还要验证泛型值类型、托管内部引用与越界异常 |

C01 方法体指令区实测十六进制为 `02162F02162A02033102032A022A`。仅用于复核当前编译器输出。SDK 升级后应重新读 IL，按行为判定，不要求字节永久相同。首轮补测上下界、相等值和负数，C04 增加空数组负例。

## 3. 扩展顺序与限制

1. **先扩编译器语料。** 扩展成员、`field`、空条件赋值、用户定义复合赋值、分部构造函数和 Span 转换分别编译并保留调用链。记录求值次数、变异结果、异常和元数据，避免只检查最终整数。
2. **再扩真实类库。** 从 String、Array、Object、Exception、Nullable、List、Dictionary、Delegate、Span 开始。对每个入口列出可达内部调用、泛型实例和平台依赖。类型可加载与成员可执行分列。
3. **把高风险语义单列。** 装箱和拆箱、受约束虚调用、静态抽象接口成员、值类型内嵌引用、finally/filter/rethrow、反射构造、异步状态机、任务调度和线程同步分别验证。单线程完成一次 await 不能证明线程池可用。
4. **保持版本边界。** 先固定一个 .NET 10 补丁和目标架构，加入第二个补丁时复验布局和绑定。对未知布局明确拒绝。标准 API 兼容、微软私有接口兼容及跨平台服务可用性分别公布。

现阶段未承诺支持所有 NuGet 包、动态代码生成、程序集卸载、任意原生互操作或所有操作系统 API。每项由实际需求与专项测试推进。
