Runtime30 独立回归

从仓库根目录运行。$p 指向同一版本的两个 Windows x64 宿主所在目录，
$out 是仓库外尚未创建的目录。需要 .NET 10 SDK 和 Microsoft.NETCore.App
10.0.14。省略 --output 时，成功后清理临时目录，失败时保留输入。

    python -B tests/compat/priority/runtime30/check.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out
    if ($LASTEXITCODE) { throw "Runtime30 replay failed" }

也可在包含两个宿主的 CMake 构建目录 $build 上运行。

    ctest --test-dir "$build" -C Release --output-on-failure --no-tests=error -R "^compat_priority_runtime30$"

每个宿主分别执行以下四个独立程序集。输入按顺序为 0、1、-1、
Int32.MinValue、Int32.MaxValue。三个正向组分别生成 Priority.dll、
cases.tsv、raw.tsv 和 trace.tsv。微软 .NET 只执行正向组生成参照，
两个 NovaCLR 宿主分别执行同一份 DLL，核对五个结果和入口总数。

    rejections   6 个入口，30 行拒绝，禁止在微软运行库执行
    stream       1 个入口，5 行同步流返回
    runtime      8 个入口，40 行运行时辅助方法
    module       1 个入口，5 行模块初始化器重入及重复调用

拒绝组保持 Foreign、Bounds、Limit、Empty、Underflow、Unknown 的顺序。
Limit 逐行返回状态 7，其他五项逐行返回状态 5。两个进程均须退出 1，
每行结果槽保持 Int32.MinValue，完整标准输出和错误分别保存在
rejections 下的 native.out、plain.out、native.err、plain.err。

TASK-024 后的流返回检查

旧夹具将 ReturnedStream 一并列入 35 行拒绝。原测试中的 MakeStream
创建 MemoryStream 并按 Stream 返回，调用方读取 CanRead。现在同一程序集
内部的这个调用允许跨帧返回流。宿主入口依然返回 int，本例未覆盖直接向
C ABI 返回流或跨程序集传递流。

ReturnedStream.cs 保留这两个方法的实现，单独交给原有优先组的微软参照
程序。五个结果应依次等于五个输入。插桩宿主每次必须记录调用方的 call、
被调方法的 newobj 和返回后的 callvirt，并检查调用目标和所在方法的
MethodDef。这样即使把入口误改成直接返回输入，轨迹检查仍会失败。
这些独立回归不增加优先组索引，也不回写旧版拒绝结果。

2026-12-26 Windows x64 复核

在失败现场的原始 Priority.dll 上，微软 .NET 10.0.14 仅通过反射调用
NegativeCases.ReturnedStream，五个结果均等于输入。旧宿主在这五行
均返回状态 5，新宿主在同一 DLL 上与微软参照一致。旧拒绝表曾把预期
值都写成 0，因此新宿主在四个非零输入上报告数值不匹配、状态 0。
旧日志附带的 Unknown 诊断属于前一次失败。ABI 规定成功操作保留该线程
最近的失败记录，不能据此把成功调用计为拒绝。

分组后，三个版本的普通与插桩宿主各通过 50 行正向和 30 行拒绝，
其中六个拒绝入口的输入、顺序、状态和结果哨兵均保持不变。

    原始七入口 DLL  SHA256  cec69d34a808d92093796f4c7b5ec6c1894aefacef94c8a030029c1d122dd730
    独立流入口 DLL  SHA256  5afdf369eb0830fbf7c7faa42311ce6582da7834c144101c72bdb10478f990b9
