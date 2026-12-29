TASK-026 / TASK-051 · 已验证 i32 指令的语义校验

设计
    typed 暴露 binary 和 unary，只接收已核定为 i32 的操作数。
    保持原始 IL opcode，FE 前缀在高字节。指令预算与分支目标由执行器负责。
    共享标量解释器的 checked、convert、divide、shift_right 和 signed_bits。
    让共享算术的失败接收者可替换。标量保留 Frame，typed 记录异常全名，
    返回 noexcept 调用边界之后通过 plan.h 的 fail 抛出 ir::Error。
    数值异常为 6，未知或操作数数量不符为 5，均须保留调用方传入的 Token 和偏移。

验证
    由独立 .NET 10 程序用 Reflection.Emit 为每条原始 IL 生成小方法并运行。
    将边界值、位移次数和数值异常分别对照 NovaCLR 单头的计算结果及首错。
    分支跳到返回 1 的标签，未选中路径返回 0。额外检查 API 错用。
    本测试不覆盖装载器、类型合流、静态初始化、GC、native int 或 64 位运算。

从仓库根的 x64 Developer PowerShell 独立复验

$src = 'tests/compat/typed_arithmetic'
$d = Join-Path $env:TEMP ("typed-i32-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $d
Copy-Item "$src/Program.cs","$src/Oracle.csproj" $d
dotnet build "$d/Oracle.csproj" -c Release -p:Platform=AnyCPU -p:NuGetAudit=false
dotnet "$d/bin/Release/net10.0/Oracle.dll" "$d/cases.txt"
cl /nologo /EHsc /std:c++17 /O2 /MD /W4 /WX /utf-8 /Isrc "$src/arithmetic_test.cpp" "/Fo$d\run.obj" "/Fe$d\run.exe"
& "$d/run.exe" "$d/cases.txt"

Wasm32 复验可接续使用以下命令。Node 只对受信任的本地测试启用 NODERAWFS。

$sdk='C:\Program Files\dotnet\packs\Microsoft.NET.Runtime.Emscripten.3.1.56'
$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT="$sdk.Sdk.win-x64\10.0.14\tools"
$env:DOTNET_EMSCRIPTEN_LLVM_ROOT="$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT\bin"
$env:EM_CACHE="$sdk.Cache.win-x64\10.0.14\tools\emscripten\cache"
$env:DOTNET_EMSCRIPTEN_NODE_JS=(Get-Command node).Source
$env:EMSDK_PYTHON="$sdk.Python.win-x64\10.0.14\tools\python.exe"
& "$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT\emscripten\em++.bat" -std=c++17 -Wall -Wextra -Werror -fexceptions -Isrc -O2 -g2 -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH "$src/arithmetic_test.cpp" -o "$d/typed.js" -sNODERAWFS=1
Push-Location $d
node typed.js cases.txt
Pop-Location

2026-12-18 作者自检

    Windows x64，.NET SDK 10.0.403，微软运行时 10.0.14。CMake 临时工程
    复用根配置函数构建本目录目标，MSVC 19.44 Release 与 Emscripten 3.1.56
    -O2 / Node v26.13.0 均通过 24 条一元和 44 条二元指令。
    每个操作数遍历 32 个边界值，二元使用笛卡尔积。两端均输出
    typed i32: 45824 rows, 2189 overflows, 128 zero divisors, 12 rejections
    Windows 生成 cases.txt 的 SHA-256
    6595cbac5d9ac64464826e9169626e8fa96049fd36a7110d5a0becac76ad58a3
    未生成 cases.txt 就启动的首次 Node 试跑报告 incomplete reference data (0 rows)，
    说明参照输入缺失会阻止通过。程序非零退出时保留生成输入与首错行。

从根构建及复验实际执行链

    以下 Windows x64 命令沿用上文的 $d 和 $src。compat_typed_arithmetic
    在 NOVACLR_COMPAT_TESTS 下独立启用。其余命令用于共享实现回归和实际
    计划执行。原始输入与参照由 tests/compat/aot/README.txt 的流程产生。
    plan_test.cpp 只链接 novaclr.lib，逐方法调用 typed::compile 和
    typed::execute。这样可以避免常规宿主为这些标量方法选择其他后端。

$b = "$d/scalar"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_AOT_TESTS=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build $b --target compat_typed_arithmetic execute_test compat_aot_test compat_integer -j 3
ctest --test-dir $b -R '^(execute_test|compat_aot_test|compat_integer|compat_typed_arithmetic)$' -V
$inputs = "$b/tests/compat/aot/inputs"
cl /nologo /EHsc /std:c++17 /O2 /MD /W4 /WX /utf-8 /Isrc "$src/plan_test.cpp" "/Fo$d\plan.obj" "/Fe$d\plan.exe" "$b/novaclr.lib"
& "$d/plan.exe" "$inputs/oracle/bin/Release/net10.0/Compatibility.dll" "$inputs/cases.txt"

    2026-12-18 MSVC Release 作者自检。首次 compat_integer 链接时尚缺
    typed::execute 定义，LNK2019。实现接入后重新编译并通过上述 4 个 CTest。
    原生计划对照的预期输出为 typed execute methods=50 rows=22134 faults=5410。
    其中 faults 来自微软运行时的异常参照，要求首错方法和异常全名一致。
    这里的 typed::execute 复验限于 Windows x64。Wasm32 只运行前述单头对照。
