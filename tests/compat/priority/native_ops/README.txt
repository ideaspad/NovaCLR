TASK-026 与 TASK-028 原生整数运算符复验

使用 .NET SDK 10、Microsoft.NETCore.App 10.0.14 和已构建的 priority_plain C11 宿主。
在仓库根目录将 $build 指向启用 NOVACLR_COMPAT_TESTS 的 Release 构建树后执行

python -B tests/compat/priority/native_ops/verify.py --native "$build/tests/compat/priority/priority_plain.exe"

要保留插桩结果，请传入独立的新目录。省略 --output 时脚本只在临时目录运行。

$p = Join-Path $build "tests/compat/priority"
$out = Join-Path $env:TEMP ("native-ops-" + [guid]::NewGuid())
python -B tests/compat/priority/native_ops/verify.py --native "$p/priority_plain.exe" --trace-host "$p/compat_priority.exe" --output $out

仅运行 Microsoft .NET 参照时使用 --reference-only。两次进程分离。
Oracle.csproj 通过 System.Reflection.Metadata 生成 NativeOps.dll，直接发出带
System.Runtime 10.0.0.0 身份的 IntPtr、UIntPtr 运算符 MemberRef。
每个类型分别验证加减偏移量、相等、不等、32 位和 64 位整数双向显式转换。
额外两个入口的 IL 对窄化溢出进行捕获，在 x64 上每个入口都有四个异常输入。
输入顺序是 0、1、-1、Int32.MinValue、Int32.MaxValue。
脚本将独立参照生成的 cases.tsv 与同一 DLL 交给 NovaCLR 宿主，逐行核对结果。
宿主报告 exceptions=0 表示没有逸出的异常，包含 IL 已捕获的窄化溢出。
任一子进程失败、入口缺失、接口数量或结果不符都判为失败。

--trace-host 额外执行同一 DLL 和同一份 cases.tsv。Sites.cs 从生成的 PE 按指令边界读取
MethodDef、IL 位置、操作码、MemberRef、声明类型、名称与原始签名，校验 System.Runtime
程序集版本、公钥标记、区域与标志。sites.tsv 保留 18 个解码结果。脚本要求两个宿主
各自的 90 个结果与参照一致，并要求 raw.tsv 中每个入口都恰好命中对应调用点 5 次。
trace.tsv 沿用父夹具的六列格式，每个调用点一行。declarations.tsv 列出实际命中的
16 个 MemberRef 和签名。两个 NarrowOverflow 入口复用各自类型的 To32 声明。

额外的 bad-Addition.dll 和 bad-UFrom32.dll 分别把 Int32 偏移量改为 UInt32、
把 UInt32 转换源改为 Int32。仅修改测试程序集的签名字节，保留操作数宽度。
两宿主均须在原调用点返回状态 5，保留结果哨兵并且没有该调用的执行轨迹。
现在两条路径均要求标量规划器报告 unsupported MemberRef call。支持 conv.i 后，
Addition 的两种规划器都能走到 IL_0004，同位置选标量诊断。另增两项带异常处理的
NarrowOverflow 和 UNarrowOverflow，分别交换最后一个参数的原生整数符号，
要求带类型绑定器报告 unbound external method。四项均核对入口令牌和指令位置。
异常元数据不交给微软运行时，也不计入正常轨迹。

2026-12-27 的 Windows x64 Release 联验初次在 Addition 的旧诊断断言失败。
复核两个规划器和 src/host/invoke.cpp 后在相同 DLL 上复跑，两个宿主各通过
90 个正确输入、20 个错误签名输入，仍有 18 个调用点和 16 个声明。

2026-12-18 Windows x64 作者自检，SDK 10.0.403、.NET 10.0.14、
MSVC Release 的 priority_plain.exe 和 compat_priority.exe 各通过 18 个入口、90 行。
插桩记录 18 个调用点、16 个声明，两宿主各拒绝 10 行错误签名。首次反例自检
将两条失败路径都限定为带类型诊断，UFrom32 实际来自标量路径。核对
src/ir/program.cpp 和 src/vm/typed/bind.cpp 后按两条路径分别断言并复跑通过。
NativeOps.dll SHA256 bc7d2a6bab3af5ea808c3a7763755851fbeeef96b7005870d59dd5fa79f0f706

本夹具独立于父目录 Priority.dll 的 C# 执行轨迹，不计入该归档。
不包含 void* 运算符、非托管地址、原生整数装箱和 32 位跨平台验证。
