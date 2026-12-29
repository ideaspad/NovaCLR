TASK-014   C# 14 正式特性输入与独立参照

设计

以 Microsoft Learn 的 C# 14 正式清单为边界，覆盖九组新特性。按特性拆分源码，
编译为一个标准 net10.0 DLL。案例均使用全局类型 Language14 的 public static
int 方法，无参数。另一个工程仅在微软 .NET 10 下调用这些方法，并留下方法体、
声明签名及调用证据。每项与预先给定的整数和副作用约束比较。C# 13 保持同一
目标框架、同一 Roslyn 和同一套引用，在独立文件上逐项验证语言版本边界。
文件式应用另由 SDK 构建，验证指令解析与本地依赖，不要求 VM 识别源码指令。

来源
https://learn.microsoft.com/en-us/dotnet/csharp/whats-new/csharp-14
https://learn.microsoft.com/en-us/dotnet/csharp/language-reference/preprocessor-directives
https://learn.microsoft.com/en-us/dotnet/core/sdk/file-based-apps

预期
扩展成员       实例属性和方法、静态属性和方法、运算符分别经扩展块绑定。
空条件赋值     空接收者跳过右值及索引，非空接收者只执行一次，包含复合写入。
开放泛型名称   nameof 在编译期取无类型参数的名称，调用只验证降级后的常量。
Span 转换      数组扩展接收者、泛型推断、可写别名和空输入异常分别记录。
Lambda 修饰符  省略参数类型，核对 scoped ref、in、out、ref readonly 的值和别名。
field 属性     生成后备字段，验证写入转换和重复写入。
分部成员       构造函数初始化链与事件的添加、触发、移除分别验证。
复合赋值       实例运算符经别名原地修改，另验实例递增、递减。
文件式应用     SDK 指令、属性、项目、本地包与追加源码必须共同产生预定输出。

复验与交接
从仓库根执行 python -B tests/compat/csharp14/verify.py <新的目录>。
需要 .NET 10 SDK 10.0.300 或更新的 10.0 版本及 net10.0 引用包。失败退出非零，
保留工作目录。只执行受信的仓库用例。输出 CSharp14.dll、cases.tsv 和参照证据。
cases.tsv 为无表头 UTF-8，每行按 Tab 分隔方法名与十进制期望值。NovaCLR C11
宿主应独立加载该 DLL，按 Language14、方法名、i32() 解析并调用，逐项核对
返回码、输出与异常。记录未执行和不支持，不能把编译或微软参考结果计为自主执行。

2026-12-18 作者自测

Windows x64，HEAD 3b234c8 加工作区输入，SDK 10.0.403，微软 .NET 10.0.14。
Release DLL 的 SHA-256 为 D1E4E0DE50BB1378CCA5D313E8C0A04128570762BD20A64C670AEBFC42629429，
MVID 为 22b707fc-d2db-41f6-ba27-9929def568c2。两次独立构建结果相同。不同
换行符或编译器可能改变摘要，复验必须使用本次实际 CSharp14.dll 和对应的
reference.json，不能跨构建借用 Token。

expected.tsv 固定 17 个结果。参照驱动逐项调用两次，全部符合，reference.json
另存 59 个声明的方法签名、Token、IL、方法和字段操作数及捕获类型。元数据
中出现的调用点只说明静态依赖，不代表运行时每条路径都曾执行。引用操作数保存
原始 token、声明类型和解析后的 definition。跨程序集的 definition 须结合
所引用的程序集另行解释，不能将它当作本 DLL 中的行号。

各方法检查点

ExtensionProperty、ExtensionMethod、ExtensionStatic、ExtensionOperator 分别得到
18、13、42、27，覆盖接收者、静态扩展和运算符。NullAssignment 返回 19，即
右值调用一次并写入 9。NullIndex 返回 26，即先算索引再算右值，共两次，数组
元素由 4 加到 6。UnboundNameof 验证两个名称，降为常量 14，IL 为 1F0E2A。
SpanReadOnly、SpanInference 得到 11、12，常量数组被该版编译器降为
RuntimeHelpers.CreateSpan<T>。初版检查误要求前者经过 op_Implicit，读回实际
IL 后改为验证 Head 调用。SpanWritable 使用 Span<int> 的数组转换，原数组变为
31。SpanEmpty 经过 ReadOnlySpan<int> 数组转换，捕获 IndexOutOfRangeException
后返回 41。其他异常直接使参考进程失败。

LambdaModifiers 返回 38，即 out 取得旧值 3，ref 写入被限制后的 8。
FieldProperty 返回 120，即 6 转成 12，随后负值归零。PartialConstructor 先执行
this() 设置 5，再加 8 得到 13。PartialEvent 的添加、移除和触发计数各一，
结果 111。CompoundAssignment 由别名读回 9，Increment 从 2 增到 5 再减到 3，
返回 53。空条件、事件和实例运算符用结果编码副作用，具体操作数见归档。

降级与 SDK

每个 suite 源文件单独用 SDK 自带 csc.dll、System.Runtime.dll 和
System.Collections.dll 做对照。14.0 全部成功，13.0 在 Conditional、Lambdas、
Names、Operators、Properties 命中 CS9260，Constructor 为 CS1073，Event 为
CS8703，Extensions 含 CS1513，Spans 含 CS1929 和 CS0411。全量编号存 csharp13。
降级验证针对同版 Roslyn 的语言开关，未安装或测试旧版运行时。

app/FileApp.cs 用 #!、#:sdk、#:property、#:project、#:package、#:include 构建，
从本地工程取得 42，临时打包的本地 NuGet 依赖取得 23，附加源码取得 5，输出
70。关闭 PublishAot，仅使用临时本地源与包缓存。#:include 要求 SDK 10.0.300+。
不测试 Unix 直接启动、.NET 11 的 #:ref、外部 NuGet 或 NativeAOT 发布。

本目录的 novaclr 字段始终是 NOT_RUN。实际执行或拒绝见独立宿主
../language_host/README.txt。覆盖正式特性分类并不保证每种语法组合、泛型实例
和框架调用都被覆盖。核对脚本拒绝输出错配、降级未被拒绝和关键调用链缺失。
