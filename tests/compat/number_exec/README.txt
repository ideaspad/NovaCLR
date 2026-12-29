TASK-034 / TASK-051 · 宽整数和浮点的带类型执行

设计
    在 vm/typed/numbers 中按已验证的 Kind 调用标量、宽整数或浮点运算。
    I32 和 F32 使用低 32 位，高半部必须为零。I64 与 F64 传递完整位模式。
    整数二元操作要求同宽，移位量固定 I32。两种浮点宽度相遇时先提升至 F64。
    比较和条件分支判断返回 I32，原始 IL 偏移、预算和跳转由执行器管理。
    区分非法操作数、未支持指令、运行时异常。StorageError 沿现有执行器传播。

验证
    从 C# 14 编译独立 net10.0 类库。公开入口只有 int(int,int) 签名，
    使用较宽的中间结果验证乘除、量化、环绕、舍入、分支和溢出。
    微软运行时单独执行并导出值或异常。C11 消费端只链接公开 ABI，
    从原始 DLL 加载、解析并调用，对异常检查状态、诊断和未提交的输出。

    数值入口见 src/vm/typed/numbers.h。常量使用原始位模式，算术和分支按
    原始 IL 操作码分发。conv.r.un 把整数位模式视为无符号，并返回 F64。
    转成 native int 时按本机指针宽度落到 I32 或 I64。适配层用 3 拒绝
    非法宽度、类型和操作数组合，用 5 拒绝未实现指令。托管异常为 6。
    公开调用保留异常全名、最初出错的方法和 IL 位置，批量调用还应有行号。

输入与断言
    Numbers.dll 中有 31 个公开入口。19 个 int 边界值的笛卡尔积用于各入口。
    私有方法还会传入、返回 I64、F32 和 F64，覆盖定点乘法、折扣、插值、
    汇率换算、位打包、饱和边界、NaN 无序比较和区分正负零。
    参照先遍历真实方法体的指令边界，验证 26 个关键操作码确实出现。
    数值异常值与类型来自微软运行时。异常位置依据原始 IL 的唯一受检操作
    或唯一整数除余指令确定，不采信 JIT 栈的指令偏移。每行依次记录方法、
    左右输入、返回值、失败位置和异常名。成功行的偏移为 -1，异常栏为 -。
    失败行的返回值没有语义，C11 端要求结果哨兵保持原值。

    C# 未直接提供 ckfinite 运算符。Program.cs 核对 NarrowRatio 的完整
    tiny 方法体，将副本 IL_0005 的 conv.r4 换成同宽 ckfinite 得到 Finite.dll，
    再由 .NET 10 从该副本实际计算独立参照。另一副本 Invalid.dll 将该位置
    换成只允许整数输入的 conv.r.un。C11 端要求在 IL_0005 返回状态 3，
    说明输入应为整数。非法副本仅作 NovaCLR 验证器负例。

    每个方法重复一组成功输入做两行批次。已有成功样本后遇到失败样本，
    再构造首行成功而第二行失败的批次，检查 row=1 以及两项结果均未写入。
    额外的适配层测试校验混合精度、宽度、分支真值和 16 个错误路径。

静态字段与跨调用状态
    Ledger.cs 覆盖 static long、ulong、float、double 和在类型初始化器中
    赋值的 static readonly long。Set 和 Apply 写入，Read 通过另一个公开方法
    读取整数上下半部、浮点量化值、负零和 NaN 判断。脚本在同一加载映像中
    交替使用单次和批量调用。ledger.txt 每段第一行依次为方法名、行数、
    首次异常行和 IL 偏移，随后每行给出两个参数及期望值。

    Apply 在写入所有字段后才做整数除法。第二行除零时应保留此前已发生的
    字段写入，包括第二行写入，第三行不执行，所有输出哨兵保持原值。
    单行除零也要保留已经写入的字段。之后的 Read 逐项对照独立 .NET 10
    参照状态。Ledger.Address 用 ldsflda 取 balance 的托管地址。先执行
    单次修改，再执行三行批次，最后调用 Read 逐项核对所有字段。
    同一上下文加载两次原始映像，再销毁并创建新上下文重放，三次均须从
    同一初始化状态开始。静态字段按映像区分，不共享进程全局状态。

    字段签名将 I8/U8、R4、R8 投影到 I64、F32、F64。静态字段地址保留
    FieldDef 和所属映像。实例布局另见 wide_struct。签名测试对 Shapes.dll
    的静态字段核对身份与类型，再在独立副本中清除 static 标志并要求拒绝。
    IsVolatile modreq 只接受静态 I4 上的精确 System.Runtime 类型身份。
    volatile. 前缀行为另见 tests/compat/volatile_exec/README.txt。

从仓库根的 Windows x64 Developer PowerShell 复验

$d = Join-Path $env:TEMP ("numbers-" + [guid]::NewGuid())
cmake -S . -B "$d/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
cmake --build "$d/build" --target compat_number_exec compat_number_adapter compat_typed_shapes compat_typed_signatures -j 2
ctest --test-dir "$d/build" -R '^(compat_number_|compat_typed_shapes$|compat_typed_signatures$)' -V

    构建和测试均须退出 0。原始数据在 build/tests/compat/number_exec/inputs。
    失败时保留目录和最早一行差异。仅复验 Wasm32 适配层时接续以下命令。

$sdk='C:\Program Files\dotnet\packs\Microsoft.NET.Runtime.Emscripten.3.1.56'
$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT="$sdk.Sdk.win-x64\10.0.14\tools"
$env:DOTNET_EMSCRIPTEN_LLVM_ROOT="$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT\bin"
$env:EM_CACHE="$sdk.Cache.win-x64\10.0.14\tools\emscripten\cache"
$env:DOTNET_EMSCRIPTEN_NODE_JS=(Get-Command node).Source
$env:EMSDK_PYTHON="$sdk.Python.win-x64\10.0.14\tools\python.exe"
& "$env:DOTNET_EMSCRIPTEN_BINARYEN_ROOT\emscripten\em++.bat" -std=c++17 -Wall -Wextra -Werror -fexceptions -Isrc -O2 -g2 -sENVIRONMENT=node -sALLOW_MEMORY_GROWTH src/vm/typed/numbers.cpp src/vm/numerics/wide.cpp tests/compat/number_exec/adapter_test.cpp -o "$d/adapter.js"
node "$d/adapter.js"

2026-12-18 作者自检
    基线 3b234c8 与本轮工作树改动。此前的静态库在第 1 行 FixedPoint
    0x06000004 IL_0001 返回 5，unsupported IL opcode。首版参照曾将浮点除法和
    多步 checked 都当作独立失败点。已分开计数并缩小受检范围。
    .NET SDK 10.0.403、.NET 10.0.14、C# 14、MSVC 19.44 Release。
    Numbers.dll 的 C11 调用结果
    methods=31 rows=11191 faults=1201 batches=31 failed_batches=13
    Finite.dll 的 C11 调用结果
    methods=1 rows=361 faults=19 batches=1 failed_batches=1
    Invalid.dll 拒绝通过。Emscripten 3.1.56 -O2、Node v26.13.0 仅测适配层。
    Windows 参照 SHA-256
    cases.txt   827b51b0b66b3b7c017e72599bbffa670a4cf65d85880326ac1de9cd9a68afcf
    finite.txt  5e38be8ade24dfdbe9ead00c0cf64a4fc1317c60d3684b96359347bd9efdcf5f
    追加 Ledger 后，在新目录重新构建并运行签名、类型形状和 5 个 compat_number_
    测试。三份映像各输出 ledger calls=18 batches=12 faults=2 address rejected。
    另计的取址拒绝为 Ledger.Address IL_0000 状态 5，返回值保持原哨兵。
    ledger.txt SHA-256
    541e3f59dcc687637e220bb6669db252e3fd8ceed6bef1131f2ff0e546b48c8e
    本次带 Ledger 的 Numbers.dll SHA-256
    43f2305bc3f80ad22c454155d22d692d341ea9fe00817836a5ea999705c7f60e
    编译目录会影响 DLL 摘要。未验证公开浮点或宽整数签名、宽数值实例字段、
    完整 native int 类型系统、AOT、浏览器或 Wasm32 上的 DLL 调用。
