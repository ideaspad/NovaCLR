# R2 直接调用、闭合静态字段与跨库失败复验

2026-12-30（UTC+8） · [REQ-068](../product/PRD.md) · [TASK-068](../tasks/TASKS.md) · [TEST-068](../development/acceptance.md) · [R2.1、R2.2](../tasks/055-single-kernel.md) · [K04 与分阶段验收](../development/kernel-validation.md)

**结论与范围。** 在本次单内核候选中，外部 C11 宿主可先加载多个 DLL，在同一上下文中执行受支持的静态直接调用、有限递归和静态初始化。两套泛型静态计数相互独立，驱逐执行码保留状态，关闭后重建归零。跨库失败快照能同时指明请求入口与实际失败位置。公开入口仍为 R1 的 i32 形状。只记录下列输入，不据此判断所有泛型、类型初始化或完整 BCL 可用。

## 1. 修订、环境与首个失败

基础修订 `0368fc229ddc65b356ed3cb96ae0cfa1dd1f6567` 加 R2 未提交工作树。使用本批源文件和安装包，单独检出该提交不能复现。按 [R1 第 1 节](kernel-r1.md)的路径与文件摘要算法，对本批 [production_files()](../../tests/kernel/dependencies/rules.py) 的 41 个条目核对，得到 `f702411f3b259010606b0c60d43a837d8271e3810a8a23771c0c37c10d61f83f`。直接构建与两份隔离源树一致。后续修订的额外能力须独立复验。

**归档身份。** 未发布的 NovaCLR-R2-win-x64-msvc.zip 的 SHA-256 为 `2e356b00b19b789ea15a822209c48182892e2d40adf96432960ea7fdd00d0f73`，R2-SHA256SUMS.txt 为 `bd67885244858f4d6d2b94746cffdc07c1088e71a7fd674fdf032ccbc8adf031`。逐一读取压缩包中的字节核对，sources 下 103/103 项与清单一致，归档两库与下表一致。工作树进入后续阶段后可在解压后的 sources 中重建 R2。R1 旧库和独立生成函数需另取。

Windows x64、PowerShell 7、MSVC 工具集 14.52.37025、CMake 4.5.2、Ninja 1.13.2、Python 3.11.9、SDK 10.0.403、.NET 运行包和引用包 10.0.14。使用 C11 与 C++17，/W4 /WX /utf-8。C# 14 原件为[独立参照脚本](../../tests/kernel/reference/verify.ps1)生成的 [KernelCases.dll 和 Probe.dll](kernel-contracts.md)，两份 SHA-256 在驱动中逐一核对。

**先给 R1 旧库同一输入。** 在第 2 节原件就绪后，用 [R1 归档](kernel-r1.md)的 Release 头库代入 `$r1Release` 复现。此命令应单独运行，预期失败。

```powershell
./tests/kernel/calls/run.ps1 -Prefix $r1Release -Configuration Release -Cases $cases -Probe $probe -OutDir "$work/r1-before"
```

旧库依次加载 Calls、Provider、KernelCases、Probe 成功。direct 进程退出 1，未超时。direct.stderr 的首错为 Statics，MethodDef 06000004，IL_0002，Unsupported，准备阶段，0 步、0 效果。运行库尚可继续。R2 对照在相同公开表、同一 DLL 上首次返回 112。

| 本批直接构建或调用驱动输入 | SHA-256 |
| --- | --- |
| api.h，与 R1 相同 | `e792175c3672e860ba940721a18ea150b23f296783a30588c879fc40a683b000` |
| Debug novaclr.lib | `52646cd8195d87a8ba0d7149827e27adf4b7960a41467bfe7bea8b4c922bda51` |
| Release novaclr.lib | `b22a5dfe5a66cd1ab37458d92ab8c59e8ff5a3f92d45ca3bb0618f1c8b348758` |
| [Calls.dll](../../tests/kernel/calls/Calls.cs) | `f8e111821fbd452fdf41fd7617db4540e3b5cb05d737755612df4401c6de5e7c` |
| [Provider.dll](../../tests/kernel/calls/Provider.cs) 正常版本 | `83ba4652fb002aef8f0ddcc34a77c1bcbd797ba20024928b9e458e18c24af1a9` |
| [最终 C11 调用者](../../tests/kernel/calls/calls.c)，含跨库首错断言 | `c0ebecc05548443147a1be7844ec930545f892a65c68b56e2997fcb895191036` |

## 2. 从原件到独立安装调用

在已配置 x64 MSVC 的 PowerShell 7 中从本批仓库根运行。dotnet 指向指定 SDK，输出目录不得已存在。所有正常命令预期退出 0。先按日志核对安装树、输入和结果，再核对负例与恢复。

```powershell
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('nova-r2-' + [guid]::NewGuid())
./tests/kernel/reference/verify.ps1 -Dotnet dotnet -OutDir $work
$cases = "$work/original/KernelCases.dll"
$probe = "$work/Probe.dll"
foreach ($config in @('Debug', 'Release')) {
    $build = "$work/$config"
    $prefix = "$work/install-$config"
    cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$config" -DBUILD_TESTING=ON "-DNOVACLR_CASES=$cases" "-DNOVACLR_PROBE=$probe"
    if ($LASTEXITCODE) { throw 'configure failed' }
    cmake --build $build
    if ($LASTEXITCODE) { throw 'build failed' }
    ctest --test-dir $build --no-tests=error --output-on-failure
    if ($LASTEXITCODE) { throw 'CTest failed' }
    cmake --install $build --prefix $prefix
    if ($LASTEXITCODE) { throw 'install failed' }
    ./tests/kernel/scalar/run.ps1 -Prefix $prefix -Configuration $config -Cases $cases -Probe $probe -OutDir "$work/scalar-$config-final"
    ./tests/kernel/calls/run.ps1 -Prefix $prefix -Configuration $config -Cases $cases -Probe $probe -OutDir "$work/calls-$config-final"
    ./tests/kernel/types/run.ps1 -Prefix $prefix -Configuration $config -Cases $cases -Probe $probe -Dotnet dotnet -OutDir "$work/types-$config"
}
python -B tests/kernel/verify_install.py --toolchain msvc --cases $cases --probe $probe --out "$work/isolated"
if ($LASTEXITCODE) { throw 'isolated verification failed' }
```

**集成自检。** 两配置各 19/19。原 13 项外新增 stack、static、instantiation、plan、driver、cache。原 [R1 标量调用](../../tests/kernel/scalar/run.ps1)两种装载次序仍各 15 项匹配，输出摘要保持 R1 记录值。另按 [R1 兼容测试](../../tests/kernel/compat/verify.py)在每个配置用原 R0 头库作 `--r0`，本次安装前缀作 `--r1`，四种组合通过。此参数名代表扩展表客户端，本次实际新库为上表 R2 库。

**隔离与交叉复核。** 集成者和参与编写缓存测试的复核者分别在两处新目录运行[隔离驱动](../../tests/kernel/verify_install.py)。默认无 DLL 时各 11 项，显式传入两份原件时 Debug、Release 各 19 项，移位安装后外部消费各 1/1。每库 19 个生产对象，外部 C 链接入口仅 ncr_query。错误配置、不可用扩展拒绝。八个依赖负例命中，包括准备层读取 VM 静态区、元数据层间接包含解释器、消费方私有头或多余路径、额外 C 符号、离线对象、接口和传递工具库，恢复后通过。复核者另在独立构建目录重跑 cache、faults 及两配置 calls 差分。复核者参与了原测试开发，未达到无先验上下文的独立接手。

## 3. 三条正常路径和状态寿命

[调用驱动](../../tests/kernel/calls/run.ps1)先编译并运行[微软参照](../../tests/kernel/calls/Oracle.cs)，包含独立进程的 fresh 结果。随后构造限制与拒绝变体，编译只依赖安装头库的 C11 进程。每一配置的 commands.jsonl 有 20 条成功记录，输入与工具见 hashes.csv。各路径的 stdout 字节等于对应微软输出加 ms-fresh.stdout，均含表头和 18 行结果。诊断独立写入 stderr。

| 路径 | 定义与调用 | Scale(19) | Remote(7) 与 Pending(7) | 两配置一致的 stdout SHA-256 |
| --- | --- | ---: | ---: | --- |
| direct | Calls 直接引用 Provider | 56 | 22 | `49245f0c4e1c815f8a46001978fcd5d748fe46ee543cf9f763bf451824e45d83` |
| forwarded | Provider 将类型转发到 Destination | 55 | 21 | `bada56f51c423e7b1a1a742161142a8ce2e9b87db185c2c3472ab1f175025526` |
| back | Provider 回指 Calls.Offset，调用链有终点 | 58 | 24 | `5a12ef63f18cd6c25a330df83b59b122ab52adaf27a36eacf447625d90b05b34` |

其余结果包括同 Token 的两个 Clamp 和 Offset 分别返回 10、8、24，Twice(5) 返回 15，Sum(9) 返回 45。KernelCases.Statics 依次 112、324，另一映像中同名泛型计数的 Isolated 依次 13、36。初始化前、首次和重复读取依次 0、142、142。Pending 只写一次。关闭后旧方法失效，新上下文的 Statics 返回 112，初始化计数为 0。

**组件证据。** [闭包测试](../../tests/kernel/ir/plan_test.cpp)把 Statics 的三次调用还原为两个不同的 Bump 实例，含入口共三个方法、两个静态字段。分别压低方法数、边数、指令数上限，准备均在 0 步返回 LimitExceeded。放宽到三个方法、七条边即可准备。另用[帧驱动](../../tests/kernel/vm/call_driver_test.cpp)的受控深度测试、[静态状态机](../../tests/kernel/vm/static_test.cpp)的初始化重入与模块重查测试验证内部约束。组件测试中的人工限额和合成帧不等同于安装库公开上限。

**类型绑定专项。** [types/run.ps1](../../tests/kernel/types/run.ps1) 将同批私有头与上表安装库配对，只编译 C++ 验证者与 C# 输入，不执行托管方法。两配置的 result.json 均记录 binding 12 项、instantiation 11 项、cross 3 项预期拒绝，统计的是断言次数。binding.stdout 中缺引用指向 23000001、文件偏移 1906，转发环指向 27000001、914，继承环指向 02000003、886，嵌套 TypeRef 环指向 01000008、836。跨库负例为缺依赖、未支持的约束与类型深度超限。重复提交 Host.dll 代替 Library.dll 时在 20000001 拒绝重复程序集身份，子进程退出 1。恢复 Library.dll 后新进程的 recovery.stdout 与 cross.stdout 逐字节一致。此项不证明通用泛型约束已实现。

**驱逐试验。** [cache.cpp](../../tests/kernel/abi/cache.cpp) 用公开 C 函数调用，只在所属线程两次操作之间读取 [catalog 的内部计数](../../src/runtime/catalog.h)或驱逐代码。错误参数不准备，首次有效请求各发布一份根产物，重复调用只增加命中。ViaField 拒绝计入尝试且不发布。驱逐使三项缓存及保留字节归零，累计尝试、发布与命中不变。原 Statics 句柄再次解析相同，第三次结果由 int 的第 5、6 次与 uint 的第 3 次写入得到 536，第四次为 748。关闭重建后计数归零，旧句柄拒绝，重新调用得到 112、324。该内部试验不构成对外缓存管理接口。

## 4. 可定位到被调用方的失败

每轮独立新建上下文。所有拒绝都保留结果哨兵。缺 Provider、换成错误版本均为 ResolutionFailed，转发环为 BadImage。三个请求的入口均为 Pending，准备时在 Remote 的 06000003、IL_0001 失败，未执行写入，随后 Writes 仍为 0。

**不同映像的错误归属。** [C11 负例](../../tests/kernel/calls/calls.c)将 Scale 所属映像分别放在第 1、2、3 个登记位置。负例中的 back 只交换装载顺序，forwarded 则穿过转发程序集。按实际 load 返回的句柄检查 image，防止把内部数组下标、请求映像或转发中间层作为结果。method 始终是原始入口句柄，token 和 IL 指向实际失败定义。以下三项在两种配置的三条路径均一致。

| 调用与终点 | image、token、IL | 阶段和计费 | 影响与处置 |
| --- | --- | --- | --- |
| Pending → Remote → Scale，Scale 需要框架对象 | Provider 或 Destination，06000001，IL_0001 的 newobj | Prepare，Unsupported，0 步 | effects=0，Healthy，允许继续。Writes 为 0 |
| Remote → Scale，Scale 自跳转 | 同一变体的实际定义映像，06000001，IL_0000 | Execute，LimitExceeded，1,000,000 步 | effects=1，已进入，无静态写入，Healthy，允许继续 |
| Pending 写入后经 Remote 到同一 Scale | 与上一项相同，method 改为 Pending | Execute，LimitExceeded，1,000,000 步 | effects=3，已进入且可能已写，Faulted，仅允许诊断和关闭。再调 Writes 返回 WrongState |

同一程序集另用 ReadOnly 与 AfterWrite 调用 Spin，均停在 0600000A、IL_0000。前者可继续，后者不得进入新业务。失败不隐式重放，不能将未提交宿主结果解释成静态写入已撤回。受支持的托管异常、完整清理和后台工作没有在该路径得到证明。

## 5. Wasm32 对照和计量边界

使用 [Wasm32 驱动](../../tests/kernel/targets/verify_wasm.py)。Microsoft Emscripten 3.1.56 的 Sdk、Python、Cache 工具包版本 10.0.16，托管输入仍为 10.0.14 参照。按 [R1 第 5 节](kernel-r1.md)准备 packs、Chrome、Edge 路径和上次生成的 Generated.cpp。将 `$prior` 指向旧 Wasm32 安装前缀，`$generated` 指向该生成文件。

```powershell
python -B tests/kernel/targets/verify_wasm.py --cases $cases --probe $probe --packs $packs --pack-version 10.0.16 --node node --browser $chrome --browser $edge --r1-prefix $prior --generated $generated --out "$work/wasm"
```

旧库在 Node 复现 Statics 的 06000004、IL_0002、0 步、0 效果，输出仍为 2147483647。新构建的 19 份生产翻译单元和公开头与本批逐一匹配。libnovaclr.a 的 SHA-256 为 `cd8e3faea6f46d47dd3521772ee29425d93dfd30013dc803ba5c6fa1ba40e2bf`，runtime.wasm 为 `bc81492eb04de9ae2e10ee8e436cd9225446af288dbd509934deb6b7ecab366b`。

Node v26.15.1、无头 Chrome 159、Edge 159 均返回原 7 个标量结果和 Statics 的 112、324、重建后 112。线性内存从 16,908,288 增至 20,316,160 字节。静态状态走新内核，单独链接的生成函数只覆盖原来三个标量方法。省略 `--r1-prefix` 或 `--generated` 可单验新库解释路径，相应旧库拒绝或生成函数结果须标未复验。

**计量边界。** 对同一 Release 库运行 [R1 成本驱动](../../tests/kernel/cost/run.py) 的 collect 与 verify，重放和 14 个拒绝检查通过。命令沿用 [R1 第 4 节](kernel-r1.md)，新采集使用本轮 `$work/Release`，原 R1 JSON 只代表旧版。此轮只核对 BM-101 至 BM-103 的标量负载，不推断跨方法性能或产品帧率。

上述结果不覆盖完全开放的泛型实例化、任意静态构造异常、独立加载域卸载、对象与追踪式回收、混合后端、托管多线程或完整目标框架。若重验在某次序失败，保存 commands.jsonl、hashes.csv、首错和执行库，按入口及定义映像核对。恢复同一套原件和匹配配置后在另一空目录复验。
