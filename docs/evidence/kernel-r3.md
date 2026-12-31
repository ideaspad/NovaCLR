# R3 受信框架输入、内部地址与精确根复验

2026-12-30（UTC+8） · [REQ-069](../product/PRD.md) · [TASK-069](../tasks/TASKS.md) · [TEST-069](../development/acceptance.md) · [R3.1、R3.2](../tasks/055-single-kernel.md) · [K06、K07、G1](../development/kernel-validation.md)

**结论。** 本批 Windows x64 静态库从原始 DLL 执行 Interior。进入回收服务时，唯一根指向包含字段的数组，沿数组元素再到达节点。帧退出后两者均能回收。另用双引用值验证两处独立根和相邻的内部地址。以下分开记录外部 C11 行为、VM 内部计数和构造帧反例。R4 的分派与异常、R5 的框架方法另验。

## 1. 修订与前后对照

基础提交 `0368fc229ddc65b356ed3cb96ae0cfa1dd1f6567` 加 R3 未提交工作树。位宽修正重编 [managed_values.cpp](../../src/vm/managed_values.cpp)，新增 [managed_width](../../tests/kernel/vm/managed_width_test.cpp)。按 [R1 的生产输入摘要算法](kernel-r1.md)核对 [43 个生产翻译单元及其头](../../tests/kernel/dependencies/rules.py)，共 92 项，直接构建与隔离副本均为 `72450862414c8f4724de531206a7c900a686d030ae3a29c422df553029e81e1b`。仅检出基础提交不能复现。

| 本批输入和直接安装产物 | SHA-256 |
| --- | --- |
| api.h | `50a498318439b4d8ebdbd52326f7b7a8ceb3f90478306a1d3a440b628ef0e2e6` |
| Debug novaclr.lib | `d5bc5f92517b15637382277afb19aa6dea8b576b8fff0ad98fdae50993560edc` |
| Release novaclr.lib | `686cc140398e568d0dbd17b13c0404309be1623261a4f4a6640281a1136084ce` |
| KernelCases.dll | `8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3` |
| Novel.dll | `24c034019364c0e573d4923a504fd577af8e01a325525c95a1b96ed01a43c2fd` |

**先验证旧库拒绝的位置。** 每配置将同一个 [R3 消费对象](../../tests/kernel/compat/r3_consumer.c)分别链接到[原 R2 库](kernel-r2.md)与本批库。R2 请求 80 字节时返回 NCR_VERSION_MISMATCH，保留输出哨兵，再请求 72 字节成功。拒绝发生在表协商，尚未调用 Interior。R3 在 72 字节前缀后提供 load_framework，协商成功，空输入拒绝且映像输出未变。R0、R1、R3 三代客户端对 R0 至 R3 四代库每配置 12 组符合预期，见 compat/relink.json。

## 2. 复验命令

使用与 [R2](kernel-r2.md) 相同的 Windows x64 MSVC 14.52.37025 开发环境、PowerShell 7、CMake 4.5.2、Ninja 1.13.2、Python 3.11.9、SDK 10.0.403、C# 14 和 .NET 10.0.14。仓库根下运行。重链另需 out 下的 R0、R1 归档，`$r2sdk` 指向含 Debug、Release 两个安装前缀的目录。复验前确认 dotnet 对应指定 SDK。

```powershell
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('nova-r3-' + [guid]::NewGuid())
$dn = (Get-Command dotnet -CommandType Application).Source
$fx = Join-Path (Split-Path $dn -Parent) 'shared/Microsoft.NETCore.App/10.0.14'
./tests/kernel/reference/verify.ps1 -Dotnet dotnet -OutDir $work
$cases = "$work/original/KernelCases.dll"
$probe = "$work/Probe.dll"
foreach ($c in 'Debug','Release') {
    $b = "$work/$c"
    $p = "$work/install-$c"
    cmake -S . -B $b -G Ninja "-DCMAKE_BUILD_TYPE=$c" -DBUILD_TESTING=ON "-DNOVACLR_CASES=$cases" "-DNOVACLR_PROBE=$probe" "-DNOVACLR_FRAMEWORK_DIR=$fx"
    if ($LASTEXITCODE) { throw 'configure failed' }
    cmake --build $b
    if ($LASTEXITCODE) { throw 'build failed' }
    ctest --test-dir $b --no-tests=error --output-on-failure
    if ($LASTEXITCODE) { throw 'CTest failed' }
    cmake --install $b --prefix $p
    if ($LASTEXITCODE) { throw 'install failed' }
    python -B tests/kernel/compat/relink.py --config $c --r2 "$r2sdk/$c" --r3 $p --out "$work/compat-$c"
    if ($LASTEXITCODE) { throw 'relink failed' }
    ./tests/kernel/framework/run.ps1 -Prefix $p -Cases $cases -Configuration $c -Stage R4 -Dotnet dotnet -OutDir "$work/framework-$c"
    ./tests/kernel/novel/run.ps1 -Prefix $p -Configuration $c -Case R3 -Dotnet dotnet -OutDir "$work/novel-$c"
}
python -B tests/kernel/verify_install.py --toolchain msvc --cases $cases --probe $probe --framework-dir $fx --out "$work/isolated"
if ($LASTEXITCODE) { throw 'isolated verification failed' }
```

**证据层级。** 位宽修正后的 fix-build、fix-test 和两份 Testing/Temporary/LastTest.log 对应 Debug、Release 各 42/42。accept-width 两配置下的安装驱动实际用 `-Stage R4`，包含 R3 的 Interior，另以 `-Case R3` 单验新 DLL。检查 commands.jsonl 的退出码、超时标志、输入摘要、stdout 与 stderr。微软进程只提供独立期望值。隔离驱动 iso3w.log 记录无外部输入时 20 项，传入原件和框架后两配置各 42 项，移位安装消费均通过。每库 43 个生产对象，C 入口只有 ncr_query。配置错配、不可用扩展和八项依赖负例均被拒绝，恢复后消费通过。该轮属于集成者隔离复跑，未验证无先验上下文的独立接手。

## 3. 公开边界与新输入

[受信清单](../../src/loader/framework_input.cpp)按大小、整份 SHA-256、程序集身份和目标核验指定实现包。Windows 使用系统 bcrypt.lib。外部 [C11 驱动](../../tests/kernel/framework/framework.c)显式加载 System.Private.CoreLib、System.Runtime、System.Collections，三者的完整摘要见清单及 framework/hashes.csv。System.Console 另用于输入测试。引导测试覆盖身份、延迟类型初始化、异常种子和空串身份。登记成功不保证该包中所有方法可执行。

- 两种装载次序均先拒绝用户 DLL 冒充框架、普通加载 CoreLib、引用包及改动一字节的 Runtime，状态均为 8。随后正确登记成功，重复 Runtime 返回 6。封闭后 Interior(37) 返回 37，额外断言 Interior(Int32.MinValue) 返回原值。
- [独立样本](../../tests/kernel/novel/Novel.cs)与微软进程逐行对照。Spacing 在步长 24、字段偏移 16 和 4 下，输入 8、−3 得 91、−30。Nested 沿第三个数组元素两级字段传递 ref 并回收，输入 12、−3 得 31、1。Snapshot 复制结构后修改原值和共享节点、清空原引用并回收，输入 8、−3 得 61、50。这里可观察值复制与引用共享，根数由下节另测。

## 4. 根、回收与失败位置

1. **真实调用。** [计划检查](../../tests/kernel/ir/managed_plan_test.cpp)记录两个构造器、Collect 和 _Collect 两个方法体、一个字段取址和一处最终服务。[执行驱动](../../tests/kernel/vm/managed_driver_test.cpp)核对实际进入。两配置的 Interior(37) 和 Interior(−9) 均返回原值，峰值深度 4、39 步、一次显式回收，额外压力回收分别为 0 和 18 次。显式回收报告 1 根、标记 2 个对象，退帧后再收集为 0 根、释放 2 个对象。预算改成 2 时已分配，停在映像 0 的入口 IL_0006，LimitExceeded、2 步、域故障、未进入异常处理器。
2. **唯一内部地址。** [帧级夹具](../../tests/kernel/vm/managed_heap_test.cpp)让被调帧接收数组第二个元素的字段地址，清掉数组与节点的直引及调用方借用。另把垃圾对象地址按整数存槽。此时 1 根保住数组，扫描两处引用并标记数组和节点，释放伪装成整数的垃圾对象，仍能读出 37。经别名替换后旧节点释放。退帧后回收数组和新节点，存活字节为零，旧借用再读报 StaleHandle。
3. **相邻两根。** 位宽测试按目标引用宽度 p 设置引用偏移 0 和 p，独立于 8 字节执行槽。复制内联值后清原槽和源元素，保留两根、标记两对象，源数组回收。错位宽布局被拒绝。再把值复制到新数组，仅保留指向第二个引用的内部地址及其相邻整数，1 根保住 3 个对象，整数仍为 0x12345678。清第二个引用释放 1 个，清借用再释放 2 个。两份 Windows 日志均为 `reference=8 slot=8`。

**边界。** 以上根数来自测试驱动，公开表不提供根枚举。压力回收总数不能证明每个暂停点都已单独注入。没有据此验证任意原生回调、并发或移动收集、全部 BCL、跨补丁兼容和性能目标。目标宽度为 4 时的实际执行需另取对应平台记录。

**真实错补丁反例。** 从[微软发布记录](https://builds.dotnet.microsoft.com/dotnet/release-metadata/10.0/releases.json)的 10.0.13 项取 Windows x64 Runtime ZIP，核实整包 SHA-512 为 `2b98792ce86adc50899764ad2e4d21bd25cfda5432eeb0b4dfe7944f3ea049f9e0570a8f4aee92314d97cdb5f8b7be1363d501fc5012e680371e607af648ef40`。仅解出三个 DLL 并作为数据交给同一 [C11 消费者](../../tests/kernel/framework/framework.c)。以下 `$other` 指向解压后的 shared/Microsoft.NETCore.App/10.0.13。额外参数替换常规运行中的引用件负例，保留原 10.0.14 登记、变异、重复和调用检查。

```powershell
foreach ($c in 'Debug','Release') {
    Push-Location "$work/framework-$c"
    try {
        foreach ($order in 'forward','reverse') {
            foreach ($name in 'System.Runtime','System.Private.CoreLib','System.Collections') {
                ./framework.exe R3 $order "$other/$name.dll"
                if ($LASTEXITCODE) { throw "wrong-patch control failed in $c $order $name" }
            }
        }
    } finally { Pop-Location }
}
```

R3 各配置六个新进程均在装载阶段以 8 拒绝，零步、无效果、输出哨兵不改。同一上下文随后装载正常，Interior(37) 与 Interior(Int32.MinValue) 都返回输入值。相同检验在 R4 以 R4 参数另跑 12 次，附带 Unwind 两项也成功。公开前缀没有原生回调注册路径，不能授予缺根协议的回调。原生回调在引入时另需核验失效协议与撤根。

## 5. 独立包与跨目标记录

本地开发包 `NovaCLR-R3-win-x64-msvc.zip` 的 SHA-256 为 `9f52c1d09f2deb410eb42d1b6abb39cfe18a6f86207790e3866cbbcbbd16401b`。211 个成员中包含 194 个可重建来源。R3-SHA256SUMS.txt 的 SHA-256 为 `62a9a24c7e9e951213c1b9b240646e7944ab1804f00168491922e6c38bf74ba0`。本地包可能带构建路径，没有分发。对同一批字节重复打包完全一致，未要求重新编译后库文件逐字节相同。独立解包后核对两份清单、8 项包装反证、两个 C11 消费者和独立重建，默认测试 20 项，带实物 42 项。按包内说明运行 [打包工具](../../tests/kernel/release/pack.py)。归档没有附带微软 DLL。

Windows 主机以 Emscripten 3.1.56、Release、C++17、Wasm 例外支持、可增长内存独立构建。Node 26.15.1、Chrome 159.0.8154.113 和 Edge 159.0.4402.78 使用相同输入。以第 2 节的输入变量和本机工具目录复跑，`$packs` 为 Microsoft.NET.Runtime.Emscripten.3.1.56 的 Sdk、Python 和 Cache 三件 10.0.16 工具包所在父目录。`$chrome` 和 `$edge` 分别指向实际浏览器可执行文件。

```powershell
python -B tests/kernel/targets/verify_wasm.py --dotnet $dn --packs $packs --cases $cases --probe $probe --browser $chrome --browser $edge --negative-fx $fx --out "$work/wasm"
if ($LASTEXITCODE) { throw 'Wasm runtime failed' }
python -B tests/kernel/targets/verify_wasm_objects.py --packs $packs --fx $fx --cases $cases --browser $chrome --browser $edge --out "$work/objects"
if ($LASTEXITCODE) { throw 'Wasm object test failed' }
```

43 个编译单元匹配。运行模块摘要 `09893455b6a5d5b259487423c49d599b1cb17201b22c8a854bd7c15381cd0a56`。三宿主的 R3 表 44 字节，框架装载在偏移 40。Statics 产生 112、324，重建后 112。内存从 16,908,288 增至 20,316,160 字节，旧视图失效。提交三件 Windows 框架均在 Load 拒绝，零步无效果，原哨兵不变，之后 Clamp(19) 仍返回 10。另构建的八个单元用真实 4 字节引用和 8 字节对齐验证唯一根、别名、伪地址与撤根。没有把这些结果记作浏览器托管框架可用。

[微软 VMR 源码](https://github.com/dotnet/dotnet/tree/v10.0.14/src/runtime)在 browser、wasm、CoreCLR、Release 参数下另产出三个 10.0.14-dev 实验输入。即使名称相同，它们也不满足 [ADR-0008](../adr/0008-bcl-il.md) 的生产包来源要求。单独在 Node 交给上述表均拒绝，重建实验不作为正式门禁前置。
