TASK-008 引用方法在 Wasm32 上的独立验证

环境与输入

    使用仓库根目录、x64 Developer PowerShell、Python 3.11+、.NET 10 SDK、
    CMake、Node 和 Emscripten。仅接受本地可信输入。Node 使用 NODERAWFS
    直接读取传入的绝对路径，测试程序有本机文件权限。生成物留在独立目录，
    不向 Wasm 嵌入或随仓库分发 CoreLib。

    原生输入为 Microsoft.NETCore.App 10.0.10 win-x64 System.Private.CoreLib.dll。
    Wasm32 输入为微软 dotnet-experimental 的
    runtime.browser-wasm.Microsoft.DotNet.ILCompiler.LLVM 10.0.0-rc.1.26357.1
    所含 runtimes/browser-wasm/native-hidden/System.Private.CoreLib.dll，
    SHA-256 5788ef75682375c2b0aae3bd0e6377086085d4d0ca385e72d0f3b7fb4ac8b1ee。
    这是 NativeAOT 实验包，只使用匹配目标的实现程序集。未使用 Mono，
    没有执行包内编译器或参考 VM。不能据此认定正式版、其他补丁或浏览器通过。

复验

    $b = Join-Path $env:TEMP ("refs-wasm-" + [guid]::NewGuid())
    cmake -S . -B $b -G "Visual Studio 17 2022" -A x64 -DNOVACLR_CORELIB_TESTS=ON -DNOVACLR_AOT_REFS=ON
    cmake --build $b --config Release --target aot_refs_test
    ctest --test-dir $b -C Release -R "^aot_refs_" -V
    $r = Join-Path $b "tests/aot/refs"
    $native = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll"
    $wasm = "已解包的 Wasm32 System.Private.CoreLib.dll 的绝对路径"
    python -B tests/aot/refs/wasm.py "$r/Release/novaclr_refc.exe" "$r/fixture/bin/Release/net10.0/Arrays.dll" $native "$b/wasm" --wasm32 $wasm --packs "$env:ProgramFiles/dotnet/packs"

    各步骤应返回 0。使用 --packs 时通过 .NET SDK 的 Emscripten 3.1.56
    Sdk、Cache 和 Python 三项 win-x64 包编译，工具包版本默认 10.0.14。
    省略 --packs 时需要 PATH 中的 em++ 和 wasm-dis。输出目录必须全新。
    省略 --wasm32 时只运行 x64 拒绝路径，不能将该模式当作目标执行通过。

覆盖与停止条件

    先用 x64 库生成本机包，再确认同一库无法用于 Wasm32 生成。
    将原生生成源码用 em++ 重编到 reject.wasm，在 Node 中拒绝激活 x64 库，
    并要求 64 位包在业务入口前报 5，零次进入、零条指令、无堆对象和帧。
    随后指定真正的目标输入，原生 novaclr_refc 用 prepare_wasm32 离线核验，
    只读元数据和语义计划。执行时要求在目标位宽 activate 成功。
    引用制品协议 v2 绑定完整输入摘要、目标位宽、CoreLib 摘要、入口和根图，
    v1 源文件必须清理并重新生成。

    count 为 -O0 -fno-inline，final 为 -O2，均开启 -g2 -fexceptions。
    对照同一 DLL 的语义解释执行。检查三帧调用、数组读写与越界、
    唯一内部引用根存活、逐指令预算失败、帧平衡及失配拒绝。保存
    生成的源码、JS、Wasm 和 WAT。脚本核对计数版三项方法签名及帧构造，
    优化版检查保留符号或合并后的方法标识。两版都检查根图发布、内部
    引用登记和回收调用。引用方法间生成直接调用，不验证稳定槽或 DHE
    复用。任何一项失败均返回非零。文件大小包括测试宿主和符号。

2026-12-18 作者自检

    Windows x64、MSVC 19.44 Release 与 .NET SDK 10.0.403，原生 CTest
    2/2 通过。Arrays.dll 的 SHA-256 为
    c6fd762f2cdeac4fa44262a8c16bfa105deb76f73bb44908b8c750f672a5612d。
    Emscripten 3.1.56，Node 26.13.0，生成与运行都拒绝 x64 目标混用。
    对上述实验版 Wasm32 输入，两版均实际进入三层逻辑帧，成功调用在
    23 个指令边界回收，4 次只剩求值临时根，1 次只剩内部引用根。逐项
    检查 23 个预算截断点，另测 -1、2、INT32_MAX 越界。帧深及再次
    回收后的存活数均为 0。只覆盖直线调用，不含静态初始化和 EH 处理区。

    count.wasm  2408107 字节
    23ac53b00d25092d84aa626aba98d949f10da31440f3ff08527ecb7ac8baa1bc
    final.wasm   446856 字节
    03978d0da5dcfd8f969980022aeadb8330e34837447917063b92aa7337884147

    计数版保留三项 (i32,i32,i32) -> i32 方法符号，分别接收状态、实参和
    调用者帧指针。优化版 WAT 未保留单独的 method_* 符号，三个方法标识
    都在 invoke_generated 内，不能将三个逻辑帧当成三次独立机器调用。
    Frame::step、Frame::publish 和 gc::Frame::set_byref 仍可在优化版追踪。
