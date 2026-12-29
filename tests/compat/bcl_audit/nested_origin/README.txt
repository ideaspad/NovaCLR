TASK-054  嵌套调用失败位置复验

范围
----
依据 docs/contracts/ABI.md 中的跨程序集诊断约定。验证期若能确定失败指令，
应报告该方法所在的模块、MethodDef 和 IL 偏移。这里只验证两种可定位的失败。
筛选器准备尚无具体指令，仍由原 foreign_filter.py 验证发起调用的位置。

在 Windows x64、Python 3.11 以上、.NET SDK 10.0.403 和 .NET 10.0.14 下，
从仓库根运行。使用同一构建的 priority_plain.exe 和 bcl_audit_host.exe。
参数 --hosts 是包含这两个文件的目录，可替换为已有的 Release 构建目录。
需要构建时可在 MSVC x64 Developer PowerShell 中执行以下命令。

    $build = Join-Path $env:TEMP ("nova-origin-" + [guid]::NewGuid())
    cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $build --parallel 2 --target priority_plain bcl_audit_host
    $hosts = "$build/tests/compat/priority"

正向验证和反例各使用全新目录。每条命令都应退出 0，失败时保留输出。
反例只改工作副本，无需 R8 原构建目录或此前运行留下的文件。

    $test = 'tests/compat/bcl_audit/nested_origin'
    $fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
    $out = Join-Path $env:TEMP ("nova-origin-run-" + [guid]::NewGuid())
    python -B "$test/verify.py" --hosts $hosts --runtime $fx --out $out
    if ($LASTEXITCODE) { throw 'Origin verification failed' }
    python -B "$test/test_records.py" --capture $out --work "$out-controls"

判据
----
verify.py 固定 docs/evidence/bcl-signed/inputs.sha256 的 SHA-256，并核对原始
驱动。重新构建受控 C# 样例，使用 dotnet 生成参考输入与观测值。Sites.cs
读取新 DLL 的实际 IL 和令牌，校验调用者、目标方法、程序集及签名。两个
NovaCLR 原生宿主各自执行相同输入，普通宿主和审计宿主必须分别通过。

1. no-leaf

   原 minmax_cases.py 的 12 批仍逐一执行。no-leaf 显式装入 System.Runtime、
   System.Private.CoreLib 和 Bridge，故意不向 NovaCLR 提供 Leaf。56 个入口
   经 10 个 Bridge 方法缺件失败，每宿主 280 次状态 5，输出哨兵不变，无
   分派和托管执行事件。每行都从原始输入和已核对的两级调用点推导。样例
   Entry.chain_D_Double_Max_0_Lo 在 IL_0080 调用 Bridge.D_Double_Max，
   真正引用缺失 Leaf 的位置是 Bridge.dll 中 06000001 的 IL_0002。
   即使两个方法的 RID 相同，也要检查程序集和方法全名。

2. Count129

   复用 graph_limits.py 生成 128/129 个方法、4096/4097 字节 IL、两种
   128/129 混合入口顺序及恢复调用。每宿主 60 行，40 次成功、20 次状态 7。
   外部根自身占一项。Sites.cs 逐条解析 Boundary.Count129 内的 128 次
   call，确认首次超限的指令为 GraphLibrary.dll 中 06000083 的 IL_0379，
   操作数 06000080 指向 Leaf127。原 GraphClient.dll 中 06000002 的 IL_0001
   是入口调用点。只允许这 5 次诊断改报内部位置。其余 15 次及恢复序列、
   分派和托管事件保持原判据。原始 IL 证据见 origin.tsv。

R8 对照及失败含义
------------------
R8 的输入清单、历史日志和原有脚本保持原样。验证器分别构造历史和当前完整
日志，先核对历史字节摘要，再逐字节核对真实宿主输出。仅以下四个文件允许
上述特定行采用新位置。

    probes/mixed/minmax/no-leaf.priority_plain.log
    probes/mixed/minmax/no-leaf.bcl_audit_host.log
    probes/suite/graph_limits/priority_plain.log
    probes/suite/graph_limits/bcl_audit_host.log

每个文件均要求原有错误类别、原因、输入、顺序及全部非目标行一致。新建
GraphClient 和 GraphLibrary 的文件摘要可能受构建路径影响。验证器先绑定
实际映像并检查整份托管调用树，再仅将这两个摘要映射到 R8 的值做历史比较。
inputs.sha256 记录本轮映像与检查源码。各组目录保留原始输入、输出和跟踪。

原 graph_limits.py 在验证 Count129 时仍要求外层位置，因而会非零退出并
提前结束 phase3.py。原 minmax_cases.py 会核对结果和路径，但没有断言这两份
no-leaf 日志的完整文本。此前使用的 compare.py 是外部作业的严格字节比较器，
不属于仓库验收入口。其非零结果不得改写为冻结版通过。遇到上述差异时需同时
保留原始失败和本校验结果。其余子项仍须分别执行，不由本验证器替代。

test_records.py 检查 17 个篡改反例。旧外层位置、错误模块、方法、令牌、
相邻 IL、错误状态、哨兵覆盖、宿主不一致、非目标行变化、意外执行和丢失
恢复等必须被拒绝，恢复副本后再通过检查。该证据只覆盖上述 Windows x64
受控调用链，不证明其它嵌套调用、AOT、Wasm 或完整 BCL 兼容。
