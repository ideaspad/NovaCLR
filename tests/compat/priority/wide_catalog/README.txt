64 位常量反射和静态字段加载探针

在仓库根目录执行。$hosts 指向同一构建的 tests/compat/priority 目录。
使用 Python 3.11 以上、.NET SDK 10.0.403、Microsoft.NETCore.App.Ref 10.0.14
和微软运行时 10.0.14。生成器只使用框架组件，构建时清空 NuGet 源。

    $out = Join-Path $env:TEMP ("wide-catalog-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/wide_catalog/verify.py --native "$hosts/compat_priority.exe" --plain "$hosts/priority_plain.exe" --output "$out"

--native 指定可记录调用的宿主，--plain 指定普通宿主。--output 必须是新目录。
省略它时，脚本创建临时目录并打印路径。必要时加 --pack 指向
Microsoft.NETCore.App.Ref/10.0.14。成功和失败均保留原始输出。

输入和独立参照

verify.py 复用 tools/compat/surface/run.py 的 inputs 校验参考包的
FrameworkList 和全部程序集的联合摘要。ReferenceFields.cs 读取参考程序集
的 Constant 表，筛选公开类型的公开静态 Int64 与 UInt64 字面量字段，
并在微软运行时按声明身份逐个核对。expected.tsv 为每次运行生成的五列清单，
依次为参考程序集身份、完整类型名、字段名、声明类别、无符号十进制位模式。
本版本共 69 项，其中 44 个枚举字段、21 个 TimeSpan 字段、4 个整数边界字段。
不读取 NovaCLR 源码中的常量目录。输入依次为 0、1、-1、Int32.MinValue、
Int32.MaxValue。各字段的两位编号对应从 00 开始的清单行号。

执行与断言

WideAccess.dll 的 L 和 H 入口经 ldtoken、GetTypeFromHandle、GetField、
GetRawConstantValue 和 unbox.any 取得完整值，分别取低 32 位和高 32 位
与输入异或。每一半都与参考包的位模式和微软运行结果核对。LocalRaw
读取本地 Int32 字面量 73，Control 读取有存储的 String.Empty。
每个宿主应通过 140 个入口的 700 行。跟踪宿主应产生 2,090 行记录。

WideLoads.dll 的 Load 入口执行对应 MemberRef 的 ldsfld。字面量没有
静态存储，F 入口仅捕获 MissingFieldException。异常处理放在调用方，
确保调用目标在进入方法前解析失败时也能观察到异常。正常返回与捕获
异常分别用 0 和 1 与输入异或，错误地返回任意数值都将导致断言失败。
每个宿主应通过 69 个入口的 345 行。跟踪宿主应记录 345 次调用和
345 次加载。反射读取和预期异常不增加直接成功加载的成员计数。

查看 summary.json 中的宿主、程序集、输入、日志和跟踪摘要。*-oracle.out
包含微软环境的入口标记、IL 字节和五个结果。*-native.out、*-plain.out
及对应 .err 保存双宿主输出。*-trace.tsv 中的方法、IL 偏移、操作码、
目标标记、外层入口和当前方法标记必须逐行匹配。若未生成 summary.json，
请先查看最后一个已生成阶段的 .out 和 .err。
