TASK-034 · Single / Double 独立指令语义

设计
    接收一个或两个标明宽度的原始位模式、原始 IL 操作码。32 位输入高半部须为零。
    使用调用方已确定的 Single 或 Double 精度进行运算，比较和分支输出 i32 布尔值。
    错误 3 表示非法操作数，5 表示不支持的指令，6 表示数值异常。失败无可用结果。
    先检查转换范围再进行 C++ 整数转换，避免超范围行为。受检转换先向零截断，
    用能精确表示的 2 的幂作为上界。负零、次正规数、正负无穷必须逐位相符。
    对 NaN 数值运算只比较是否仍为 NaN，不规定传播的载荷或符号。

验证
    在隔离进程中以微软 .NET 10 的 Reflection.Emit 创建原始 IL 方法并逐条运行，
    以位串保存输入和结果，异常取完整类型名。C++ 独立读入同一份参照并逐项对照。
    补充错误宽度、混合类型、无效操作码、错误操作数数量和非法位模式。
    本目录只测内部运算函数。以 int 签名进入带类型执行器的公开 C11 对照见
    tests/compat/number_exec/README.txt。本测试不涵盖 AOT、Half、Decimal、
    通用数学、SIMD、非默认舍入模式或托管浮点库。

接口与约束
    src/vm/numeric/float_ops.h，C++17，novaclr::vm::numeric 命名空间。
    float_binary(op, left, right) 只接受同宽 F32 或 F64。支持加减乘除、rem、
    ceq、cgt、clt、无序比较和长短比较分支。分支结果仅表示是否跳转。
    float_unary(op, input) 支持 neg、ckfinite、conv.r4、conv.r8 及浮点到
    有符号或无符号 8/16/32/64 位整数的受检和非受检转换。窄类型扩展到 i32。
    I32、I64 输入可转 F32 或 F64。conv.r.un 将整数位串解释为无符号并返回 F64。
    FE 前缀位于操作码高字节。返回 FloatResult，成功时 status 为 0、reason 为空，
    失败时 value.kind 为 Invalid。调用方负责方法身份、IL 偏移和失败传播。
    需要 IEEE binary32/binary64、默认最近偶数舍入、保留次正规数及屏蔽硬件浮点陷阱。
    不启用 fast-math。非受检转换按本次 .NET 10 参照处理 NaN 和溢出。
    非受检 8/16 位转换按饱和的 i32 结果截取低位。浮点取余采用截断商。

复验命令
    在仓库根的 x64 Developer PowerShell 逐条执行。程序退出码均应为 0。
    先构建参照与 Windows 原生测试，随后用同一份 cases.txt 运行 Wasm32 测试。

$d = Join-Path $env:TEMP ("float-" + [guid]::NewGuid())
cmake -S . -B "$d/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
cmake --build "$d/build" --target compat_floating -j 2
ctest --test-dir "$d/build" -R '^compat_floating$' -V
$out = "$d/build/tests/compat/floating"
Get-FileHash "$out/cases.txt"

    在单独的 .NET 进程中再禁用硬件内建并复验。该选项仅作用于参照进程。

cmake -E env DOTNET_EnableHWIntrinsic=0 dotnet "$out/oracle/bin/Release/net10.0/Oracle.dll" "$out/software.txt"
Get-FileHash "$out/software.txt"
& "$out/compat_floating.exe" "$out/software.txt"

    以下使用本机安装的 .NET Emscripten 3.1.56 工具包。Node 的 NODERAWFS
    用于读取本地的参照输入，仅运行本目录受信的测试程序。

$sdk='C:\Program Files\dotnet\packs\Microsoft.NET.Runtime.Emscripten.3.1.56'
$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT="$sdk.Sdk.win-x64\10.0.14\tools"
$env:DOTNET_EMSCRIPTEN_LLVM_ROOT="$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT\bin"
$env:EM_CACHE="$sdk.Cache.win-x64\10.0.14\tools\emscripten\cache"
$env:DOTNET_EMSCRIPTEN_NODE_JS=(Get-Command node).Source
$env:EMSDK_PYTHON="$sdk.Python.win-x64\10.0.14\tools\python.exe"
& "$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT\emscripten\em++.bat" -std=c++17 -Wall -Wextra -Werror -fexceptions -Isrc -O2 -g2 -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH tests/compat/floating/float_test.cpp -o "$out/floating.js" -sNODERAWFS=1
Push-Location $out
node floating.js cases.txt
Pop-Location

2026-12-18 作者自检
    工作树基线 3b234c8，包含本轮未提交文件。Windows x64，SDK 10.0.403，
    参照为 C# 14、Microsoft.NETCore.App 10.0.14。输出每行依次为参数数、
    输入种类、十进制操作码、结果种类、左右无符号位串和期望位串或异常全名。
    参照包含 49 个 Single、54 个 Double，二元操作遍历同类型笛卡尔积。
    整数转浮点另有 I32 和 I64 样本。106 统计的是输入类型与操作码的组合。

    两端首次在第 183 行失败。ckfinite 收到负无穷，原实现报告
    System.ArithmeticException，微软运行时实际抛出子类 System.OverflowException。
    改为具体异常全名后 MSVC 19.44 Release 和 Node v26.13.0 中的 Wasm32 均通过。
    floating 161621 rows, 106 typed operations, 397 overflow, 10 ckfinite, 3438 NaN results, 13 rejections

    两次生成的 Windows 参照摘要相同，包括禁用硬件内建的一次。
    cases.txt SHA-256
    fc83171da7819c81b685f0ea275f3d0af6ab355a0458c5ed087dd184049b1185
    将参照副本第 2 行的预期值从负零改为正零，原生程序退出 1 并准确定位
    row 2 f32 opcode 6b (80000000, 0) expected f32 0, got kind 3 bits 2147483648 status 0 -
    Wasm32 使用同一 Windows 参照，未运行浏览器或微软 Wasm 运行时。
    失败时保留原始 cases.txt 与首错行，另查操作码、位串、返回状态和错误全名。
