TASK-052 与 C# 14 组合回归

在仓库根目录运行。$native 和 $plain 分别指向同一版本构建的
compat_priority.exe 和 priority_plain.exe。$out 为仓库外尚不存在的目录。
需要 Python 3.11 或更高版本、.NET SDK 10 和 Microsoft.NETCore.App 10.0.14。
不指定 --output 时会保留并打印独立临时目录，便于定位失败。

    python -B tests/compat/priority/interop16/verify.py --native $native --plain $plain --output $out
    if ($LASTEXITCODE) { throw "interop16 replay failed" }
    Get-FileHash "$out/summary.json" -Algorithm SHA256

测试边界

Interop16.csproj 使用 C# 14 编译真实的 Release 和 Debug 映像。先由微软
运行库独立运行 Program.cs，输出方法 token、五个输入和对应的结果行。两种
配置的 DLL 必须不同，生成的 cases.tsv、boundaries.tsv 必须逐字节一致。
再将同一映像交给两个独立的 NovaCLR 客户端。两个进程分别执行同一批入口，
每个入口的输入依次为 0、1、-1、Int32.MinValue、Int32.MaxValue。微软进程
只生成参照，NovaCLR 不调用微软进程代为执行。此处没有测试浏览器或 AOT。

正向组每个配置 11 个入口、55 行。每个入口的通过记录、顺序、计数、退出码
和空标准错误均须匹配。插桩宿主的 raw.tsv 须包含全部正向入口。测试用例包含
临时 StrongBox<int> 字段构造单元素 Span、跨 GC 的枚举器及其副本、接口别名
转换失败后跨 catch 和 finally 的只读观察、以 StrongBox 对象身份注册事件、
C# 14 扩展属性与条件复合赋值、field 支持的属性、栈存储与可变参数组合。
边界组保持三个独立入口和原始顺序。默认模式要求 BooleanArgument 和
CollectionDuringEvent 逐行匹配微软结果，EventField 仍须拒绝。默认模式
要求诊断指向 Receiver..ctor 写 handlers 的指令。回放已支持回调内 GC、
仍在 EventField 入口拒绝的旧宿主时，追加 --legacy-field。SDK17 到
SDK20 追加 --b20，按旧版预期核对后两个拒绝入口。SDK16 则使用
--baseline 核对三个拒绝入口。三个开关互斥，均保留旧的 EventField
入口诊断。各版本的参照表及同一编译配置的 DLL 必须相同。

    BooleanArgument        bool 参数调用签名
    CollectionDuringEvent  委托回调内执行 GC.Collect()
    EventField             含 EventHandlerList 字段的部分事件接收器

每个入口各五行。对于拒绝的入口，两个 NovaCLR 进程必须返回状态 5 并保持结果槽未写，逐项
检查方法 token、IL 位置、消息和归属方法。最后重复 Recovery 五行必须成功。
缺口的微软结果仅用于检查输出哨兵，不能计入 NovaCLR 兼容性，Recovery 重播
也不能重复计数。后续新增支持时先验证实际行为，再更新 supported_boundaries
与 unsupported 两组断言，保留此前参照表的摘要和顺序。
若编译器更换后诊断位置改变，应独立复核对应 IL 并保留旧证据。

EventField 拒绝位置

2026-12-26 使用 .NET 10.0.14 读取下列两份原始 DLL 的反射信息和
GetMethodBody().GetILAsByteArray()。InteropBoundaries.EventField
的 MethodDef 是 0x06000020，Release 在 IL_0001、Debug 在 IL_0002
以 newobj 调用 Receiver 的 int 构造器。该构造器的 MethodDef 均为
0x06000006，IL_0001 创建 System.ComponentModel.EventHandlerList，
IL_0006 用 stfld 写入 Receiver::handlers，字段 token 为 0x04000003。
可用 Module.ResolveMethod 和 Module.ResolveField 复核上述指令操作数。

解析器现在能继续检查构造器，字段签名仍不接受局部槽专用的
EventHandlerList。默认模式逐行断言 Receiver..ctor 的 IL_0006 和
“unsupported type outside a local slot”。旧版模式逐行断言
InteropBoundaries.EventField 的 IL_0000 和
“unsupported method, sections or locals”。两种预期不互相兼容，
均须保留状态 5、原结果哨兵、精确诊断和后续恢复检查。

留证与定位

Release、Debug 各有 build.log、oracle.log、cases.tsv、boundaries.tsv、
native.log、plain.log、native-boundary.log、plain-boundary.log、对应的
.err 和 raw.tsv。先根据 summary.json 的 failures 和文件摘要定位失败。
若编译或参照生成提前失败则保留现有目录与错误，不会产生通过报告。

2026-12-18 使用 .NET SDK 10.0.403、.NET 10.0.14 及 Windows x64 两份宿主。
.15 与 .16 候选在相同映像上复跑。前者 AddressOwner、EnumeratorCopy、
InvalidAlias 均报 unsupported single-element span backing，BoxKey 报
operand type mismatch，驱动按预期失败。后者两个配置、两个宿主都通过上述
正向和诊断断言。每个宿主正向共 110 行，另有 30 行状态 5 和 10 行恢复验证。
这组附加结果不累加到优先组入口数。以下为本机首次对照的 SHA256。

    Release/Interop16.dll 7b904f2e536397f9f1b0ba8da3414b86549351c83386a7d3760f282143c092aa
    Debug/Interop16.dll   56268cdc36f6546f6a98a8d22524062da155a8472f3a3ecde80fc3b95cd833a2
    cases.tsv             660f7e5419861d1cb3028bbd7c5fbcec2aa38d153f1a416ec1399f54454afc1a
    boundaries.tsv        51e696f347b50f39b49e237e958ac43b6647df1e7bf8e9dab5841eb1a8967274

2026-12-18 SDK17 在两种配置、两个 Windows 宿主上重放此前断言，均在边界组
失败。BooleanArgument 从 IL_0005 的签名拒绝变为返回微软参照值。保留此前
失败记录后，SDK17 默认模式每个宿主通过原正向 110 行和 bool 参数 10 行，
另 20 行拒绝、10 行恢复符合预期。再以 --baseline 重放 SDK16，保留 30 行
拒绝及其诊断。两次复验均使用同一批方法和参照表。本机输出摘要如下。

    interop17-updated/summary.json 63219a8e4fb9f80e3b460a0ceafc4fa514029ca9a6031a0ad1d1113c0367b7fa
    interop16-legacy/summary.json  45fb19bcb180cfdecdb6e8aaeb9abd522a754e1228ee530dd503b531f21f23ed

2026-12-26 使用原始 DLL 和参照表复核诊断迁移。旧断言在现版 Windows
x64 两个宿主、两种配置的四组边界输出上均失败。更正定位后，单宿主
单配置通过 55 行正向、10 行边界、5 行状态 5 和 5 行恢复，隔离运行
compat_priority_interop16 通过。按宿主文件摘要匹配 SDK16、20、21
原构建，分别用 --baseline、--b20、--legacy-field 回放，每个宿主
每种配置各拒绝 15、10、5 行。两种配置的 DLL、正向及边界参照表
摘要均与上列首次对照一致。SDK16 和 SDK21 的插桩跟踪摘要亦与各自
原始记录一致。将 SDK21 宿主用于默认模式，或将现版宿主用于
--legacy-field 时，两次均仅在四组边界输出上按预期失败。EventField
仍是未支持的组合。
