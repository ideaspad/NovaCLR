公开常量字段的反射和直接加载

正式验收

从仓库根目录执行。$p 为同版 compat_priority.exe 和 priority_plain.exe
目录。两个程序应分别使用启用追踪和未启用追踪的 NovaCLR 静态库。

    $out = Join-Path $env:TEMP ("literal-run-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/literal_access/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

省略 --output 时，脚本使用全新临时目录，成功后清理，失败则保留并输出
路径。默认要求两个宿主结果、顺序、行数和异常处理都符合 .NET 10.0.14 参照，
退出码为 0 且无错误输出。summary.json 和两个子目录记录以下内容。

1. reflection/LiteralAccess.dll 与 .15 原映像逐字节相同。只把 R00 至 R45、
   LocalRaw 和 Control 写入 cases.tsv。每端比较 230 次外部常量反射值、
   5 次本地常量反射值和 5 次 String.Empty 控制结果。仍用微软运行时
   检查原始 F00 至 F45 的 230 次未捕获 MissingFieldException。
2. loads/LiteralLoads.dll 单独检查异常语义。Load00 至 Load45 保留原始
   F 方法的 ldsfld、ldarg.0、xor、ret 指令及字段标记。微软运行时可能
   在首次调用的编译阶段就报告缺失字段，因此在调用方 F00 至 F45 捕获
   System.MissingFieldException。保护区间 [0,11)，处理区间 [11,16)。
   读取成功时返回输入值，捕获指定异常时返回 1 与输入的异或结果。每个
   输入的两条路径都可区分，错误类型和未捕获异常无法冒充数值成功。
   每端要求全部 230 次命中指定处理程序。该结果不证明常量具有静态存储。
3. 每个子目录的 sites.tsv 是调用点清单，raw.tsv 是追踪宿主的实际记录。
   无表头，六列分别为调用者、IL 偏移、操作码、标记、入口和调用者
   MethodDef。按入口连续执行五个固定输入。反射映像应有 710 条记录，
   包括 GetTypeFromHandle、GetField、GetRawConstantValue 和控制字段。
   异常映像应有 460 条记录，依次为调用辅助方法和尝试读取字段。
   两组记录不可合并为字段直接执行次数。成员覆盖由独立证据工具判定。

2026-12-18，Windows x64，.NET SDK 10.0.403，.NET 10.0.14，
候选 .16 的双宿主作者自检通过上述两组。summary16.json 记录对应
宿主和两份映像的运行证据摘要。原始拒绝模式另用 .15 双宿主复跑，
summary.json 与 summary15.json 逐字节相同。

历史拒绝复验

2026-12-18，Windows x64，.NET SDK 10.0.403，微软运行时 10.0.14，
NovaCLR .15 候选 b15 双宿主。作者负例自检，仅验证当前拒绝与诊断。
本组不加入直接执行站点统计，不减少任何成员缺项。

从仓库根目录执行。$p 指向构建出的 compat_priority.exe 和
priority_plain.exe 所在目录。指定全新输出目录，失败后保留全部原始文件。

    $out = Join-Path $env:TEMP ("novaclr-literal-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/literal_access/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output "$out" --expect-unsupported

可另加 --inventory "$gate/TASK-024-033.csv" 对照预检导出的优先组清单。
基线为 sdk14-gate 生成的 TASK-024-033.csv，其 SHA-256 为
71604004adbf45372c395ed561e847dd6b65151ce532fb6d3c85be2899fdd7b3。
筛选公开字段且签名是 Char 或 valuetype 的所有行。fields.tsv 无表头，
每行依次为任务、完整程序集身份、声明类型、字段名和签名，行号从 0
起算。TASK-024 有 18 项、TASK-032 有 11 项、TASK-033 有 17 项。
逐项核对声明，包括公钥标记和枚举字段签名。生成器在微软环境用
DeclaredOnly、Public、Static 和 IsLiteral 确认其身份。脚本固定字段表
与生成 DLL 的摘要，生成器只引用 System.Runtime、Microsoft.CSharp。

Generator.csproj 运行 Program.cs，使用 System.Reflection.Metadata
发出不依赖生成器的 LiteralAccess.dll。方法 R00 至 R45 和 F00 至 F45
分别对应同一行。oracle.out 每行保留方法名、MethodDef、IL 十六进制
及五次结果。两宿主使用同一 DLL 和 cases.tsv。固定输入为 0、1、-1、
Int32.MinValue、Int32.MaxValue。检查器要求逐行结果、IL、错误内容、
诊断偏移、输出哨兵、日志与恢复后的对照方法均满足下列断言。

1. R 入口由 ldtoken 和 Type.GetTypeFromHandle 取得声明类型，再调用
   Type.GetField 和 FieldInfo.GetRawConstantValue，拆箱原始 Int32
   或 Char 并与输入做按位异或。微软运行时 230 次均与独立逐字段读取
   推导的结果一致。NovaCLR 每宿主 230 次状态 5，诊断 IL_0000 的
   unsupported IL opcode。此处仅表明入口在开始位置被拒绝，不表示
   GetRawConstantValue 已执行或所有 ldtoken 都不支持。
2. F 入口发出 ldsfld，操作数是对应声明的完整外部字段 MemberRef。
   随后只与输入做按位异或并返回。微软运行时全部 230 次抛出
   MissingFieldException，这些常量没有可直接读取的静态存储。
   NovaCLR 每宿主 230 次在 IL_0000 返回状态 5，尚未复现参考异常。
   因双宿主仅接受五个整数结果，cases.tsv 的 F 行用 0 占位。
   任何整数返回，包括 0，均使检查失败。oracle.out 保留异常名称。
3. LocalRaw 改用同一程序集内的静态常量 LocalValue，其常量表值为 73。
   微软环境读取后可按位异或。NovaCLR 准备此方法时报告 IL_0014 的
   unbound external method，操作数为 GetRawConstantValue，独立于
   46 个外部类型的查找问题。
4. Control 真正执行 ldsfld System.String::Empty 并检测非空。两宿主
   均在前面 465 次失败后通过五次调用。raw.tsv 只含本对照的五个
   IL_0000、操作码 7E、字段标记 0A000032 记录。

summary15.json 保存本次运行的 DLL、宿主、原始日志摘要及分类计数。
宿主在此负例中预期退出码为 1，脚本检查所有断言成功时返回 0。
正式验收改用上节两个映像。不得把 R 的数值、
F 的拒绝、Control 的成功或 ../literals 的内联结果相互替换。

离线复核

$access 为本组 --output 目录，$inline 为 ../literals/verify.py 的 --output 目录，
$gate 为同版 10.0.14 预检目录。先用 ../literals/reconcile.py 按程序集完整身份验证
字段及内联值清单，再运行以下命令。

    python -B tests/compat/priority/literal_access/replay.py --run $access --inline $inline --worklist $gate

replay 根据报告区分正式验收和历史拒绝，复核两份日志、调用轨迹、
参考 IL 及输入。对于这 46 个常量，反射组按原值
与输入异或，内联组的输入零取低 32 位，非零取高 32 位再与输入异或。复验会
分别还原并比较。正式验收可额外传入 --mutations，在临时副本中逐个删去
原始轨迹、追踪宿主输出、普通宿主输出、站点、输入和参照各自的首行，
或在普通宿主错误输出中加入额外诊断，同时更新对应文件摘要。两个映像
各 7 次、合计 14 次均应被拒绝。该命令不重新构建或调用运行时。

取地址与写入

    python -B tests/compat/priority/literal_access/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --storage

可另传 --output 新目录和 --inventory 指向同版本预检的 TASK-024-033.csv。
以相同程序集身份、字段名和完整签名生成两份受控映像。取地址组发出 ldsflda
后丢弃地址，写入组先推入输入值再发出 stsfld。方法返回 0 与输入的异或值。
调用方仅捕获 MissingFieldException，其结果为 1 与输入的异或值。使用固定的
DLL 摘要、微软参照表、原始 IL 及异常区间独立验证。两个宿主每组都必须得到
46 个入口、230 次指定异常、未捕获异常数为零。追踪宿主每组核对 460 条记录，
其中 230 条为调用，另 230 条为取地址或写入尝试。不能将它们计为成功访问。
范围限于 Int32 枚举和 Char 常量，没有暴露静态地址，也不会持久化任何写入。

将 --storage 输出记为 $store，普通模式输出记为 $raw。在根目录执行下列命令。
$out 必须为新目录。离线复验不运行 DLL，不依赖当前安装的微软运行时。

    python -B tests/compat/priority/literal_access/storage_replay.py --storage $store --raw $raw --table tests/compat/coverage/literal-fields.csv --out $out

按完整身份关联三个操作，比较方法、字段、偏移和捕获次数。只在固定版本的
两个生成器中执行这种 MemberRef 行号交叉比对。不得跨任意映像比较裸令牌。
dev.20261218.20 的结果见 storage-fields20.csv 和 storage-summary20.json。
