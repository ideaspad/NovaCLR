# 原版 BCL 第三阶段 · 标量方法与跨程序集异常

2026-12-26，Windows x64，基准提交 3b234c8 加工作区变更。使用 MSVC 19.44、C++17、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。微软工具链编译样例、读取元数据并在独立进程提供预期值。被测宿主通过 C ABI v1 显式加载 DLL，调用 NovaCLR 静态库。宿主运行时不借用微软 VM。

## 这批迁移了什么

[48 个声明](bcl-phase3/changes.csv)的直接静态调用由 NovaCLR 解释微软原版 IL。按方法名划分为 15 个 Abs、24 个 Clamp 和 9 个 CopySign。按声明类型划分为 20 个 Math、2 个 MathF 和 26 个基础数值类型重载。这里的计数针对方法签名。每个签名在整数内建、带类型选择器和共享执行代码中的改动数量不同。

- [整数内建](../../src/ir/intrinsic.h)再撤销 Math 与 Int32 的 Abs、Clamp 以及 Int32.CopySign 共五个入口。与[上一批](bcl-phase2.md)合计 11 个包装方法改走原版路径。[整数操作](../../src/bcl/net10/integer.h)保留退役编号的空位。17 个包装仍复用 11 种整数操作。
- [带类型选择](../../src/vm/typed/math_scalar.cpp)和[本机整数](../../src/vm/typed/native_integer.h)撤销本批直接替代。[约束泛型](../../src/vm/typed/generic_number_execute.inc)仍有单独分派，不能用普通静态调用的证据认定其已迁移。
- [方法选择器](../../src/vm/managed_calls.cpp)优先复用已验证的 Int32 标量图。需要宽标量、浮点或异常时，[构建器](../../src/vm/typed/linked_scalar.cpp)校验目标映像、签名、局部变量、闭合实参、控制流和可达调用。运行后不换路径重试。缺少 System.Runtime 或 System.Private.CoreLib 均应拒绝。
- [执行器](../../src/vm/typed/linked_execute.inc)在堆上保存外部帧和继续执行的位置。外部帧与本地帧共享异常对象、搜索、深度和步数。原生异常处理块先退出，再继续托管搜索，避免多层展开耗尽本机栈。重抛保留来源，调用方的筛选器可以再次进入库方法。

## 如何区分原版方法和 VM 服务

例如调用 Math.Abs(Int32.MinValue)，原版方法判断溢出，进入 Math.ThrowNegateTwosCompOverflow，执行到 IL_000A 的 throw。反序上下界由 Math.Clamp 进入闭合的 Math.ThrowMinMaxException&lt;T&gt;，在 IL_001B 抛出。调用方可捕获、执行 finally 或重抛。未捕获时诊断同时提供调用者和真实抛出位置。原始方法定义、IL 字节、调用操作数及关联顺序由[独立核验器](../../tests/compat/bcl_audit/math_proof.py)对照程序集复查。

六个服务定义为 Unsafe.BitCast、Vector128.get_IsHardwareAccelerated、SR.GetResourceString、SR.Format 和两个异常的字符串构造器。VM 只接受对应 CoreLib 定义与受支持的签名、实现标志及泛型实例。Vector128 在此解释器中报告未加速，只有证明硬件分支没有其他入口时才能跳过。装箱仅供本批格式化使用。中性资源取自加载的 CoreLib，资源字符串与用户字面量分开，格式化结果按调用创建。尚未验证本地化资源和任意对象格式化。

## 迁移前后实测

[专项入口](../../tests/compat/bcl_audit/phase3.py)在九组共同用例中为普通宿主和审计宿主提供同一批 DLL、调用次序和预期值。额外的缺件和等宽签名错配只在普通宿主执行。异常已在调用者捕获时，ABI 可以成功返回。两者都不能把已展开的被调帧计作成功返回。

[原版方法清单](bcl-phase3/math-methods.tsv)和[专项汇总](bcl-phase3/math-summary.json)覆盖 182 个入口，每个入口接收 5 个输入。910 次调用按根方法划分为 210 次 Abs、570 次 Clamp、130 次 CopySign。719 次正常返回，191 次在原版辅助方法内抛出并在调用方捕获，其中反序边界 170 次、溢出 21 次。74 个原版方法定义形成 85 个闭合实例，6 个服务定义形成 11 个实例。2,438 次进入恰好对应 1,979 次正常返回和 459 次展开。另有 191 次抛出和 938 次服务分派，共 6,005 条事件。

- 在保留旧路径并优先选择原版的构建上采集，再移除普通静态绑定。两次的调用 DLL、预期值、分派与原版事件逐字节相同。移除后对未加载两个依赖、仅缺 CoreLib、仅缺 System.Runtime 三组输入分别验证 910 次拒绝，保留输出哨兵。
- [旧实现的差异](bcl-phase3/clamp-differences.tsv)按原始位记录 18 个不同的浮点输入，其中 2 个负零、16 个 NaN 边界。每个 Double 用两个 Int32 入口观测。4 个输入的高低字同时出错，因此对应 [22 次旧输出错误](bcl-phase3/clamp-words.tsv)。迁移后全部与 .NET 10.0.14 的预期位相同。
- [调用图破坏测试](../../tests/compat/bcl_audit/linked_mutations.cpp)对 85 个方法实例各改 3 项、150 个调用边各改 3 项、215 个调用者各改 8 项，共 2,425 次。必须拒绝并核对原始 Token 和 IL 偏移。另用同步实现标志替换资源方法，两个宿主均须在进入前拒绝并能在原件恢复后继续运行。
- [负例工具](../../tests/compat/bcl_audit/test_math_mutations.py)分开校验方法体结构和冻结结果。交换同一入口的负零和 NaN 调用树时，即使所有计数相同，完整事件流的摘要也会变化。错误汇总、错方法表及 15 种原有错配分别拒绝，恢复后重新核对原件。主组还有独立的[伪造证据检查](bcl-phase3/report-negative.log.txt)。

## 栈、资源与预算

[外部调用](../../src/vm/typed/linked_execute.inc)的继续执行位置随托管帧存放。[本地分派](../../src/vm/typed/execute.cpp)先完成解析和审计，退出分派函数后再调用下一层方法或委托。旧路径在 MSVC Debug 默认 1 MiB 栈上可由递归的 Array.ConvertAll 和 List.Exists 触发进程异常 0xc00000fd。现在数组、列表和不可变集合的回调各自保留接收者与实参。ImmutableArray 的投影路径不再为其他生成器操作预留同一份本机栈帧。

[深度测试](../../tests/compat/bcl_audit/depth_cases.py)先读取可执行文件的 PE 头，要求 x64、栈保留量 1,048,576 字节。16 种调用序列各运行 5 次，覆盖第 64 层、拒绝第 65 层、同一上下文再执行浅层与深层调用。超限应返回 7，不能覆盖结果。另核对回收后列表内容、投影时发生分配与异常、异常来源、筛选器重入和资源串身份。

[图规模测试](../../tests/compat/bcl_audit/graph_limits.py)核对 128 和 129 个方法实例、4,096 和 4,097 字节单方法 IL、128 和 129 个外部入口。同一 MemberRef 重复调用不多计，分别交换两种外部图的绑定顺序。每台宿主 40 次成功和 20 次受控拒绝。[计划构建测试](../../tests/compat/bcl_audit/scalar_limits.cpp)另外修改私有解析结果中的本地 IL 长度，用可跳过的合法指令表隔离验证器工作量。旧版将外部图与本地预算分开，曾接受 1,048,577 字节。修复后，两种图都接受恰好 1 MiB，总量增加 1 字节即在原调用地址返回 7。该项直接测试计划构建器，未将改写后的内存视图当作合法 PE 文件输入。

## 全量审计口径

[审计汇总](bcl-phase3/summary.json)记录五张表及[调用事件汇总](bcl-phase3/linked.json)的 SHA-256。[变动表](bcl-phase3/changes.csv)逐声明对比第二阶段。172 个实现程序集各自装载成功，54,285 个声明可静态映射，317 个仍待解析。实际执行来源依据优先组的 7,114 个入口和 35,570 行输入。未命中的签名保留未知。

| 实际路径，互斥计数 | 第二阶段 | 第三阶段 |
| --- | ---: | ---: |
| 只观察到原版方法 | 11 | 59 |
| 同一声明分别观察到原版和原生分派 | 0 | 16 |
| 只观察到原生分派 | 20,065 | 20,003 |
| 执行来源未知 | 34,526 | 34,524 |
| 合计 | 54,602 | 54,602 |

本批 46 个声明从原生转为原版，另有 Math.Abs(Int32) 和 Math.Clamp(Int32) 两个声明从未知转为原版。后两者在主组中由 Int32 的同名方法调用，直接入口由专项验证。其余 16 个声明在内层已执行原版 IL，原有直接调用仍走原生。因此原版证据覆盖 75 个声明，原生证据覆盖 20,019 个，求并集须扣除交集。

主组保留 55 条旧标量返回。新增的带类型调用有 308 次正常根返回和 12 次根异常展开。全部层级有 788 次正常退出、26 次异常退出、12 次抛出和 276 次服务调用。根与子帧分开计数，不能将服务或异常展开写成原版成功返回。格式及拒绝规则见[诊断流契约](../contracts/DATABASE.md)。

[分派分组](bcl-phase3/handlers.txt)中仍有 13,219 个普通托管候选、6,800 个边界复核项。普通候选中有 842 个没有显式调用点。[静态实例复验](bcl-phase3/candidate-instances.txt)展开 10,888 个非泛型根，共 31,518 个唯一实例。另有 2,331 个泛型候选需要真实实参。可达性不能证明某个原生实现可以删除。

## 从仓库根复验

使用 Windows x64 MSVC 开发环境、Ninja、Python 3.11 或以上版本、SDK 10.0.403，以及 10.0.14 的引用包和实现包。各输出目录必须尚不存在。失败保留日志与临时目录。运行以下命令时，除单独列出的发布预检外，每步都应成功。

```powershell
$b = Join-Path $env:TEMP ("nova-phase3-" + [guid]::NewGuid())
$p = "$b/tests/compat/priority"
$fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
$a = "tests/compat/bcl_audit"
python -B tests/compat/il/verify.py --patch 10.0.14
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON
cmake --build $b --parallel 4
cmake --build $b --parallel 4 --target bcl_audit_host bcl_limits bcl_scalar_limits bcl_linked_services bcl_linked_mutations
python -B "$a/phase3.py" --hosts $p --runtime $fx --out "$b/suite"
python -B "$a/scalar_cases.py" --hosts $p --runtime $fx --out "$b/scalar"
python -B "$a/verify.py" --hosts $p --runtime $fx --out "$b/fresh"
python -B "$a/verify.py" --replay "$b/fresh/capture" --ref "$b/fresh/ref" --out "$b/replay"
python -B "$a/migration.py" --hosts $p --priority "$b/fresh/capture/priority" --out "$b/vb"
python -B "$a/external_cases.py" --host "$p/priority_plain.exe" --out "$b/external"
& "$p/bcl_limits.exe" "$b/external/caller/bin/Release/net10.0/App.dll" "$b/external/valid/bin/Release/net10.0/Numbers.dll"
python -B "$a/effects.py" --hosts $p --out "$b/effects"
dotnet exec --fx-version 10.0.14 "$b/fresh/capture/artifacts/bin/Scan/release/Scan.dll" $fx "$b/instances.jsonl" --instances
python -B "$a/verify_instances.py" "$b/fresh/capture/scan.jsonl" "$b/instances.jsonl" "$b/fresh/report/migration.csv"
python -B tools/compat/bcl_audit/by_task.py "$b/fresh/report/ledger.csv" --output "$b/by-task.csv"
python -B tools/compat/bcl_audit/handlers.py "$b/fresh/report/migration.csv"
python -B tools/compat/coverage/replay.py --build $b --out "$b/coverage"
ctest --test-dir $b --parallel 3 --output-on-failure --no-tests=error
python -B tests/host/verify_install.py --toolchain msvc
python -B scripts/check_docs.py --all --toolchain msvc
```

这组命令从头生成引用和受保护声明。已有冻结输入时可给首次采集加 `--ref`，并在后续回放中继续指向同一根目录。实测使用已锁定的输入，按[四批回放记录](bcl-phase3/frozen.log.txt)分别复验扫描结果、原始调用、全部报表和实例。回放不再次调用 VM。每张[分任务表](bcl-phase3/by-task.csv)中的 NATIVE 和 ORIGINAL 均包含交集，按任务求并集时须扣除 overlap。原有 30,434 个直接用例索引、24,168 个缺项以及其中 5,577 个已核验的常量是独立于执行证据的另一种统计。

## 同一批源码的复验

- [专项日志](bcl-phase3/focused.log.txt)记录数值、参数宽度、异常和堆栈、两类调用图互调、深度、依赖身份、集合回调与图上限九组。每台 Release 宿主合计 1,410 行，其中状态 0 共 1,366 行、8 行异常外逸、36 行超限。普通宿主另有 2,730 行缺件和 10 行等宽签名错配拒绝。服务约束、[内部图变异](bcl-phase3/graph-mutations.log.txt)与[外部证明变异](bcl-phase3/proof-rejections.log.txt)另计。旧版失败用于定位问题，未拿它们替换 .NET 参考值。
- [Release 联合构建](bcl-phase3/ctest-all.log.txt)通过 185 项。首次未启用 AOT 的回归曾在主组索引检查失败，更新对应证据后复验。另由独立工作目录运行[基础安装复验](bcl-phase3/install.log.txt)，Debug 与 Release 各 29 项测试和四组 C11 消费者通过。Debug 普通及审计宿主在默认 1 MiB 栈各复验 330 行。以上是作者自检及隔离复跑，尚未记录独立接手。
- [AOT 和解释器](bcl-phase3/aot.log.txt)分开核对。39 个已编译入口共 11,439 行，2,224 次异常。11 个依赖 CoreLib 的入口由解释器完成 10,695 行，3,186 次异常。两组都逐预算停止复测。旧标量 AOT 不接收本批外部方法图。另有[十组差分回放](bcl-phase3/replay.csv)，其中整数组 78,336 行同时含原版和现存原生路径。
- [普通安装与格式 3 开发包](../../tests/compat/typed_sdk/README.txt)来自同一生产快照，分别通过 17 个 C# 14 入口、三组扩展、四组值消费者和 23 组实时差分。首次本地打包的构建超时，未产生可接受的包。原命令复跑通过，校验压缩文件完整性、十个成员的内容和解压后的安装。两组[独立 C11 客户端](bcl-phase3/sdk-clients.log.txt)各执行 35,570 行，标准输出与主组一致。[跨程序集错误记录](bcl-phase3/abi-errors.log.txt)来自附加 C11 客户端，两个来源各核对 179 项，含内层抛出位置、失败行、调用副作用与恢复。
- [预检](bcl-phase3/preflight-summary.json)返回 3，和 .32.1 的既有清单相比只改变安装摘要。公开成员缺直接托管索引 22,223 个，受保护成员缺 1,945 个。发布批准仍为空。未签名，未发布，未据此更新 Web 端的历史记录。

[SHA-256 清单](bcl-phase3/inputs.sha256)中 runtime 取自上文实现目录，capture 和 report 为本批重新采集的原始输入与完整表。release 是联合构建，focused 是用于专项的同源码独立构建，debug 是隔离调试构建。sdk 和 typed_sdk 分别指本机安装产物与归档的八份验收报告，evidence 指本页的同名目录。大体积扫描和分派流水由命令生成，仓库保存无损摘要和复验入口。

## 补充复验

复测默认栈时，用单独的 Debug 目录构建两个宿主。下列命令以与安装复验相同的 MSVC x64 选项重建，六组分别 80、70、45、45、30、60 行。不要传入额外的链接器栈参数。

```powershell
$debugRoot = "$b-debug"
$debugHosts = "$debugRoot/tests/compat/priority"
cmake -S . -B $debugRoot -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build $debugRoot --parallel 3 --target priority_plain bcl_audit_host
foreach ($case in "depth","exception_stack","mixed","identity","callback","graph_limits") {
    $file = if ($case -eq "graph_limits") { "graph_limits.py" } else { "${case}_cases.py" }
    python -B "$a/$file" --hosts $debugHosts --runtime $fx --out "$debugRoot/check-$case"
    if ($LASTEXITCODE) { throw "$case failed" }
}
```

按 [SDK 复验流程](../../tests/compat/typed_sdk/README.txt)准备两份安装目录，`$install` 为普通安装，`$unpacked` 为解压后的本机开发包，`$pin` 是打包进程独立打印的清单摘要。使用上面专项生成的 `exception` 输入复验 [C11 错误诊断](../../tests/compat/bcl_audit/abi_errors.c)。预检读取仓库当前的验收归档。完整兼容仍有缺项时应返回 3。另用已有的 `--ref` 输入时替换下列引用根目录。

```powershell
python -B "$a/abi_errors.py" --install $install --package $unpacked --sha256 $pin --exception "$b/suite/exception" --runtime $fx --out "$b/abi"
python -B tools/compat/coverage/preflight.py --surface "$b/fresh/ref/reference" --family "$b/fresh/ref/protected" --out "$b/preflight"
```

[混合路径](bcl-phase3/mixed.csv)按主组索引指定的直接调用见证和托管子帧对账。表内 16 个声明的所选见证共执行 80 次。[全部直接调用](bcl-phase3/mixed-sites.csv)按完整签名和真实分派统计为 1,415 次，涉及 39 个物理位置和 56 个测试入口。CoreLib 内部另有 290 次托管进入。可用[按调用点复算工具](../../tools/compat/bcl_audit/mixed_counts.py)核对，命令见[后续值类型验收](bcl-scale.md)。

## 尚待验证

范围限定为基础标量的普通静态调用、受检的无强名称应用程序依赖和本批 CoreLib 路径。Math.Abs(Decimal) 和 Math.Clamp(Decimal, Decimal, Decimal) 仍走存量实现。Decimal、Half、NFloat、Int128、UInt128 等需要单独的值类型传参及布局验证。外部方法内部的筛选器、通用静态接口分派、任意类初始化和 UnsafeAccessor 执行均未由此放开。

[TASK-054](../tasks/054-bcl-audit.md)保持 ACTIVE。后续还需将剩余原生路径按实际阻塞归并，追踪泛型实参、动态目标和继承槽。当前结果不证明完整兼容、跨程序集 AOT、Wasm32 的托管路径、发布资格或相对于其他运行时的速度。
