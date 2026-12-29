TASK-013 · .NET 10 引用程序集公开 API 清点

范围和输入

这份清单回答指定引用包声明了哪些公开类型和成员。执行主体是微软 .NET 10 SDK 构建的
离线元数据工具。只用 PEReader 和 System.Reflection.Metadata 读取受信文件，不加载候选程序集。
没有调用 NovaCLR，也没有分配兼容性 PASS。见 docs/product/compatibility.md 的分层验收。

本机 SDK 10.0.403 的 Microsoft.NETCoreSdk.BundledVersions.props 在
KnownFrameworkReference / Microsoft.NETCore.App / net10.0 下指定 TargetingPackVersion=10.0.14。
已装 10.0.10 和 10.0.14 两版引用包，选用 SDK 对应的 10.0.14。实现侧的 10.0.10 CoreLib
继续使用其自身的版本与证据，不能把两者合并。范围只含 Microsoft.NETCore.App.Ref
的 ref/net10.0 目录。排除分析器、XML 文档、运行时实现、桌面、ASP.NET 和其他包。

从仓库根执行

准备 Python 3.11+、.NET SDK 10.0.403 和上述引用包。SDK 安装在 PATH 中的 dotnet 所在目录。
若引用包另有安装位置，给 run.py 加 --pack 参数，指向包含 data 和 ref 的 10.0.14 目录。
在 PowerShell 执行以下两条命令。无需网络、NuGet 外部源、CMake 或任何自研库。

$out = Join-Path $env:TEMP ("NovaCLR-surface-" + [guid]::NewGuid().ToString("N"))
python -B tools/compat/surface/run.py --out $out
python -B tests/compat/surface/test_surface.py

两步各应退出 0。采集器在临时目录固定 SDK 和 C# 14，清空外部源后构建，在新目录发布
summary.json、assemblies.csv、surface.jsonl。输入不符、解析失败或输出已存在时退出 1，
参数错误退出 2。复验脚本失败会提示临时目录。保留错误和输入版本，检查首条差异。
不要改写基线消除失败。换回原始工具及配套输入后用新目录复跑。

可用以下命令查看 System.String 的 Concat 重载。

Get-Content "$out/surface.jsonl" | Select-String '"type":"System.String".*"name":"Concat"' | ForEach-Object { ($_.Line | ConvertFrom-Json).signature }

数据契约 · format 1

输入由 data/FrameworkList.xml 中 Type=Managed 行与磁盘 DLL 清单双向核对。每个 DLL 校验
名称、程序集版本、公钥标记和 SHA-256。文件名按序数排序，每个文件用文件名、英文冒号、
小写十六进制 SHA-256、LF 拼成一行，对合并后的 UTF-8 字节再求 SHA-256，必须等于
bc0f6d6649266102de76bfdcd0cf08b38ffec316e5f0d4d73ba3ae7bdd34d42b。

小型基线位于 tests/compat/surface/summary.json 和 assemblies.csv。CSV 逐程序集列出
名称、版本、公钥标记、文件摘要、各类计数，包括只有转发或零公开声明的程序集。
summary.json 汇总各类计数、包外目标及生成文件的 SHA-256。JSONL 按文件名、元数据
行顺序输出定义，最后按程序集身份和类型名追加转发。使用 UTF-8、LF，无绝对路径、无时间戳。
详细文件按需重建，不纳入仓库。更改输入补丁、计数口径或记录结构时应另立基线并重跑。

计数口径

type          顶层 Public 或所有外层也公开的 NestedPublic TypeDef。nestedType 为其中子集。
members       下列五类直接声明之和，不展开继承与泛型实例，无派生专用 protected 成员，
              不按名称合并重载。类型与成员各自计量。
constructor   公开构造方法。
method        其余公开 MethodDef，含运算符，不重复计访问器。
field         公开字段，含枚举值与常量，枚举 value__ 存储另列。
property      至少一个公开访问器的 Property 行，包括索引器。
event         至少一个公开访问器的 Event 行。
accessor      MethodSemantics 关联的公开访问方法，按 MethodDef 另记。私有 setter 不计入。
storage       RTspecialname 且名为 value__ 的公开底层存储，保留签名，不进入 members。

每行 assembly 指向唯一的程序集记录，记录内含完整身份、模块 MVID 和原始摘要。
类型保留命名空间、嵌套路径、泛型元数、约束、基类、接口列表及元数据标志。成员保留
声明类型、Token、名称、签名。方法和属性签名包括调用约定原字节、泛型元数、必需参数数、
参数和返回类型，支持泛型参数 !n 与 !!n、多维数组形状、指针、函数指针、byref、自定义
修饰符及复合类型。方法还列参数标志及名称。字段、属性、方法保留原签名 blob。
事件列目标类型，属性和事件列公开访问器 Token。相同 Token 只在同一输入模块内有效。
可见性筛选后，按程序集、声明类型、成员表、名称与签名检查唯一性。重复定义直接拒绝，
不能把不同 Token 作为不同 API 的依据。程序集不同或重载签名不同的记录分别保留。
常量值、默认实参、可空性批注等自定义属性、编译器语法糖和运行时行为不在本次清点内。

转发独立于类型和成员计数。遍历 ExportedType 的嵌套链，再按程序集身份与完整类型路径
查找包内最终定义，检测环、身份不符和缺失类型。版本 0.0.0.0 的转发引用只在包内名称唯一、
区域性和公钥标记匹配时绑定到已知版本，保留原始 direct 和解析后的 target。
forwarder 为指向公开定义的转发记录，nestedForwarder 为其中嵌套子集，hiddenExport 为
指向非公开定义的记录。externalForwarder 指向包外，无法证明其目标可见性，保留但不扩展。
以上均为每个源程序集的记录数，同一目标可能被多个门面引用。

2026-12-18 作者自检

Windows x64，SDK 10.0.403。首次解析暴露了 Microsoft.VisualBasic 等门面使用版本
0.0.0.0，以及 System.CodeDom 等目标不在包内。按上述绑定与分列规则修正后，用新目录
重建，167 份程序集有 3,960 个公开类型，含 234 个嵌套类型。52,442 个成员由 3,608 个
构造、33,937 个方法、6,516 个字段、8,248 个属性和 133 个事件组成。另有 10,549 个
公开访问器、544 个底层存储字段。6,077 条包内公开转发含 156 条嵌套转发，另有 20 条
非公开目标及 935 条包外目标，后者分属 19 个程序集。

两次重建的详细文件均为 29,154,471 字节，SHA-256 同为
e8a786b9add916963a72f2b0f0d3c169633fec4fb810aa5e4d65f17d64c88071。
复验用自建 Shape 和 Facade 交叉检查嵌套隐藏、泛型重载、参数方向、多维数组、函数指针、
访问器与转发分列。隔离副本删除目标、缺失引用、损坏 DLL、更换重载 Token 及输出目录复用
各有独立断言。脚本自检未代替独立接手或任何运行时 API 实测。
