# 联合构建与原版执行复验

<!-- NY23 verification -->
## NY23 开发快照  2026-12-29

### 变更范围

基于 NY22 恢复 z809、z812、z815、z818、z823、z826、z827、z828、z829、z830、z832、z833、z835、z836、z837、z838、z839、z840、z841、z842，追加 z844 至 z849。涉及宽整数、内存视图、同步、集合、流、跨模块反射、类型绑定、平台信息与语言用例。未修改公开 ABI。已集成的工作项仍需按各自的完整验收标准判定。

### Windows x64 复验

MSVC 19.44，Ninja Release，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。微软程序仅提供独立期望值。使用新的构建目录，从 x64 开发环境执行下列命令。保留 Ninja 的宿主对象文件供内存重载验证。脚本默认逐组保留结果，任一组出错会返回非零。

~~~powershell
$build = Join-Path $env:TEMP ('nclr-build-' + [guid]::NewGuid())
$out = Join-Path $env:TEMP ('nclr-proof-' + [guid]::NewGuid())
$fx = Join-Path $env:ProgramFiles 'dotnet/shared/Microsoft.NETCore.App/10.0.14'
cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_CSHARP14_STRICT=ON -DNOVACLR_CORELIB_TESTS=ON -DNOVACLR_DHE_TESTS=ON -DNOVACLR_AOT_REFS=ON -DNOVACLR_SDK_EXTENSIONS=ON -DNOVACLR_NUMERICS_AVX2=OFF
if ($LASTEXITCODE) { throw 'configure failed' }
cmake --build $build --target novaclr priority_plain compat_priority bcl_audit_host bcl_core_signature novaclr_aotc novaclr_aot_bridge
if ($LASTEXITCODE) { throw 'build failed' }
python -B tests/compat/verify_runtime_resumed.py --build $build --runtime $fx --out $out
~~~

[20 组复验入口](../../tests/compat/verify_runtime_resumed.py) 可用 --group 指定单项。框架清单见 [Priority 说明](../../tests/compat/priority/README.txt)。普通回放和带轨迹回放必须使用同一应用、输入和依赖。原来的三、六、七、十一和十四件离线记录保留独立的顺序与摘要校验。新增 System.Numerics.Vectors 和 System.Runtime.Intrinsics 供 System.Linq 的 Sum 与 Min 调用。

### 联编观测与未完成项

证据相对目录为 F:/nclr-build/cx32a。下列结果属于各自的候选，不作跨版本累计。

| 版本及输入 | 实测结果 |
| --- | --- |
| NY22，七件，普通宿主 | ny22_work/joint22c-full 的 7,213 个方法中 7,188 个完全通过，25 个方法的 123 行不同。除历史 108 行，另有 Grouping32 的 15 行调用栈差异。 |
| NY23B，十一件，原 44 项 | ny23_work/testB/prior.log 中普通与跟踪两个宿主、正序和逆序各 44 项、220 行通过。z844 至 z849 的独立联编脚本均返回 0。 |
| NY23B，C# 14 新矩阵 | ny23_work/testB/838.log 记录 Release 和 Debug 夹具各 17 个方法，每个方法 5 个输入，三宿主共 510 次比对通过。另测锁、降级拒绝和过期句柄。 |
| NY23B，十四件，普通宿主 | ny23_work/bfull 记录 7,164 个方法全部通过，49 个方法的 229 行不同。包含 LINQ、流、反射、窄整数与集合枚举。依赖发生变化，不能由 44 项通过推断全量通过。 |
| NY23C，后续候选 | 复合修正涵盖字段导入、静态 ToHashSet 分派、流状态、构造器查询、原子操作与枚举校验。16 件清单的浏览器离线测试 10 项通过，详见 deliveryNY21-23/offline16.log。尚未取得该版本所有运行时门槛通过的证据。 |

z832 的旧测试将已支持的带库 HasFlag 预期为拒绝。候选改为既查缺库拒绝，也查加载后实际值与托管事件。z839 的正式范围为已经联编的三个方法、15 个输入，额外只读视图与字典实验尚未完整验证。历史 Priority 索引和覆盖率预检仍需使用同一批输入完整复采。未据此认定完整的 32 位、Web 运行时或发布验收通过。

### NY23C 提交前抽查

MSVC Release 的运行时库、普通、跟踪、审计宿主、核心签名工具及 AOT 编译器与桥接库完成联编，见 ny23_work/buildC.log。加载十六件依赖，普通与跟踪宿主正序和逆序复跑原 44 个方法，每组通过 220 行，见 ny23_work/testC/prior.log。

另取 NY21、NY22 七件和 NY23B 十四件失败方法的并集，按原用例次序对相同 Priority.dll 进行普通宿主抽查。共 93 个方法、465 行，83 个方法完全通过，40 行失败。输入见 deliveryNY21-23/regression23.tsv，日志见 deliveryNY21-23/focused23/forward。以下为尚需复现和修复的范围。

- Linq20Cases.Sets、Linq21Cases 的 Edges、PartitionAccess、Roots，以及 StackQueue25Cases 的 CrossCopy、Live、Sequences 共 35 行返回 status=3，诊断为 invalid typed execution index。
- StringCases 的 FoldCompare、FoldEqual、InvariantIdentity 共 5 行虽返回 status=0，实际值与微软参照不符。需核查大小写折叠与比较语义，不能只按宿主返回码判定结果。

以上为失败集合复跑，十六件配置的全量 7,213 项未验收。

<!-- end NY23 -->

<!-- NY22 verification -->
## NY22 集成及 NY21 扩大复验  2026-12-29

### 冻结后发现的回归

Windows x64，MSVC 19.44，Ninja Release，.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。微软宿主编译和计算独立期望值，NovaCLR 普通、跟踪及审计宿主执行被测 IL。工作目录 F:/nclr-build/cx32a。NY21 冻结后的 Priority 重采集见 ny21_work/coverage-check/RECOLLECT.md。NY21 记录中的 41/42 是 CTest 选集，不含此项新采集。

| 复验对象 | 输入及观察 |
| --- | --- |
| NY21 跟踪宿主 | 7,213 个方法共 36,065 行，7,169 个方法全部通过，44 个方法出现 218 行失败。采集程序提前退出，未生成合格归档。 |
| NY20 与 NY21 普通宿主 | 固定同一 DLL、原六个框架程序集和加载顺序，对失败的 44 项共 220 行复验。NY20 有 108 行失败，NY21 有 218 行失败。两者相差 22 个方法的 110 行。 |
| NY22 修复前 | 同一组 44 项仍有 218 行失败，见 ny21_work/coverage-check/rechecks/base22。 |
| NY22 联合候选 | 普通与跟踪各通过新增回归 110 行，重新编译的参照程序集和原采集 DLL 字节一致。39 个 JSON 入口双宿主通过 195 行，1,005 次直接 JSON IL 调用成对返回或展开。见 ny22_work/fixed 的 prior-plain.log、prior-trace.log、mixed.log、json.log。其余旧缺口需在后续批次分别复验。 |

参照 Priority.dll 的 SHA-256 为 f6ef724684347081d07592de492faaa00864bb0d098e4df3a1f8f11b272562be。仓库入口为 [混用调用复验](../../tests/compat/priority/verify_mixed_calls.py)。原六件依次为 Microsoft.VisualBasic.Core、System.Runtime、System.Private.CoreLib、System.Memory、System.Text.Encodings.Web、System.Text.Json。以工作区为当前目录，使用已生成的 Release 宿主和全新输出目录。

~~~powershell
$hosts = 'F:/nclr-build/cx32a/relNY22/tests/compat/priority'
$out = Join-Path $env:TEMP ('novaclr-' + [guid]::NewGuid().ToString('N'))
python -B tests/compat/priority/verify_mixed_calls.py --hosts $hosts --output $out
if ($LASTEXITCODE -ne 0) { throw 'mixed priority check failed' }
$runtime = 'C:/Program Files/dotnet/shared/Microsoft.NETCore.App/10.0.14'
python -B tests/compat/bcl_audit/json_writer_mixed.py --hosts $hosts --runtime $runtime --raw $out --out "$out-json"
~~~

### 集成内容与限制

本批 25 个任务为 z743, z792, z793, z794, z795, z796, z798, z800, z802, z807, z808, z810, z813, z814, z816, z817, z819, z820, z821, z822, z824, z825, z831, z834, z843。在 NY21 上保留 z793 后接 z831 的顺序。Windows 构建使用 /W4 /WX，脚本入口见 [增量复验](../../tests/compat/verify_runtime_extensions.py)。该入口列出 25 项，实际联编另用工作目录中的 ny21_work/suite.py 和 ny22_work 各分组复验，历史对照与相邻回归另行保留。

- Task 订阅和原版取消回调按同一登记次序调度。聚合异常保留基础消息，交给原版 getter 组合。隔离自检另覆盖两组相邻类型的 125 行输入。
- 已迁移的写入操作保留托管执行。尚未迁移的重载与序列化路径共用流缓冲和写入状态。此组合仅验证默认编码的流，不支持自定义编码器、其他输出载体和要求扩展位栈的深层混用调用。只载入应用 DLL 时 Json32 仍有 5 项缺少外部绑定。
- 多维结构数组优先复用已经登记的值类型投影。字符串路径通过原版 GetTypeFromHandle 读取句柄字段。内存移动按逻辑区域和真实偏移计算对齐，避免宿主分配位置影响正反序轨迹。新增虚派发必须与 CoreLib 元数据匹配，保留缺件、篡改、非法形状及同上下文恢复断言。
- MSVC 对大型执行单元和 managed_calls.cpp 使用 /bigobj。Wasm32 的受限链接图需要显式初始化集合并在头文件处默认定义只持有共享状态的析构函数。该配置不提供完整 Web 运行时验收。

NY21 与 NY22 的公开头文件摘要均为 c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68。离线 Priority 索引、dynamic_strings 回放和 SDK 输入与历史归档存在漂移。全量复采须包含同批主组、探针、回放和已安装及打包 SDK，不能通过修改旧摘要代替运行。

### 增量提交及复验边界

本次 Git 提交保留开发中的集成结果，未作发布验收。隔离目录 ny22_work/joint22b 的八组新增专项均通过。BCL 与 multicast 等相邻检查中，环境测试的微软参照进程曾被 DOTNET_PROCESSOR_COUNT=2 限制，宿主实际读到 32。去除覆盖后原测试和拒绝、恢复断言全部通过，见 real804.log。CTest 选集 41/42，compat_priority_index 的 10 条错误信息与 NY21 一致。旧覆盖率预检仍有 6 项失败及 1 项错误。x64 和 Node Wasm32 的浮点、静态字段、按引用图已在该轮通过。这些记录均只对应当轮输入。

继续以同一份 Priority.dll 普通宿主复跑 7,213 个方法，六件依赖下有 39 个方法共 190 行差异。和 NY20 已知失败输入逐行比较，新增 82 行。BitArray 的 55 行需 System.Collections.dll，另 27 行来自枚举常量、框架字段或基类解析和 UTF-8 格式化。后续版本增加第七件依赖，保留三件与六件旧归档的完整校验，并修复 TypeRef、FieldInfo 和 Rune 异常传递。六件复验脚本仍使用原清单，新增六个方法，普通与跟踪宿主均通过 28 个方法、140 个输入，见 ny22_work/fresh-joint22c.log。另行增加的严格异常审计探针尚在隔离目录，未将普通宿主的通过当作异常轨迹已验收。

本轮候选另见 ny22_work/joint22c-driver.log 和 joint22c-full。扩展依赖后 Grouping32 的三个 ToHashSet 入口出现调用栈错误，列入下一轮联合修复。禁止将局部通过外推至全量 Priority、BCL 或 C# 14 支持。
<!-- end NY22 -->

<!-- NY21 verification -->
## NY21 联编复验 · 2026-12-29

Windows x64，MSVC、Ninja Release、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。旧的跨目标 CoreLib 测试沿用 10.0.10。微软运行时用于编译及独立参照。普通和审计宿主均链接本批 NovaCLR。工作目录为 F:/nclr-build/cx32a，源码在 stageNY21，构建在 relNY21，校验清单为 frozenNY21/ready.txt。首轮失败保留在 ny21_work 下的 firstCTest.log 及 tail_*.log。

仓库便携入口为 [verify_runtime_joint.py](../../tests/compat/verify_runtime_joint.py)。先执行 python -B tests/compat/verify_runtime_joint.py --help。可加 --dry-run 生成计划。新入口验证了参数、拒绝路径和命令预演，下面的实测使用原分组脚本。

本批 31 份增量为 z750, z763, z768, z769, z770, z772, z774, z775, z776, z777, z778, z779, z780, z781, z782, z783, z785, z786, z787, z788, z789, z790, z791, z797, z799, z801, z803, z804, z805, z806, z811。按任务原始版本逐文件合成，主岗负责集成复跑。另有未参与原开发的复核人员用隔离副本核对原始失败和修复。主要修复如下。

- 多播委托在显式收集后访问失效实例，ArraySegment 跟踪在 GcRoots 的 IL_0154 提前展开。IntListEnumerator 独立分支恢复 Span、Segment、委托和异步槽的精确根布局。typed_verify 增加局部槽和操作数槽断言，修前失败，修后通过。双宿主 ArraySegment 正反序和恢复各 50 行，另有 5 组变异。
- 可空对象调用撤回误入的服务校验，保留平台服务边界。跨程序集嵌套静态值保留引用字段的所属类图。相同输入在 NY20 成功、NY21 首轮失败，修复后两项通过。
- 类型签名测试覆盖新增的 string 数组、Span<string> 和布尔数组，保留等长非法变体。List、取消和十六进制转换的审计按真实 IL 调用点及拒绝位置校正。测试脚本从自身目录解析源码。
- 弱引用绑定表显式初始化，队列析构在声明处默认生成。Emscripten 首轮编译失败及后续链接失败分别见 tail_aot.log 和 second_aot.log。修复后 third_aot.log 退出 0。

在 F:/nclr-build/cx32a 下按以下命令复验。每次给 suite.py 一个未占用的输出目录。先在 VS x64 环境完成开发指南的工具准备，保留 toolchainP.json、coreW、a32/tmp/prior 及 z704/tmp/x86/dotnet.exe。缺少最后一项时 AOT 驱动只跑 x64。重新编译请使用独立构建目录，避免占用正在被使用的可执行文件。

```powershell
python -B ny21_work/build_ny21.py --all
python -B ny21_work/build_ny21.py --targets bcl_core_signature
python -B ny21_work/suite.py 21 check-a smoke multicast bcl1 bcl3
python -B ny21_work/suite.py 21 check-b bcl2 ctest
python -B ny21_work/verify_ny21.py aot
```

构建复核见 final_build.log 及 host-check.json。原定 28 项及 2 项夹具全部通过。扩展后 joint/ctest/ctest-targeted-28.log 实际选中 42 项，通过 41 项，CTest 返回 8。严格 C# 14 和历史语言已通过。额外的 compat_priority_index 仍失败，NY20 与 NY21 分别直接运行 test_priority.py，五项错误一致，见 coverage-check/priority20.log、priority21.log。early 和 middle 共 32 个本批验证调用和一项旧多播回归，另含双宿主冒烟和 List 回归。early 下的同步流参照曾在 Recover(-1) 得到 -6，见 flush-first/oracle.tsv。等待一个成功的任务无法保证另一个已取消任务也完成。显式等待各自的取消结果后，单独复跑见 flush-fix.log，45 行通过。其余调用直接通过。原生静态库、AOT 编译器、三个宿主和签名探针按 SHA-256 单独冻结。公开 ABI 头文件摘要保持 c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68。上述结果只对应此增量，没有跑全量 CTest 或发布矩阵。

另用 10.0.14 的 167 个引用程序集重建公开和受保护清单。52,442 条公开声明有 22,223 条缺直接索引，2,160 条受保护声明有 1,945 条缺直接索引，合计 24,168 条，其中 5,577 条常量另有行为验证。索引不能证明当前执行能力。正式预检因 dynamic_strings 源码与历史回放摘要不一致退出 1。NY20 和 NY21 的六项离线测试均报告 6 个子测试失败和 1 个错误，涉及优先组夹具及消费者、generic_owner_exec、generic_static_exec、struct_array_exec 安装与 ZIP 归档。详见 ny21_work/coverage-check 和 ny22_work/v03/COVERAGE.md。需重建同版本安装包并重新采集测试记录，任务保持 ACTIVE。
<!-- end NY21 -->

2026-12-27，Windows x64。结果来自工程内的静态库与 C 宿主。开发机使用 VS 2022 的 MSVC 19.44、Ninja、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。既有跨目标 CoreLib 回归仍绑定开发指南的 10.0.10 制品。微软进程只负责编译输入和生成独立参照。这里记录开发增量，不变更正式任务的完成判据。

## 源码和构建

工作树在 `F:\NovaCLR`，构建区在 `F:\nclr-build\cx32a`。各轮在独立目录修改和验证，按改动前摘要校验后逐文件合入。P 的源码与普通回归在 stageP、relP，结果见 ctestQ.log，全部 244 项通过。Q 的生产源码（含 S2）以 baseR 为快照，stageQ 的 relQ 是可移植配置，relQA 是 x64 AVX2 配置。frozenR 和 frozenJA1 是两组真实普通宿主、审计宿主和 Release 静态库。J2 在编译附加原生测试时修正了旧测试的枚举类型构造，改为同时传入所属映像和令牌。拒绝条件保留。

在仓库根的 x64 Developer PowerShell 中先按[开发指南](../development/DEVELOPMENT.md)准备工具和核准的 Wasm CoreLib。准备一个全新的输出目录。以下命令重建可移植版本。在支持 AVX2 的机器上，将最后一项换为 ON 并另选构建目录，再执行一次即可构建硬件版本。

```powershell
$r = 'F:\nclr-build\cx32a'
$fx = "$env:ProgramFiles\dotnet\shared\Microsoft.NETCore.App\10.0.14"
$b = Join-Path $env:TEMP "novaclr-$([guid]::NewGuid())"
$wasmCore = "$r/coreW/System.Private.CoreLib.dll"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_CSHARP14_STRICT=ON -DNOVACLR_CORELIB_TESTS=ON -DNOVACLR_DHE_TESTS=ON -DNOVACLR_AOT_ROOTS=ON -DNOVACLR_AOT_METRICS=ON -DNOVACLR_AOT_REFS=ON -DNOVACLR_SDK_EXTENSIONS=ON "-DNOVACLR_WASM_CORELIB=$wasmCore" -DNOVACLR_NUMERICS_AVX2=OFF
cmake --build $b --parallel 6
cmake --build $b --parallel 6 --target priority_plain bcl_audit_host bcl_core_signature bcl_linked_spec_test bcl_static_interface_target_test bcl_linked_conversion_test bcl_try_span_binding bcl_sequence_test bcl_list_add_binding
ctest --test-dir $b --parallel 4 --output-on-failure --no-tests=error
```

## 运行时变化

| 范围 | 已接入的行为和边界 |
| --- | --- |
| TASK-024–026 | 版本显示与资源查找按加载上下文隔离。跨程序集枚举转发保留映像身份。补字典接口、键值对、组合继承和嵌套约束。不能据此推断任意跨库泛型都可执行。 |
| TASK-027–029 | 补布尔托管引用、受限泛型静态字段、初始化异常缓存、局部 ref object 合流和 Nullable 局部类型。支持部分多级静态接口、枚举按值参数和类协变返回。 |
| TASK-030–031 | 补跨库异常传递，第一轮搜索保留逻辑帧，清理按选中的处理器进行。结构体矩阵的秩和元素身份分开校验。只读跨度的取长、索引、异常进入正式原版执行对照。 |
| TASK-033、036、052 | 复验委托目标保活和顺序、多维数组反射、窄整数 AOT 与独立安装消费。单个目标的执行结果不代替其他宿主验收。 |

## 固定优先集

按[整数旋转](bcl-rotate/README.txt)、[浮点极值](bcl-extrema/README.txt)、[只读跨度](bcl-readonly/README.txt)的顺序复跑。每轮两个宿主各 7,114 个入口、35,570 行。Q18 到 J1 的普通和审计结果日志分别逐字节相等。2,912,342 次分派中只有 3,775 次改变去向，全部有原版记录。新增的 9,464 条事件包括 23 次越界与展开。其余原生索引未被抹去。归档保留每批小表、摘要、脚本和负例。完整重放还需上批声明表和原始采集。第十九批产物在构建区 r33/tmp/ledgerJ1。

## List 与 Sum 的单独对照

在九项依赖齐全时，`Enumerable.Sum(IEnumerable<int>)` 通过原版闭合泛型、静态抽象数值调用和真实枚举或跨度分支运行。硬件版用到的向量指令属于运行时原语。分组、溢出检查和 finally 顺序由框架 IL 决定。实际执行的 `List<int>.Add` 链包括 AddWithResize、Grow、GetNewCapacity 和 set_Capacity，Array.Copy 仅记作服务。核算时同时检查调用者、操作数、目标映像、类型和完整事件顺序，不能按共享处理编号认定迁移。

| 实测输入 | 联合结果 |
| --- | --- |
| 公开 C 宿主 | 两版各自通过单次 480、批量 80、重试 80 及缺依赖、补回依赖的对照。向量宽度各验 50 个值、5 个依赖缺失场景，40 项跨宽度可观察差异。另有 64 行不支持的游标在枚举前拒绝。 |
| 加载 System.Linq 的原始 60 行和扩展 660 行 | AVX2 版相对默认参照零差异，670 次标量、50 次向量，589 次返回、131 次展开。可移植版与四通道参照一致。扩展组核对 5,280 次 Add，首次分配 320、已有余量 4,280、扩容复制 680。 |
| 去除 System.Linq | 仍使用历史路径，硬件默认参照差异分别为 9 行和 6 行。不得计为原版迁移，也不能宣称缺件时兼容。 |
| 回调与异常 | 早期筛选器错序导致 18/128 不符。现在先搜索后清理，含清理替换异常及嵌套 GC，两版各 128/128 和 296/296 通过。 |
| List 实例与额度 | 正反加载顺序、两项依赖分别缺失、25 行 GC 语料的 85 次 Add 通过。额度组 35 行中 15 次在 set_Capacity 的 IL_0021 正确拒绝，20 次边界、释放和恢复正确。 |
| 固定入口选出的 28 项、140 行 | 三包组 Sum 90 和 Add 30 均为原生。仅缺 System.Linq 时 Add 30 为原版。九包组 Sum 90 为原版，含 80 次枚举、10 次跨度、85 次返回和 5 次溢出。Add 30 均为原版，另 15 次 ReadOnlyCollectionBuilder.Add 保留原生。 |

两套实测日志分别见 publicJ2、publicJA2、widthJ2、widthJA2、traceJ3R、traceJ3JA1、prioritySumJ3R、prioritySumJ3JA1 对应的 .log。核验九包组使用 P16 的同一固定输入投影，避免改变历史声明总表。新机器需复制相同输入，不能重建一份不同的 DLL 后复用原摘要。新构建用本次构建的同一对宿主和静态库，普通 C 宿主驱动还需将三者放入同一目录。

```powershell
$a = "tests/compat/bcl_audit"
$out = Join-Path $env:TEMP "joint-$([guid]::NewGuid())"
$hosts = "$r/frozenR"
$policy = "portable"
python -B "$a/sum_public.py" --build $hosts --runtime $fx --policy $policy --out "$out/public"
python -B "$a/numerics_width.py" --hosts $hosts --runtime $fx --gate $policy --out "$out/width"
python -B "$a/sum_filter.py" --build $hosts --runtime $fx --out "$out/filter"
python -B "$a/sum_callbacks.py" --build $hosts --runtime $fx --out "$out/callbacks"
python -B "$a/list_add_linked.py" --hosts $hosts --runtime $fx --baseline "$r/frozenQ" --out "$out/add"
python -B "$a/sum_public_trace.py" --baseline "$r/publicO" --hosts $hosts --runtime $fx --out "$out/trace" --policy $policy --list-add
python -B "$a/priority_sum_delta.py" --inputs "$r/a32/tmp/prior" --before "$r/P16-capture" --index "$r/ledgerP16/declarations.csv" --runtime $fx --hosts $hosts --out "$out/priority" --promote all --list-add
python -B "$a/test_priority_sum_delta.py" --capture "$out/priority" --list-add
```

硬件版将 hosts 换成 frozenJA1 并把 policy 改成 default。每轮重建 out。所有命令都应退出 0。新边界用例在用户 Current 内再次执行 Sum 时出现结果正确但审计流缺边，首次复现于 Direct 第 16 行。继续开发时须同时验证回调进入、返回和展开，以及错误调用者和残缺序列的拒绝。

## 第三轮联合验证

源码为 stageR，编译区 relR。在 x64 Developer PowerShell 使用本页构建选项。最初 Release 审计宿主的 typed/execute.cpp 触发 MSVC C1128。CMake 只给该源文件启用各配置的 /bigobj，复用相同编译器、优化、警告级别和输入。静态库、普通宿主、审计宿主、113 个公开标量签名及附加原生检查程序均构建成功。开发机的 frozenK1 与 baseW 对应，后者冻结早于上述构建选项修正。构建命令在上文，开发包的推导与回放另计。

第二十和二十一批分别迁移 [BitOperations 旋转](bcl-bit-operations/README.txt)与 [MinNumber 和 MaxNumber](bcl-number/README.txt)。每个中间版本均用 Release 对象局部重链并执行双宿主。K1 再从本轮生产源码联合构建，两个宿主各执行 7,114 个入口、35,570 行。K1-capture 和 R21-capture 的 audit.tsv 与 managed.tsv 分别逐字节相同。第四列的操作数、映像、真实 MethodDef 与方法内偏移参与核验。账本只含同一输入中可追溯的声明。

| 领域 | 本轮代码和已知边界 |
| --- | --- |
| 加载与类型身份 | 程序集显示名的转义、引号、卫星包区域名和父级解析。外部嵌套类型与转发枚举保留所属映像。泛型继承投影、委托逆变与值类型约束仍按可验证闭包选择。 |
| 字段与分派 | 支持部分多层结构体布尔字段和构造参数、结构体对象字段经静态方法转发、不同底层枚举传参和接口返回。补普通接口协变返回及多级静态默认接口分派。 |
| 初始化和线程 | 普通和闭合类型的受支持 ThreadStatic 标量使用实际线程身份。异常 Data 保存嵌套异常键值和循环关系。完整并行写入、线程退出后槽位释放和异常图回收仍需单独验证。 |
| 异常与调用 | 跨库筛选与重抛保留真实位置。EDI 的 Throw 内置边界不冒充原版方法，实际没有 IL 偏移时保留 -1。两组宿主各 5 个偏移与微软 17 的差异单列。 |
| 数组与 GC | 扩展结构体矩阵复制与有偏下界、数组反射、弱句柄和开放委托的目标保活。独立验证的 AsSpan 与 List 索引器绑定还不能作为公开路径迁移计数。 |

原来的 Sum 递归用例在 Direct 的第 16 行缺少真实用户调用者。现在每个同步枚举器回调都从活动服务指令取得原始位置和操作数，记录实际用户目标的映像和 MethodDef。callback 与 callback-return 或 callback-unwind 包围内部调用。解析器只在紧邻服务、位置一致、映像正确时允许切换调用者。先前的筛选器挂起和恢复规则不变。原始文件保持九列，历史八列记录仍按原规则解析。

K1 的 sum_reentry 用例中 12 组共 60 行数值匹配，另 10 行在第 21 层返回资源限制。每个超限组的 105 次 Sum 进入全部展开，305 个回调配对，无托管 throw。跨库异常帧和 EDI 专项通过。EDI 每台宿主分别 30 项结果、15 项拒绝和 15 项恢复，已知偏移差异独立断言。本地非泛型结构体数组反射的两种加载模式各 415 行通过、15 行不支持的形状被拒绝。以下为独立复验入口，所有输出目录都须新建。

```powershell
$p = "$r/frozenK1"
$work = Join-Path $env:TEMP "novaclr-r-$([guid]::NewGuid())"
python -B "$a/test_linked_events.py"
foreach ($suite in 'sum_reentry','edi_frames','foreign_frame','gettype_struct_arrays','decimal_temporary') {
    python -B "$a/$suite.py" --hosts $p --runtime $fx --out "$work/$suite"
    if ($LASTEXITCODE) { throw $suite }
}
python -B tests/compat/priority/weak_gc_handles/verify.py --plain "$p/priority_plain.exe" --native "$p/bcl_audit_host.exe"
cmake --build $b --parallel 5 --target bcl_checked_cross bcl_checked_cross_audit bcl_checked_conversion_map_test bcl_linked_byte_table bcl_list_item_binding compat_list_span
$d = "$b/tests/compat/priority"
python -B "$a/checked_conversion_map.py" --test "$d/bcl_checked_conversion_map_test.exe" --out "$work/map"
python -B "$a/checked_cross.py" --host "$d/bcl_checked_cross.exe" "$d/bcl_checked_cross_audit.exe" --out "$work/cross"
```

## Q 的签名回归及安装验证

联合构建 relQ 的 J2 首跑 268/270。compat_typed_verify 原来只接受 NullableBoolAddress 和 NullableAddress 在声明处被拒。现在先验证已初始化值的地址能写入对应局部，再检查未赋值、底层类型不同、直接写入 null 和读取未赋值地址的失败位置。旧 IL_0001 的 stloc.0 仍须拒绝。

compat_typed_shapes 首次在 TaskSlots.BadRef 失败。保留这个静态 ref bool 输入并核对元素标签。对本地枚举、矩形结构体数组检查实际所有者、元素和秩。增加不支持的签名与错误编码对照。仅修改测试。修订后在同一构建重新编译并运行下列子集，两个夹具、verify、shapes 和 routes 共 5/5 通过。Q、R、U 的独立三版 shapes、routes 和 signatures 另测 9/9。没有把分组复跑当成整套重新运行。

```powershell
$b = "$r/relQ"
cmake --build $b --parallel 3 --target compat_typed_verify compat_typed_shapes compat_typed_routes priority_verify
ctest --test-dir $b --parallel 2 -R "^(compat_typed_(verify|shapes|routes)|priority_verify)$" --output-on-failure --no-tests=error
python -B tests/host/verify_install.py --toolchain msvc
python -B tests/compat/coverage/test_preflight.py
```

verify_install.py 的 Debug、Release 各通过 29 项测试及独立 C11、C++17 消费。原归档的七个 C 消费者与工作树不一致，两条路径各出现七个摘要错误。按 [SDK 复验步骤](../../tests/compat/typed_sdk/README.txt) 从 relQ 安装并独立构建 typed.kitq1，解压前后 10 个文件逐个比对。每种安装分别实跑 17 个语言用例、3 个附加套件、4 个值类型套件以及 23 个实时消费者。更新八份报告后六项离线预检通过。

交付预检从相同引用包独立构建 surface 和 family，按[覆盖命令](../../tools/compat/coverage/README.txt)执行 preflight.py。退出 3 表示仍有缺项。[后续 U 版的预检摘要](runtime-u-preflight.json)与 tests/compat/coverage 中按字面量分区冻结的旧版只差库摘要。两次 counts.csv 完全相同。直接索引 30,434，未建立直接索引 24,168，发布许可为空。

## 只读跨度声明的口径校正

第十九批的 get_Length 原版证据覆盖 Byte，不能推定其他闭合类型使用同一路径。对照第 24 批的全量分派和实际 MethodDef，Byte 上的 1,930 次原版访问以外仍有 2,241 次原生访问。按声明去重应同时计入两类来源。旧账本和校验摘要继续保留以便复现。第十九批原表的仅原版 188 和混合 6，按此项校正为 187 和 7，二者合计仍是 194。

## R 的整套回归和复跑范围

初跑 273 项中 270 项通过。verify、shapes 的原因与 Q 相同。compat_priority_index 报 delegate input drift。开放实例委托新增文件后，旧报告的输入摘要已过期。保留[第八批委托报告](bcl-signed/delegate-refs.json)及八份文件原有联合校验，使用原来的两台宿主重新生成现行委托证据。显式提供历史目录时，全部输入仍须来自指定目录。当前副本须通过实时输入摘要、轨迹、宿主及与旧报告的结果对照。

下列 CTest 复跑通过 6 项，包括两个夹具。三项原失败均已复跑，未将该次定向命令描述为新的整轮。

```powershell
$b = "$r/relR"
cmake --build $b --parallel 3 --target compat_typed_verify compat_typed_shapes compat_typed_routes priority_verify
ctest --test-dir $b --parallel 2 -R "^(compat_typed_(verify|shapes|routes)|compat_priority_index|priority_verify)$" --output-on-failure --no-tests=error
python -B tests/compat/bcl_audit/test_boundary_coverage.py
```

原版标量转换另有两种检查。checked_conversion_map.py 在 110 个有序整数对上核对 330 个目标、220 个 MethodSpec 及错误参数等变异。checked_cross.py 使用两个实际宿主，每台 30,010 个值，包括 4,970 次溢出。char_byte_tables.py 的无 CoreLib、无转发库、缺表以及只读写入拒绝均通过，还原后 35 行产生 94 条事件。

## U 的完整构建和第 22 至 26 批

在本页相同的 Windows x64 配置下，将构建路径替换为 relU。固定 SDK、运行时实现包、Priority.dll、cases.tsv 和三项框架依赖。U22 至 U26 的先后顺序由每批 README 的 --index、--before、--after 指定。NU1 是包括同阶段其他功能的联合库，另测 133 个标量目标、12 个内部帮助方法及 19 个装载变异。

普通宿主与审计宿主独立运行，输出各为 7,114 个入口、35,570 行。U26 和 NU1 的四份原始文件逐字节相同。两个结果日志的 SHA256 同为 `92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d`，audit.tsv 为 `c10eb42829dfe0adb2544d3746e199b100f1e71197586eb0023ffa949ea1e1dc`，managed.tsv 为 `72dda8b6160047c445291cec96acd6f1f1c1741628faa8dd5e9751c912494406`。

| 核对范围 | 仅原生 | 仅原版 | 混合 | 未知 |
| --- | ---: | ---: | ---: | ---: |
| [第 26 批原表](bcl-decimal-sign/by-task.csv) | 19,850 | 228 | 3 | 34,521 |
| [补查跨度](bcl-span-history/totals.csv) | 19,850 | 227 | 4 | 34,521 |
| 再计入已观察的 GetReference 内部调用 | 19,849 | 227 | 5 | 34,521 |

三行均以 54,602 个公开及受保护声明为分母。每批跨度调查见[读取与重算说明](bcl-span-history/README.txt)。只读 Length 的十种实例中只有 Byte 的 1,930 次直调来自原版，其他九种还有 2,241 次原生访问。第 25 和 26 批的 CoreLib 06000E18 内部另有 50 次原版取长。

MemoryMarshal.GetReference 的只读重载 06007BAF 由 Priority 方法 0600111F 的 IL_0036 经 MethodSpec 2B000361 原生直调五次。CoreLib 的 06003390 与 0600337F 在四处内部调用共进入同一原版 96 次。因此这一项有两种来源。另一个重载 06007BAE 对应 2B000360，保持分开计数。补充核对不改过去的声明文件和校验摘要。

## U 联合版回归与双来源 SDK 复验

2026-12-27 用本页的 Windows x64 Release 配置和 `relU` 运行 CTest，全部 278 项通过。[逐项结果](runtime-u-ctest.txt)列出测试名和秒数。总用时 3,548.67 秒，机器上同时有其他构建和回放，用时不作性能基准。复跑示例如下。

```powershell
$r = 'F:\nclr-build\cx32a'
$b = Join-Path $r 'relU'
cmake --build $b --parallel 5
ctest --test-dir $b --parallel 5 --output-on-failure --no-tests=error
python -B tests/compat/coverage/test_preflight.py
python -B tests/compat/coverage/test_sdk_reports.py
python -B tools/compat/coverage/sdk_reports.py --kit . tests/compat/typed_sdk
```

在 U 对应的工作树中，前两项命令验证本机构建，后面三项命令验证报告和输入一致性，预期均退出 0。六项预检单测与九项报告单测均通过。完整交付预检须带上 surface 和 family，见下方命令。

[两批 SDK 完整复验](runtime-ru-sdk.json)中第 1 组为 R，第 2 组为 U。每组从该版静态库安装到独立前缀，另用 `local_sdk.py` 独立制包。校验清单及 ZIP，逐件比对解压结果，使用两套头库分别执行 17 个语言用例、3 个附加套件、4 个值类型套件、23 个消费套件。报告摘要和重建步骤见[SDK 实测](../../tests/compat/typed_sdk/README.txt)。R 和 U 对应同一基准提交加不同未提交改动，安装库摘要不同。禁止混用两份报告。交换两版源、安装、制包、ZIP 和消费报告的 38 项对照均被拒绝。该额外对照取自独立检查，原件在本机 `y35/tmp/consumer/sdk-pairs.json`。

```powershell
python -B tools/compat/coverage/sdk_reports.py --artifacts --kit "$r/stageR" "$r/kitR1" --kit "$r/stageU" "$r/kitU1" --expect docs/evidence/runtime-ru-sdk.json
python -B tools/compat/coverage/preflight.py --surface "$r/kitQ1/surface" --family "$r/kitQ1/family" --out (Join-Path $env:TEMP "preflight-$([guid]::NewGuid())")
```

第一项在原始构建目录齐备时退出 0。离线报告不包含包或实现程序集。第二项需要来自同一 10.0.14 引用包的声明清单，重建步骤见[覆盖说明](../../tools/compat/coverage/README.txt)。两批完整预检均退出 3，缺少直接用例的公开声明 22,223 个、受保护声明 1,945 个，合计 24,168 个，其中 5,577 个字面量字段另有行为证据，余下 18,591 个为非字面量。优先范围的 46 个均属前一类，仍按原规则保留在直接索引缺口中。30,434 个直接索引仅说明声明和测试入口有关联。[U 版预检结果](runtime-u-preflight.json)仍没有发布许可。

## NY2 联合版及第 27 至 39 批

U 合入工作树后，在 F:\NovaCLR 用独立构建执行 `python -B tests/host/verify_install.py --toolchain msvc`。Debug 和 Release 各通过 29 项，另通过直接链接和 CMake 消费的 C11 与 C++17 样例。`python -B tests/replay_native.py` 的 22 组诊断回放通过，没有计时。原始输出在构建区 installProdU.log 和 replayProdU.log。

2026-12-27，NY2 的生产源码与成对宿主分别保存在构建区 sourceNY2 和 frozenNY2，构建和验证使用 stageNextW 及 relNY2。旧版源码树中的测试入口早于下述两项夹具修正。CMake 编译选项见本页开头。Windows x64 Release 的[完整回归记录](runtime-ny2-ctest.txt)保留首轮 295/296 和修正后单独复跑的 1/1。首轮 2,950.71 秒，复跑 66.25 秒，共享机器的运行时间不能用作吞吐量比较。

- 首次失败是 `compat_priority_native_ops`。覆盖 conv.i 后，NativeOps.Addition 在标量和带类型规划中均能到达 IL_0004，按同位置的优先顺序保留标量诊断。更新两个标量断言，并增加两条带异常处理的窄化调用，要求带类型拒绝。使用原 DLL 再生成相同字节，两个宿主各 90 行正确，20 个错签名全部在对应位置拒绝。命令和故障输入见[夹具说明](../../tests/compat/priority/native_ops/README.txt)。
- 额外的 21 组原生和框架图测试有 19 组首次通过。整数转换的审计目标原先只单独编译了转换图，未采到调用方。补齐解释器的事件构建以后，普通及审计端按两种顺序各通过 7,518 行，包含 590 个溢出。List.Add 的历史默认模式预期旧写入路径，改用原有 `--writes` 核对当前路径，两宿主通过 85 个根调用、15 个预期配额失败和 20 个边界或恢复用例。
- 已验证的运行时增量包括按映像解析的跨库枚举和方法签名、闭合泛型字段及接口目标、异常展开与捕获、弱引用持有、多维数组与非只读跨度。各项限于已执行的闭合与宿主。不能据此推定泛型共享、异步调度、回收卸载或 Wasm 交付全部达标。

顺序迁移从[浮点步进](bcl-float-steps/README.txt)到[整数幂判定](bcl-integer-power/README.txt)。其中第 33 批补齐当前输入上四个跨度取长与判空入口，第 35 批直接执行四个 Slice 重载，第 36 批覆盖 12,707 次可写下标。第 37 批保留对象约束调用的原生对照，第 38 批的六项字符分类只核对单字符重载。第 39 批账本记 19,730 项仅原生、350 项仅原版、2 项混合、34,520 项未知，共 54,602 个声明。[分批证据](../README.md)按采集顺序验证。不能将后续联合构建的方法命中叠加到这个历史分母。

### Y39 和 NY2 的调用差分

两个版本使用同一优先组，每版的普通和审计宿主分别通过 7,114 个入口、35,570 行。对照 2,912,342 条实际分派，整数 CreateChecked、CreateSaturating 和 CreateTruncating 的 50 个物理位置共 59 个入口组合，新增 320 次原版根调用，其中 290 次返回、30 次展开。加上 6,935 次内部调用，完整新增 14,540 条事件，包括 7,195 次返回、60 次展开、30 次抛出。旧有 288,128 次服务不计入。另有 50 行等待器处理器变化，单列核对，不计原版。独立视图保留原有账本，见[摘要](bcl-joint-integer/summary.json)和[校验清单](bcl-joint-integer/contents.sha256)。

按映像摘要和 MethodDef 去重后，新增 36 个转换入口、43 个内部方法及 2 个 Type 辅助方法。后两者同时有托管和原生见证。这里的 81 项不能当作 81 条新增公开声明。优先组仍有 125 次 Create 调用未迁移。后续若使用同一批转换重新生成顺序账本，不再累计此处计数。

在 x64 开发环境中执行下列命令。前两条只检查归档和 20 项脚本回归。完整重放使用有原始捕获和冻结宿主的工作区，输出必须是新目录。此次新生成的八个文件与隔离复验逐字节一致。

```powershell
$r = 'F:\nclr-build\cx32a'
$a = 'tests/compat/bcl_audit'
$fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
python -B "$a/priority_joint.py" --pair Y39-NY2 --verify docs/evidence/bcl-joint-integer
python -B "$a/test_priority_joint.py" -v
$out = Join-Path $env:TEMP "ny2-joint-$([guid]::NewGuid())"
python -B "$a/priority_joint.py" --pair Y39-NY2 --input "$r/a32/tmp/prior" --runtime $fx --index "$r/y27/tmp/next/tmp/ledgerY39/declarations.csv" --before "$r/Y39-capture" --after "$r/NY2-capture" --before-hosts "$r/frozenY39" --after-hosts "$r/frozenNY2" --out $out
python -B "$a/priority_joint.py" --pair Y39-NY2 --verify $out
```

## NY2 的 SDK 和覆盖复采

2026-12-28，Windows x64 解释执行。普通安装与独立制包解压分别通过 17 个语言用例、3 个附加套件、4 个值类型套件和 23 个实时消费套件。[制品核对结果](runtime-ny2-sdk.json)保留两套头文件、静态库、消费输入、报告及包的摘要。只有具备构建区里的原始安装、压缩包、日志和夹具时才可复跑带 `--artifacts` 的命令。离线命令只校对已归档报告和仓库中的对应输入。

第 131 项的错误签名夹具修正改变了显式引用组的源码摘要。使用 relNY2 中同一对跟踪及普通宿主，按[覆盖说明](../../tools/compat/coverage/README.txt)依次重采主组和六个独立组。20 个显式引用程序集的输入和结果全部重新生成。当时七份报告保存在 tests/compat/coverage，NY2 另存于构建区 recovNY2/joint。历史七份 JSON 保留在 docs/evidence/bcl-signed。两组原始调用位置表完全相同，共 90,922 行，SHA256 为 `ac7bd97c28f51a9a451bcc0b860579723fc031409c405fca745a5c630acfc068`。历史和当前归档分别锁定。当前批还需按原始输入、宿主、引用身份与绑定位置重新验证。

```powershell
$r = 'F:\nclr-build\cx32a'
python -B tools/compat/coverage/sdk_reports.py --artifacts --kit . "$r/kitNY2" --expect docs/evidence/runtime-ny2-sdk.json
python -B tools/compat/coverage/sdk_reports.py --kit . tests/compat/typed_sdk
ctest --test-dir "$r/relNY2" -R '^(compat_priority_index|compat_priority_native_ops)$' --output-on-failure --no-tests=error
foreach ($test in 'coverage/test_priority','bcl_audit/test_boundary_coverage','coverage/test_preflight','coverage/test_sdk_reports','coverage/test_isa_refs','typed_sdk/test_wasm_inputs') {
    python -B "tests/compat/$test.py"
    if ($LASTEXITCODE) { throw $test }
}
python -B tools/compat/coverage/preflight.py --surface "$r/kitQ1/surface" --family "$r/kitQ1/family" --out (Join-Path $env:TEMP "ny2-preflight-$([guid]::NewGuid())")
```

重采后 CTest 两项通过，六组脚本共 57 项通过。Wasm 输入检查只验证夹具清单。最后一条命令返回 3。[NY2 预检](runtime-joint-preflight.json)与[U 版](runtime-u-preflight.json)只差安装摘要，统计表逐字节一致。在 54,602 个公开及受保护声明中，直接索引为 30,219 个公开声明和 215 个受保护声明，仍缺 24,168 个。以上结果不覆盖正式 Wasm32、后端一致性和发布验收。

使用新输出目录重建全部直接索引。实际运行生成的 evidence.csv 和 family-tasks.csv 与归档逐字节相同。managed-changes.csv 只有表头。主组直接涉及 21,087 个声明，其他套件按完整键取并集，不能与该数直接相加。

```powershell
$out = Join-Path $env:TEMP "ny2-index-$([guid]::NewGuid())"
python -B tools/compat/coverage/evidence.py --surface "$r/kitQ1/surface" --family "$r/kitQ1/family" --candidate-priority "$r/recovNY2/joint" --out $out
if ($LASTEXITCODE) { throw "index failed" }
foreach ($name in 'evidence.csv','family-tasks.csv') {
    if ((Get-FileHash "$out/$name").Hash -ne (Get-FileHash "tests/compat/coverage/$name").Hash) { throw $name }
}
```

## NY6 开发联编与第 40 至 48 批归属

2026-12-28，普通与审计宿主使用同一套 Windows x64 Release 源码。主库加入跨映像闭合方法调用、调用方身份绑定、挂起异常清理、静态字段地址和私有上下文处理。首轮编译发现 StringBuilder 的追加计划仍使用旧的文本类型助手。改用精确的接收类型和既有 CoreLib 或 System.Runtime 身份检查后，静态库、普通宿主、跟踪宿主、审计宿主和签名检查器联编通过。签名检查覆盖 256 个公开标量目标，附 45 个已登记助手与 39 次变体重载。签名检查不证明方法体执行。

本轮只作开发差分。使用本页开头的构建选项与 10.0.14 的三份框架映像。两个宿主以同一 Priority.dll 的 46 个方法、每个 5 个输入运行，均匹配 230 行，两个错误流为空。审计流的 11,054 行含 5,123 次进入、5,064 次返回、59 次展开、27 次抛出和 781 次服务。进入事件包括 MemoryStream.Read、StringBuilder.Append、DateOnly.FromDateTime、TimeOnly.ToTimeSpan、Half.CreateChecked 和 Half.CreateTruncating。46 个方法只是开发组，按此组观察到的调用次数不能换算为新增声明。

构建目录为 `$r/relNY6`，保存的产物位于 `$r/frozenNY6`，输入和日志位于 `$r/smokeNY6`。以下命令在仓库根以同一台机器上的输入复跑。其他开发机按[覆盖说明](../../tools/compat/coverage/README.txt)重建相同的 Priority 输入，按 `smokeNY6/input/cases.tsv` 列出的入口取原始五个期望值。

```powershell
$b = "$r/relNY6"
$h = "$b/tests/compat/priority"
cmake --build $b --target priority_plain compat_priority bcl_audit_host bcl_core_signature --parallel 5
& "$h/bcl_core_signature.exe" "$fx/System.Private.CoreLib.dll"
$out = Join-Path $env:TEMP "smoke-$([guid]::NewGuid())"
python -B -c "import sys;from pathlib import Path;sys.path.insert(0,'tests/compat/bcl_audit');from test_priority_transitions import run_hosts;run_hosts(*map(Path,sys.argv[1:]))" "$r/smokeNY6/input" $h $fx $out
```

顺序归属独立于 NY6 联编。第 40 至 45 批覆盖跨度单元素构造、包装浮点、受约束比较和整数转换。第 46 至 48 批使用[包装类型分类](bcl-wrapped-classifiers/changes.csv)、[宽整数转换](bcl-wide-create/changes.csv)、[Half 目标转换](bcl-half-destination/changes.csv)。第 48 批使用修正后的 `Y48r-capture`，完整账本目录为 `$r/z88/tmp/y48/ledgerY48`，核对[清单](bcl-half-destination/outputs.sha256)和[分项](bcl-half-destination/by-task.csv)。固定的 54,602 个声明中，19,645 仅见原生，411 仅见原版，23 两者均见，34,523 来源未知。两个直接 Half 入口各 5 次，UInt16BitsToHalf 还保留 30 次原生对照。另有[插值分派](bcl-interpolation/attribution.csv)与[NY4 至 NY5 的方法树变化](bcl-execution-paths/sources.csv)，NY5r 主组四份输出与 NY5 一致。联合对照与顺序账本不能相加。

```powershell
$a = 'tests/compat/bcl_audit'
python -B "$a/priority_wrapped_classifiers.py" --verify docs/evidence/bcl-wrapped-classifiers
python -B "$a/priority_wide_create.py" --verify docs/evidence/bcl-wide-create
python -B "$a/priority_half_destination.py" --verify docs/evidence/bcl-half-destination
python -B "$a/priority_interpolation.py" --verify docs/evidence/bcl-interpolation
python -B "$a/priority_execution_paths.py" --verify docs/evidence/bcl-execution-paths
```

当前七份直接引用输入报告来自 NY5r 成对的普通与跟踪宿主。20 个显式程序集包含 Decimal 操作符用例的新源摘要。90,922 个位置的 CSV 与 NY2 逐字节相同。保留第八批历史报告及独立摘要。当前报告、浏览器参数与候选收集的定向离线检查分别通过 4、3、6 项。NY2 的安装及预检报告只证明当时制品，NY6 未执行全套验收。NY4 的完整回归首次有 11 项失败，旧版 `typed_remote_static` 取相同六项输入为 5/30，NY5r 为 30/30。其余修正仍需同版联验。配对平台先前在原版依赖加载后遇到 Wasm 输出差异，含 `CharCases::Ascii` 的五条拒绝。合入了 32 位字节表修正，仍待同版本平台复跑，未更新支持承诺。

## NY7 底层执行与原版调用联编

2026-12-28，普通、跟踪、审计三个宿主和静态库在 Windows x64 Release 联编。加入跨程序集闭合虚方法与继承者绑定、循环装载上下文、实例和数组委托、终结器与强弱根、闭合值类型、泛型静态字段、异步等待、异常筛选、字符串和流操作。移入原版调用链的范围可由下列定向输入核对，未对未覆盖重载作推断。

首次 46 个方法的联合小样在 IO29Cases 的 MemoryStream.set_Position（0600943D，IL_0006）产生 25 条拒绝。超时校验和流位置检查共享 ArgumentOutOfRangeException。按具体泛型方法和签名分流，保留 ThrowIfNegative<Int64> 与 ThrowIfLessThan<Int32> 两个调用图。相同输入于 smokeNY7C 恢复，两个宿主各 230 行通过。审计记录有 2,570 个根、14,070 次进入、13,931 次返回、139 次异常展开、57 次抛出、3,228 次服务。65 次虚分派按原始调用点、声明槽和覆盖关系校验，其中 CanWrite 50 次、Length 10 次、IsValueTypeImpl 5 次。通用解析器仍默认严格比对。

超时小样两宿主各通过 30 行，另有 7 条线程观察相符。记录 35 次 TryEnter 原版进入，7 次原版范围检查，18 次快速探测。两代互相引用的程序集通过 100 行，加载上下文另外 20 行和 6 次过期句柄检查。签名检查通过 256 个公开标量入口、45 个助手与 39 个变体。另在 directNY7 的 10 份直接引用输入中比对 50 个入口、250 行，458 个观察位点得到 139 条候选证据，去重 29 个键。候选不计入正式索引和原版执行表。

在上文所述开发环境中，令 $r 为构建根、$b 为本次构建目录、$fx 为 10.0.14 实现目录。输入目录包含与 NY6 相同的主组 DLL 和用例表。以下定向命令使用新的输出目录。

```powershell
cmake --build "$b" --target priority_plain compat_priority bcl_audit_host bcl_core_signature registered_cycles_test --parallel 8
$h = "$b/tests/compat/priority"
$o = Join-Path $env:TEMP "novaclr-ny7-$([guid]::NewGuid())"
& "$h/bcl_core_signature.exe" "$fx/System.Private.CoreLib.dll"
python -B tests/compat/bcl_audit/linked_smoke.py --input "$r/a32/tmp/prior" --hosts "$h" --runtime "$fx" --out "$o/smoke"
python -B tests/compat/registered_identity/cycles.py --native "$b/tests/compat/registered_identity/registered_cycles_test.exe" --output "$o/cycles"
$case = "tests/compat/monitor_milliseconds"
dotnet build "$case/Milliseconds.csproj" -c Release -o "$o/app" "-p:BaseIntermediateOutputPath=$o/obj/"
cl.exe /nologo /EHsc /MD /utf-8 /std:c++17 /DNDEBUG /O2 /Isrc /Idocs/contracts "$case/monitor_milliseconds_test.cpp" "/Fo$o/monitor.obj" "/Fe$o/monitor.exe" "$b/novaclr.lib"
python -B "$case/verify.py" --framework "$fx" --probe "$o/app/Milliseconds.dll" --ordinary "$h/priority_plain.exe" --audit "$h/bcl_audit_host.exe" --native "$o/monitor.exe" --output "$o/monitor"
```

构建区的 stageNY7、relNY7、frozenNY7、smokeNY7C、moniNY7、directNY7 分别留存工作副本、构建、宿主与库摘要、调用记录、锁和装载记录、引用候选。当前只做开发小样。统一回归、完整原版归属采集、同版双平台和 SDK 验收留到功能合并后进行。

## NY8 运行时增量

2026-12-28，Windows x64 Release，MSVC 19.44 与微软 10.0.14 实现程序集。跨程序集闭合类型、实例方法、泛型默认接口与值类型构造共用受检槽，跨库静态初始化按定义映像保留成功、重入和失败状态。整合了箱内位置读写、数组和弱引用包装器的 GC 存活、异步私有字段、列表接口、Unicode 数值读取、内存流变长、泛型参数反射及 Half 运算。开发样本只证明实际执行的形态。

原版数值叶方法路径先校验程序集身份、声明和完整标量签名，再检查真实指令、调用帧及预算。只接收数值类型集合中的有参静态方法，要求无局部签名、调用、字段、异常区和前缀并排除标有 Intrinsic 的方法。调用图验证仍生效。两个 Ascii.IsValid 重载、IntPtr 与 UIntPtr 的 Add 和 Subtract 从原生处理改为直接执行原版 IL。45 行标量样本中 30 次分派改为原版，另 15 次为原版对照。80 行浮点样本中 60 次比较改为原版，20 次角度转换为已有对照。保留未加载框架时的兼容路径，未更新正式归属。

联编首次发现 instance_iterator.inc 仍使用旧构造器签名，统一向闭合构造传递依赖映像。启用可选的 MSVC 源依赖模式后，该次修正重编 5 个对象。TimeSpan 极值在 06000CAC IL_001E 触发窄整数装箱限制，现按 Int32 或 Int64 的实际类型保留异常参数。毫秒和 TimeSpan 两种锁等待样本各 30 行及各 7 条线程观察一致。两代循环装载记录 100 行，另有 20 行上下文、6 个过期句柄和 8 行跨库转发。泛型默认接口独立小组通过 170 次比对、50 次预期故障与 50 次恢复，跨库静态字段 68 行一致。

MethodFactory.Closed 的 IL_0017 原来在 ldtoken 和 castclass 之间覆盖同一 TypeSpec 的反射记录，现分开存放目标类型并为委托准备调用签名。修正后 40 行一致，45 个调用根、3,575 条事件和 100 次虚分派可重放。Half 的预选方法名与最终槽匹配分开检查，签名组通过 285 个公开目标、74 个助手和 44 个变体。最终两宿主的 46 方法、230 行小样通过，记录 2,635 个根、14,489 次进入、14,315 次返回、174 次展开、77 次抛出、3,504 次服务和 99 次虚分派。directNY8 的七份新输入通过 130 行，94 条候选记录对应 23 个键，不计入正式直接引用表。

按前节准备 $r、$b、$fx、$h 和新的 $o。可在配置阶段加入 `-DNOVACLR_MSVC_SOURCE_DEPENDENCIES=ON`。本轮构建和实测分别保留在 stageNY8、relNY8、frozenNY8、miniNY8B、moniNY8C、miniNY8D、smokeNY8D 和 directNY8。主要定向复跑命令如下。

```powershell
cmake --build "$b" --target priority_plain bcl_audit_host compat_priority bcl_core_signature registered_cycles_test compat_generic_static_imports compat_generic_static_import_checks --parallel 8
& "$h/bcl_core_signature.exe" "$fx/System.Private.CoreLib.dll"
python -B tests/compat/bcl_audit/linked_smoke.py --input "$r/a32/tmp/prior" --runtime "$fx" --hosts "$h" --out "$o/smoke"
python -B tests/compat/bcl_audit/scalar_leaf.py --plain "$h/priority_plain.exe" --audit "$h/bcl_audit_host.exe" --out "$o/leaf"
python -B tests/compat/bcl_audit/scalar_leaf.py --plain "$h/priority_plain.exe" --audit "$h/bcl_audit_host.exe" --operators --out "$o/operators"
python -B tests/compat/priority/method_delegate/verify.py --audit "$h/bcl_audit_host.exe"
python -B tests/compat/interfaces/closed_defaults/verify.py --native "$h/priority_plain.exe"
$g = "$b/tests/compat/generic_static_exec"
python -B tests/compat/generic_static_exec/imports/verify.py --native "$g/compat_generic_static_imports.exe" --checks "$g/compat_generic_static_import_checks.exe"
```

本轮为开发集成。完整回归、正式 BCL 归属及直接引用重采、同版 Windows 和 Wasm 运行、安装消费与发布验收仍待执行。

## NY9 跨库执行与原版调用

2026-12-28，Windows x64、MSVC 19.44 Release、SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。新增跨程序集普通字段与闭合泛型派生类、转发迭代器、反射委托、布尔任务和宽整数局部变量。原版调用涵盖部分时间、JSON、列表、内存流及 Unicode 入口。该组保留既有资源、存储和调度服务，未改变公开 C ABI。

### 两个联编问题

- 派生类 Router<T>.Forward<U> 在 IL_0004 进入了转发迭代器专用校验，CrossImage 和 Save 各有 5 行状态 3，Restore 随后遇到空引用。接收者校验现只对没有闭合实例所有者的转发工厂执行。重编 verify.cpp 并重链后，原派生类夹具 65 行通过，另有 40 次预期拒绝和 40 次恢复。
- 新调用经过 TypeHandleOf 和 Stream.CopyTo，原回放器只认识两个流属性和一个类型属性。现按物理调用者、IL 位置和声明槽逐一验证接收者覆盖、签名和调用次序。原 46 个入口、230 行在修正后的双宿主上重跑通过，计 2,710 个根、15,119 次进入、14,937 次返回、182 次展开、82 次抛出、3,633 次服务和 154 次虚分派。分母和输入摘要未改。

GetRuneAt 的旧绑定已撤销。组合用例在 Release 与 Debug 下分别验证登记 System.Runtime 和 CoreLib 时全部 50 行、无依赖的 45 行，以及依赖缺失、仅登记转发库和仅登记实现库时各 5 次拒绝。完整登记时审计宿主还要逐次确认调用来自真实 Rune 方法体。

### 定向开发结果

修正前的 NY9 联编中，跨库静态字段 198 行和 155 行内部校验通过。反射委托在两种加载顺序下各 40 行、170 个根。布尔任务主样本两宿主各 240 行，另有挂起和错配检查。List 导入 105 行，谓词终端 80 行，泛型序列复用及交叠枚举通过。TimeSpan 运算核对 237 个根与 8 次溢出。MemoryStream 在两种顺序中各 60 行、140 个传输调用。JSON 状态每宿主 35 行，完整依赖时 810 个事件。签名组保留 285 个公开目标、74 个助手和 44 个变体。七份直接引用输入 180 行通过，114 个候选见证对应 23 个候选键，未计入正式台账。

本机开发根为 F:\nclr-build\cx32a。stageNY9、relNY9 和 frozenNY9 为首次联编版本，shortNY9 记录各项首次结果，directNY9 保存直接引用样本。readyNY9 含派生接收者修正和组合夹具修正。leadDerived9/build 下的宿主重链了新验证器，derived.log、mixed.log 和 smokeNY9E/results 是修正后证据。其他定向组尚未在修正后的同版宿主上全部复跑。按上文准备独立构建目录 $b、宿主目录 $h、实现目录 $fx、全新输出 $o 和原始 Priority 输入 $prior，执行下列命令。

```powershell
cmake --build "$b" --target priority_plain compat_priority bcl_audit_host bcl_core_signature compat_generic_static_imports compat_generic_static_import_checks --parallel 8
python -B tests/compat/closed_generic_derived/verify.py --plain "$h/priority_plain.exe"
python -B tests/compat/priority/combinations/verify_mixed.py --native "$h/compat_priority.exe" --plain "$h/priority_plain.exe" --audit "$h/bcl_audit_host.exe"
python -B tests/compat/bcl_audit/linked_smoke.py --input "$prior" --runtime "$fx" --hosts "$h" --out "$o/linked"
python -B tests/compat/bcl_audit/generic_sequence_cleanup.py --runtime "$fx" --hosts "$h" --out "$o/sequence"
python -B tests/compat/bcl_audit/memory_transfer.py --runtime "$fx" --hosts "$h" --out "$o/stream"
```

后续集成将继续补齐共享类型、指令和调用图。整体 Windows 与 Wasm 复验、直接引用复采、SDK 安装消费及发布判定后置。本次不调整任务完成状态。

## NY10 数值转换、跨库调用和追踪来源

2026-12-28 在 Windows x64 使用 MSVC 19.44、C++17、SDK 10.0.403、Microsoft.NETCore.App 10.0.14 开发联编。只改内部实现及测试宿主，公开 C ABI 未改。下列数字来自开发输入，未更新正式兼容台账。

### Convert 的托管入口

System.Convert 的目标矩阵含 Boolean、Char、SByte、Byte、Int16、UInt16、Int32、UInt32、Int64、UInt64、Single 和 Double。共 144 个单参数重载。直线标量方法按实际定义、签名、属性和 IL 准入。需要范围检查的整型结果进入验证过的嵌套图。涉及 Char 的六个非法转换经真实装箱和 IConvertible 的显式实现抛出异常。未覆盖 Decimal、String、Object 及带格式提供方的其他重载。

| 独立模式 | 重载 | 输入 | 审计结果 |
| --- | ---: | ---: | --- |
| 默认 | 75 | 375 | 全部执行原版，其中 Int32 自身转换沿用标量 IR |
| --checked | 63 | 315 | 原版调用 315 次，溢出 174 次 |
| --edges | 同一批 63 | 315 | 原版调用 315 次，溢出 110 次 |
| --casts | 6 | 30 | 30 次原版进入与异常展开，逐个核对接口槽、MethodImpl 和抛出位置 |

两宿主和独立 .NET 参照共对照 1,035 组输入。另有 36 个接口变体在执行前拒绝。转换前的直线组由旧宿主只命中 5 次原版、370 次旧服务。NY10 保留未登记完整框架时的旧匹配，异常消息存在差异。下一步是撤销已证实的精确重载，验证缺件拒绝及同一上下文补载恢复。资源字符串、异常构造等服务按事件保留，不计作上层 IL。

### 跨库调用与故障

- 修复跨库继承、静态引用根、初始化和整数借用。派生调用 180 次对照、125 次拒绝及 125 次恢复，另有 1 次加载拒绝。整数借用在 Release 和 Debug 各宿主各过 240 行、40 次拒绝和 40 次恢复。八项定向 CTest 首轮六项通过，补齐跨库转发输入和嵌套引用的 IL 现场校验后，两项原失败均复跑通过。
- 八类定向测试之外，签名组核对 308 个公开标量入口、74 个助手和 44 个变体。整数运算投影 120 行，非运算符接口 370 行。两个方向的时间值相等性检查各 105 行。流 Span 读写各序 65 行，含别名、扩容、异常及恢复。Rune 的 UTF-16 编解码各有原版轨迹，编码与解码分别拒绝 8 和 10 项错误绑定。
- Windows x64 的双映像宽整数桥执行 250 次实际生成的入口、350 次解释调用，观察到 56 次溢出和 10 次除零，核对 7,995 个预算边界。此版本的外部宽整数辅助帧没有计入生成命中。Wasm32 仅核对生成文本。
- 首次编译时异常格式化存在两个有歧义的重载。共用带默认参数的实现后完成联编。取最终宿主复跑 46 个原入口、230 行，计 2,775 个根，15,484 次进入等于 15,297 次返回加 187 次展开，另有 87 次抛出、3,869 次服务、164 次虚分派。

### JSON 与直接调用来源

未登记 System.Text.Json 时，InvalidNestedRead 对五个输入给出 101 或 103，参照为 129 或 114。已修复 Skip 和 TrySkip 在格式异常时丢失已读状态的问题。只有输入不足且返回 false 才回滚。上述五行恢复后，SkipPartialError 在未登记路径上仍有五行 Source 和 Message 差异。完整登记实现后 JsonReadCases 的 75 行均通过。该缺口仍须以登记和撤旧处理。

工具新增可重复的 --implementation DLL SHA256，只接收同一实现目录下名称及摘要一致的文件。启用时追踪宿主接受 --trace-images，向默认六列追加实际调用方映像的 SHA-256。相同 MethodDef 与 IL 偏移可以出现在不同映像。应用站点仍与 DLL 解码结果逐项匹配，框架事件另验摘要、实际方法、IL 位置和指令，写入 framework.tsv。服务事件没有直接声明见证资格。六份输入两宿主各 195 行，其中 1,117 条框架事件单独保存，49 个候选见证对应 7 个键。旧六列接口不变。八个离线校验用例通过。

### 复跑入口

从仓库根执行。沿用本页的 $b、$h、$fx、$prior，并以新的外部目录 $o 保存输出。$h 指向本次构建的 tests/compat/priority。工具链、实现程序集、调用方和宿主须为对应批次。

```powershell
cmake --build "$b" --target priority_plain compat_priority bcl_audit_host bcl_core_signature bcl_linked_convertible_test novaclr_aotc --parallel 6
foreach ($mode in "leaf","checked","edges","casts") {
    $extra = @()
    if ($mode -ne "leaf") { $extra += "--$mode" }
    python -B tests/compat/bcl_audit/convert_numeric.py --plain "$h/priority_plain.exe" --audit "$h/bcl_audit_host.exe" --out "$o/$mode" @extra
    if ($LASTEXITCODE) { throw $mode }
}
python -B tests/compat/closed_generic_derived/verify.py --plain "$h/priority_plain.exe"
python -B tests/compat/priority/integer_borrows/verify.py --plain "$h/priority_plain.exe" --audit "$h/bcl_audit_host.exe" --output "$o/borrows"
python -B tests/aot/resolver/verify.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/bridge"
python -B tests/compat/bcl_audit/linked_smoke.py --input "$prior" --runtime "$fx" --hosts "$h" --out "$o/linked"
python -B tests/compat/bcl_audit/json_iteration.py --hosts "$h" --runtime "$fx" --out "$o/iteration"
python -B tests/compat/coverage/test_direct_cases.py
```

本机复跑根 F:\nclr-build\cx32a。stageNY10 是开发源码，relNY10 为独立构建。convNY10、shortNY10、ctdevNY10、ctdevBNY10 和 bridgeNY10.log 记录分步结果。frozenNY10 早于 JSON 修正，readyNY10 是加入来源列后的宿主与库。recheckNY10 保存最终冒烟与 JSON 轨迹，directNY10 和 directBNY10 保留首次行为差异和旧追踪冲突，directCNY10 为启用映像来源的结果，摘要 b888433ae6b29de12f42503f75212971d913ebf4536e9d44120bdbb32bc4428d。随后补充只读回放接口与测试，未重复整批采集。完整 Windows、Wasm、SDK、长稳与发布验收均后置。

## NY11 原版转换、跨库引用与调用帧

2026-12-28，Windows x64，MSVC 19.44 Release，.NET SDK 10.0.403、C# 14 和 Microsoft.NETCore.App 10.0.14。主岗在未提交的 NY10 工作区副本上分批合入，使用独立目录联编。下列是开发期的实际运行结果，TASK-024 至 TASK-053 均仍在实施。完整清单、Wasm32、安装、性能与正式验收尚未重跑。

### 实现和执行证据

- 移除 Convert 对 Boolean、Char 和十种整数、浮点类型之间 144 个数值重载的旧兜底。原版 Convert 在两宿主各 1,035 个输入中有 721 次正常、284 次溢出与 30 次无效转换。原版调用由审计事件逐项核对。普通 C ABI 按 207 个夹具入口、七个依赖不满足的阶段，共拒绝 1,449 组，批首行失败时保持输出原值。按三条路径同句柄补件，恢复 621 组。63 个边界入口重复使用正常组的重载，拒绝次数和入口数均不能与重载数相加。
- 受检的装箱来源与 IConvertible 接口定位支持有符号、无符号和浮点组合。两个组合用例的 C++ 计划检查得到 33 个调用点、144 个实现、125 个 Convert 调用和 592 项拒绝。整数范围组 265 行验证 43 个具体目标，数值创建组 560 行验证 99 种来源、模式和目的类型组合。CoreLib 签名探针确认 338 个公开目标、101 个助手和 57 项重载变异检查。
- 跨映像整数引用、闭合值类型根、帧内借用、异步取值、私有类型、委托令牌、反射实参、异常筛选与跨库传播共 12 项定向 CTest 通过。泛型类静态引用、对象图、静态数组、数组类型链与借用另 5 项通过。私有反射的补件测试修正后通过，合计 18 项。类数组同类型复制正反登记各 55 行，通过屏障、边界及异常校验。异类型逐项转换仍在本版拒绝。
- 读流循环 60 行，覆盖短读、EOF 与恢复。ToArray 快照 35 行、TryGetBuffer 40 行，确认原版片段构造与共享缓冲。List.Reverse 每序 75 行，包含 35 次展开。Rune UTF-8 读数组和栈输入通过，保留 11 项拒绝。该脚本第一次误用 --hosts，在 shortBNY11 改为 --host 后重跑。
- 两映像混调的两个计划各执行 300 个生成根，辅助方法分别为 650 次生成和 0 次解释、450 次生成和 200 次解释。每个计划实际核对 14,150 个预算边界、56 个溢出和 20 个除法故障。该组运行于 x64，另生成 Wasm32 源码。
- 直接调用小组的七份输入含字典游标与视图、JSON 分段和数值接口。两宿主各 42 个入口、210 行。首批 DictionaryViewEdges 缺少导出类名 Cases 后缀，改为 DictionaryViewEdgeCases 后原样保留方法和输入，七份均通过。37 个候选见证对应 14 个声明键，88 个框架事件另列，未计入正式清单。归档摘要 ff6ea2a81288dbfe6e0d47949839ffd0a55f5167ee3feef65a9e29b10f3b1c4c。

### 合并回归和定位

1. Date21Cases::DateCompare 的五个输入在 CoreLib 06001077 的 IL_000C 报状态 3。直接 UInt32 槽校验误拒日期字段。比较时单独核对字段只读性、原始槽与所属帧，保留一般引用写入约束。日期比较双序各 60 行复跑通过。
2. IO29Cases::Range 的 Stream.ReadAtLeastCore 在 IL_000D 经 Stream.Read 槽进入 MemoryStream.Read。初次回放在第 31,389 行拒绝新虚槽。现检查实际方法体、签名、声明、继承链、读取次序和 EOF 构造，完整与短读各五次。最终固定组 46 个入口、230 行双宿主一致。2,895 个根、16,662 次原版进入，16,460 次返回、202 次展开，92 个 throw、4,219 个服务和 229 次覆写。
3. MethodInfo.CreateDelegate 的失败路径实际新执行 String.op_Equality，两个调用点多出 10 个根和 470 个事件。单独校验这些树后，原 45 个工厂根、3,575 个事件和 100 个覆写仍全部匹配。私有反射仅登记 System.Runtime 时，Drop 内的 Count 在 IL_001E 调用同一方法，缺少实际 CoreLib 目标。逐一核验状态 5、令牌和 IL 位置，再调用动态路径验证恢复。

### 复跑入口

沿用本页构建参数和原始 7,114 入口输入，$b 为独立构建目录，$h 为其 tests/compat/priority，$fx 为 10.0.14 实现目录，$prior 为原始 DLL 与 cases.tsv 目录，$o 为未使用的输出目录。先执行以下命令。

```powershell
cmake --build "$b" --target priority_plain compat_priority bcl_audit_host bcl_core_signature bcl_convert_dependencies bcl_convertible_calls compat_private_budget novaclr_aotc --parallel 6
foreach ($mode in 'leaf','checked','edges','casts') {
    $flags = @()
    if ($mode -ne 'leaf') { $flags += "--$mode" }
    python -B tests/compat/bcl_audit/convert_numeric.py --plain "$h/priority_plain.exe" --audit "$h/bcl_audit_host.exe" --out "$o/$mode" @flags
    if ($LASTEXITCODE) { throw $mode }
}
python -B tests/compat/bcl_audit/convert_dependencies.py --probe "$h/bcl_convert_dependencies.exe" --leaf "$o/leaf" --range "$o/checked" --edge "$o/edges" --casts "$o/casts" --out "$o/dependencies"
python -B tests/compat/bcl_audit/linked_smoke.py --input "$prior" --hosts "$h" --runtime "$fx" --out "$o/smoke"
python -B tests/compat/bcl_audit/stream_read_loop.py --hosts "$h" --runtime "$fx" --out "$o/reads"
python -B tests/compat/bcl_audit/rune_utf8_decode.py --host "$h/bcl_audit_host.exe" --runtime "$fx" --out "$o/rune"
python -B tests/compat/priority/method_delegate/verify.py --audit "$h/bcl_audit_host.exe"
ctest --test-dir "$b" -R '^load_context_private_invoke$' --no-tests=error --output-on-failure
python -B tests/aot/resolver/verify.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/mixed"
```

本机根 F:\nclr-build\cx32a。stageNY11 为源码，relNY11 为构建目录。convNY11 在日期字段修正前用 frozenNY11 验证，前三组复用 leadConvertFloat9/build 中对应的已校验输入。miniNY11D、smokeNY11D 保存初次失败。readyNY11 对应修正后的宿主和库。fixNY11、ctdevNY11、ctdevBNY11、ctdevCNY11、shortNY11、shortBNY11、directBNY11 和 bridgeNY11.log 分别记录修复、定向测试、真实调用和混合执行。当前仍要消除缺件时的字符串、JSON 手写路径，并完成跨库闭合接口和异类型数组的联合验证。

## NY12 泛型约束、异步流和三映像混调

2026-12-28，Windows x64，MSVC 19.44 Release，Python 3.14.6，.NET SDK 10.0.403、C# 14、Microsoft.NETCore.App 10.0.14。主岗在 NY11 的保留副本上合入并联编。Wasm32 使用同版 SDK 附带的 Emscripten 3.1.56 和 Node v26.13.0，仅复跑下述混调样本。全库、浏览器、性能、安装与发布验收仍未完成。TASK-024 至 TASK-053 继续实施。

### 实现和实测

- 普通泛型约束失败沿真实 CoreLib 捕获子句进入 RuntimeType.ValidateGenericArguments 和 RuntimeTypeHandle.SatisfiesConstraints，类型装载及上下文检查保留 VM 服务。诊断文本、内因、ArgumentException 构造和 throw 在托管图中核对。两宿主正反序各 50 行，另验七组拒绝。按原 PE 重放 175 个根、102,760 个事件，含 44,235 次进入、44,085 次返回、14,240 次服务、150 次展开和 50 个 throw。核对 110 次约束检查和 50 个捕获故障。
- 允许已核验的同映像静态方法返回 Type[] 并在调用方保留别名。新夹具在框架和两组私有映像各过 30 行，未载框架的普通组过 25 行。引用矩阵保留秩、下界和本地类或接口的类型标识，写地址要求元素类型精确匹配。私有泛型接口、异常构造和静态对象图、反射实参、矩阵、跟踪分区、宽结果异步调用共七项定向 CTest 通过。
- ValueTask<long> 与 ValueTask<double> 保留 64 位结果和跨 await 字段。MemoryStream 字节数组的 ReadAsync、WriteAsync 进入 Stream 包装、虚槽和完成或取消路径，正反登记和恢复各 100 行。任务分配和部分缓存读取仍属 VM 服务。Array.Reverse 每序 90 行、200 次反转，IndexOf 与 LastIndexOf 每序 80 行、390 次调用和 2,473 次比较。用户值类型的默认比较器每序 40 行，140 个根、六次闭合初始化。
- Decimal、Int128、UInt128 的接口操作 505 行，89 个具体运算、574 个根、3,505 次进入。四类整数的直接和受约束 TryFormat 每宿主 245 行。正常组 90 行覆盖 11 个物理调用点、145 次整数入口，没有命中旧格式化分派。ConvertibleProviderCases 另有七入口、35 行、19 个候选见证，对应 12 个声明键，框架事件为零。未计入正式覆盖率。
- 撤销 String.Contains(string)、CompareOrdinal(string,string)、Utf8JsonReader.Skip 与 TrySkip、Char 和 Rune 的 ToUpperInvariant 与 ToLowerInvariant 八个旧入口。Contains 每序 60 行中 55 个原版根，Ordinal 每序 70 行有 70 个根。两组都核对四种缺错件及同句柄补件。JSON 主样每宿主 65 行、117 次直接读取和 52 次嵌套读取，Skip 另测十行。生产者和服务有单独记录。大小写依赖固定的数据表与不变文化配置，未覆盖任意文化。
- 固定 46 个入口的 230 行在普通与审计宿主一致。3,175 个根、18,142 次进入、17,940 次返回、202 次展开、92 次 throw、4,464 次服务和 229 次虚槽覆写。标量两组分别 45 和 80 次原版调用，旧入口均为零。委托工厂 45 根、3,575 个事件和 100 次覆写，参数名比较另十根。
- 同一组 Local、Peer 调用方对 Remote 的生成包选择在 x64 与 Wasm32 上分别得到 800 次生成入口、1,250 次生成依赖、250 次解释依赖、172 次故障恢复、800 次参数拒绝和 30,900 个预算边界。两个双映像计划各 300 次生成入口，依赖分别为 650 生成和 0 解释、450 生成和 200 解释。Wasm 反汇编检查三模块各有 13、10、27 个表项和 12、10、26 个帧调用。本轮仍限定每个图一个直接依赖，公共标量 ABI 未扩大。

### 联编中的首个差异

1. LinkedListItem 的数组存储声明使共享头引入的 Bytes 与同名内部别名冲突。将布局移到 linked_array_stores.h，仅由需要完整定义的执行和绑定单元包含。hostBNY12.log 保存成功联编。
2. Entry.UnsupportedProvider 在 IL_001E 将 DateTimeFormatInfo 作为 IFormatProvider 传入。接口合法，数字投影不支持。保留状态 5 和准确诊断，修正旧的状态 3 预期。框架未登记时原有错误类型断言及四个非法变体仍是状态 3，均无托管调用。原日志与 tryB 复跑分开保存。
3. 约束回放第一次在 _validate 处缺少 activations 和 constrained_calls。此组没有这两种例外，显式传空集合，再完整重跑两宿主和拒绝组。保留所有虚槽、异常边和指令位置断言。

### 本地复跑

F:\NovaCLR 为未提交源码，主岗维护共享工作区。隔离根 F:\nclr-build\cx32a 下的 stageNY12、relNY12 和 frozenNY12 是本次源码、构建和宿主。ctdevNY12、miniNY12D、smokeNY12D、shortNY12、returnedNY12.log、directNY12、bridgeNY12.log 与 wAotNY12.log 分别留存实测。沿用本页 MSVC x64 配置，以下命令从相同源码的根目录运行，$o 应选新的输出目录，$prior 为既有固定组输入。

```powershell
$b = 'F:\nclr-build\cx32a\relNY12'
$h = "$b/tests/compat/priority"
$a = 'tests/compat/bcl_audit'
$fx = 'C:\Program Files\dotnet\shared\Microsoft.NETCore.App\10.0.14'
$prior = 'F:\nclr-build\cx32a\a32\tmp\prior'
$o = Join-Path $env:TEMP ([guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $o | Out-Null
cmake --build "$b" --target priority_plain bcl_audit_host compat_priority bcl_json_skip_recovery string_search_recovery bcl_value_interfaces_probe novaclr_aotc --parallel 7
python -B "$a/linked_smoke.py" --hosts "$h" --runtime "$fx" --input "$prior" --out "$o/smoke"
foreach ($name in 'integer_try_format_cases','array_reverse_types','array_search_types','value_comparers','memory_async_array','type_constraint_failure_cases') {
    python -B "$a/$name.py" --hosts "$h" --runtime "$fx" --out "$o/$name"
    if ($LASTEXITCODE) { throw $name }
}
python -B "$a/value_interfaces.py" --hosts "$h" --runtime "$fx" --out "$o/values" --probe "$h/bcl_value_interfaces_probe.exe"
python -B "$a/json_iteration.py" --hosts "$h" --runtime "$fx" --out "$o/json" --recovery "$h/bcl_json_skip_recovery.exe"
python -B "$a/string_search_cases.py" --hosts "$h" --out "$o/text" --recovery "$h/string_search_recovery.exe"
python -B "$a/rune_casing.py" --host "$h/bcl_audit_host.exe" --runtime "$fx" --out "$o/rune"
python -B tests/compat/priority/returned_types/verify_returned_types.py --native "$h/priority_plain.exe"
python -B tests/aot/resolver/verify.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/mixed"
python -B tests/aot/resolver/dispatch_wasm.py "$PWD" "$b/tools/aot/novaclr_aotc.exe" "$o/wasm" --packs "C:/Program Files/dotnet/packs"
```

NY13 在注册更多 Int128 原版运算后，须同时回放 value_interfaces.py 和 time_span_parts.py，防止宽整数根守卫误拒绝由 TimeSpan 工厂调用的构造器。后续还需验证矩阵转换、跨库接口默认实现、宽枚举、模块初始顺序及同句柄恢复。

## NY13 · 2026-12-28 · 闭合类型、矩阵、异常和原版调用

Windows x64，MSVC 19.44 Release，Python 3.14.6，SDK 10.0.403，C# 14，Microsoft.NETCore.App 10.0.14。开发者联合自检。首次联编中 class_array_binding 尚使用旧签名，已显式传入诊断参数并复核。frozenNY13/ready.txt 记录静态库 SHA-256 6fcc84cec8dc1747b65867fe1c3a4adbb4824b709cabef4d752864da95398df3 和本版宿主。

- 定向 CTest 9/9（含夹具）。两个宿主的固定组各 46 个方法、230 行。审计记录根 3,180 次、进入 18,162 次、返回 17,960 次、展开 202 次、抛出 92 次、服务 4,464 次、重写 229 次。事件数包含重复执行。
- 泛型复合签名正逆序各 140 行成功、10 行边界对照、25 行预期拒绝。原始类型向量支持跨帧，嵌套数组此处仅证明闭合类型。导入过滤器顺序、跨库异常帧、可空结构体根、窄枚举向量、线程引用向量、模块初始化和默认接口分别通过定向检查。
- 受约束值类型运算 505 行，89 个目标，574 次根调用，3,505 次托管进入。TimeSpan 分量路径原先被公开宽整数检查拦截，已将该根内部依赖与公开入口分开校验。每个装载顺序通过 40 行，84 次根调用，109 对 BigMul 和加法，4 条异常路径。Decimal 的 50 行覆盖九个闭合方法、70 次受约束调用和一次静态初始化。
- 枚举相等比较器每序 90 行，205 次根调用、9 次初始化、2,346 次 IL 调用和 782 次服务。浮点 Array.IndexOf 和 LastIndexOf 每序 40 行，含 NaN 与有符号零，130 次比较、15 次展开。引用向量逐项转换每序 55 行，含部分写入、可靠复制拒绝和回收。矩阵每序 70 行，140 次真实传输、35 次预期异常。
- MemoryStream.CopyToAsync 每序 80 行并复跑恢复。包装方法进入微软 IL，任务和部分流服务仍由运行时提供。字符串范围每序 115 行。三个 List 入口的脚本已按脚本路径导入 linked_events，重跑分别验证 630、390、60 行。浮点引用参数通过 55 行正例和 55 行拒绝。
- 四个直接调用样本每个宿主合计 155 行。仅得到 2 条候选证据、1 个声明，候选摘要 8782aa7581a75a8faed250ec073db585c02ca308c0eff4d0400e132a47dd1924。未刷新全库清单。多依赖 AOT 组的工具已接入，联合跨后端执行另记。

在本机 x64 开发环境从此版源码根运行。$b 指向对应的 Release 构建目录，$fx 为上述共享框架目录，$o 为新建的空目录。

```powershell
$h="$b/tests/compat/priority"
$a="tests/compat/bcl_audit"
cmake --build "$b" --target priority_plain bcl_audit_host bcl_value_interfaces_probe bcl_time_span_parts_budget bcl_decimal_statics_probe bcl_class_array_binding bcl_matrix_binding bcl_boxed_delegates --parallel 6
ctest --test-dir "$b" -C Release -R '^(compat_priority_imported_filter_order|compat_priority_narrow_enum_arrays|compat_priority_linked_exception_frames|compat_priority_nullable_struct_roots|compat_thread_class_vectors|compat_module_initializers|compat_typed_shapes|typed_imported_interface_defaults)$' --no-tests=error --output-on-failure
foreach ($n in 'time_span_parts','value_interfaces','decimal_statics','enum_comparers','array_search_floating','composite_type_specs','array_cast_linked','matrix_transfer_linked','memory_copy_async') {
    $extra=@()
    if ($n -eq 'time_span_parts') { $extra=@('--budget',"$h/bcl_time_span_parts_budget.exe") }
    if ($n -eq 'value_interfaces') { $extra=@('--probe',"$h/bcl_value_interfaces_probe.exe") }
    if ($n -eq 'decimal_statics') { $extra=@('--probe',"$h/bcl_decimal_statics_probe.exe") }
    python -B "$a/$n.py" --hosts "$h" --runtime "$fx" --out "$o/$n" @extra
    if ($LASTEXITCODE) { throw $n }
}
python -B "$a/string_char_range.py" --hosts "$h" --out "$o/string_char_range"
```

本机 F:\nclr-build\cx32a 下 stageNY13、relNY13 分别保留源码和构建。hostNY13.log 与 hostBNY13.log 保留首次失败和修正联编。ctdevNY13、shortNY13、miniNY13D、additionalNY13、listBNY13、directNY13 和 classes13.log、matrix13.log、boxed13.log 保留此轮证据。尚未进行全套安装、跨平台和发布验收。

## NY14 · 2026-12-28 · 视图与跨程序集混合调用

Windows x64，MSVC 19.44 Release、.NET SDK 10.0.403、C# 14、Microsoft.NETCore.App 10.0.14，另用该版本安装包的 Emscripten 工具和 Node 运行 Wasm32。以下为开发者联合自检。NY14 的新能力仍需按完整需求独立验收。

### 运行时与专项检查

- 7 项定向 CTest（含夹具）通过，覆盖已登记方法身份、可空结构体原版调用、跨程序集反射和溢出、带引用的线程静态值及类型形状。装箱方法保留接收者和 MethodDef，预算用尽后可恢复。引用向量的临时装箱根和部分写入另有强制回收检查。
- 两宿主固定组均为 46 个方法、230 行。原版根 3,225 次，进入 18,302 次，返回 18,100 次，展开 202 次，抛出 92 次，服务 4,464 次，重写 229 次。旧标量和运算符两组分别 45、80 行。直接调用样本未发现可新增到正式清单的键。
- Memory 和 ReadOnlyMemory 视图每序 85 行，585 次视图及字符串根调用，30 次展开，3 个闭合数组初始化，检查别名、复制独立性、错件拒绝、恢复和连续五个上下文。装箱数组每序 50 行，包括部分拆箱与范围异常。时间分量每序 75 行，285 次根调用和 725 次原版调用。
- 字符串范围每序 140 行，缺少或替换框架时四组各拒绝 140 行，两种顺序均验证原句柄恢复。Rune 与整数格式化 90 行，含 UTF-8 快照和 15 组拒绝。整数文本 85 行，28 个物理点，330 次原版整数调用，未见原有分派。首跑未计入 DateTimeFormatInfo 的调用，已按真实路径补齐事件断言。
- Utf8JsonReader 布尔读取专项每宿主 15 行，错件、缺件和恢复另查。退出码专项正逆序各 55 行，检查上下文隔离与历史调用者。首跑用顺序下标解析 Builtin，遇显式保留的编号时断言失败。修正脚本按显式赋值和后续增量读编号，未更改分派编号。
- ElementAt 系列分别通过索引 160 行、分区 100 行和状态 140 行，分区另有 10 行限额拒绝。未覆盖任意未知长度游标。

### 跨后端复跑

首次 Wasm32 编译在 linked_span_transfer.inc 中因 switch 漏列八个内存视图操作而失败。已显式把这些操作留给独立的 memory_signature 校验，保留警告即错误。修正后的 x64 增量重链、固定组与内存视图专项均通过。

| 同一组在 Windows x64 和 Node Wasm32 各跑一遍 | 每档根调用 | 各档生成与解释的辅助调用次数 | 每档异常及恢复 |
| --- | --- | --- | --- |
| A 调 B、B 调 C，四档 | 250 | 893/0、493/400、400/493、0/893 | 19 次溢出，50 次除法故障，69 次恢复 |
| 多依赖组，三档 | 200 | 720/0、387/333、0/720 | 19 次溢出，40 次除法故障，59 次恢复 |

生成与解释的组合只描述这些调用图。上述 Wasm32 证据不涵盖表外的 BCL 专项。x64 混合图使用第一次联编的库，Wasm32 由修正后源码构建。frozenNY14/ready.txt 固定初版 x64 库 fd882821451c7620c5812bd095c43d3c8f9619f56ae8330cd3f376309af8cf79。经重链的 relNY14/novaclr.lib 为 815593089a55d424d4fdf7151739f81f1f17020d086e1df59765306542d4a50f。二者的固定组统计一致。

从此版源码根运行，$b 为 Release 构建目录，$fx 为 x64 10.0.14 共享框架目录，$o 为新的空目录。下列命令可优先检查此次失败点。

```powershell
$a="tests/compat/bcl_audit"
$h="$b/tests/compat/priority"
cmake --build "$b" --target priority_plain bcl_audit_host bcl_memory_view_reload bcl_exit_context novaclr_aotc --parallel 6
python -B "$a/memory_views.py" --hosts "$h" --runtime "$fx" --reload-host "$h/bcl_memory_view_reload.exe" --out "$o/views"
python -B "$a/exit_code.py" --hosts "$h" --runtime "$fx" --context "$h/bcl_exit_context.exe" --out "$o/exit"
python -B "$a/integer_text_cases.py" --hosts "$h" --runtime "$fx" --out "$o/text"
foreach ($n in 'chain','group') {
    python -B "tests/aot/resolver/$n.py" "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/$n" --wasm --packs 'C:/Program Files/dotnet/packs'
    if ($LASTEXITCODE) { throw $n }
}
```

本机 F:\nclr-build\cx32a 下的 stageNY14 和 relNY14 为本版源码及构建。hostNY14.log、hostBNY14.log、relink14.txt、miniNY14D、linkedNY14E.log、ctdevNY14、boxed14.log、classes14.log、shortNY14、directNY14 保存开发记录。shortNY14/codes.txt 为首跑，textB.log、exitB.log、viewsB.log 是修正或重链后的复跑。aotNY14chain.log 保存首次失败，aotBNY14chain.log、aotBNY14group.log 保存两平台结果。未刷新全库归档、执行安装验收或发布。

## NY15 · 2026-12-28 · 跨库字段、泛型调用与原版整数转换

本版为主岗 Windows x64 联编自检，MSVC 19.44 Release，SDK 10.0.403、C# 14、Microsoft.NETCore.App 10.0.14。补充 Node Wasm32 的五程序集整数调用图。未执行发布验收，以下方法、输入和事件三种计数不得相加。

### 失败定位与修正

- 两个闭合类 Box<int> 与 Box<string> 在强制回收后读取各自字段。首个输入 0，预期 10，实际返回状态 3，输出仍是哨兵，FieldCases.ClosedFields 的 06000001 IL_0000 报 invalid imported value field layout。原来的类字段和外部值布局共用 E8 前缀。现用 CE 标识闭合类及其迭代器字段，高位同 D0–D7 多实参方法键和 E8 布局键分别做编译期检查，两个 12 位行号保持不变。原主机 5 行均失败，修复后普通、跟踪、审计宿主各 5 行符合参考，跟踪中逐组检查写入、回收、读取顺序。迭代器字段尚缺同等专测。
- 首轮 12 项定向 CTest 中 11 项通过。补充诊断后定位到 FormatSlots.BadType。新的直接方法参数支持 System.Type，原测试仍要求拒绝。改为核实真实 Type 槽，另检查 ref Type 和 TypeInfo 的拒绝。夹具与形状测试重跑均通过。修正字段并重链后的定向 CTest 7/7 还覆盖路由、闭合委托重绑、拆分接口默认实现、跨库静态值和闭合调用帧。
- 两宿主固定组各 46 方法、230 行，修正字段前后均为 3,265 次根调用、18,702 次进入、18,500 次返回、202 次展开、92 次抛出、4,494 次服务、229 次重写。

### 联合开发证据

- C# 发射器构造 MemberRef 直接调用 IntPtr 和 UIntPtr 的八个整数转换运算符，避免调用被编译器折叠为单个指令。四个入口原来走服务，现由受检标量叶方法执行转换指令。两种装载顺序、两个宿主每轮 40 次均进入真实 CoreLib，33 次正常返回。7 次溢出均来自 0600183D 或 060029C9 的 IL_0001，核对抛出、展开和未写入结果。该组按 64 位参照构造。
- 闭合枚举向量及泛型元组的独立小程序集含 36 个方法，两宿主各 180 行。另核对元组字段和方法签名、枚举操作数 15 次拒绝及 25 次恢复。模块循环与初始化失败别名、跨库封闭结构体静态存储、双依赖默认接口、泛型方法委托重绑、反射搜索及异常包装、可空结构体回调和异步多参数分别通过定向测试。
- 15 组短测全部通过。包括整数元组构造 40 行、排序比较器 205 次根调用、16 个有序比较器字段，异步流重写 65 行、160 次根调用。线程身份每序 30 行，检查跨线程、GC、退出后引用及四个无效计划。驻留字符串每序 45 行，旧宿主 15 行差异消失，六组缺错件共 270 行拒绝，恢复驱动中 36 次成功、108 次拒绝、3 次旧句柄拒绝。
- 混合装箱数组每序 50 行，矩阵每序 60 行、150 次维度读取、35 次传输。单段 JSON Int32 与 Utf8Parser 分别 25、45 行。TimeSpan 缩放、时间对象比较、偏移变换分别 75、50、60 行。浮点 List 搜索每序 50 行，316 次比较。按 Index 访问游标 140 行，First 系列 210 行。
- 五程序集 AOT 整数图在 x64 与 Node Wasm32 均完成 direct、shared、partial、none 四档。直接依赖组 126 次根调用、236 次生成辅助调用、44 次故障恢复。共享依赖组每档 189 次根调用，生成及解释辅助方法分别为 2,103/0、1,167/936、0/2,103，各恢复 90 次。两组不同输入合计 315，重复的配置未作新增覆盖。

### 最小复跑

$b 为本版 Release 构建目录，$fx 为 10.0.14 的 Windows x64 共享框架目录，$o 为新建空目录。从源码根在 MSVC x64 开发环境执行。

```powershell
$h="$b/tests/compat/priority"
cmake --build "$b" --target compat_priority priority_plain bcl_audit_host compat_priority_local_tuples compat_imported_value_slots novaclr_aotc --parallel 6
python -B tests/compat/priority/closed_instance_fields/verify.py --hosts "$h" --out "$o/fields"
python -B tests/compat/priority/verify_closed_frames.py --hosts "$h" --runtime "$fx" --local "$h/compat_priority_local_tuples.exe" --out "$o/frames"
python -B tests/compat/bcl_audit/native_conversion_leaf.py --hosts "$h" --runtime "$fx" --out "$o/convert"
ctest --test-dir "$b" -C Release -R '^compat_imported_value_slots$' --no-tests=error --output-on-failure
python -B tests/aot/resolver/integer_graph.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/integer" --wasm --packs 'C:/Program Files/dotnet/packs'
```

本机 F:\nclr-build\cx32a 下 stageNY15、relNY15 保留源码和重链构建。初版 frozenNY15 的库 78ab00e80259dfe7edf2b9d23cd4b0b5d0ba85d7863af6b867e5af26160c42c1 对应 hostNY15.log、miniNY15D、shortNY15、locNY15、ctdevNY15、shape15CASE.log、shapeB15CASE.log 和 aotNY15integer_graph.log。字段修复后 readyNY15 的库为 5454f885e5d9e27eb8b66a3f247c10c60ac105c30308843da46cc536c8f711fc，重链与复跑见 hostBNY15.log、boxFieldNY15、fieldCT15、finalNY15。框架缺件时保留的部分适配、嵌套外部结构体、故障 ValueTask 的原始抛出事件及更多反射约束待跟进。未重算全库分类。

## NY16 · 2026-12-28 · 静态结构体数组、闭合方法与原版执行

本次为 Windows x64 主岗联编自检。MSVC 19.44、Ninja Release、SDK 10.0.403、C# 14，微软参考与运行时登记的实现程序集取 Microsoft.NETCore.App 10.0.14。另用 Node 执行 Wasm32 布尔调用图。主树 F:\NovaCLR 未提交。以下数字仅覆盖列出的局部场景。

### 共享阻塞和结果

- 对外 Substring/Remove 与 Trim 内部使用的 InternalSubString 原先重名。现在分别保存公开切片及内部子串的方法图和缓存。外部签名和内部调用仍各自校验。首轮 Wasm32 编译在 linked_span_transfer.inc 的签名 switch 报四个分段内存操作未列出。通用签名分支显式返回 false，由专用分段签名检查处理，两个目标均重编。
- 初轮定向 CTest 11/12。compat_typed_shapes 的 StructArrays.Stored 仍要求拒绝，现在静态字段允许精确的 Point[]。首次更新遗漏同一循环的 IndirectCalls.Stored，复跑在 owner 断言处失败。修正后核对静态字段、Point 与 Pair 的元素身份，改为实例声明时仍须拒绝。函数指针静态字段的拒绝断言单列。原 11 项复跑通过，修正后的夹具和形状检查 2/2。另跑 method_closures、method_origins 和 closed_frames 3/3。各轮有重复，按测试名去重。
- 结构体静态根探针检查 48 行数组、52 行装箱，跨库闭合静态值及闭合委托保留各自定义域。父接口变体在普通、跟踪、审计三种宿主按两种加载顺序各比对 40 行，泛型基类约束 65 项相符、5 项拒绝、60 项邻接输入仍可用。
- 新增独立的 generic_method_closure.cs.in 执行器，覆盖方法定义、替换实参、缓存扩容、重复构造、独立返回数组和错误后的再次构造。三宿主各 16 个方法、80 行。按目标映像、MethodDef、调用位置和配对事件确认 RuntimeMethodInfo.MakeGenericMethod 进入 120 次、展开 35 次，GetGenericArguments 进入 80 次，GetGenericMethodDefinition 进入 40 次。物理抛出使用被调方位置，返回与展开使用调用点。方法句柄、查找缓存等下层服务不重复算入原版方法体。

### 原版 IL 及不同调用方式

- 双宿主固定组各 46 个方法、230 行。记录 3,295 次根调用，19,194 次进入、18,982 次返回、212 次展开、97 次抛出、4,701 次服务和 247 次重写。标量两组 45 和 80 次原版调用，均无原生替代。338 个公开标量签名和 101 个辅助入口检查通过。
- ArgumentException.ThrowIfNullOrEmpty、ThrowIfNullOrWhiteSpace 改走原版参数检查和抛出链，移去这两个手写检查分支及 String/Char 空白判断的旧入口。坏辅助方法与资源各 5 行在派发前拒绝，恢复组 20 行、192 次派发、632 条受管事件。字符串切片双宿主 60 行、120 次根调用。StringBuilder.Length 写入、Clear、重复字符追加核对长度变化与填充。异常对象构造、资源访问和内存传输仍有 VM 服务。
- Thread.CurrentThread 检查共享计划、线程退出和回收。MemoryStream 内存异步每序 60 行，SyncStream 每序 40 行。元组读取与解构 65 行。DateTimeOffset 构造及 Unix 工厂 85 次原版根调用、24 次抛出。DateOnly、TimeOnly 比较器 50 行、265 次根调用。JSON 整数读取以读取器和 Utf8Parser 为限，恢复组每宿主 75 行。
- LINQ 集合 Index 150 行，Where 后 First 系列 285 行及小集合 15 行，整数选择器 160 行。数值矩阵传输每序 65 行、185 次原版传输、45 次预期抛出，另有 10 次既有负参数处理。独立探针检查身份、字节区间、预算和异常恢复，共 30 次 GC 轮询。
- 五程序集布尔参数、局部和返回在 Windows x64 及 Node Wasm32 均跑三个配置，每档同组 315 次根调用。辅助方法生成代码与解释执行次数依次为 1947/0、1219/728、0/1947。每档包含 10 次溢出、3 次除法故障和 13 次恢复。根方法始终生成代码。未把开关组合或两种平台相加为新覆盖。

### 复跑与限制

从本版源码根、MSVC x64 环境执行。$b 为带兼容和 AOT 测试的 Release 构建目录，$fx 指向共享框架 10.0.14，$o 是新的输出根。

```powershell
$h="$b/tests/compat/priority"
cmake --build "$b" --target priority_plain compat_priority bcl_audit_host compat_typed_shapes bcl_thread_id_context string_search_recovery novaclr_aotc --parallel 6
python -B tests/compat/priority/verify_method_closures.py --hosts "$h" --runtime "$fx" --out "$o/methods"
python -B tests/compat/bcl_audit/thread_id.py --hosts "$h" --context "$h/bcl_thread_id_context.exe" --runtime "$fx" --out "$o/thread"
python -B tests/compat/bcl_audit/numeric_matrix_linked.py --hosts "$h" --runtime "$fx" --out "$o/matrix"
ctest --test-dir "$b" -C Release -R '^(compat_typed_shapes|compat_priority_(method_origins|method_closures))$' --no-tests=error --output-on-failure
python -B tests/aot/resolver/boolean_graph.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/bool" --wasm --packs 'C:/Program Files/dotnet/packs'
```

F:\nclr-build\cx32a 下 stageNY16、relNY16 配对。shortNY16 与重链并发时四项找不到审计宿主，hostCNY16.log 记 LNK1104。hostDNY16.log 复链通过。repairNY16 用 frozenNY16 固定副本重跑四项和相邻两组通过。15 组各取成功记录。最终库与宿主哈希见 readyNY16/ready.txt，冒烟见 miniNY16F，定向记录见 ctdevNY16、ctrepairNY16、ctfieldsNY16、ctclosuresNY16、extraNY16、matrixNY16.log 和 aotNY16Bboolean_graph.log。多段 JSON、阻塞等待、跨库泛型组合仍需开发。未重新统计全库或执行 SDK 安装及正式发布验收。

## NY17 · 2026-12-28 · 泛型异步帧、跨库委托和分支调用

Windows x64 开发联编自检，MSVC 19.44、Ninja Release、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。普通、跟踪与审计宿主均链接 NovaCLR。合并时保留静态结构体根和原版调用身份检查。跨库 OwnerScope 原先只传数组映射，ImportedClosure 增加委托映射后 instance_variance.inc:61 出现 C2661。现为外部映像明确传入两个空映射，避免引用调用方的 TypeRef。hostBNY17.log 重链成功。

### 已运行的开发检查

- 17 项 CTest 通过，含夹具。涉及跨库委托、方法来源和显示、基于属性的初始化、异步状态机、两种浮点引用、可空数组、闭合接口释放、三库静态值和加载上下文独立版本。双宿主固定 46 个入口各 230 行，记录 3,295 次根调用、19,194 次进入、18,982 次返回、212 次展开、97 次抛出、4,701 次服务及 247 次重写，标量和运算符两组 45 与 80 次原版调用。
- 15 组专项通过。Thread.IsAlive 检查对象身份、线程退出与 34 次验证拒绝。Stream.Synchronized 工厂 40 行，ValueTask 故障读取含 15 次 ExceptionDispatchInfo 抛出与 5 次取消抛出。七个有符号整数范围检查沿原版 IL 访问比较、资源和异常方法，撤销对应原生槽 3、4、5、8、9、10、11。恢复验证 70 行、140 次派发及 548 条关联事件。6、7 号相等检查留待后续。
- Count 与 TryGetNonEnumeratedCount 共 160 行，用户列表 ElementAt 160 行，Average 的两种整数选择器 130 行，Select 后的 First 系列 255 行及小集合 30 行。数值矩阵每序 65 行，记录 195 次原版传输与 55 次预期抛出，另有矩阵参数检查各 40 行。JSON 文本比较、整数排序、时间精度及旧 Where 用例均通过。
- 六组独立驱动通过。装箱数组复制每序 98 次调用。跨库基类访问 125 次匹配、10 次拒绝，115 行不受影响。接口中继三宿主每序各 50 行。向量泛型参数交换后 5 个错型拒绝，10 个恢复。闭合反射三宿主各 80 行。
- 五程序集 switch 在 x64 和 Node Wasm32 每档 315 个根调用，三档辅助方法生成与解释次数为 1434/0、947/487、0/1434。原生宽度 switch 本版只在 x64 复跑，各 315 个根，分别为 1245/0、796/449、0/1245。每档 1 次溢出、2 次除法错误，3 次均恢复。

### 复跑入口

本机 F:\nclr-build\cx32a 下保存 stageNY17、relNY17、frozenNY17/ready.txt、miniNY17D、ctdevNY17、shortNY17、extraNY17、aotNY17switch_graph.log 和 aotNY17native_switch.log。源码根 MSVC x64 环境，$b 为构建目录，$fx 为共享框架 10.0.14，$o 为新目录。

```powershell
$h="$b/tests/compat/priority"
ctest --test-dir "$b" -C Release -R '^(compat_third_value_slots|compat_priority_(async_generic_machine|using_scopes|linked_float_borrows|method_display))$' --no-tests=error --output-on-failure
python -B tests/compat/bcl_audit/sequence_count.py --hosts "$h" --runtime "$fx" --out "$o/count"
python -B tests/aot/resolver/switch_graph.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/switch" --wasm --packs 'C:/Program Files/dotnet/packs'
python -B tests/aot/resolver/native_switch.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/native"
```

待开发项包括闭合结构体的默认接口嵌套调用、跨库泛型实例委托、更广泛的可空数组传参和原生宽度 Wasm32 调用图。未做全库分类或发布验收。

## NY18–NY19（含 Z719、Z748、Z752）· 2026-12-28 · 联合收口与主工作区合入

Windows x64 联编自检，MSVC 19.44、Ninja Release、SDK 10.0.403、C# 14、Microsoft.NETCore.App 10.0.14，另用 Node 复跑 Wasm32 受检转换调用图。本次收口将尚未合入 `F:\NovaCLR` 的全部已完成增量合并进主工作区，涵盖 `stageNY18` 32 份、`stageNY19` 10 份及已完成且带 `result.txt` 的 3 份后续增量（Z719、Z748、Z752），合计同步并按 SHA-256 校验 279 个源码与测试文件（新增 138、修改 141，其中 `src/` 127、`tests/` 151、`tools/` 1），相对 `stageNY17` 零漂移、零冲突标记。尚未产出 `result.txt` 的 27 项在研目录（z724、z725、z730、z732–z740、z742、z743、z745–z747、z749–z751、z753–z759）及已登记中止的 11 项（z678、z682、z684、z685、z697、z699、z710、z729、z731、z741、z744）均未纳入主工作区。

### 联编冲突与回归修复

- `compat_priority_linked_float_arrays` 在 `relNY18` 首跑失败：`src/vm/typed/execute.cpp` 中 NY17 遗留的通用窄数值 `ldelema` 分支截留了 `Kind::DoubleArray` 并写入 `count = 0`，遮蔽了 Z696 的浮点数组分支，导致 `linked_float_argument` 报 `invalid linked floating array address`。移除前一支路对 `Kind::DoubleArray` 的截留，使双精度数组落入专用浮点分支并核验 `Type{Kind::F64}` 与真实长度。修复后 `compat_priority_linked_float_arrays` 与 Z645 的 `generic_vector_index`（15 方法、双序各 75 行、355 次 `Array.Empty`）同时通过。
- `src/vm/typed/member_lookup.h` 的 `property_search` 回调补齐 Z689 新增的第三参数 `std::u16string_view key` 并校验 `key != request.key`。
- `src/vm/typed/linked_member_search.inc` 中 `ReadOnlySpan<T>.CopyTo`（Z689 字符大小写）与 `ReadOnlySpan<T>.ToArray`（Z727 属性索引参数）共用 CoreLib 同一 `Buffer.Memmove<!0>` 的 `MethodSpec` 令牌，导致 `ToArray` 误取 `char_token` 触发 `invalid binder text copy`。现按调用方区分 `ToArray`（`index_element`）与 `CopyTo`（`char_token`）并校验重复边，`compat_priority_indexer_overloads` 与 Z689 `method_matching` 同时通过。
- `src/vm/typed/verify.cpp` 让本地槽 `initobj` 走既有 `slot_value` 分支、仅数组元素地址走 `nullable_integer_array` 分支，并同步 `tests/compat/typed_verify/verify_test.cpp` 对已支持 `Task<long>`/`Task<double>`、`unbox` 宽类型地址与插值处理程序引用参数的断言，`compat_typed_verify` 通过。
- `tests/compat/bcl_audit/sync_flush.py` 适配 Z721 迁移至原版 IL 的 `System.Threading.Tasks.Task::get_CompletedTask` 根帧并校验其干净返回，同时补齐 `ValueTaskPreserve.cs.in`、`DateDelta.cs` 与 `tests/compat/priority/parameter_domains/` 接线。

### 已运行的联编与复验结果

- `relNY19` 28 个 Release 目标 `/W4 /WX` 全量构建通过，库与主要可执行件 SHA-256：`novaclr.lib` `5d14ba3350e1d773356fc2252527e89542e53ec1f5e12ea411f310a372ae699e`、`priority_plain.exe` `5705e7ff4c624c9f95f93f15242c26454df0cc8eb70c1c53cc38b6849dca2fd4`、`compat_priority.exe` `d2c0848f98b674d1112d1dfdfe6dc66364fc2ae7fab7af5e6a381add793e170f`、`bcl_audit_host.exe` `655cfccfd0754e1b6d976008178b6931df489a30b701260cdd5b14efe974d91d`、`novaclr_aotc.exe` `64d7d13d35fd7606872ee04fc0dc7b8797a42d2585125a3f497543982357dfc7`。
- 定向 CTest 22/22 通过（耗时 69.00s）：涵盖 NY18 全部 10 项（含已修复的 `compat_priority_linked_float_arrays`）、NY19 及 Z719/Z752 新增 7 项（`typed_closed_struct_defaults`、`compat_readonly_strings`、`load_context_private_chain`、`load_context_private_types`、`compat_priority_nullable_enum_arrays`、`compat_priority_indexer_overloads`、`compat_priority_parameter_domains`）及 `compat_typed_verify`、`compat_typed_shapes`、`compat_typed_routes`、`typed_csharp14_fixture`、`compat_priority_nested_object_fields`。
- 9 组 BCL、查找、泛型向量与双宿主冒烟全部通过：Z645 `generic_vector_index`（15 方法、双序各 75 行）、Z689 `method_matching`（290 次查找、230 次大小写折叠、20 歧义、15 空参）、`test_linked_events`（18/18）、Z691 `sync_flush`（45 行及全部 9 组 CoreLib 变异拒绝与恢复）、Z721 `value_task_preserve`（90 行、105 次 Preserve、150 次 AsTask、30 次完成属性、25 项绑定拒绝）、Z726 `matrix_clear_linked`（双序各 40 行、135 次原版矩阵清理）、Z728 `multi_closed_fields`（三宿主双序各 60 行、20 项拒绝、40 项恢复）、Z748 `date_delta`（双序各 120 行、638 根、3,016 次 IL 进入、400 项拒绝恢复）与双宿主固定 46 入口 230 行冒烟（roots=3,300、enter=19,249、return=19,037、unwind=212、throw=97、service=4,701、overrides=247）。
- Z720 五程序集受检整数转换 AOT（`checked_graph.py`）在 Windows x64 与 Node Wasm32 均通过三档（checked-all、checked-mixed、checked-none），每档 315 根调用、930/0、453/477、0/930 生成与解释辅助调用，Wasm32 176 溢出 + 2 除零全部按原始位置核对并恢复。

### 复跑入口

本机 `F:\nclr-build\cx32a` 保存 `stageNY19`、`relNY19`、`cfgNY19.log`、`hostNY19.log` 与 `writeNY19.log`。从源码根 MSVC x64 环境运行，`$b` 为 Release 构建目录，`$fx` 为共享框架 10.0.14，`$o` 为新空目录：

```powershell
$h="$b/tests/compat/priority"
ctest --test-dir "$b" -C Release -R '^(compat_priority_(linked_float_arrays|indexer_overloads|nullable_enum_arrays|parameter_domains)|typed_closed_struct_defaults|compat_readonly_strings|load_context_private_(chain|types)|compat_typed_(verify|shapes|routes))$' --no-tests=error --output-on-failure
python -B tests/compat/bcl_audit/sync_flush.py --hosts "$h" --runtime "$fx" --out "$o/sync_flush"
python -B tests/compat/bcl_audit/value_task_preserve.py --hosts "$h" --runtime "$fx" --out "$o/preserve"
python -B tests/compat/bcl_audit/matrix_clear_linked.py --hosts "$h" --runtime "$fx" --out "$o/matrix_clear"
python -B tests/compat/bcl_audit/date_delta.py --hosts "$h" --runtime "$fx" --out "$o/date_delta"
python -B tests/aot/resolver/checked_graph.py "$PWD" "$b/tools/aot" "$b/novaclr.lib" "$o/checked" --wasm --dotnet32 "F:/nclr-build/cx32a/z704/tmp/x86/dotnet.exe" --packs "C:/Program Files/dotnet/packs"
```

未重算全库 BCL 分类，未执行 SDK 安装或商业发布验收，正式任务状态维持 25 项 DONE、30 项 ACTIVE。

## NY20（35 份）· 2026-12-28 · 联合集成、跨任务修复与全量复验

Windows x64 联合构建自检（`F:\nclr-build\cx32a\stageNY20` 与 `F:\nclr-build\cx32a\relNY20`，冻结产物 `F:\nclr-build\cx32a\frozenNY20`），MSVC 14.44.35207、Ninja Release `/W4 /WX`（`-DNOVACLR_NUMERICS_AVX2=OFF`）、.NET SDK 10.0.403、C# 14、Microsoft.NETCore.App 10.0.14，另用 Emscripten 3.1.56 与 Node 复跑三套 Wasm32 跨程序集 AOT 调用图。本批合入 35 项已验证增量（`z724`、`z725`、`z730`、`z732`–`z740`、`z742`、`z745`–`z747`、`z749`、`z751`、`z753`–`z762`、`z764`–`z767`、`z771`、`z773`、`z784`，其中 AOT 链严格按 `F:\NovaCLR -> z754 -> z765 -> z784` 合入），相对 NY19 主树合计变更 281 个代码与测试文件（修改 153、新增 128，零冲突标记，`managed_calls.h`/`RangeGuards.cs.in`/`bind_test.cpp` 保持 CRLF，公开 C ABI `docs/contracts/novaclr.h` SHA-256 `c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68` 零改动）。尚未合入 `F:\NovaCLR`，待协调同步（见 `F:\nclr-build\cx32a\ny20_work\sync_to_main.py`）。

### 联编冲突与跨任务回归修复

- `src/vm/typed/local_int_cursor.h`：`z738` 将 `long_count_source` 重命名为 `enumeration_source`，同步更新 `z761` 的 `single_source`。
- `src/vm/typed/plan.cpp`：移除 `z756` `bind_kvp` 块内重复的 `scope` 声明，消除 MSVC `/W4 /WX` C4456 遮蔽警告。
- `src/vm/typed/generic.h`：为 `z749` 新增的 `metadata::ClosedMethodSpec*` 参数补齐前向声明，修复 `src/vm/reflection/invoke.cpp` 编译。
- `src/vm/typed/generic_field.cpp`：在 `validate_imported_static_base` 中先检查单元素 `ClosedOwner` 若指向泛型定义则报 `status=3`（`imported initializer definition mismatch`），使 `compat_third_value_initializers` 与 `z755` 的 `compat_nested_readonly` 同时通过。
- `src/vm/typed/linked_sequence.cpp`：将 `value_lookup` 的列表投影依赖检查条件由 `graph_->size_switch` 调整为 `graph_->endpoint_slot`，使 `z747`（`Last`/`LastOrDefault` 无 `size_switch` 但有 `endpoint_slot`）的缺 `System.Runtime.InteropServices.dll` 拒绝与 `z761`（`Single`/`SingleOrDefault` 无 `endpoint_slot`）共存通过。
- `z766` 修复 NY19 遗留的 `List<int>.get_Capacity` 回归（`list_add_linked.py --writes` 25/25 通过），`z760` 接通实例 `Type.GetType()`（`06000A84`）并扩展 `Object.GetType()` 接收者/句柄，`z764` 接通 `JitInfo` 与 `Marshal.AreComObjectsAvailableForCleanup` 受控 InternalCall 服务边界。

### 已运行的联编与复验结果

- `relNY20` 全部 707/707 个 Ninja Release 目标 `/W4 /WX` 零警告零错误构建通过（`bcl_core_signature` 同步构建至 `frozenNY20`）；`novaclr.lib` `1a6d61b591f8afe39cb5b60ae841719547b1b3d1847919c0e0f9350dc3596c2d`、`priority_plain.exe` `affedf39b347593844c3115be17cbf9f23730a6031ab1684ab496e61cfd4f2ff`、`compat_priority.exe` `0d6b9ecd887d8960ddaafdeb637411dbe6e8fdce2532434814fdf5b82ce4369f`、`bcl_audit_host.exe` `ce0377b9a452195495695b4b92c8fbbae3178d6a8f9dfa9c4527cab75ab1879b`、`novaclr_aotc.exe` `1909978813580f63100701712b3a2babbf228caeb4e0a57899eaa29536a56408`。
- 定向 CTest 28/28 通过：含全部 20 项 NY19 定向 CTest（含复验通过的 `compat_third_value_initializers`）、4 项 NY20 新增 CTest（`typed_nested_default_calls`、`compat_nested_readonly`、`load_context_private_generics`、`compat_priority_nullable_enum_boxes`）以及 `monitor_taken_differential`、`compat_dynamic_strings`。
- 双宿主固定 46 入口 230 行冒烟（`linked_smoke.py`）通过：`roots=3320 enter=19962 return=19750 unwind=212 throw=97 service=5099 overrides=268`；`z766` 的 `list_add_expanded.py` 与 `list_add_linked.py --writes` 全过。
- 全部 28 组 NY20 双宿主 BCL/优先/反射专项（`z724`、`z725`、`z730`、`z732`+C++探针、`z733`、`z734`、`z735`、`z736`+C11恢复探针、`z738`、`z739`、`z740`、`z742`、`z745`、`z746`、`z747`、`z751`、`z756`、`z757`、`z759`、`z760`、`z761`、`z762`×3、`z764`+C++探针、`z767`+恢复探针、`z771`、`z773`）28/28 通过。
- 三套跨程序集 AOT（`z754` `unsigned_graph.py`、`z765` `short_char_graph.py`、`z784` `float_graph.py`）在 Windows x64 与 Node Wasm32 3/3 全部通过。

未重算全库 BCL 分类，未执行 SDK 安装或商业发布验收，正式任务状态维持 25 项 DONE、30 项 ACTIVE。
