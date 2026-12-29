公开字面量的 FieldInfo 差分

在仓库根目录运行，$p 指向同一版本的两个 priority 宿主。需要 .NET SDK
10.0.403 和 .NET 运行时 10.0.14。脚本离线构建，不访问 NuGet 源。

    $out = Join-Path $env:TEMP ("literal-info-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/literal_info/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

重现 .19 拒绝行为时，使用 .19 宿主并追加 --expect-unsupported。
每次执行都要选择新的证据目录。省略 --output 会创建并保留临时目录。
任何一端出现多余的成功、拒绝、错误诊断或缺失轨迹均视为失败。

来源与判定

复用相邻 literal_access/fields.tsv 的 46 个字段身份，顺序和规范化摘要
保持不变。它们包含 44 个 Int32 枚举字段和 2 个 Char 字段。此处不读取
NovaCLR 运行时常量表。Program.cs 在 .NET 中逐项按程序集、类型和字段名
获取公开静态字段，比较 GetValue(null) 的精确装箱类型、值和底层原始值。
然后用 System.Reflection.Metadata 独立生成 LiteralInfo.dll，逐一调用
新程序集的所有入口，将方法名、令牌、真实 IL 和 5 个结果写入 oracle.out。
verify.py 核验固定映像摘要和方法顺序，两个宿主均运行相同 DLL。

字段序号 00 至 45 对应清单行号减一。每行依次生成以下六个 int(int) 入口，
结果均与输入 0、1、-1、Int32.MinValue、Int32.MaxValue 做按位异或。

    Literal   FieldInfo.IsLiteral
    Static    FieldInfo.IsStatic
    Init      FieldInfo.IsInitOnly
    Flags     FieldInfo.Attributes 的完整整数值
    Value     FieldInfo.GetValue(null) 后按 Int32 或 Char 执行 unbox.any
    Type      GetValue(null).GetType() 是否等于声明字段的类型

cases.tsv 包含 276 个入口，每个宿主共 1,380 次调用。正常模式要求逐次
符合 .NET 结果，并逐行检查追踪宿主的 raw.tsv。每组五次调用的轨迹依次包含
GetTypeFromHandle、GetField 和待测成员。Type 还要执行 Object.GetType、
GetTypeFromHandle 和 Type.op_Equality。合计 4,830 条调用轨迹。
.19 模式要求 1,380 次绑定失败，status 5，明确拒绝点且没有执行轨迹。

reject.tsv 单独验证拒绝边界和失败后恢复。ReadOnlyValue 在 .NET 上读取
本地 static readonly int 的默认值，NovaCLR 当前只承载常量的 GetValue，
故要求 5 次 status 5，不能用默认零冒充成功。后续 Control 调用 Char.MaxValue
的 GetRawConstantValue，5 次应与 .NET 一致。此组每端预期退出码为 1，
脚本检查每条错误的状态、方法、IL 偏移和消息。reject-raw.tsv 单独保留。
summary.json 记录运行模式、宿主和文件摘要、计数。该检查只验证字段的
反射行为，不把反射成功计作直接字段访问或消除直接访问缺口。
