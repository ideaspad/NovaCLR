# TASK-077 静态依赖、运行时分派和默认 R5 联验

[REQ-077](../product/PRD.md) · [BR-077](../domain/business-rules.md) · [ADR-0029](../adr/0029-call-obligations.md) · [DESIGN-033](../design/033-call-obligations.md) · [TEST-077](../development/acceptance.md)

[任务状态](TASKS.md) · [设计理由](../research/r5-cli.md) · [验证时机](../design/033-call-obligations.md) · [写入和借用](../design/034-cli-summaries.md) · [运行时服务](../design/035-runtime-boundaries.md) · [联合验收](../development/kernel-validation.md)

## 目标与边界

TASK-077 实现静态依赖、运行时目标和发射时机的分层验证。TASK-078 和 TASK-079 分别提供跨方法摘要与真实服务约束。

这三项是 [TASK-071](TASKS.md) 的实施工作。首个里程碑为本页和三份设计、三份 ADR、追踪与验收的文档复核。第二个里程碑为默认配置同一候选通过 TEST-071、TEST-077 至 079 及相应联合用例。明确区分研究、独立实现、集成、双配置同源复跑和独立接手。一个目录中的实验结果不能替另一个候选消除缺口。

优先处理通用 CIL 语义和真实依赖。不再由多个小组分别向准备入口插入按框架方法和调用位置识别的普通规则。团体划分按模块所有权，任务交接按证明和用例。工作队列中的历史增量先保留原件及失败样本，按新规则重新分类后才可选择性复用。

## 前置与现场

仓库根先运行 `python -B scripts/check_docs.py`。在 [Windows x64 MSVC 开发环境](../development/DEVELOPMENT.md)和 PowerShell 7 使用外部空目录。先跑原工作树再跑集成版，使用新目录分别保存证据。下列命令使用默认启动数据，不设置可选开关，不替换原版 DLL。

```powershell
$ErrorActionPreference = 'Stop'
$source = (Get-Location).Path
$work = Join-Path $env:TEMP ('nova-r5-closure-' + [guid]::NewGuid())
$dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
$fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
./tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir "$work/ref"
$cases = "$work/ref/original/KernelCases.dll"
$probe = "$work/ref/Probe.dll"
foreach ($c in 'Release','Debug') {
    $build = "$work/build-$c"
    $sdk = "$work/sdk-$c"
    cmake -S . -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$c" "-DNOVACLR_CASES=$cases" "-DNOVACLR_PROBE=$probe" "-DNOVACLR_FRAMEWORK_DIR=$fx"
    if ($LASTEXITCODE) { throw 'configure' }
    cmake --build $build --parallel 4
    if ($LASTEXITCODE) { throw 'build' }
    ctest --test-dir $build --output-on-failure --no-tests=error
    if ($LASTEXITCODE) { throw 'ctest' }
    cmake --install $build --prefix $sdk
    if ($LASTEXITCODE) { throw 'install' }
    Get-FileHash "$sdk/include/novaclr/api.h","$sdk/lib/novaclr.lib",$cases,$probe
}
```

下面各行独立执行，先选择 `$c = 'Release'`，再换 `'Debug'`，重新设置 `$sdk` 和 `$public`。失败保留实际命令、退出码、标准输出、错误与第一次拒绝。剩余独立检查使用各自的新目录继续。失败样本不能删行、改为预期成功或改成只测参照。

```powershell
$c = 'Release'
$sdk = "$work/sdk-$c"
$public = @{ Prefix=$sdk; Dotnet=$dn; Configuration=$c }
./tests/kernel/framework/run.ps1 @public -Stage R5 -Cases $cases -OutDir "$work/original-$c"
./tests/kernel/novel/run.ps1 @public -Case R5 -OutDir "$work/novel-$c"
./tests/kernel/fill/run.ps1 @public -SourceRoot $source -OutDir "$work/fill-$c"
./tests/kernel/collections/run.ps1 @public -SourceRoot $source -Cases $cases -OutDir "$work/collections-$c"
./tests/kernel/vm/transfer/run.ps1 @public -Case All -OutDir "$work/all-$c"
./tests/kernel/vm/transfer/run.ps1 @public -Case Assignment -OutDir "$work/assignment-$c"
./tests/kernel/vm/transfer/run.ps1 @public -Case Resize -OutDir "$work/resize-$c"
./tests/kernel/vm/verify_clone.ps1 -Source $source -Library "$sdk/lib/novaclr.lib" -Framework $fx -Configuration $c -OutDir "$work/clone-$c"
& "$work/build-$c/kernel_managed_move.exe"
if ($LASTEXITCODE) { throw "managed move $c" }
./tests/kernel/vm/lifetime/run.ps1 -Source $source -Library "$sdk/lib/novaclr.lib" -Framework $fx -Configuration $c -OutDir "$work/lifetime-$c"
./tests/kernel/vm/bulk/run.ps1 -Source $source -Library "$sdk/lib/novaclr.lib" -PublicInclude "$sdk/include" -Framework $fx -Configuration $c -OutDir "$work/bulk-$c"
./tests/kernel/fill/verify_capabilities.ps1 @public -SourceRoot $source -OutDir "$work/capabilities-$c"
./tests/kernel/termination/verify_termination.ps1 @public -SourceRoot $source -OutDir "$work/termination-$c"
```

首次同源构建后生成跨程序集输入，再在新目录复验两配置、外部消费者和依赖关系。[R5](../evidence/kernel-r5.md) 和 [R7](../evidence/kernel-r7.md) 的历史命令各自对应原归档。未启用外部输入时的 CTest 数目不能代替全量配置。分别保留构建、公开消费、私有跟踪、独立参照和原始日志。

```powershell
./tests/kernel/calls/run.ps1 -Prefix "$work/sdk-Release" -Configuration Release -Dotnet $dn -Cases $cases -Probe $probe -OutDir "$work/calls"
$calls = "$work/calls/Calls.dll"
if ((Get-FileHash $calls).Hash -ne 'f8e111821fbd452fdf41fd7617db4540e3b5cb05d737755612df4401c6de5e7c') { throw 'Calls.dll' }
python -B tests/kernel/verify_install.py --toolchain msvc --cases $cases --probe $probe --calls $calls --framework-dir $fx --r5-dotnet $dn --out "$work/isolated"
if ($LASTEXITCODE) { throw 'isolated install' }
```

### 同一安装物的联合取证

以下整段在首轮双配安装后执行。复现 [A10a](../evidence/kernel-r5.md) 的 90 项 CTest 时，先生成并核验上面的 Calls.dll，再以空的构建和安装目录重做首轮。此时配置命令追加 `"-DNOVACLR_CALLS=$calls" "-DNOVACLR_BUILD_AOT_TOOL=ON" "-DNOVACLR_MSVC_SOURCE_DEPENDENCIES=ON"`。保留 `$cases`、`$probe`、`$calls` 的绝对路径，将 `$work` 指向新的空目录，沿用 `build-$c` 和 `sdk-$c` 两种子目录。扩展脚本按 `--work` 查找安装物，只改变主脚本两个前缀会混用两轮库。新增测试会改变 CTest 总数，不能用旧分母抵销缺项。

```powershell
$s = "$source/tests/kernel/r5"
python -B "$s/test_evidence.py"
if ($LASTEXITCODE) { throw 'archive and CRT controls' }
$o = "$work/installed-joint"
$options = @(
    '--source', $source, '--debug', "$work/sdk-Debug", '--release', "$work/sdk-Release",
    '--debug-sha256', (Get-FileHash "$work/build-Debug/novaclr.lib").Hash,
    '--release-sha256', (Get-FileHash "$work/build-Release/novaclr.lib").Hash,
    '--cases', $cases, '--probe', $probe, '--dotnet', $dn, '--out', $o
)
python -B "$s/installed.py" @options
$capture = $LASTEXITCODE
python -B "$s/installed.py" @options --verify
$review = $LASTEXITCODE
python -B "$s/test_installed.py" --dotnet $dn --out $o
$negative = $LASTEXITCODE
python -B "$s/extensions.py" "$work/extra" --work $work
$extra = $LASTEXITCODE
[pscustomobject]@{ Capture=$capture; Review=$review; Negative=$negative; Extra=$extra }
```

[默认联验](../../tests/kernel/r5/README.txt)的采集和复算须各自退出 0。退出 3 表示脚本失败或逐项不匹配。若采集中断则保留现场，单独跑其余独立项。负控须验证缺行、错误库、缺件、部分结果和先前写入。比对 `obs/rows.csv` 全部 232 行，分清原脚本首拒、未调和独立重放。单独的 [参数与异常观察](../../tests/kernel/r5/extensions.txt) 同样须保留非零结果。两套异常观察器、三件与五件框架的 C# 结果不合并。保留同一独立微软参照，再用 `tests/kernel/coverage/csharp/transition.py` 区分首拒移动、新增匹配和旧成功回退。

### 空地址与异常回归

用同一份安装及其构建库复核 [TEST-078](../development/acceptance.md)。下列脚本先检查可重建夹具和同义 IL，随后在保留历史原件时检查其固定摘要。两个输入目录保留各自的身份和结果。无原件的接手者可完成重建部分，在报告中列出原件缺口。历史 `test.exe` 仅作摘要核对。

```powershell
$refcheck = "$source/tests/kernel/bcl/refcheck"
$archive = "$source/out/r5g/bcl/flow/refcheck"
$inputs = @(
    '--source', $source, '--dotnet', $dn,
    '--debug', "$work/sdk-Debug", '--release', "$work/sdk-Release",
    '--debug-sha256', (Get-FileHash "$work/build-Debug/novaclr.lib").Hash,
    '--release-sha256', (Get-FileHash "$work/build-Release/novaclr.lib").Hash
)
python -B "$refcheck/test_run.py"
if ($LASTEXITCODE) { throw 'refcheck controls' }
foreach ($mode in 'rebuild','original') {
    $fixture = @('--rebuild')
    if ($mode -eq 'original') {
        if (!(Test-Path -LiteralPath "$archive/Novel.dll")) {
            Write-Warning "Missing original refcheck DLL in $archive"
            continue
        }
        $fixture = @('--original', $archive)
    }
    $dest = "$work/refcheck-$mode"
    python -B "$refcheck/run.py" @inputs @fixture --out $dest
    $capture = $LASTEXITCODE
    python -B "$refcheck/run.py" @inputs @fixture --out $dest --verify
    $audit = $LASTEXITCODE
    python -B "$refcheck/run.py" @inputs @fixture --out $dest --verify --require-all
    [pscustomobject]@{ Mode=$mode; Capture=$capture; Audit=$audit; Behavior=$LASTEXITCODE }
}
foreach ($c in 'Release','Debug') {
    $sdk = "$work/sdk-$c"
    $public = @{ Prefix=$sdk; Dotnet=$dn; Configuration=$c }
    python -B tests/kernel/byref_errors/run.py --prefix $sdk --configuration $c --dotnet $dn --out "$work/byref-errors-$c"
    if ($LASTEXITCODE) { throw "byref errors $c" }
    foreach ($suite in 'RefFields','NullableBorrows') {
        foreach ($opt in '+','-') {
            ./tests/kernel/bcl/ref_fields.ps1 @public -Suite $suite -Optimize $opt -OutDir "$work/$suite-$c$opt"
        }
    }
    ./tests/kernel/bcl/borrow_queries.ps1 @public -OutDir "$work/query-$c"
    ./tests/kernel/bcl/verify_required.ps1 @public -OutDir "$work/required-$c"
    ./tests/kernel/eh_initialization/verify.ps1 @public -OutDir "$work/eh-init-$c"
}
```

[逐项复算](../../tests/kernel/bcl/refcheck/README.txt)默认检查已达到的回归边界。只有 `--require-all` 退出 0 才说明这个输入集全部匹配。每配 50 个输入另列，不向 R5 的 116 个输入累加。对 `DefaultCase(13)` 必须实际返回 14，默认字段和指向 null 对象的有效地址走不同分支。实际解引用时检查故障位置、异常对象、先前写入、清理与预算前缀。对未获准的服务或未证明寿命的地址仍核对首次拒绝和零效果。不同脚本失败时保留原件，在独立的新目录继续剩余项目。

`NullableBorrows` 每种编译方式有 40 个入口各三个输入。[C11 与压力观察](../../tests/kernel/bcl/ref_fields.ps1)逐行对比 111 次执行，含 57 次未捕获空引用异常。另九次为零步、零效果的准备拒绝。`Restricted` 和 `RestrictedAlias` 分别检查原空地址与异常后仍可为空的别名。`Cycle` 检查互相依赖的返回证明。保留 `reference.stdout` 里的真实 .NET 结果，拒绝不能计作执行匹配。

`ExternalField(0)` 返回 0，`ExternalWrite(0)` 在显式回收后返回 53。两者的 13、-9 都必须在字段指令抛错。相同输入下 `FieldCatch` 在 `stfld` 前已自增一次并返回 100，`AddressOrder` 在 `ldflda` 抛出且返回 0。两种优化下 `AddressNested` 均有三次字段取址，最后一次用于回读。用 `graph.stderr` 中的 `fault` 行对照公开宿主的 token、IL 和步数。核对调用方局部、只读返回、清除数组别名后的回收、交换形参和转交后的实际故障方法。

同一脚本用 [TwinFields.cs](../../tests/kernel/bcl/TwinFields.cs) 分别编译 Left.dll、Right.dll，再用别名编译 [TwinUse.dll](../../tests/kernel/bcl/TwinUse.cs)。逐行对照 `reference-twins.stdout` 和 `graph-{forward,reverse}.stdout`，两个加载顺序各 30 次。此组只用内部类型驱动，不计入上面的 C11 分母。[计划变体](../../tests/kernel/bcl/null_borrows_test.cpp)核对闭合调用者、原标记、实例表、同类型字段替换、只读写入、右值根缺失和预算边界。`LeftAddress`、`UnsignedAddress`、`RightAddress` 在调用程序集取址。三个 Relay 入口则在字段声明程序集取址。颠倒顺序后，声明和实际故障映像必须随方法身份变化。替换完整调用记录或移除目标必须在发布前拒绝。

## 文件与契约

共 32 个并行岗位，准备 6、类型 4、对象 5、类库 4、调用 3、平台 3、后端 2、差分 3、集成 2。岗位只决定改动归属，验收编号以 [K、P、O、B 等组](../development/kernel-validation.md)为准。源码名相对 src，测试路径相对仓库根。

| 岗位 | 职责 | 改动范围与应交证据 |
| --- | --- | --- |
| 准备1 | 通用调用义务 | prepare/plan_graph 与新建的只读义务记录，固定图、隐含边、P03 及失效 |
| 准备2 | 值关系和失效 | il/facts 与区域关系转移，同根字段重复读取、长度、无符号区间和别名撤销 |
| 准备3 | 跨方法写入摘要 | 新增 il 层摘要求解模块，正常出口、先读后写、参数替换和循环收敛 |
| 准备4 | 借用和返回来源 | 新增 il 层借用规则，所有者、权限、局部逃逸、栈值和 byref-like 返回 |
| 准备5 | 验证器消费与预算 | il/verify 的唯一改动人，接入 准备2、准备3、准备4 的通用接口，局部初始化与预算回归 |
| 准备6 | 空地址来源和受限消费者 | prepare/null_borrows、受限内建的使用证明和回归。按来源传播，反查全体消费者，在发布前重验 |
| 类型1 | 装载和转发 | metadata/assembly_refs 与 types/binding，完整作用域、合法转发、身份错配、环与缺件 |
| 类型2 | 签名、泛型和约束 | metadata/cli_signature 与 types/instantiation，修饰位置、闭合身份、参数约束、共享边界和递归增长 |
| 类型3 | 实例与字段布局 | types/managed_layout、layout_table，父类有效尾部、对齐、显式重叠与引用图 |
| 类型4 | 类型关系和接口槽 | types/assignability、dispatch_map、static_dispatch，变体、数组赋值、默认接口与最具体实现 |
| 对象1 | 精确根与回收 | gc/precise_heap 和根遍历，归属、复合类型槽、异常中的唯一根与压力回收 |
| 对象2 | 受管地址与复制 | vm/managed_access、managed_move 和 block_ops，边界、别名方向、屏障和批间轮询 |
| 对象3 | 对象状态和寿命 | vm/object_ops、managed_heap，浅复制、身份、部分构造与弱关系的明确拒绝或保活 |
| 对象4 | 终结登记与执行权 | 实际虚槽登记、代次和根交接。区分清零、构造失败、抑制、重复登记与工作完成。独立调度见 [ADR-0032](../adr/0032-finalization.md) |
| 对象5 | 弱关系和临时句柄 | 弱目标、依赖对与受管句柄，核对短弱清除、提升后的二次收敛、跨域及释放次序 |
| 类库1 | 框架身份与服务目录 | bcl/net10/service_catalog、managed_services，内建描述、占位体、唯一登记入口、分类、P04、B5 和缺件反例 |
| 类库2 | 资源和文化 | metadata/manifest_resource、vm/resource_windows，真实流、资源读取、缺项与反向释放 |
| 类库3 | 核心类型与句柄 | bcl/net10/core_bootstrap 及 prepare/runtime_type，受信布局、类型身份、所有消费者及生命周期 |
| 类库4 | 字符串构造与借用 | bcl/net10/string_constructor、vm/literal_pool，长度、UTF-16、发布、可变窗口撤销和只读源 |
| 调用1 | 真实调用目标 | prepare/dispatch_plan、types/virtual_dispatch，接收动作、装箱、交替接收者和失效 |
| 调用2 | 异常、帧和恢复 | vm/exception_driver、exception_flow、call_stack 和 runtime/call_driver 的唯一接入。筛选、清理、写入顺序、续点、计费和首错不重放 |
| 调用3 | 委托与闭包 | types/delegate_target、vm/delegate_object，开放与闭合接收者、顺序、多播和异常短路 |
| 平台1 | 初始化与静态状态 | vm/static_state、runtime/core_activation，模块顺序、线程静态、失败缓存、重入与回收 |
| 平台2 | 同步与清理 | vm/monitor_state、runtime/cooperative_driver，所有者、锁重入、异常释放与关闭 |
| 平台3 | 平台与默认输入 | pal 目标查询、授权窗口与真实文化输入，拒绝无权资源，默认配置不注入开关 |
| 后端1 | 解释执行 | interp/slot_code 与槽执行，核验真实受检位置、未选边、根和计费 |
| 后端2 | 静态证明一致性 | aot/managed_ir、static_binding 与离线工具，共享事实编码、旧包错配和零发布 |
| 差分1 | 用户 DLL 差分 | 独立生成等价与反例 IL，逐请求转移、写入和拒绝归因，固定原始分母 |
| 差分2 | 默认 R5 联合复验 | 独立安装 C11、K09、K10、O5、B5 及相关真实程序集，保留局部失败和组合缺口 |
| 差分3 | 原件、后端和跨位宽复核 | 固定 byref 用户 DLL 及重建对照，逐项核对解释与静态结果。tests/kernel/targets 核对布局、声明和受限操作，Windows 与 Wasm 证据隔离 |
| 集成1 | 集成与构建图 | 只此岗编辑 prepare/managed_plan.cpp、ir/checked.h、公共组合接口、CMake 和依赖规则，集成各域增量 |
| 集成2 | 架构复核 | 独立核对边界、旧特例迁移与新增授权，复验首错、契约和追踪，不修改待审生产代码 |

## 实施顺序

1. 工作区冻结时记录原始来源摘要、编译器、生成器、框架与夹具摘要。每岗在独立副本修改，不共享构建目录。公共声明的更改提交给唯一所有者，避免不同测试使用同名但布局不同的类型。
2. 类型组仅向上提供符号身份、精确签名、布局和分派查询。准备组负责位置、区域与摘要。类库组提供只读授权和运行时操作要求。组合入口以值和受限视图连接，不向通用验证器传递运行时对象地址。调用与对象组负责真实执行、根、异常和恢复。后端组必须复用同一证明。
3. 公共 IR 变化先列出受影响的比较、序列化、签名计算、根图及旧制品读取点。新字段遗漏须有确定失败用例。单模块可做隔离试验，同一生产文件的正式接入只能有一个所有者。新增生产源须同时交 CMake、包清单与实际依赖图的更新建议。
4. 每个增量交付受影响文件、最小用户 DLL 源、旧结果、新结果、同义改写、负控、真实输出和回退步骤。缺省能力拒绝必须可重现。不得以更改框架键值、以 DLL 名判答案或加入固定偏移的普通算法规则消除失败。
5. 先集成不依赖新授权的改动，再接入经交叉复核的通用分析。调用图、类型与实际执行需在同一库联验。单项冲突隔离时保留初始失败、实际差异和修正理由。新的失败先定位到模块边界，禁止继续叠加掩盖首次差异的改动。

## 验收与失败

| 关口 | 同一候选的可核查结果 | 不能据以结案 |
| --- | --- | --- |
| 架构泛化 | [TEST-077、078、079](../development/acceptance.md) 的独立 DLL、反例、闭包、从属证明和真实执行。补充 [P01 至 P07](../development/kernel-validation.md) 中与本次能力相交的输入 | 只合并接口、减少常量、改变首拒、复用历史快照 |
| K09 与 TEST-071 | 原始 11 行双序和 novel R5 独立程序集。Fill(41)=42。零长度、起点与长度越界、协变、嵌套引用、用户同名调用、失败后的数组和真实异常。冻结批次 10 个入口各测 ABI、普通跟踪、压力跟踪，共 30 组，每组三个输入 | 21/30、24/30 或非默认配置的 30/30。结果或消息不一致 |
| K10 | Dispatch(7)=8，空列表、枚举体抛出、替换接收者、禁用缓存、重建、非空扩容、嵌套结构体。保留真实 Add、Copy、接口槽、装箱、Dispose 与已提交写入 | 集合基本组通过但 Grow、GrowNested、赋值、可靠复制或清理未通过 |
| O5、M3、M4 | 真实浅复制、新对象身份、独立字段槽、共享引用子对象、哈希与锁头隔离。清零、向两侧重叠移动、跨批尾部、保活、轮询和压力回收 | 只看结果整数、只比哈希不同、绕过框架方法或只验普通 GC |
| B5、P04、适用的 B6 | 增加未知消费者、移除所需原语、移动、屏障或轮询，准备时拒绝且不递归执行占位体。分开记录错误重入、拒绝终止与失败后关闭 | 只核服务存在或只测成功路径。不可在微软参照中实际执行终止调用 |
| 相关能力与历史回归 | 按目标登记 C2 至 C5、R0 至 R4 的适用组、完整构建、依赖隔离、安装与语言样本逐行回归。标出未支持组合及所属未结任务 | 混合不同版本、只跑一套构建、跳过后用总数补齐。缺适用项时不得判定通过 |

记录以目标、默认配置、输入概要、源树及两份原生库的摘要为主键。每请求附上实际目标、原始位置、阶段、返回位或异常、根和可见效果、计费、最后状态及后续调用。不同目标、配置或修订只作对照。先判定默认 Windows x64 的 R5，再重验 R6 的 K11 选择与混调、R7 的 K12 暂停与排空、R8 的 K13 和 TEST-049 至 054。正式产品仍需真实应用、目标、授权与审核，不自动发布。

## 复验命令

按本页“前置与现场”从新目录重放构建和专项。另执行 `python -B scripts/check_docs.py --all --toolchain msvc` 核对文档、声明和参照。该命令不运行新内核业务方法，不能取代上述专项。按 [TEST-077](../development/acceptance.md) 逐项核对首错、恢复、未触达方法和预算。保留失败现场与输出目录。

## 交付与撤回

移交调用位置、固定区及失效原因、发布与拒绝样本、真实 DLL 和摘要索引。若发现回放、额外授权或漏根，停止相应准入，按原协议排空并整套换回上一版，不在同一个请求里切换后端。

### 文档复核与下一步

复核者逐条对照 [ADR-0020](../adr/0020-kernel-baseline.md)、[ADR-0023](../adr/0023-managed-execution.md)、[依赖边界](../architecture/dependencies.md)、[原始首拒](../research/r5-cli.md)及[实际验收](../development/acceptance.md)。确认固定缺件、晚绑定、预算、可变别名、异常、根与制品各有可区分的成功和失败路径。用 PowerShell 语法检查所列命令，再核对脚本参数和产物路径。将复核日期、范围、未测项和第一批实现入口写入[交接](HANDOFF.md)。文档复核完成只允许进入实现。任何实现结果还需独立取证。
