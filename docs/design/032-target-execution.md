# DESIGN-032 目标实现包、指令语义和执行认证

[ADR-0028](../adr/0028-target-execution.md) · [托管执行](027-managed-execution.md) · [协作暂停](029-cooperative-gc.md) · [交付证据](030-release-evidence.md)

| 阶段 | 需求 | 规则 | 任务 | 验收 |
| --- | --- | --- | --- | --- |
| R8 目标执行 | [REQ-076](../product/PRD.md) | [BR-076](../domain/business-rules.md) | [TASK-076](../tasks/TASKS.md) | [TEST-076](../development/acceptance.md) |

## 1. 需求背景

同一令牌在两份文件里可以指向不同方法。能解析某个框架声明，也可能在首次需要关联的运行时服务时停止。必须能回答某次调用使用了哪份文件、哪个闭合目标、哪个原始 IL 位置以及哪种执行机制。

## 2. 目标

从显式输入重建封闭目录，按目标检查操作数、位模式、内存和帧转移。给出独立复验所需的正常结果、拒绝位置、实际步数及未执行项。以 [ECMA-335 第六版](https://ecma-international.org/publications-and-standards/standards/ecma-335/) 分区 I §12、II §22–23 和 III 的对应指令为基线，对未规定的结果和目标差异另做同补丁对照。

## 3. 非目标

本页不授权任意原生地址、原生变参 ABI、任意硬件指令或整方法替换。解释器的执行证据不能代替 AOT、其他位宽、其他框架补丁或并行执行验证。清单收录的文件数量不表示可执行 API 数。

## 4. 当前基础

首个组合使用 Windows x64、MSVC、.NET SDK 10.0.403 与 Microsoft.NETCore.App 10.0.14。框架清单编入 `src/loader/framework_input.cpp`，普通输入和授权输入共用 `src/runtime/catalog.cpp` 的封口及代际规则。[框架复核说明](../../tests/kernel/framework/manifest.txt)给出实施包来源、重建方法和核对总数。微软工具仅用于生成输入、独立参照和元数据核对。NovaCLR 执行进程只使用宿主交付的映像和本次构建的运行库。

## 5. 总体设计

| 阶段 | 成功时保留的事实 | 不足时的判定 |
| --- | --- | --- |
| 装载 | 目标、映像摘要、实际角色、作用域和代际 | 身份不符不发布授权，重复名称不任选一份 |
| 准备 | 闭合声明、调用点、可达目标、类型和根图、服务许可 | 无法证明的可达操作拒绝准备，本次程序不发布，执行步数为零 |
| 实际进入 | 后端、方法实例、映像、MethodDef、IL 偏移、计费及调用或转移事件 | 只解码、投影或生成代码都不能证明原方法进入 |
| 行为一致 | 结果位、异常与处理顺序、写入、活性和预算与独立预期相符 | 预期拒绝、未执行、证据缺失和目标差异各自保留 |

## 6. 详细设计

### 6.1 清单、角色和绑定

宿主逐件调用 `load_framework`。先检查目标和限额，冻结私有字节，对完整 PE 比对长度和 SHA-256，使用同一快照解析 CLI。核对实际 Assembly 名、四段版本、空文化、PublicKey 标志和密钥长度。完整摘要同时约束公钥、MVID 和方法体。拒绝引用包、错补丁、错目标和内容变异。角色来自命中条目，分为 CoreLib、Runtime、Collections、Console 与 Additional。内部传入期望角色时仍须比对。受信门面只按真实元数据转发，不能代替 CoreLib 授予服务。

同域至多 64 份普通输入和 172 份已授权输入，每份至多 64 MiB，合计至多 256 MiB。普通装载相同字节不会获得授权。封口后不再添加依赖，重复程序集名拒绝。缺件须在新目录显式补齐，不搜索 SDK 或依赖目录。框架可读取受信实现文件内的托管 IL，不执行其中的预编译机器码。

`src/types/binding.cpp` 按来源映像与行解释 AssemblyRef，逐项核对名称、文化、版本和密钥身份。短令牌与完整公钥的对应取自目标授权。仅当两端均已认证且来源、完整引用令牌和目标逐行命中时，允许清单规定的版本差异。原包 126 行中 121 行请求 0.0.0.0，5 行请求 9.0.0.0。业务请求不继承这些例外。沿 TypeRef、嵌套声明及 ExportedType 转发到实际 TypeDef，检测环和错模块。类型实参替换后仍保留定义映像，不能以同名或同号令牌合并。缺少真实目标报 `ResolutionFailed`，不默认为可执行。

### 6.2 位宽、数值和计费

`src/il/decode.cpp` 保留前缀序列、真实位置和下一偏移。受检前端验证前缀与目标的组合、跳转边界、异常区以及栈类型。前缀和目标共用一个计费位置。报告同时保留原始编码与计费事件，不能给组合中的每个前缀重复扣步。

`src/interp/numeric.cpp` 与 `float_ops.cpp` 区分存储宽度、栈宽度及有符号解释。用高位非零值检查窄存储和再加载，分别覆盖符号扩展、零扩展、受检溢出、除零和移位边界。非受检整数运算按相应位宽保留低位。整数存储相同不能据此互换名义类型或取得可写别名。

浮点槽按原始位装拆，区分单精度和双精度。x64 在单个数值操作内保存并设置 MXCSR，离开时恢复，宿主回调和追踪不能继承临时环境。比较分别处理无序谓词，保留负零和可观察的 NaN 位差。受检实数转整数先排除非有限值，向零截断后验证目标范围，例如 −0.9 可转为无符号字节 0。此目标的非受检浮点转 32 或 64 位整数对 NaN 给零，越界饱和。窄化另核对实际目标宽度。其他平台不得照抄结果。

### 6.3 类型化引用与托管变参

`mkrefany` 要求精确类型的可写借用。栈布局的两个机器字分别对应受检位置和域内类型身份，另维护真实借用、所有者与类型记录。拒绝只读映像地址、自覆盖和伪造字节。复制经验证的值须同步复制记录，使数组元素、字段及跨帧地址在收集时仍可追溯。正常帧、筛选和异常展开后都须复核所有者。不能把位置放入长期存储或让其跨越来源帧寿命。

`refanyval` 要求类型精确相等。Int32 和 UInt32 即使宽度相同也须走 InvalidCastException。匹配后取回原位置，写入必须能由原持有者观察。`refanytype` 构造域内运行时类型句柄。只有经审查的框架生产者可返回类型化引用。参照 [CoreCLR 的取值检查](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/TypedReference.CoreCLR.cs#L15-L28)，实际借用与保活由 `src/vm/managed_values.cpp` 管理。

此目标的变参限定同模块静态托管调用，调用约定 5，结果及全部参数为无修饰 Int32，参数总数至多 1024。MemberRef 须以对应 MethodDef 为父，哨兵位置等于固定参数数。无可选项可直接引用 MethodDef。拒绝跨模块、入口直调和错误签名。按调用点将可选值复制到被调帧的独立四字节单元。`arglist` 通过帧代际和额外来源记录定位实参，筛选器使用所属方法帧。ArgIterator 校验受信字段布局、剩余数和游标。游标副本分别推进，不能在撤帧后继续读。

`argument_frames.cpp` 只使用全部已接纳来路的可选参数数目下界。新增空实参来路后须重算，撤销原来“至少有一个”的推断，保留耗尽时的异常边。参照平台本身拒绝变参时记录具体异常与环境，不能当作 NovaCLR 执行结果。

### 6.4 静态转移与继续点

`src/prepare/call_plan.cpp` 的普通转移限同映像、默认调用约定、非泛型静态托管正文，参数均为 Int32，结果为 Int32 或 void。排除构造、同步、服务和实例调用。先核验异常区、来源帧中仍活跃的位置及返回契约。受保护区、尚需清理、借用可能逃逸或存在不兼容根时不得替换。

- `jmp` 要求空求值栈、参数和结果精确相同。转发当前参数，包括 `starg` 改写后的值。
- `tail. call` 仅允许直接调用，栈上恰好是出站实参，结果相容且字节上紧邻 `ret`。参数个数可改变。不得把不支持的形态静默改成普通递归。
- `src/runtime/call_driver.cpp` 再查源目标、槽数、根、继续点和替换资格。替换当前帧，保留父调用的返回与展开位置。转移处和真实目标分别计费，不再执行旧帧的 `ret`。预算不足时只允许出现完整轨迹的前缀，禁止重放。
- 无调试器时 `break` 计一次通知并继续。`no.` 的有效掩码组合仍在准备期拒绝，非法掩码按格式错误处理。同补丁参照对专项的三个有效掩码用例抛 InvalidProgramException，当前拒绝形态与之不同，保留差异。

### 6.5 块操作、别名与内存序

`src/vm/block_ops.cpp` 先检查所有参与区间再动目的地。长度为零也要检查借用与写权限。非零操作检查实际对齐，`unaligned.` 只接受 1、2、4 且须适用于相应操作。单次块操作上限 16 KiB，借用数组的一个元素不代表可访问整段数组。超限、越界、只读、过期或引用投影错误时，用目的区及相邻哨兵前后快照验证没有部分提交。

| 操作 | 必须保持的语义 | 反证输入 |
| --- | --- | --- |
| `cpobj` | 按令牌布局核对两端每个完整引用位置及其间的非引用区，允许精确同址 | 两端字节数相同但缺引用槽，或只重叠半个值 |
| `cpblk` | 原样复制无引用区，非空时区间必须分离 | 非空同址、部分重叠、覆盖引用或内部地址 |
| `initblk` | 只使用填充值低八位，限定无引用区 | 跨引用边界，即使填充值为零 |
| `readonly. ldelema` | 只读借用可以读或作复制源 | 经别名写回，或以零长度当成写许可 |

`volatile.` 的受检字段路径限定单前缀的实例或静态读写及已支持的整数、原生整数和引用槽。当前驱动对字段别名保守地在写前做 release、读后做 acquire。其他指令组合需要各自证明。读后写不会因此变成一次不可分割更新。

`src/vm/atomic_access.cpp` 在执行租约内核验 4 或 8 字节宽度、自然对齐、可写性和结果槽。读后 acquire、写前 release，交换、比较交换和交换加使用顺序一致屏障。引用按对象身份处理，禁止引用加法，更新必须经过受检引用写入。测试比较交换须包括失败时返回旧值且不改目的地、负零和不同 NaN 位型。屏障只提供顺序保证。若出现不受同一执行租约约束的别名，需要另证不可分割性及暂停、回收的交互。

### 6.6 ISA、软件回退与服务撤权

`src/bcl/net10/service_catalog.cpp` 按已授权 CoreLib、外层和嵌套类型、方法签名、标志及正文形态分类。调用者受限项还要核对真实来源，依赖消费链的项须整段证明。编译调用程序与实际服务执行分别复核绑定和槽形态。服务标识是操作类别，不接受来自元数据的可执行地址。

当前标量配置将向量加速和 x86 ISA 能力均报告为假。核验锁定包内 74 个 x86 自调用布尔探针，包括嵌套类型。直接触达未授权的自调用硬件操作时在准备期返回 Unsupported。宿主 CPU 支持某指令不构成授权。保留 [BitOperations 的原版软件分支](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Numerics/BitOperations.cs#L395-L430)，记录探针结果、实际分支、后续原始 IL 和输出。目录分类的 74 项不能直接计为执行命中。

未识别的外部导入、运行时实现及没有合法正文的目标不能进入解释器。普通有正文的方法仍须走受检准备。用同字节无授权副本、同令牌另一映像、错误消费点、删除必需服务登记和普通业务递归做对照。撤权导致占位递归、无依据常量折叠或越权接管时停止验收。不能把正常递归统一识别成占位，也不能给任意缺失服务补一个默认结果。

## 7. 影响范围

装载器负责身份快照，类型系统负责绑定，前端和准备器负责语义证明，VM 管理借用及写入，调用驱动负责继续点、执行事件和首错。沿用已有 ABI 与故障处置。内部地址、私有类型编号和可选参数记录不可作为宿主句柄。实现包变更影响上述全部缓存及 [产品复核](030-release-evidence.md) 的输入。

## 8. 风险与应对

- 合法调用可能在更深的依赖处失败。按首次未满足条件保留映像、令牌、IL、阶段与原因。修复一处绑定后须重跑原程序，不得以首错后移作为行为一致。
- 只见过一次正常分支会漏掉空实参、别名写入或异常清理。补充不同来路与预算中止，校验旧假设已撤回。
- 准备拒绝不能证明运行时写入具有原子性。块执行表与直接 VM 内存快照分开验收。借用检查另须覆盖帧撤销和跨收集存活。

## 9. 测试方案

从仓库根使用 Windows x64 MSVC Developer PowerShell 7.2 以上、Python 3.11 以上和 SDK 10.0.403。第一步只读核对当前目标。失败先查安装版本与实现目录，禁止用重生清单掩盖输入漂移。

```powershell
$dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
$fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
./tests/kernel/framework/manifest.ps1 -Framework $fx
```

随后按 [TASK-069、TASK-072](../tasks/TASKS.md) 建立同修订的 Debug、Release 构建和安装，保留其 `$work`、`$dn`、`$fx`。以下从同一份原始输入复验。源树、安装头和静态库必须同修订同配置，私有观察器不可跨修订链接。每次用新目录，任一步出错停止该组合并保存现场。

```powershell
$ErrorActionPreference = 'Stop'
$run = Join-Path $work ('target-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $run | Out-Null
./tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir "$run/ref"
$cases = "$run/ref/original/KernelCases.dll"
foreach ($config in 'Debug','Release') {
    $prefix = "$work/sdk-$config"
    $lib = "$prefix/lib/novaclr.lib"
    $out = "$run/$config"
    $snap = "$out/snapshot"
    New-Item -ItemType Directory -Path $snap -Force | Out-Null
    Copy-Item -LiteralPath src,"$prefix/include" -Destination $snap -Recurse
    Copy-Item -LiteralPath $lib -Destination $snap
    $opt = @{Dotnet=$dn; Configuration=$config}
    ./tests/kernel/framework/run-manifest.ps1 @opt -Prefix $prefix -Cases $cases -OutDir "$out/package"
    ./tests/kernel/integers/run.ps1 @opt -Snapshot $snap -OutDir "$out/integers"
    ./tests/kernel/numeric/run.ps1 @opt -Snapshot $snap -Group Numbers -OutDir "$out/numeric"
    ./tests/kernel/typed/run.ps1 @opt -OutDir "$out/typed"
    ./tests/kernel/typed/verify_handles.ps1 -Source $PWD.Path -Library $lib -Config $config -Dotnet $dn -OutDir "$out/handles" -TypedCases "$out/typed/TypedCases.dll" -Iterator
    ctest --test-dir "$work/aot-$config" --output-on-failure --no-tests=error -R '^kernel\.(atomic_bits|atomic_gc|block|catalog|typed_verify|tail_verify|float_machine|numeric_machine)$'
    if ($LASTEXITCODE) { throw 'kernel checks' }
    $args76 = @('--source','.','--runtime',$fx,'--candidate',$lib)
    if ($config -eq 'Debug') { $args76 += '--debug' }
    foreach ($suite in 'block','tail') {
        python -B "tests/kernel/$suite/run.py" @args76 --out "$out/$suite"
        if ($LASTEXITCODE) { throw $suite }
    }
    python -B tests/kernel/coverage/il/measure.py @args76 --fixtures "$run/ref" --out "$out/il"
    if ($LASTEXITCODE) { throw 'IL measurement' }
    python -B tests/kernel/coverage/il/test_measure.py "$out/il"
    if ($LASTEXITCODE) { throw 'IL replay' }
}
```

检查 CTest 确实列出八个所选测试。普通测量退出 0 仅表示记录核对通过。另用新目录给 `measure.py` 增加 `--require-complete`。仍有未执行编码时须返回 3。详见[编码口径](../../tests/kernel/coverage/il/README.txt)、[块断言](../../tests/kernel/block/README.txt)和[帧断言](../../tests/kernel/tail/README.txt)。`typed/run.ps1` 只生成微软参照，另查 `handles/result.log` 的真实调用与压力回收。保留命令、工具版本、输入及制品摘要、标准输出、错误输出和退出码。

## 10. 迁移与回滚

升级时先平行核验新的实现包与引用表，再绑定服务和重新生成计划。对旧版摘要、跨包重定向及撤权做负控。任一必验项失效即停止新增调用，按协作关闭规则排空并释放旧上下文。恢复整套已核验的应用、库、框架和配置，静态库变更后重新链接宿主。重新装载和复验，拒绝旧句柄、旧帧及旧代码。

## 11. 实施顺序

1. 冻结目标、工具、实现文件与独立参照。按实际元数据核对角色、重定向及失败位置。
2. 逐条确定操作数、布局、合法前缀、根和计费。先验证拒绝无副作用，再测最小执行和真实组合。
3. 先登记服务及其拒绝对照，再允许目标事实参与分支证明。新来路改变事实时重验所有受影响目标。
4. 重放同一制品的观测表、失败突变和恢复样例，向 [TASK-074](../tasks/TASKS.md) 提交原始记录及缺件清单。

## 12. 验收

按 [TEST-076](../development/acceptance.md) 分四组判定，分别列出作者自检、隔离复验与独立接手的范围。

1. 清单应重建 172 份实现文件，共 63,196,496 字节。逐件末字节变异均拒绝。核对 932 条包内 AssemblyRef 成功，其中 126 条重定向，另 33 条包外引用拒绝，14,449 个 TypeRef 指向真实定义。错角色、同名、额度溢出后不得发布句柄，重新建域可恢复。
2. 逐位对照数值正常值与异常，核对真实加载宽度、前缀和位置。块专项的 37 项须核验结果、完整轨迹或精确拒绝。另查 VM 失败前后字节、引用和根。未提供写入前后证据时不得声称无部分提交。
3. 对正确及错误类型、空与非空变参、复制游标、过期借用分别核验。转移专项核对 40 项、18 项独立参照、12 次单条件突变拒绝及恢复。两种 4096 次递归的帧峰值均应为 1，目标位置必须实际进入。另查服务撤权、合法递归和软件回退的独立轨迹。
4. 对 219 个编码逐行比对静态出现、解码、受检位置、真实计费、结果和目标差异。区分独立指令体、业务 DLL、框架原版 IL 和投影事件。`NOT_EXECUTED` 保留为未观察，不能按拒绝或静态出现消账。删轨迹、错映像、重行、错后端及虚构转移均须使重放失败。缺少严格完成证据时保留未完成项。
