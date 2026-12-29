TASK-019 UTF-16 值服务

目标与边界
在 src/vm/collections 已有的 GC i32[] 表示上提供不可变 UTF-16 码元操作。
内部接口供解析过 System.String 目标的 VM 使用。此层不解释 IL，不自行引导
CoreLib，不公开 C 接口，不声称已接通 ldstr、字符串驻留或文化相关比较。

所有权
String 默认为 null。非空实例由一个已登记的强句柄持有数组，堆必须活得更久。
只允许转移所有权。调用方在 GC 独占执行权内构造和销毁，后续分配可触发收集。
构造从已校验长度的 UTF-16 视图或 #US 条目复制，不借用原始缓冲区。#US 输入
不含压缩长度，保留末字节标志，加载器负责校验 Token、流范围和长度前缀。
每个槽保存一个无符号码元，不作 UTF-8 往返、正规化或代理项修补。

实施顺序与判定
先核对 .NET 10 对空串、null、内嵌零、孤立代理项和负索引的实际行为。
再实现 string.h、string.cpp 的构造、按码元读取、序数比较、子串、拼接和查找。
失败不改输出，类别分开传递，托管异常分派归调用方。引用图由已有 GC 维护。
tests/compat/text 通过共享输入逐行比较微软执行结果与原生结果，并单测错误的
字面量、跨堆拒绝、分配前强制回收和释放。若返回值、异常类型或存活集不符，
停止接入，按输入行复现。撤回时移除值服务和测试，已有集合实现保持可用。

接入约定
包含 vm/text/string.h，命名空间 novaclr::vm::text。用 String::from_user_string
传入包括末尾 0 或 1 的小端负载，或用 String::from_units 传显式长度的
std::u16string_view。两个构造入口都不接收以零终止作为长度约定。单串最多
16,777,216 个码元，对应 GC 数组的 64 MiB 上限。String 自身作为 VM 侧值
存放，禁止将其 C++ 布局解释为托管对象。销毁或被替换时撤销强根，调用方须在
关闭堆之前释放值。创建新值时允许输出与源值同一实例。

length、at、substring、index_of 的位置以码元计。零长度在末尾有效，子串
可以切开代理对。compare_ordinal 和 equals 允许 null，排序时 null 最小。
比较按 .NET 10 实测返回完整差值，按两个码元读取，短串尾部按零扩展。concat
将 null 视为空串，index_of 和 contains 仅做序数查找，空目标在起点命中。
IndexOutOfRange、ArgumentOutOfRange、ArgumentNull、NullReference 对应托管
异常类别，尚未交给 EH 展开。InvalidReference、InvalidLiteral、Limit 是内部
失败，不得作为可捕获异常。KMP 查找最多需要模式长度乘 4 字节的原生前缀表。
原生内存分配失败由调用方按 VM 资源错误处理。这里没有宿主 ABI 入口。

独立复验
在仓库根的 x64 Developer PowerShell 运行。使用 Python 3.11 以上、.NET 10 SDK
与 Microsoft.NETCore.App 10.0.10。临时目录包含构建输出。改用 /Od /MDd
可复验调试版。C++ 先执行内核所有权断言，随后与 .NET 读取相同的十六进制输入。

    $root = (Get-Location).Path
    $out = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("nclr-text-" + [guid]::NewGuid()))
    Push-Location $out
    try {
        cl /utf-8 /EHsc /std:c++17 /W4 /WX "/I$root\src" "$root\src\gc\heap.cpp" "$root\src\vm\text\string.cpp" "$root\tests\compat\text\string_test.cpp" /O2 /DNDEBUG /Fe:string_test.exe
        if ($LASTEXITCODE) { throw "compile failed" }
    } finally { Pop-Location }
    python -B tests/compat/text/verify.py --native "$out/string_test.exe"

2026-12-18 作者自检，Windows x64 MSVC 19.44.35229、SDK 10.0.403。
优化版和调试版均退出 0。8,233 条逐行一致，包含 3,666 条异常类型。输入 SHA-256
1ba9bbeecd2d9b0fee155942dbcf858cc2fcc73bd169c337b56968918b9d4fb7。
首次两次构建参考 DLL 的摘要不同。设置固定路径映射并关闭调试信息后，两个独立
临时目录的 Reference.dll 均为 SHA-256
e2a1bdc658448adab5becc85653904be31fc11df37fa554508dd16eb360bc7da。
原生代码直接使用 GC 服务。微软程序仅提供对照，不参与 VM 执行。未独立抽验。
