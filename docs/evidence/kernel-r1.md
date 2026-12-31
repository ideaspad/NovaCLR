# R1 标量入口、二进制兼容与成本复验

2026-12-30（UTC+8） · [TASK-067](../tasks/TASKS.md) · [TEST-067](../development/acceptance.md) · [ADR-0021](../adr/0021-scalar-entry.md) · [DESIGN-026](../design/026-scalar-entry.md) · [原始成本记录](kernel-r1-cost.json)

**适用修订**　R2 合入前的 R1 候选，基础提交 `0368fc229ddc65b356ed3cb96ae0cfa1dd1f6567` 加当时的未提交工作树。仅检出该提交无法重建。以下结果限定在这批输入和制品上。后续阶段需重验变更过的目录、指令、能力与错误处置。

**执行主体**　Windows x64 静态库内的 NovaCLR 槽位解释器执行原始 IL 经验证生成的单帧程序。独立 C11 进程从安装树取头和库。微软进程只生成对照值，在原生测试开始前退出。损坏的变体只交给受测实现。单独的 Wasm32 实验见第 5 节。

**本地归档。** 未发布的 NovaCLR-R1-win-x64-msvc.zip 摘要为 `b99ddb5ccf3abb31d3794a7f62e97268bc804cdcb3d72cc9cf55305fb70b5994`。R1-SHA256SUMS.txt 摘要为 `2ddafe7990adb7de91a45d5bdf816e821673c6bd6a439d6b85503a3283773462`，已逐一比对 sources 下 75 个文件。包内两配置库与第 1 节的直接构建一致。后续源码变更时，使用解压后的 sources 作为第 1 节根目录。第 4 节的归档 JSON 与第 5 节的独立 AOT 生成工具需从相应仓库修订另取。

## 1. 复验与输入身份

Windows 10.0.19045 x64、MSVC 工具集 14.52.37025、CMake 4.5.2、Ninja 1.13.2、Python 3.11.9、PowerShell 7、.NET SDK 10.0.403、引用与运行包 10.0.14。C11 与 C++17，/W4 /WX /utf-8，Debug 关闭优化，Release 用 /O2 /Ob2 /DNDEBUG。

在 x64 Developer PowerShell 的仓库根运行。先将 `$r0` 设为 [R0 原始安装包](kernel-r0.md)的解压目录，具有 Debug、Release 两棵头库树。旧版头文件副本只用于核对，不能代替真实旧库。后续目录一律新建。若缺旧包，可单独执行 R1 正反例，跨版本重链须保留未复验状态。

```powershell
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('nova-r1-' + [guid]::NewGuid())
./tests/kernel/reference/verify.ps1 -Dotnet dotnet -OutDir $work
$cases = "$work/original/KernelCases.dll"
$probe = "$work/Probe.dll"
Get-FileHash -Algorithm SHA256 -LiteralPath $cases,$probe
foreach ($config in @('Debug', 'Release')) {
    $build = "$work/$config"
    $prefix = "$work/install-$config"
    cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$config" "-DNOVACLR_CASES=$cases" "-DNOVACLR_PROBE=$probe" -DBUILD_TESTING=ON
    if ($LASTEXITCODE) { throw 'configure failed' }
    cmake --build $build
    if ($LASTEXITCODE) { throw 'build failed' }
    ctest --test-dir $build --no-tests=error --output-on-failure
    if ($LASTEXITCODE) { throw 'CTest failed' }
    cmake --install $build --prefix $prefix
    if ($LASTEXITCODE) { throw 'install failed' }
    ./tests/kernel/scalar/run.ps1 -Prefix $prefix -Configuration $config -Cases $cases -Probe $probe -OutDir "$work/first-$config"
    python -B tests/kernel/compat/verify.py --r0 "$r0/$config" --r1 $prefix --config $config --out "$work/compat-$config"
    if ($LASTEXITCODE) { throw 'cross-link failed' }
}
python -B tests/kernel/verify_install.py --toolchain msvc --out "$work/d1"
if ($LASTEXITCODE) { throw 'default isolation failed' }
python -B tests/kernel/verify_install.py --toolchain msvc --cases $cases --probe $probe --out "$work/p1"
if ($LASTEXITCODE) { throw 'isolation with both DLLs failed' }
```

两轮隔离构建与直接构建核对了相同的 29 份生产输入。将 [R1 依赖清单](../../tests/kernel/dependencies/rules.py)中 `production_files()` 的相对路径按字典序排列，每行由正斜杠路径、空格、文件实际字节的 SHA-256 小写十六进制和 LF 组成。整段 UTF-8 无 BOM 摘要为 `f22ddd55aca97cb885b0bdd19f2d9972cd5176e252829a7e24764a02843ee976`。本批有 13 个翻译单元。路径、调试信息与重新归档会影响库字节，分开核对每一批。

| 直接构建的输入或输出 | SHA-256 |
| --- | --- |
| [KernelCases.dll 原件](kernel-contracts.md) | `8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3` |
| Probe.dll 原件 | `414730b3f91719f40df318ca80e2d18c9abe6a8e97d475e565a2ed1c68581c95` |
| [Choices.dll](../../tests/kernel/scalar/Choices.cs) | `7523f789ec1f842706c62279f6fd49ba2b9dce94c25f8acad4d688c84b5be12a` |
| R1 api.h | `e792175c3672e860ba940721a18ea150b23f296783a30588c879fc40a683b000` |
| Debug novaclr.lib | `b9c67291dbbf78117febbd87a446b1babc5518071dcdcf6e2057170f00955ce3` |
| Release novaclr.lib | `0092666b3ba5d050b838435af908073f38cb9d7baf1f7953629b008fdf5b1276` |
| 两配置的 microsoft.stdout、forward.stdout、reverse.stdout | `51b318da6a7f7ed9eb9fbe11f1addff442a32355aa0db6f718acbb8049aca39b` |

## 2. 安装、兼容与执行证据层级

**作者与集成自检。** 首次将使用 R1 头的 [faults.cpp](../../tests/kernel/abi/faults.cpp) 重链 R0 Debug 库，客户端在请求扩展长度的成功断言处退出 1。完成 R1 后两种配置的 CTest 均为 13/13。包含 abi、ownership、generation、signature、tables、decode、verify、encoding、execute、pe、image、prepare、faults。构建日志与测试输出分开核对，零测试不算成功。

**前缀。** [重链驱动](../../tests/kernel/compat/verify.py)每配置各编译一份 R0 和 R1 C11 目标文件，每个目标分别链接原版和新库。四个组合各跑两种配置。R0 客户端两代均可创建并关闭。R1 客户端对旧库得到 NCR_VERSION_MISMATCH，输出指针保留哨兵，随后仍可协商原表。新库可取得全部扩展字段。compat.json 记录每个目标文件重链前后不变的摘要和两个库的摘要。其 R1 库与同配置外部差分所用库匹配。

| 配置 | R0 调用者 .obj SHA-256 | R1 调用者 .obj SHA-256 |
| --- | --- | --- |
| Debug | `5f851a1d168327ff6659875b18e398fc411d47829f7ce8cd5978285fc53cad5b` | `b911daabda0dad25f1497731d64b4584b7bc2b305d4b8abeb48982623afc0a0f` |
| Release | `ab20d6a184310a160afe94208cc90056aaf1a6cb692a03514dc315019ac1d5bc` | `b60f0939a1939f7e8551fd4a5a41fa991e9849e2c77843c351a256152a4b0be9` |

**隔离复跑。** [安装驱动](../../tests/kernel/verify_install.py)维护者在源树外用显式文件清单重建。d1 不传 DLL，每配置 9/9，明确跳过四项。p1 传两份原件，每配置 13/13。两轮移位后外部 C11 消费各 1/1，归档含 13 个 x64 生产对象，唯一公开 C 链接入口为 ncr_query。错配配置和不可用扩展均拒绝。七个故意引入的依赖偏差分别被捕获，包括跨层间接包含、消费方私有头和多余搜索路径、额外 C 符号、离线对象、离线链接接口及传递工具库。恢复后重验成功。参与者已知设计或参与验证工具开发，未做完全独立接手。

## 3. TEST-067 的调用、首错与恢复

[C11 差分](../../tests/kernel/scalar/run.ps1)按两种装载次序分别释放输入。每配置、每次序 15 个结果均与[微软参照](../../tests/kernel/scalar/Oracle.cs)相同。单参 Clamp 为 0、4、10，双参为 0、5、6，Wrap 为 −2147483648。零参、有符号和双参重载为 91、5、84，两条合流路径为 1004、1005，交换局部的偶数、奇数和临界循环为 37、73、73。装载缺件未触及的入口仍可执行。按用例各计一次，不将两种配置与两种顺序解释成 60 个独立功能。

| [独立消费者](../../tests/kernel/scalar/scalar.c)的输入 | 观察与恢复 |
| --- | --- |
| 截断映像、MethodDef 名称索引越界 | 装载 BadImage，文件偏移分别为 0x18C 和 0x5F4，未登记且输出哨兵不变。完整输入可装载 |
| 分支跳入操作数、栈高合流冲突 | 两个变体均能装载，准备时 BadImage，Token 06000001，分别指向 IL_0002、IL_0007。重复请求均为 0 步、0 效果。另一合法入口仍可调用 |
| 重复输入、互换 Clamp 的签名和错误类型名 | 分别在装载、解析阶段 ResolutionFailed，无进入。不能用另一份同 Token 方法补齐 |
| Swap(90907)、Swap(90908)、Forever() | 第一项完成。后两项均执行 1,000,000 步后 LimitExceeded，下一条未执行位置分别为 IL_0018、IL_0000。只置进入位，输出不变，可接收下一次独立请求 |
| 错线程、查询缓冲不足、关闭后重建 | faults 以 Probe.ViaField 的首条 newobj 在准备阶段 Unsupported 触发有效的 IL_0000。错线程解析、调用和关闭均拒绝。诊断和结构化查询失败不换首错，成功关闭保留原副本，重建清空，旧上下文、映像和方法均失效 |

输出与具体位置见各次序的 .stdout、.stderr，输入与制品摘要见 hashes.csv。[准备单测](../../tests/kernel/ir/prepare_test.cpp)另验 Wrap 的三步停顿、四步回绕和持有产物复用。首调和次调时间不能用于推算准备次数。

**重复准备专项。** 另取同修订源树外副本，在 src/runtime/catalog.cpp 的 invoke 检查 method.program 前记录 LOOKUP，成功移入产物前记录 PUBLISH，两处均带方法句柄与 Token。在 src/runtime/scalar_backend.cpp 的 prepare_scalar 调用验证前记录 PREPARE 与 Token。三项写到 stderr，按同一进程的句柄及调用次序归组。用 Release、BUILD_TESTING=OFF 安装此副本，按第 1 节运行 scalar/run.ps1。两种次序的结果摘要均与原版相同，每次各 25 次查找、15 次实际准备、11 次成功发布。两个正常 Clamp 各查找三次且各发布一次，Swap 五次只发布一次，两条坏边各两次准备且均无发布。插桩只为计数，未进入交付库或成本样本。

## 4. 成本记录与重放

[原始 JSON](kernel-r1-cost.json) 的 SHA-256 为 `74441f81c16232b17fb9983b812a349d10a5d3b795584df6a98df924d79d7cd3`。匿名测试机 lab01，Intel64 Family 6 Model 183 Stepping 1。Release 库和头与第 1 节相同。原始样本含进程编号、QPC 计数、各批次结果和方法位置表。独立回放及 14 个拒绝检查通过。

```powershell
python -B tests/kernel/cost/run.py verify docs/evidence/kernel-r1-cost.json
if ($LASTEXITCODE) { throw 'cost replay failed' }
python -B tests/kernel/cost/run.py collect --build "$work/Release" --host lab01 --out "$work/cost"
if ($LASTEXITCODE) { throw 'cost collection failed' }
python -B tests/kernel/cost/run.py verify "$work/cost/report.json"
```

[采集口径](../../tests/kernel/cost/run.py)为新进程中位数，磁盘冷热未控制。共 55 个进程。BM-102 从创建到第二次返回，不含初次读盘、协商、采样和关闭。单参与双参方法各 10 个进程，首调分别 9.50、9.75 微秒，全程 39.30、35.60 微秒。两组次调的所有样本均不超过两个时钟刻度，不能据此给出可靠热调用加速比。

BM-101 的空循环、原生对照和公开 ABI 解释调用各 7 个进程，按每批 65,536 次的均值取中位数，分别为 0.446、0.980、46.858 ns/次。未与其他 VM 比速。

| BM-103，每类 7 个进程，每批 128 个方法 | 首调微秒/方法 | 再调微秒/方法 | 每批槽码字节 | 每批旁表字节 | 最大进程工作集峰值（字节） |
| --- | ---: | ---: | ---: | ---: | ---: |
| 短方法 | 2.818 | 0.038 | 4,096 | 2,048 | 3,653,632 |
| 多分支方法 | 6.624 | 0.095 | 43,008 | 21,504 | 4,063,232 |

额外的准备计时与字节统计使用另一份映像。容量只计三个槽向量。进程峰值包含驱动和其他开销，未测 VM 单独峰值、整帧时间、GC、AOT 或生产负载。未控制温度、频率和后台负载。

## 5. Wasm32 专项对照

单独运行 [Wasm32 驱动](../../tests/kernel/targets/verify_wasm.py)。Windows 上使用 Microsoft Emscripten 3.1.56 的 SDK、Python、Cache 三个工具包，包版本 10.0.16。编译托管输入仍用第 1 节的 SDK 和引用包。把 `$packs` 设为含三包的 packs 目录，`$chrome`、`$edge` 指向浏览器可执行文件，Node 在 PATH 中。第一条需包含 [AOT 工具和测试](../../tests/kernel/aot/verify.ps1)的完整源码，只有 R1 包时可省略该条和第二条的 `--generated` 参数，仅验解释入口。

```powershell
./tests/kernel/aot/verify.ps1 -Dotnet dotnet -OutDir "$work/aot"
python -B tests/kernel/targets/verify_wasm.py --packs $packs --pack-version 10.0.16 --cases $cases --probe $probe --browser $chrome --browser $edge --generated "$work/aot/Generated.cpp" --out "$work/wasm"
```

该次 summary.json 的 13 个生产翻译单元、公开头和两个原件均与本批匹配。runtime.wasm 摘要为 `1e4256f389b9c0777fe1e50624b872e621ed4e6310a94e2bbd906650931777fc`。Node v26.15.1、无头 Chrome 159 与 Edge 159 的解释入口和独立生成函数分别返回 0、4、10、0、5、6、−2147483648。加载后销毁输入副本，线性内存从 16,908,288 增至 20,316,160 字节。指定 x64 或 x86 的映像在封闭时拒绝，零步、零效果。

生成函数独立链接，仅检验三个标量函数的可移植执行。该实验不涉及托管混调、目标制品注册、Wasm32 框架适配或交付包。完整类型、对象、跨方法调用、异常与其他阶段由[分阶段验收](../development/kernel-validation.md)另行证明。
