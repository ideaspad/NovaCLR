TASK-022 · i64 与 u64 值语义设计

边界
    src/vm/numerics/wide.h 提供 C++17 内部纯函数。以 uint64_t 位模式表示
    整数，不在 C ABI 中增加类型。沿用 ir::Op 和 Checked、Convert 的原始
    IL 操作码。编译器、解释器、AOT 及宿主尚未接线。不改变已有 i32 路径。

    结果同时携带宽度和位模式。i32 的高 32 位清零，含符号窄值先扩展至
    i32 再保存。受检溢出、除零和不支持的操作各有独立返回值，失败时
    禁止改动输出。调用方负责把错误映射到方法、IL 偏移与托管异常。

实施顺序
    1. 用 .NET 10 / C# 14 实际运行有符号、无符号和 checked 表达式，
       通过 System.Reflection.Emit.OpCodes 取得转换和受检操作码。
    2. 将有符号顺序转换为翻转最高位后的无符号顺序。加减先按位回绕，
       再按进位或符号变化判溢出。乘除余用无符号绝对值实现，覆盖最小值
       与负一。移位掩码固定 63，算术右移显式填充符号位。
    3. 转换单独携带源槽宽度和目标平台位宽。分别判定源符号、目标范围、
       截断与扩展。目标 native int 的 32 位和 64 位模型在 x64 上分别
       使用对应固定宽度表达式比对。浮点及引用转换拒绝。
    4. C++ 消费相同输入，以 .NET 实测结果为独立参照逐项比较宽度、
       位模式和异常类别。再用非法参数测试输出哨兵与恢复路径。

输入、结果和集成
    novaclr::vm::numerics::evaluate_wide 接受 ir::Op、左值、右值、原始
    opcode 和 Integer 输出。仅 Checked 消费 opcode。负数用补码位模式
    传递，移位只取右值低六位。比较和条件分支返回 32 位 0 或 1，分支
    去向由未来的执行器决定。最小负值除以负一及对应余数都溢出。

    convert_integer 接受整数转换 opcode、带宽度的 Integer 输入、目标
    平台 native int 宽度和 Integer 输出。支持 I32 与 I64 输入、i1/u1、
    i2/u2、i4/u4、i8/u8、i/u 的普通及受检转换。conv.ovf.*.un 按无符号
    来源判界。conv.i8 从 I32 符号扩展，conv.u8 从 I32 零扩展。
    非法位宽、I32 输入高位非零和未知操作均返回 Unsupported。

    不借用调用者存储，不分配，不访问托管堆。当前仅在独立测试目标
    编译。接入前须补宽类型签名、栈和寄存器槽、分支合流、返回协议、
    错误位置与执行预算，并在真实 DLL、解释与 AOT 各自复测。

Windows x64 从根目录复验
    需要 VS 2022 x64 Developer PowerShell、Python 3.11 以上、.NET SDK
    10 和 Microsoft.NETCore.App 10.0.10。使用独立目录直接编译可复现
    本次自检。各步退出码应为 0。

    $src = (Get-Location).Path
    $work = Join-Path $env:TEMP ("novaclr-wide-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $work
    Push-Location $work
    cl /std:c++17 /EHsc /W4 /WX /utf-8 /O2 /DNDEBUG "/I$src/src" "$src/src/vm/numerics/wide.cpp" "$src/tests/compat/wide/wide_test.cpp" /Fe:wide_test.exe
    Pop-Location
    python -B tests/compat/wide/verify.py --native "$work/wide_test.exe"

    也可从 CMake 已启用 NOVACLR_COMPAT_TESTS 的构建目录使用
    cmake --build "$work/build" --target wide_test
    ctest --test-dir "$work/build" -R "^wide_integer_differential$" --output-on-failure -V

向量与证据
    参照程序 Wide.cs 在真实 .NET 下运行 C# 表达式，写入临时 wide.bin。
    固定 43 个边界值两两组合，追加固定种子 512 对输入。每对测试
    38 种操作。每个边界值与每对附加输入的首值各测 30 种转换，
    源位宽和目标 native int 位宽各取 32 与 64，共四组。合计
    (43×43+512)×38 + (43+512)×30×4 = 156318 条。

    临时向量采用小端定宽 30 字节记录。偏移 0 为 u16 IL opcode，
    2、3 为输入及目标平台宽度字节，目标宽度为 0 代表非转换操作。
    4、12 为两个 u64 原始操作数，20 为输出宽度，21 为错误类别
    （0 正常、1 OverflowException、2 DivideByZeroException），22 为
    u64 预期位模式。错误记录保留零值，C++ 同时断言输出哨兵未改。
    非零退出时保留临时目录，对照失败行的编号、opcode 和原始位模式。
    先定位输入、参照或实现差异，再恢复原向量重测，不自动覆盖摘要。

    2026-12-18 作者自检，基线 3b234c8 含未提交并行改动，Windows x64
    MSVC 19.44.35229 /O2 /W4 /WX，SDK 10.0.403 和 .NET 10.0.10。
    逐项通过 123791 个值、32355 次溢出、172 次除零。另测首条记录
    改值与输入截断，均退出 1。向量 SHA-256
    36b0966e13c6459d3ca3aff79455b8c81d9cd8d170ff188a79e70e0e39e773f9
    Wide.dll SHA-256
    5afc4fe995ea24ccef196a8e95e75e7c87fed8a8b48d6856aaccaa0ab53dee9a

    附加验证使用 Emscripten 3.1.56 和 Node 26.13.0。普通 UBSan 链接
    因只读缓存缺少 libubsan_rt.a 失败。改对 wide.cpp 单独启用
    -fsanitize=undefined -fsanitize-trap=undefined，编译器直接插入陷阱。
    在 Wasm32 运行相同 156318 条记录，结果一致，未触发陷阱。此检查
    只覆盖执行到的分支。以已装好同版本 em++ 的环境为例，从根目录运行
    dotnet build tests/compat/wide/Wide.csproj -c Release --artifacts-path "$work/artifacts"
    dotnet --fx-version 10.0.10 "$work/artifacts/bin/Wide/release/Wide.dll" "$work/wide.bin"
    em++ -std=c++17 -fexceptions -Wall -Wextra -Werror -I src -O2 -fsanitize=undefined -fsanitize-trap=undefined -c src/vm/numerics/wide.cpp -o "$work/wide_checked.o"
    em++ -std=c++17 -fexceptions -Wall -Wextra -Werror -I src -O2 -sSTACK_SIZE=1048576 -sALLOW_MEMORY_GROWTH=1 -sENVIRONMENT=node -sNODERAWFS=1 "$work/wide_checked.o" tests/compat/wide/wide_test.cpp -o "$work/wide_checked.js"
    node "$work/wide_checked.js" "$work/wide.bin"

    这是表达式差分。没有由 NovaCLR 直接加载并调用 Wide.dll，没有
    改动宿主 ABI、metadata、IR、解释器、AOT 或性能验收。未独立接手。
