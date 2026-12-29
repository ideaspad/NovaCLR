# TASK-054 · 共享依赖与实测阻塞

## NY20 阻塞收口进展（2026-12-28）

在[NY20 联编](runtime-joint.md)（`stageNY20` / `relNY20` / `frozenNY20`，Windows x64 + .NET 10.0.14）中，以下早期第八批实测阻塞已通过原版 IL 与受控 VM 服务边界关闭并经双宿主复验（历史第七/八批基线口径与文件保留不动，全库分类重算留待后续批次）：

- **四个实测 InternalCall 直接绑定阻塞**：在早期已接入的 `Environment.get_ExitCode` 基础上，`z764` 完成 `JitInfo.GetCompiledILBytes`（`06004D49`）、`JitInfo.GetCompiledMethodCount`（`06004D4A`）与 `Marshal.AreComObjectsAvailableForCleanup`（`06007AFA`）的受控 VM 服务边界与拒绝/恢复校验（`icall_services.py` 全过）。
- **`System.Type.GetType()` 实例路由与 `System.Object.GetType()` 接收者/外部句柄**：`z760` 将实例 `Type.GetType()`（`06000A84`）接入原版 CoreLib IL 并扩展 `Object.GetType()` 接收者、数组与外部类型句柄（`gettype_route.py` Probe 22/22 与 GetTypeRoute 37/37 全过，保持非宽化对象拒绝）。
- **`List<int>` 扩容与接口分派**：`z766` 修复 NY19 遗留的 `List<int>.get_Capacity` 回归（`list_add_linked.py --writes` 25/25）并接入多类型闭合 `List<T>` 与 `ICollection<int>.Add`/`get_Count` 原版 CoreLib IL（`list_add_expanded.py` 55/55 双序通过）。

## 第八批结论与开发顺序

2026-12-26，Windows x64，.NET 10.0.14。[最新执行证据](bcl-signed.md)对 54,602 个声明归类。85 个仅观察到原版 IL，4 个混合，19,989 个仅原生，34,524 个未知。第八批沿用第七批的四项只读查询、运行时类型、空参数、集合及求和输入，重新生成调用记录。以下六个受限声明是**能在当前代表输入上直接重现的并集**。完整缺失绑定数仍未知，不能以六个为上限。

- [四个直接未绑定的 InternalCall](bcl-signed/icall-summary.tsv)在两套不同名称的调用者中复现。每台宿主 160 行拒绝，另有 40 行控制输入。保留[原始名称](bcl-signed/icall-original-sites.tsv)、[改名位置](bcl-signed/icall-renamed-sites.tsv)与[拒绝测试](bcl-signed/icall.log.txt)。涵盖 TASK-048 三项及 TASK-043 一项。
- [GetType 两种声明](bcl-signed/gettype-sites.tsv)中，Object.GetType 的 105 行有 75 行通过，20 行在操作数类型检查受限，10 行在后继外部类型句柄处拒绝。Type.GetType 的五行是另一个绑定，不能归入 Object.GetType 的首错。
- [调用者复核](bcl-signed/callers.log.txt)单列应用库包装的 ThrowIfNull、[隔离删除的 List.Add](bcl-signed/shared.log.txt)和 [Sum 的行为差异](bcl-signed/sum.tsv)。前两者各 15 行拒绝，均无依据计入上面的六个声明。Sum 的 60 行匹配软件参照，默认硬件宽度下有 9 行差异。两批调用者验证各拒绝[57 项错配](bcl-signed/caller-rejections.log.txt)，均以同批审核的 DLL、普通宿主与审计宿主为准。

**四个 InternalCall 已完成只读定位**。[两个隔离上下文](../../tests/compat/exitcode_binding/README.txt)核对了下表两个调用方的八个真实位置、转发目标、完整签名及方法身份。原调用方和换序调用方对 `Environment.get_ExitCode` 的引用分别是 0A00000E 和 0A000011，均指向 CoreLib 的 0600054B。见[装载与帧复验](loading-frames.md)。仍由 TASK-048 在受控子进程中验证可见进程状态，现有测试程序正常返回的退出码不能证明这个访问器已实现。对象、地址和平台依赖按[任务表](../tasks/TASKS.md)的前置条件继续。

### 当前分母

[原生直接分派](bcl-signed/handlers.txt)中有 13,209 个具有普通托管方法体的候选，另有 6,784 个[边界复核声明](bcl-signed/boundary-groups.csv)。四个混合项已含在内。6,784 项对应 7,820 个实现定义，854,017 次直接分派、72,880 次指定见证。按[静态分类](bcl-signed/categories.csv)从非泛型根追到四类依赖时，InternalCall、QCall、带 Intrinsic 标记的 IL、其他 P/Invoke 各有 7,620、7,516、7,662、7,514 个潜在根。取并集为 7,732 个，闭合实例去重后为 4,036 个。其中 627 个有相同实例的执行见证，3,409 个仍未观察。此处只表示可达关系，不能换算成需补写的原生实现数。

[边界总账](bcl-signed/boundary-counts.json)中 34,524 个未知由 24,168 个未建直接索引、9,014 个硬件异常档案以及 1,342 个其他已索引声明构成。317 个映射未决都在未知内。ISA 核对使用 priority_plain 与 compat_priority，两份同名映像中 1,756 对同名同号调用者按映像分开。[每台宿主](bcl-signed/isa-audit.log.txt)44,878 次平台不支持异常、192 次参数异常，未据此推断算术或原版方法体已执行。两批各有 [22 项拒绝](bcl-signed/isa-reject.log.txt)。[交换真实 SDK 预检](bcl-signed/sdk-preflight-cross.log.txt)也会被拒绝，恢复本批结果后通过。

下列详细表格和原始调用位置保留第七批口径。第八批的四份 InternalCall 静态表沿用第七批，已把[未观察子集](bcl-signed/icall-unknown.csv)与最新声明账逐行核对。运行记录与入口数量以本页上方第八批为准。

## 第七批原始记录

2026-12-26。Windows x64，.NET 10.0.14，工作区基于 3b234c8。[第七批全量报告](bcl-mixed.md)对 54,602 个声明逐项归属。本页将拒绝原因交给具体任务，供判断下一项开发工作。依据为[主组摘要](bcl-mixed/summary.json)、[按任务计数](bcl-mixed/by-task.csv)、双宿主最小调用与受控删除实验。后续批次沿用这些结果时须注明来源批次。

## 可以据此安排的工作

按**当前版本实际受限的唯一声明数**排序。同一项有多个站点或多个失败原因时，声明数取并集。先处理可直接定位的签名，再处理调用者的首错。每个单元的输入行数均按一台宿主计，装载顺序、重复输入及第二台宿主不扩充分母。

| 优先顺序 | 实际受限的对象 | 实测范围 | 主责和下一步 |
| --- | --- | --- | --- |
| 1 | 四个 InternalCall 的直接调用在外部成员绑定时拒绝 | 四个键各一项。TASK-048 三个，TASK-043 一个。每个键两个不同的调用者 | TASK-025、048、043 逐个核对运行时或平台契约、受检入口和失败语义。先让只读查询到达受检服务，再单验返回值 |
| 2 | System.Object.GetType 的接收者和类型句柄 | 同一个声明，6 个调用者，30 行受限。另有 75 行成功 | TASK-027、025、036 分开验证对象和数组投影、运行时类型与外部句柄。保留 null 及派生类型行为 |
| 2 | System.Type.GetType 实例方法未绑定 | 单独一个声明，RuntimeId 的 5 行 | TASK-036、025 先核对 CoreLib 06000A84 的实例方法路由，避免按同名静态查找或 Object 处理 |
| 另列 | 经过应用库包装的 ThrowIfNull | 三个包装调用点各 5 行拒绝，仅确认应用库入口限制 | TASK-025、030 先支持受检 void、Object、String 签名及字符串来源，再追内层实际抛出。未证明 BCL 内部缺失绑定 |
| 隔离删除 | List&lt;Int32&gt;.Add | 仅删掉旧绑定后的一个声明，三个调用点，15 行拒绝 | TASK-039、025、027、028、029 先补闭合实例接收者和字段取址，核对扩容及恢复后再考虑删除 |
| 行为对照 | Enumerable.Sum 接收 Int32 数组 | 60 行均经原生分派，软件参照全匹配，本机默认 SIMD 有 9 行差异 | TASK-040、025、031、034 先支持真实接口实参、Span 投影和受约束算术，保留软件与硬件两种溢出顺序 |

同一错误文字不能作为归并键。实测中至少有六个不同的公开声明在某些输入或位置受限。它们包括四个直接绑定拒绝、Object.GetType 和 Type.GetType。上表其他三项没有增加当前版本的这个并集。它不预测修复后会新增多少正常通过的声明。缺件、刻意错配、硬件禁用和计数预算另验。

## 四个可复现的直接绑定拒绝

由[声明与方法签名](bcl-mixed/icall-unknown.csv)映射至 [CoreLib 定义](bcl-mixed/icall-boundaries.csv)。实现映像 MVID 为 `47f87616-cc44-40db-91db-a39140060003`，SHA256 为 `69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28`。四个方法的类型及方法实参均为空。完整程序集身份与调用链见[原调用者](bcl-mixed/icall-original-sites.tsv)和[改名换序的第二个调用者](bcl-mixed/icall-renamed-sites.tsv)。每行原调用者第一个输入均为 0。

| 方法 | 定义及签名字节 | 原调用方法与首错 | MemberRef | 换序后的调用者 |
| --- | --- | --- | --- | --- |
| Environment.get_ExitCode | 0600054B · 000008 | ExitRead 06000001 IL_0009 | 0A00000E | State 06000004 |
| JitInfo.GetCompiledILBytes | 06004D49 · 00010A02 | Bytes 06000002 IL_000D | 0A00000F | Volume 06000003 |
| JitInfo.GetCompiledMethodCount | 06004D4A · 00010A02 | Methods 06000003 IL_000D | 0A000010 | Count 06000002 |
| Marshal.AreComObjectsAvailableForCleanup | 06007AFA · 000002 | ComAvailable 06000004 IL_0007 | 0A000011 | Present 06000001 |

[脚本](../../tests/compat/bcl_audit/icall_cases.py)与[输入](bcl-mixed/icall-inputs.sha256)固定两份调用程序集。正序、逆序、不提供框架和同上下文恢复场景各有两份调用者、四个目标及五个输入。[每台 160 行拒绝及 40 行对照](bcl-mixed/icall-summary.tsv)都与预期相符。正确加载时即有[状态 5 与未变哨兵](bcl-mixed/icall-original-loaded.priority_plain.log.txt)，没有失败调用的原生或托管进入事件。[恢复对照](bcl-mixed/icall-renamed-recovery.bcl_audit_host.log.txt)另验原版、原生和普通入口。[八个反例](bcl-mixed/icall.log.txt)覆盖错误访问器、相同签名换目标、位置和输出等。

主组有 6 个直接对应 InternalCall 的来源未知声明、7 个方法定义。另三个方法是 ExitCode 写访问器、Marshal.GetExceptionCode 和 GetExceptionPointers，只读取元数据。每个定义在 v1 的可确定反向路径均只涉及自身所属的一个声明。[四个非公开回调](bcl-mixed/icall-callbacks.csv)的上层是 [ldftn](bcl-mixed/icall-edges.csv)，实际调用与扩散范围未知。以上新探针留在专项，未把冻结的主组改写为已经命中服务。

## 其他首错如何去重

在第七批可确定的 v1 定义边中，Type.GetType 06000A84 仅反查到自身的一个声明。与上面四个 InternalCall 的静态并集合计五个。Object.GetType 060006EB 则可反查到 4,609 个不同声明，不能将其等同于接收者或后续句柄获取时受阻的声明数。

[四个调用的原始复现](bcl-candidates.md)和[逐站点诊断](bcl-mixed/first-errors.log.txt)给出具体上下文。[两组重名方法](bcl-mixed/wrapper-declarations.csv)各有独立声明身份。

- Object.GetType 的 ByteSelf、Arrays、Strings、List 各五行是状态 3 的操作数类型不匹配。Bytes、Exception 各五行是状态 5 的外部类型句柄拒绝，首错分别在 IL_000B 和 IL_000A，早前的 GetType 位置分别为 IL_0006 和 IL_0005。不能把后续句柄的错误移到 GetType 调用点。另五行 RuntimeId 在 06000016 IL_000A 调用 Type.GetType，目标 06000A84 体内 IL_0001 到 Object.GetType 060006EB 仅有静态证据。
- ForeignRef、ForeignScalar、ForeignNested 分别在 06000006 IL_0011、06000007 IL_0001、0600000B IL_0001 处遇到未绑定包装方法、外部字面量限制及嵌套调用限制。ThrowIfNull(Object,String) 直调可观察到原生分派。Queue.CopyTo 的原版方法体静态引用同一方法，现行原生复制路径未进入该方法体。
- [List 消融对照](bcl-mixed/shared-final.log.txt)的绑定键含 CoreLib 映像、0600A450、类型实参 Int32、空方法实参、签名 2001011300。Resize(0) 在 06000002 IL_0012 操作数 0A000011 拒绝。Before、After 在各自 IL_0011 遇到同一目标。限定两个声明的反例中，Add 与 AddRange 均静态可达，只有 Add 有实测受阻证据。重复边和环不重复计数，ICollection&lt;Int32&gt;.Add 接口候选保留未知。恢复后原 25 行与轨迹重现。
- [回放断言](bcl-mixed/callers.log.txt)逐项检查宿主、调用者、结果、轨迹与恢复。[42 次变异](bcl-mixed/caller-final-reject.log.txt)覆盖换实参、伪造额外调用、重复执行、掩盖溢出及丢失首错。完整分派字节限于这一批及对应 ISA 条件。

## 如何读全量统计

[四类依赖](bcl-mixed/categories.csv)按定义只选一个主类。共 137,880 个实现方法定义，131,802 个带 IL。带 Intrinsic 标记的有 2,877 个，其中 46 个按 InternalCall 计，1 个为抽象方法。QCall 不重复计入其他 P/Invoke。

| 主类 | 方法定义 | 按直接定义边回溯的声明 | 非泛型候选中潜在根 | 闭合实例 | 有同实例证据 | 未观察 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| InternalCall | 207 | 22,967 | 7,622 | 102 | 58 | 44 |
| QCall | 390 | 22,606 | 7,518 | 96 | 0 | 96 |
| 带 Intrinsic 标记的 IL | 2,830 | 26,046 | 7,664 | 3,698 | 569 | 3,129 |
| 其他 P/Invoke | 821 | 22,470 | 7,516 | 140 | 0 | 140 |
| 去重并集 | 4,248 | 26,451 | 7,734 | 4,036 | 627 | 3,409 |

定义边含声明自身。闭合图另有 94 个无方法体实例，四类与无体合计 4,130 个实例，涉及 7,752 个去重根。核对主组原生指定位置、原版解释及显式服务三种证据时，须按完整实例取并集。存在同一实例的记录不证明从每个静态根都执行过对应调用。3,409 个未观察实例不能登记为 3,409 个缺失绑定。四类的全量唯一缺失绑定数仍为未知。

### 哪些 C++ 入口还要保留

13,211 个有普通方法体的声明是审核替代的第一组。在[原生处理分组](bcl-mixed/handlers.txt)按实际处理函数定位，在原始 report/migration.csv 逐声明核对。没有原版同条件对照、性能和可见副作用证据时，不能把现有原生调用批准为热点优化。尚无全量已批准的热点统计。

对另外 6,786 个原生复核声明，[逐条检查](../../tests/compat/bcl_audit/boundary_check.py)连接了 7,822 个方法定义及 860,287 次直接原生调用，其中 73,010 次在指定见证位置。按[定义和机制](bcl-mixed/boundary-basis.csv)区分以下三组。

- 371 个有定义级依据。61 个 InternalCall、206 个 Runtime 委托、81 个方法体仅自调用后返回、23 个 Unsafe 方法体仅抛平台不支持异常。由此可以要求底层服务或专门审查，不能推导所有外层逻辑都应原生实现。
- 112 个能定位特定 VM 机制。应分别保留运行时类型、字符串布局、字节解释等能力，继续核验外层托管算法。例如 Object.GetType 有 228 次直接原生分派。Unsafe.BitCast 有 45 次直接分派（含五次错宽对照）和 250 次原版帧内服务。见[服务](bcl-mixed/boundary-services.csv)、[类型与转换](bcl-mixed/boundary-casts.csv)和[源码摘要](bcl-mixed/boundary-sources.csv)。
- 余下 6,303 个仍需按[分组](bcl-mixed/boundary-groups.csv)复核访问器、动态目标、标记方法及字符串算法。抽象方法的声明和实际接收者分开，开放实参不作闭合实例推断。两次独立读取对比和[形状变异](bcl-mixed/basis-check.log.txt)均通过。

### 未知项和异常覆盖

[第七批来源](bcl-mixed/boundary-counts.json)中的 34,524 项未知由以下三组组成。

| 分组 | 唯一声明 | 已确认和待补内容 |
| --- | ---: | --- |
| 没有直接托管索引 | 24,168 | 其中有 5,577 个常量内联用例，317 个实现映射未决也在未索引集合内 |
| 硬件禁用异常专项 | 9,014 | 两份 Isa.dll 使用不同映像摘要，1,756 个同名同号方法不合并。每台宿主 45,070 行仅校验异常 |
| 其他有索引且执行来源未证实 | 1,342 | 812 个字段、525 个 IL 声明、5 个抽象声明 |

[ISA 验证](bcl-mixed/isa-audit.log.txt)确认 44,878 次 PlatformNotSupportedException 和 192 次 ArgumentOutOfRangeException，后者来自 48 个 AVX2 Gather 的四种无效缩放。包括 470 个 Wasm 命名空间方法，实际执行平台仍为 Windows x64。两套调用与主组按完整声明键均无交集。[错批和错样本](bcl-mixed/isa-reject.log.txt)均被拒绝。全量其他组是否还有仅异常覆盖项仍未知。主组 89 个原版声明都有正常返回，两个内部抛出辅助只发生异常展开。

## 从仓库根复验

当前从[第八批构建](bcl-signed.md)取同批文件。`verify_boundaries.py`、`isa_audit.py` 和 `test_isa_audit.py` 默认使用[第八批委托原件](bcl-signed/delegate-refs.json)和 `tests/compat/coverage` 下另外七份原件，按[八份文件的原始摘要](bcl-signed/inputs.sha256)核对整批。开放委托夹具改动后，当前索引使用重新采集的委托报告。默认检查单独验证新报告的源码和轨迹，再核对新旧两份报告除夹具摘要外的所有内容。将当前索引目录显式传给历史检查会触发 `wrong coverage batch`。

使用外部原件时，把 `$coverage` 指向同批完整的 coverage-stage 目录，并给上述三个脚本的命令追加 `--coverage $coverage`。显式目录必须单独提供八份原件，ISA 复验还须配套该批原始夹具源码。复验第七批时使用第七批的完整目录、普通宿主、审计宿主、兼容性宿主、安装预检及采集目录。只重新编译同名文件不能复现二进制身份。

历史复验按[第七批构建](bcl-mixed.md)准备同一源码、MSVC x64、PowerShell 7、Python 3.11+、.NET SDK 10.0.403、10.0.14 的运行时及引用包。按下述命令生成与报告同批的四组调用方和实例文件。若已按[候选页](bcl-candidates.md)生成同批原件，直接从 icall_cases.py 续跑。以下用 `$b` 表示同一构建与输出根，`$r` 指 verify.py 的审计输出，`$p` 为双宿主目录。每个输出目录须新建。使用旧批次时须同时复原对应源码、宿主及完整报告。

```powershell
$a = "tests/compat/bcl_audit"
$r = "$b/audit"
$fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
$p = "$b/tests/compat/priority"
dotnet exec --fx-version 10.0.14 "$r/capture/artifacts/bin/Scan/release/Scan.dll" $fx "$b/instances.jsonl" --instances
python -B "$a/verify_instances.py" "$r/capture/scan.jsonl" "$b/instances.jsonl" "$r/report/migration.csv"
python -B "$a/list_add.py" --build $b --runtime $fx --out "$b/list"
python -B "$a/gettype_cases.py" --hosts $p --runtime $fx --capture "$r/capture" --out "$b/gettype"
python -B "$a/argument_null.py" --hosts $p --runtime $fx --out "$b/argument-null"
python -B "$a/sum_cases.py" --hosts $p --runtime $fx --gate portable --out "$b/sum"
python -B "$a/icall_cases.py" --hosts $p --runtime $fx --out "$b/icall" --report "$r/report"
python -B "$a/test_shared_blocker.py" --build $b --runtime $fx --list "$b/list" --report "$r/report" --scan "$r/capture/scan.jsonl" --shapes "$b/instances.jsonl"
python -B "$a/verify_callers.py" --capture $b --hosts $p
python -B "$a/test_caller_evidence.py" --capture $b --hosts $p --out "$b-caller-mutations"
python -B "$a/verify_boundaries.py" $r "$b/instances.jsonl" "$b/boundaries"
```

从[Span 采集脚本](../../tools/compat/coverage/span_refs.py)对应版本的调用点采集目录取 Surface.dll，亦可使用同一读取器产出的 priority-calls.jsonl。以下命令用于从头准备 `$accept`。若已有同批的 fresh、probes、preflight 目录，直接使用原件。若采集时用 `--ref` 指定了外部引用目录，将 `$ref` 设为实际目录。同名映像仍须比较摘要。

```powershell
$accept = "$b/accept"
$c = "tools/compat/coverage"
$w = "$accept/probes"
$ref = "$r/ref"
New-Item -ItemType Directory -Path $w | Out-Null
Copy-Item -LiteralPath $r -Destination "$accept/fresh" -Recurse
$clients = @("--native", "$p/compat_priority.exe", "--plain", "$p/priority_plain.exe")
python -B "$c/priority.py" @clients --out "$w/priority"
python -B "$c/span_refs.py" @clients --output "$w/span"
python -B tests/compat/priority/hardware/isa_direct.py build --directory "$w/isa-reference"
python -B "$c/isa_refs.py" --folder "$w/isa-reference" @clients --out "$w/isa"
python -B "$c/isa_pointer_refs.py" @clients --out "$w/isa-pointer"
python -B "$c/preflight.py" --surface "$ref/reference" --family "$ref/protected" --out "$accept/preflight"
if ($LASTEXITCODE -ne 3) { throw "Unexpected preflight exit code $LASTEXITCODE" }
```

本批预检退出 3 表示仍有兼容性缺项。若重建宿主的文件摘要和该批覆盖率归档不同，先按[采集说明](../../tools/compat/coverage/README.txt)核对对应二进制及同批证据。不能借用其他批次的摘要通过检查。

```powershell
$reader = "$accept/probes/span/reader/out/Surface.dll"
python -B "$a/boundary_check.py" --repo . --fresh $r --runtime $fx --gettype "$b/gettype" --reader $reader --out "$b/basis"
python -B "$a/boundary_check.py" --repo . --fresh $r --runtime $fx --gettype "$b/gettype" --calls "$b/basis/priority-calls.jsonl" --out "$b/basis-replay"
python -B "$a/test_boundary_basis.py" "$b/basis" "$b/basis-replay"
python -B "$a/isa_audit.py" --accept $accept --hosts $p
python -B "$a/test_isa_audit.py" --accept $accept --hosts $p --shapes "$b/instances.jsonl" --work $b
```

各测试预期退出 0，代表匹配上述成功与拒绝，不表示全部进入原版。第七批硬件对照使用默认每向量八个 Int32 和软件每向量四个 Int32。按[中断恢复记录](bcl-mixed/recovery-final.log.txt)保留上次有效输出。摘要、目标或调用方不匹配时停止合并，保留首错和失败目录，使用正确的同批输入重建并重新验证。
