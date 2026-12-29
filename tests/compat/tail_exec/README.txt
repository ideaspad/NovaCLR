TASK-051 · 静态方法尾调用

范围
TailOracle.csproj 在 .NET 10 中用 System.Reflection.Metadata 生成标准
TailExec.dll 与 TailInvalid.dll。前者有 25 个同模块静态方法，逐一核对
MethodDef 令牌和原始 IL，再通过 .NET 委托执行并用独立算式校验结果。
后者另有 8 个故意损坏的入口，只交给 NovaCLR 拒绝。C11 程序仅包含
公开 novaclr.h，按程序集句柄解析方法，重放 .NET 结果，检查诊断和恢复。
不借助参考运行时执行 NovaCLR 调用。两次调用过程分属独立进程。

复验
在仓库根的 MSVC x64 Developer PowerShell 运行。使用 .NET 10 SDK、
Python 3.11 以上、CMake、Ninja。建议在源码稳定后创建新目录。

$work = Join-Path $env:TEMP ("NovaCLR-tail-" + [guid]::NewGuid().ToString("N"))
cmake -S . -B "$work/native" -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
if ($LASTEXITCODE) { throw "configure failed" }
cmake --build "$work/native" --target compat_tail_exec -j1
if ($LASTEXITCODE) { throw "build failed" }
ctest --test-dir "$work/native" -R "^compat_tail_exec$" --output-on-failure -j1
if ($LASTEXITCODE) { throw "tail test failed" }

单独保存两份 DLL 和 reference.tsv 以复查
python -B tests/compat/tail_exec/verify.py --native "$work/native/tests/compat/tail_exec/compat_tail_exec.exe" --output "$work/replay"
if ($LASTEXITCODE) { throw "tail replay failed" }

只需生成夹具时用 --output 指向新目录并省略 --native。此时仅生成
.NET 参照，不产生 NovaCLR 证据。正常 CTest 会使用独立临时目录。

判定
Countdown 与 Plain 在 IL_0000 都有 ldnull、pop，确保走带类型解释器。
两者的差异仅为自身令牌与递归调用上的 tail.。入口算第 1 层，默认深度
64。普通递归 n=63 正常返回，n=64 在 Plain 的 IL_000D 尝试进入第
65 层，必须以状态 7 拒绝并保持输出不变。尾递归 n=64、4096 与 90908
均应按 .NET 返回值成功。整数累加会跨过有符号 32 位上界。

src/interp/execute.h 的默认预算为每次调用 1000000 条指令。每轮非零
Countdown 运行 11 条，tail. call 按一条计，原帧的 ret 不再执行。终止轮
运行 6 条。n=90908 消耗 999994，n=90909 进入终止轮时只剩 1 条，
在 IL_0001 报预算耗尽。三行批处理第二、三行同时越界时应报告 row=1，
任何行均不得改写输出。改正后重试，前两行各消耗 999994，必须逐行恢复。

MutualA 和 MutualB 分别加 1 与 3 后跳到对方。奇数轮会产生不同结果。
Forward 交换参数，Narrow 从双参数切换到单参数目标，VoidDriver 常规调用
返回 void 的 VoidLoop，后者尾递归。目标除零必须归因 Divide 的 IL_0002
与 VoidLoop 的 IL_0005，状态 6 且原输出不变。

SharedRet 的一条分支直接到尾调用后的 ret。两条路径均由 .NET 运行，
NovaCLR 对跳转路径单独验证返回栈，在真正执行尾调用时替换帧。
TailInvalid.dll 的多余栈值、调用与 ret 间插入 nop、跳入前缀后的调用、
返回类型错配和间接签名错配都必须取得状态 3、准确的令牌与 IL 位置。后续继续使用同一
上下文执行批次。此组不证明泛型、实例、异常区或非托管尾调用的执行能力。

宽数值参数和返回值
WideLoop 与 WidePlain 接受 Int32 和 Int64，返回 Int64。每轮向第二个参数
加 2^32 + 3。驱动方法把有符号 Int32 扩展到 Int64，最后取高 32 位，能检出
截断和错误的符号扩展。ToHighWord 则从两个 Int32 参数切换到仅一个 Int64
参数的尾调用目标。DoubleLoop 和 SingleLoop 分别加 1.5 与 0.5，覆盖超过
Single 精确整数范围的 Double 输入和 Single 半个末位单位的舍入。

WideDepth 的驱动方法占一层，WidePlain 的 n=62 占满 64 层。n=63 在
WidePlain 的 IL_0015 进入下一层前拒绝。WideDriver 调用 WideLoop 前后各
执行 4 条指令（含 call 和 ret），总开销为 14 + 11n。n=90907 通过。
n=90908 在 WideDriver 的 IL_000B、n=90909 在 WideLoop 的 IL_000B
耗尽预算。三行批次再核对首错、全量输出保护和预算恢复。

IndirectWideLoop 在每轮调用前另执行 ldftn，总开销为 14 + 12n。
n=83332 消耗 999998 条，n=83333 进入最后一轮时在 IL_0000 耗尽预算。
新增三种非法入口分别把 Double 传给 Int64 形参、把 Int64 交给 Int32 返回槽，
以及用 UInt64 间接签名调用 Int64 形参。最后一例要求原始签名字节不同也拒绝。
完整夹具共 59 条参照结果，其中 53 条正常、6 条应触发 NovaCLR 资源上限，
另测 3 个目标异常、8 个非法入口和两组批次失败恢复。

2026-12-18 首轮作者自检，以下摘要对应原始 11 方法夹具
基于 3b234c8 的开发工作区，Windows x64、MSVC 19.44、Ninja Release、
SDK 10.0.403、运行时 10.0.14。首次独立构建遇到并行修改中的
Storage.read_bits 与 write_bits 尚未声明，报 C2039。接口同步后串行
重建目标，CTest compat_tail_exec 通过 1/1。20 条 .NET 正常结果中，
NovaCLR 匹配 16 条，2 条触发资源上限，2 条 SharedRet 合法但暂不支持。
另有 2 条除零结果与错误位置、4 条非法 IL、失败批次和恢复检查均通过。
用 --output 重建后，两份 DLL 与 reference.tsv 均与首次生成的字节一致。

TailExec.dll SHA-256
26DC0B1232E66E9358CC7D76BD609B9FC38B3FF94E367A419DF47580BCF07C6B
TailInvalid.dll SHA-256
AAF2086EEA69291676FEFE37B4FA1C88C1B99BBE71A3DEF092228205D082D0E2

2026-12-18 共享 ret 与静态间接尾调用

第二次扩展先以新消费者重放旧库，SharedRet(13,0) 预期 13，实得状态 5，
位置 0x0600000B IL_0005。保留跳转目标，普通控制流仍校验合流栈和返回值。
IndirectLoop 通过 ldftn 加载同一模块静态方法，再以 tail. calli 进入下一帧。
验证器将 StandAloneSig 原始字节与 MethodDef 比对。非托管指针不参与执行。
本轮使用上文 CTest 入口通过，26 条 .NET 返回中 24 条相符，2 条触发预期的
资源上限。包括间接尾递归 65536 次、三次目标除零及五个非法方法拒绝。
IndirectMismatch 在 0x06000012 IL_0008 以状态 3 拒绝。批次首错和恢复通过。

TailExec.dll SHA-256
35688d1a2843c6f5ae4a956de3701887c9198ea33bc9365d662f6b507e193d26
TailInvalid.dll SHA-256
b165d5f1f2d22910c3ccbf2f6155b4e9f7d9d7260ce738bd2f2afc5ee7282023
