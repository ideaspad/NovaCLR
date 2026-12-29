TASK-026 同一程序集内整数引用的读写方向

复跑入口

Windows x64 使用 Visual Studio 2022 开发者终端、CMake、Ninja、Python 3.11
以上、.NET 10 SDK 和 Microsoft.NETCore.App 10.0.14。从仓库根执行，使用
新的仓库外目录，每一步退出码应为 0。

    $b = Join-Path $env:TEMP ("NovaCLR-direction-" + [guid]::NewGuid())
    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $b --target compat_native_direction --parallel 4
    ctest --test-dir $b -R '^compat_native_direction$' --no-tests=error --output-on-failure

保留输入和日志时使用同一构建目录的两个客户端。

    $plain = Join-Path $b 'tests/compat/priority/priority_plain.exe'
    $frames = Join-Path $b 'tests/compat/native_direction/compat_native_direction.exe'
    python -B tests/compat/native_direction/verify.py --native $plain --verifier $frames --output "$b/results"

仅生成微软参照时，执行以下命令。

    python -B tests/compat/native_direction/verify.py --reference-only --output "$b/reference"

运行主体

verify.py 复用 typed_frames 的子进程、超时和日志约定。Oracle 以 C# 14
Release 构建。禁用调试符号和 SDK 自动追加的源码修订号。在独立 .NET
10.0.14 进程中读取 NativeDirection.dll 的实际 MethodDef、签名、原始 IL、
InitLocals 及 Param 标志并写入 il.tsv。反射另查 in 引用的 IsReadOnlyAttribute。
使用实际委托逐个执行入口并写出 cases.tsv。每个入口按 0、1、-1、Int32.MinValue、
Int32.MaxValue 的顺序记录五个值。

帧检查器和链接 NovaCLR 静态库的 C11 宿主再分别消费同一份 DLL。
帧检查器必须与参照进程位宽一致。C11 宿主只调用 i32(i32)，核对每个方法
和逐行结果。十个入口共 50 行。两个捕获用例的异常均由被测代码内部处理，
宿主的未处理异常计数应为 0。退出码非零时保留工作目录。传入 --output 时
目标目录不得已存在，成功也保留 DLL、两个 TSV 和各步骤的 .txt 与 .log。

32 位另指定 --runtime 为自备的 Microsoft.NETCore.App 10.0.14 x86 dotnet.exe。
SDK 编译仍由 PATH 中的 dotnet 负责。若使用 Wasm32，另传 --node 指向
Node.js，--native 和 --verifier 指向使用同一份内部头文件和静态库构建的
Emscripten 客户端。只生成参照不能证明运行时或 Wasm32 已执行。

检查点

ReadonlyFields 从只读结构体 Snapshot 取出五个字段的地址，分别传入 Read。
五个同名重载依次处理 nint、nuint、long、ulong 和 int。只有合法只读形参
可以接收这些地址。其余九个入口均显式声明 SkipLocalsInit，预期方法体的
InitLocals 为 false。项目允许该特性，测试只用托管引用。

Native、Unsigned、Int64、UInt64、Int32 各以 Seed(out v, x) 初始化，再用
Relay(in v, out saved, ref v) 同时借用同一位置。Change 先经可写别名加 17，
Copy 随后经只读别名读取新值并转交 out。调用方回读 saved 和 v。高位常量
在 64 位保留，在 32 位被截断。参照检查本机宽度与对应定宽对照之间的关系。

Alias 向两个 out 形参传入同一未初始化位置，第二次赋值读取第一次写入的值。
Branch 通过 Either 的两个返回点分别写入。CatchWritten 和 CatchUnassigned
在 Checked 先写入再执行 checked(x + 1)。最后一个输入触发 OverflowException。
前者在进入 try 前已初始化槽，捕获后读到发生异常前的写入 2147483610。
后者在异常边上不读取未能证明已赋值的变量，直接返回 ~x，即 Int32.MinValue。

帧检查器核对声明元素、内部根、访问方向、借用期以及调用前后局部的赋值状态。
五种整数各检查六个拒绝条件，另检查分支、异常入口和两种本机整数字段的权限。

    Seed     未给 out 赋值就返回
    Copy     读取未赋值的 out，或写入只读的 in
    Relay    把只读的 in 传给可写的 ref
    调用者   只取址并丢弃就读取，或提前读取同一调用将要赋值的位置
    Either   只有一个正常返回分支给 out 赋值
    捕获块   读取发生异常的调用尚未保证写入的局部
    ReadonlyFields   分别将 Snapshot.N 和 Snapshot.U 的计划副本改成可写。
                     ldflda 在原字段取址处拒绝，诊断为 invalid native field declaration。

34 个验证器副本逐个要求状态 3、原方法令牌、准确 IL 偏移及对应原因。拒绝后
原图仍有效，逐个还原方法体或计划并重新验证。副本不交给执行器，原始 DLL 不变。
对照 native_indirect 的权限收紧用例，可写声明的只读投影允许取址，拒绝 stind.i 写入。

首次对照

Windows x64、SDK 10.0.403、运行时 10.0.14。旧 Release 静态库的公开宿主
只通过 CatchWritten 的五个输入。ReadonlyFields 在 06000001 IL_000F 状态 5，
原因 unproven readonly byref parameter。另 40 个输入在首次调用 out 时状态 3，
原因 read through uninitialized address。Native、Unsigned、Int64、UInt64、
Int32、Branch 和 CatchUnassigned 的偏移为 IL_0003，Alias 为 IL_0005。
偏移按方法体内字节数记录，编译器版本变化时要以 il.tsv 重核。

使用 x64 与 x86 的 .NET 10.0.14 分别生成参照。NativeDirection.dll 和 il.tsv
在两次构建中均逐字节一致。只有 Native 与 Unsigned 的结果随位宽变化。
保留 SHA-256 供定位输入，重建时以实际编译器产物及独立参照为准。

    NativeDirection.dll   298d74101a7be3604cc80b69be5002a120ccb3247013186be11442cd5088a666
    il.tsv                712683f04394e9a69f767e865c9f8810cbd625eefb1e0bfed1501ca9f566c41d
    cases.tsv x64         77e3099a7cf724cff2563883aaac0c4b4884f5feb62a3a1ddf723469d800096b
    cases.tsv x86         e5bcbe7e27918b2f526c14f3fc7fb4ba26a14f0315aa31988e1cdc87d2577ef2

修复后的 Windows x64 Release 增量宿主与帧检查器使用上述 DLL 和 x64
参照复验，完整 verify.py 退出 0。下面两行分别是帧图检查及公开单次调用结果。

    native_direction width=64 rejected=32 recovered=32
    NovaCLR priority methods=10 rows=50 exceptions=0

本组没有把批量调用、跨程序集引用或完整泛型方向判定计入上述结果。
