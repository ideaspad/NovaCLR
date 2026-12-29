TASK-024 · 通过名称查回当前执行的程序集

复验

从仓库根用 .NET SDK 10、Microsoft.NETCore.App 10.0.14、Python 3.11 或更新版本。
使用启用 BUILD_TESTING 和 NOVACLR_COMPAT_TESTS 的已有构建目录 $b。Windows
x64 的 Release 单配置示例如下。输出目录须尚未创建。

    cmake --build $b --target priority_plain --parallel 1
    ctest --test-dir $b -R "^loading_entry_identity$" --no-tests=error --output-on-failure
    $plain = Join-Path $b "tests/compat/priority/priority_plain.exe"
    $out = Join-Path $env:TEMP ("entry-identity-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/entry_identity/verify.py --native $plain --output $out
    & $plain "$out/caller/bin/Release/net10.0/EntryIdentity.dll" "$out/cases.tsv"

只核对微软参照时用 --reference-only 替换 --native 和宿主路径。省略 --output
时在临时目录运行，失败时保留现场。源码由 Entry.cs 与 verify.py 中的请求表
生成，写到 caller/Source.cs。构建时借用相邻 stream_contexts 的项目生成器。
DLL 经独立微软进程执行，微软结果逐行符合预期后，才提交相同 DLL 和
cases.tsv 给普通 C11 宿主。native.out 和 native.err 保留原生输出。

验收边界

只装入一份无签名的 EntryIdentity.dll，版本 2.10.20.30。三个入口为
Assembly.Load(string)、Assembly.Load(AssemblyName) 和
AssemblyLoadContext.Default.LoadFromAssemblyName。没有附加登记、流装载、
路径查找或用户解析回调。这里查询的目标已经是执行中的程序集。外部映像
显式登记的版本与公钥标记策略由相邻 registered_identity 独立验证。

每个入口分别检查 21 个请求，每个请求使用 0、1、-1、Int32.MinValue 和
Int32.MaxValue。返回值为输入与下列标志的异或。命中必须与当前程序集为
同一对象（1），保持完整名称与 GetName().FullName（2），且所属上下文为
Default（4）。未找到为 8，FileLoadException 为 16。命中或失败后都要用
标准简单名（32）和完整名称（64）再次查回原对象。

微软 10.0.14 在大小写变化、完整名称、仅给版本、两段或三段版本、四个
分量分别降低时均命中。该无签名入口即使在请求中指定非空公钥标记也能
命中。逐分量请求更高版本、请求 fr-FR 以及缺失的简单名或完整名称均抛
FileNotFoundException。三个入口合计 210 次返回掩码 103，105 次返回 104。

2026-12-26 初始复现

Windows x64、.NET SDK 10.0.403。原宿主通过 135/315。其余 180 行调用
状态均为 0，错误地进入缺件分支。首行为 ByTextLower 输入 0，期望 103，
实际 104。旧实现用完整文本与调用方名称直接比较，遗漏已加载程序集的
名称及兼容版本选择。此前收到更高版本和错误区域性请求时的拒绝必须保持。

原宿主 SHA-256 4e4b94e475c9bc31e21359781cff602b68482880f4fe01fbc84eb20bcf12f7ca
调用方 SHA-256 723a016dbf9bde5b4bd1e8bd9df28b6c8872fd6eefa070946d043f015a63d13c
微软表 SHA-256 2d62f4b2905094b61491d26dc21fd42f19fc6f5b25cf2fa4822879a6bcb4444f

2026-12-26 修复后独立复验

当前执行的程序集已经装入，复用其名称和兼容版本判定。未改变外部登记和
静态引用的绑定策略。使用修复后的普通 C11 宿主先回放原 DLL 和 cases.tsv，
再使用 --native 指定新目录，重新生成微软参照及调用方。两次各通过 315/315。
另一次 --reference-only 生成的 DLL 和微软表与基线逐字节一致。
在仓库外的独立 CMake 工程中导入同一宿主并接入本目录，单跑
loading_entry_identity 通过 1/1，记录 315 次查询。此处未重建根工程。

修复宿主 SHA-256 56c9f4958653a7fcbe7624dde083987b07b75b295653c288faed299c977ff37d
