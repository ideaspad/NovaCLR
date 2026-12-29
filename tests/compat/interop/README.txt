TASK-043 显式许可的整数 P/Invoke 组件

目标与边界
仅对可信 .NET 10 DLL 的直接静态 P/Invoke MethodDef 进行校验。宿主决定允许的
模块、精确入口名、调用约定和整型签名，显式提供进程内已有的 C++ 函数。
无文件搜索、动态加载、地址转换、原生回调或尝试其他运行时。参考程序只读
自有程序集的元数据，不调用导入声明。尚未接入普通 C ABI 和托管 call 指令。

设计与验收
从 src/metadata 的 PeView 与 Tables 读取 MethodDef、ImplMap 和 ModuleRef。
按完整 Token 绑定。来源、签名和标志精确匹配后才发布入口。许可表由创建线程
注册、封存、调用、关闭。禁止跨线程和重入，关闭后拒绝旧绑定。失败保留输出，
记录最早相关的 MethodDef、文件偏移或调用方 IL 偏移。先核对 .NET 10 对
DllImport 和 LibraryImport 的真实产物，再验证授权、拒绝和调用失败后的恢复。

接口与限制
src/vm/interop/imports.h 中的 Imports 从单个已信任的 PeView 复制声明。
宿主负责选择可信映像，传入该映像的完整 MethodDef Token，独立给出预期模块、
入口名、Convention 与具名进程内函数。不得从待执行声明自动批量授权。函数
必须在整个使用期有效。permit 成功后由 seal 结束配置，invoke 只按当前表中
的 Token 调用，close 清空函数表。宿主在创建线程上管理表的生存期，调用期间
不得销毁表。相同模块、入口和签名的另一条声明也需要单独授权。

限静态 PreserveSig、ExactSpelling，零到两个有符号 Int32 参数和 Int32 返回。
模块和入口名按字节区分大小写，仅允许 ASCII 字母、数字、下划线、连字符和
非首位的点。每表最多 4096 条导入，名字各限 256 字节，签名限 128 字节。
Winapi 与 Cdecl 只用于精确核对 ImplMap。测试直接调用有类型的普通 C++ 函数，
没有验证操作系统的 ABI 切换或动态符号解析。带包装方法的 LibraryImport、
非整数签名、SetLastError、封送、固定、其他方法特性、calli、反向调用、
原生内存和 COM 仍在范围外。对不支持的声明保留元数据，禁止授权和执行。

错误与观测
Error 携带导入 Token、可用的文件偏移、调用者传入的 Site 及原因。Site 为
宿主模拟的调用位置，不表示已经执行 IL。参数为 2，非法表为 3，未解析或未获
许可为 4，不支持为 5，目标函数抛出 C++ 异常为 6，声明预算为 7，错误状态为
8。失败不写结果，不重试目标函数，已经发生的目标副作用不会撤销。此处是
内部 C++ 组件，未增加公开 C 接口或更改运行时默认导入策略。

复验
在仓库根目录使用 x64 MSVC 开发环境运行下列 PowerShell。调试复跑将
/O2 /DNDEBUG 改成 /Od /MDd /D_DEBUG。

    $root = (Get-Location).Path
    $out = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("nclr-interop-" + [guid]::NewGuid()))
    Push-Location $out
    try {
        cl /nologo /utf-8 /EHsc /std:c++17 /O2 /DNDEBUG /W4 /WX "/I$root\src" `
            "$root\src\metadata\pe.cpp" "$root\src\metadata\tables.cpp" `
            "$root\src\vm\interop\imports.cpp" "$root\tests\compat\interop\interop_test.cpp" /Fe:interop.exe
        if ($LASTEXITCODE -ne 0) { throw "compile failed" }
    } finally { Pop-Location }
    python -B tests/compat/interop/verify.py --native "$out\interop.exe"

根构建启用 NOVACLR_COMPAT_TESTS 后可使用 interop_test 目标与 managed_interop
测试。verify.py 复制自有 C# 14 源码到临时目录，构建并运行 Reference.dll。
失败保留工作目录并输出位置。成功打印 SDK、运行时和程序集摘要。参考程序仅用
PEReader 读取声明，以独立托管算术提供期望值，从不调用导入方法。

作者自检
工作树基于 3b234c8，Windows x64，VS 2022 17.14.44，Python 3.14.6，
.NET SDK 10.0.403 与 Microsoft.NETCore.App 10.0.10。MSVC 直接编译组件，
/O2 /DNDEBUG 与 /Od /MDd /D_DEBUG 两次运行均通过，15 条导入声明与
5 组算术观测逐行一致。覆盖损坏的 ModuleRef、重复及缺失
ImplMap、错误签名和约定、未授权模块与名称、同名别名、不同许可表、关闭、
跨线程、重入及目标抛错后的恢复。Reference.dll SHA-256 为
39e02fab80d245541e5555bdfd09798efa889410416b87db7640f6f7da03f5d3。
