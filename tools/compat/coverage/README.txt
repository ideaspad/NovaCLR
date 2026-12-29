TASK-049 · 公开声明归属、差分用例索引与受保护声明补充清单

当前入口 · dev.20261220.32.1

    python -B tools/compat/bcl_audit/baseline.py --by-task
    python -B tests/compat/bcl_audit/test_baseline.py

从仓库根用 Python 3.11+ 执行。离线检查读取冻结摘要和表格，不依赖本机 out 目录。
声明按程序集身份、类型、成员种类、名称和完整签名去重。indexed 只计托管用例索引，
literals 和 other 是无直接索引的两组。实现程序集的 MethodDef 和标志计数独立报告。
原版 IL 与原生替代的实际命中仍为 UNKNOWN。退出 0 只表示对账成功，失败退出 1。
重建清单和验证执行证据仍用下文的完整流程。以下按历史批次保留，最新采集记录在末尾。

结果

2026-12-18 作者自检，Windows x64、Python 3.14、.NET SDK 10.0.403，
Microsoft.NETCore.App.Ref 10.0.14 net10.0。按 TASK-013 的规则核对全部 167 个程序集，
107 个程序集有直接公开成员。52,442 个唯一声明按程序集、命名空间和任务分成 295 组。
初次分配时的 3,512 个待复核声明分属 490 个外层类型。复核后 154 个外层类型的 803 个声明
改派到 20 个现有任务，336 个外层类型的 2,709 个声明进入 TASK-049 的 33 个具名专项。
合计 49,733 项归其他任务，2,709 项归 TASK-049，UNCLASSIFIED 为 0。此处只完成归属，
专项全部仍需实施和行为验证，具体检查计划见 tests/compat/coverage/specialties.csv。

原公开快照只索引 TASK-016 的 28 个整数内建重载。26 个属于 TASK-034，
2 个 BinaryPrimitives.ReverseEndianness 属于 TASK-031。其余 52,414 项在原快照记为
NOT_RUN。CASE_INDEXED 仅表示为该完整签名建立了差分用例，可追溯到对应测试入口。
不得将用例数、类型数、任务归属或微软参考程序的运行结果换算为 NovaCLR 兼容率。

补充索引 evidence.csv 保留 5,732 个公开托管调用签名、88 个组件签名。两类重叠 70 个，
共涉及 5,750 个公开声明。受保护清单的 2,160 条成员均已分配主任务，29 条建立了
微软参考运行时的派生类用例，191 个托管调用签名中有一条与其重合。

重建和回放

使用 ../surface/README.txt 的 Python 3.11+、.NET SDK 10.0.403 和 10.0.14 引用包，
另需配套的 Microsoft.NETCore.App 10.0.14 运行时。保持仓库内自建测试源码可信。
从仓库根的 PowerShell 运行，第一条命令可独立重建清单、执行回归并清理临时制品。

python -B tests/compat/coverage/test_coverage.py

需要逐成员复核时在新目录保留完整数据。已有本轮 TASK-013 结果可复用 $surface。

$work = Join-Path $env:TEMP ("novaclr-coverage-" + [guid]::NewGuid().ToString("N"))
$surface = Join-Path $work "surface"
$out = Join-Path $work "tables"
python -B tools/compat/surface/run.py --out $surface
python -B tools/compat/coverage/assign.py --surface $surface --out $out
python -B tools/compat/coverage/protected.py --out "$work/family"
python -B tools/compat/coverage/evidence.py --surface $surface --family "$work/family" --out "$work/cases"
python -B tests/compat/coverage/test_coverage.py --surface $surface
python -B tests/compat/coverage/test_protected.py --surface $surface
Import-Csv "$out/members.csv" | Where-Object task -eq TASK-049 | Select-Object -First 10
Import-Csv "$work/cases/family-members.csv" | Where-Object reference_case -eq REFERENCE_ONLY
Import-Csv "$work/cases/evidence.csv" | Group-Object level,case_task

每个 Python 命令应退出 0。采集失败退出 1，参数错误退出 2。输出已存在时拒绝。
脚本核对版本、明细摘要和各程序集五种声明数量，在临时目录完成分配后发布。
失败时保留诊断并检查输入与配套版本，不向缺失行填充模拟结果。更改清单版本、签名、
任务划分或证据范围后重新审阅差异，新建输出目录。历史版本只读回放。

归属规则与证据

owners.py 的规则来自 docs/tasks/TASKS.md 中 TASK-024 到 TASK-051。先按声明程序集和
最外层类型处理混合命名空间，再按特定类型、方法和最长命名空间边界选择唯一主任务。
例如 System.Reflection.Assembly.Load 归 TASK-024，而 GetTypes 归 TASK-036。
System.Threading.Tasks 命中 TASK-038，普通线程同步归 TASK-037。
review.py 按声明程序集、命名空间和外层类型复核原 TASK-049 组，输出 review.csv 逐类型归属。
例如 VB 文件操作转给 TASK-044，图形颜色留给 TASK-049 的 drawing-colors 专项。每项说明
该组要验证的行为。未匹配组保留 UNCLASSIFIED 标记并使严格回归失败。
主任务仅用于安排实施和复核，不排除同一 API 还依赖调度、GC、平台服务或其他任务。

assign.py 对类型、成员、程序集以及任务表均区分大小写。成员键的五列依次为程序集完整身份、
声明类型、种类、成员名、完整 CLI 签名。程序集身份含名称、版本、区域性、公钥标记，
类型保留嵌套路径与泛型元数。签名包含调用约定、参数和返回类型等，详见 TASK-013。
Token 仅用于模块内定位，不用于合并。同一签名重复出现直接拒绝。

用例索引调用 tests/compat/intrinsics/verify.py --reference-only 重建受信语料，
核对版本、DLL 摘要和 1,792 行微软参考输出的运行摘要。IntrinsicProbe.dll 的 SHA-256 为
3da0def8d700ead355e753b373901d517db98c9882936208013ccdfb51422e88。
读取 InspectBindings 输出的 28 个 MemberRef，与 TASK-013 的公开 MethodDef 逐项匹配完整键。
这些重载均为静态且仅含原始标量，另检查签名 blob 完全相同。不能把跨模块 blob 比较
推广到带模块本地 Token 的其他签名。原生运行时差分需按 tests/compat/intrinsics/README.txt
另行执行 compat_intrinsics，原始结果、异常、平台和后端仍由该测试负责。

仓库内小型表格位于 tests/compat/coverage/。tasks.csv 为各任务统计，groups.csv 细分到
含声明的程序集和命名空间，intrinsics.csv 保留 28 个精确成员键、原始签名和差分任务号。
members.csv 按源清单顺序输出全部键、主任务、索引状态和复核领域。review_area 仅在原
待复核项上有值。此表为 UTF-8、LF、15,479,977 字节，按需生成，SHA-256 为
c4ac13668f55fc3bef810b806f824199feeb21118d614e1e7935aecadcbaecaa。
回归检查五张小表、详细分配摘要、唯一性和逐行索引。拒绝用例覆盖分母变化、版本漂移、
详细清单摘要变动、重复声明和 MemberRef、缺失重载、错误 AssemblyRef 版本与损坏的签名。

独立的受保护声明清单

protected.py 对同一 167 份引用程序集重新读取 CLR 可见性标志，复用 TASK-013 的输入校验和
签名解码器。生成 protected.json、protected.csv、protected.jsonl、字段补表 protected-fields.jsonl
以及访问器映射 protected-semantics.tsv。前两份小表与两张补表归档在
tests/compat/coverage/。未改变 TASK-013 的输入和输出，也没有把两种分母合并计量。
详细记录按程序集、声明类型、种类、名称和签名标识，含同一模块中的 Token、类型路径和
成员可见性。JSONL 的 SHA-256 为 e4af22241abf9af98f19cd0c2c0b35f0edb3919f7e34fa4763a33a657e133832。

从顶层公开类型递归检查嵌套声明，只允许 Public、Family、FamORAssem 路径。私有、
仅同程序集和 FamANDAssem（private protected）路径全部排除。补充清单有 6 个嵌套类型，
2,160 个成员，其中 Family 1,976 个、FamORAssem 160 个，另有 24 个成员自身公开、
但所属类型路径受保护，记作 PublicOnProtected。按种类分为构造 582 个、方法 1,397 个、
属性 116 个、事件 4 个和字段 61 个。类型单独统计，三种可见性列只累计成员。
这里只检查元数据声明，不推断特定派生类是否可以实例化基类或成功调用。

属性与事件按最开放的有效访问器确定可见性。另列 162 个补充清单声明的访问器，
以及 30 个已公开属性或事件上的受保护访问器。两组均不重复计入 members。
test_protected.py 用 Visibility.cs 验证受保护嵌套路径、混合访问器、内部和私有拒绝，
再按同一程序集内的 Token 与 TASK-013 逐行检查无重叠。test_coverage.py 包含该复验。

受保护任务归属

evidence.py 按同一套主任务与专项规则分配受保护声明。额外识别 System.Runtime 的
System.ContextBoundObject，归 TASK-049 的 remoting，System.Threading.Thread 的
System.LocalDataStoreSlot 归 TASK-037。受保护成员分布于 24 个任务，2,062 项归其他任务，
98 项归 TASK-049 的 15 个专项。没有未分类项。摘要见 tests/compat/coverage/family-tasks.csv。
每个完整成员键、可见性、主任务、复核领域和用例层级保存在按需生成的 family-members.csv。
该文件为 602,329 字节，SHA-256 为
4e5d6bcd0580f18830906eb3d50cfdacbd69be74ba34d26ce2d4041aabdfd5c9。

分层用例索引

tests/compat/coverage/evidence.csv 按范围、完整声明键和用例来源区分以下三类。

MANAGED_CASE   独立宿主向 NovaCLR 传入相同 DLL 进行托管差分。TASK-016 整数内建
               28 项，TASK-031 两种 Span 14 项及数组 17 项，TASK-032 字面量 3 项与动态串
               55 项，TASK-033 委托 11 项，TASK-040 LINQ 22 项，TASK-042 公历 3 项。
               动态串覆盖全部三个字面量签名。上述 153 个来源记录去重后 150 条。
               二十个显式引用程序集贡献 185 个，委托改写组 7 个，独立可写 Span 组 54 个。
               compat_priority 增加 5,619 个来源记录，与上述来源重叠 92 条。
               托管来源共 6,018 条记录，去重后 5,923 个签名。
               日历的 Days 与 CaughtDays 计同一声明。
COMPONENT_CASE C++ 辅助组件对照微软语料。TASK-016 整数操作 17 项、TASK-019 字符串
               9 项、TASK-021 原子操作 19 项、TASK-023 Guid 13 项、TASK-033 调用列表
               5 项、TASK-035 GC 生命周期 17 项、TASK-037 Monitor 7 项和
               Thread.Interrupt 1 项。合计 88 条。
               例如 GC 只比较受控收集和句柄行为，未验证终结线程或托管调用绑定。
REFERENCE_ONLY 受保护 29 项。tests/compat/coverage/FamilyCases.cs 在微软 .NET 10.0.14
               运行派生类，检查浅复制、固定种子取样、流参数边界、字段读写、释放、
               组件事件、集合通知顺序和回滚、字典读取及只读视图。断言失败阻断生成。

公开部分仅有组件索引的声明为 18 条。另有 46,692 条没有这两类索引，46,710 条没有
托管调用索引。受保护成员中 2,131 条尚无参考用例。System.Object.MemberwiseClone
同时保留参考与托管来源。System.Object.Finalize、14 个动态类型构造函数与 139 个异常
序列化构造函数另有托管来源。另有 AssemblyLoadContext 两个构造和三个方法以及
TraceListener 两个构造和 NeedIndent 属性，以及 MissingMemberException 三个字段。
受保护成员的历史变更见下文。
剩余 1,969 条未建立托管索引，其中 28 条只有参考来源。

优先任务的真实轨迹

2026-12-19 dev.20261218.23 的 Windows x64 作者自检和同机隔离复跑。
插桩与普通宿主各验证主组 2,193 个入口、10,965 行。两次采集的 Priority.dll、
cases.tsv、raw.tsv、trace.tsv 逐字节相同。Priority.dll 的 SHA-256 为
8e62a392acdbf647aef73a2cde64f51b42c207c1460b28808efa12f118d58046。
23,368 条入口与外部站点组合对应 18,157 个位置、5,619 个声明。
compare_sites.py 对照 .21 新增 218 个入口和 1,798 条组合。主组新增 792 个声明，
合并 40 个来源的 6,135 条记录后，compare_runs.py 确认新增 777 个公开成员和
2 个受保护成员，既有托管声明均保留。受保护新增项为 TraceListener 的带参构造和
NeedIndent 属性。二十个显式程序集共 194 个目标入口，另有 DomainRefs 两个对照入口、
可写 Span 组 54 个和委托组 3 个入口实例。连同主组，每个宿主验证 2,446 个入口实例、
12,230 行。
预检仍以 3 退出，缺少直接托管索引的 48,679 个成员中，TASK-024 至 TASK-033
占 46 个。它们均为常量字段，反射读取、编译内联、原始值和强制加载失败的
证据已复验，直接调用抵扣为 0。此预检没有给出发布批准。

此前 dev.20261218.21 的快照

2026-12-18 dev.20261218.21 的 Windows x64 作者自检和同机隔离复跑。
插桩与普通宿主分别验证主组 1,975 个入口、9,875 行。主线和独立采集的 Priority.dll、
cases.tsv、raw.tsv、trace.tsv 逐字节相同。Priority.dll 的 SHA-256 为
1afd16ad947e50ff7e5c8be684ae880179aff92af01660313632c035a7970d4f。
21,570 条入口与外部站点组合对应 16,426 个位置、4,827 个声明。
前版 4,556 项全部保留，主组新增 588 项，含 583 项公开声明及 5 项受保护声明。
共 40 个来源、5,343 条记录。主组、显式探针与两个 DomainRefs 对照入口
合计 2,228 个入口实例，每个宿主验证 11,140 行。
interop16 在 Release、Debug 中分别对照 55 行正例及 10 行边界成功。
另有 EventField 的 5 行拒绝，确认状态、方法、IL 偏移与结果槽均符合约定。
这些额外复验未纳入直接声明数。TASK-024 至 TASK-033 的 46 项常量字段
仍分别核验运行时标志与取值、编译内联、原始值及强制加载失败。

此前 dev.20261218.20 的快照

2026-12-18 dev.20261218.20 的 Windows x64 作者自检和同机隔离复跑。
两个宿主分别验证主组 1,793 个入口、8,965 行。主线和独立采集的 Priority.dll、
cases.tsv、raw.tsv、trace.tsv 逐字节相同。Priority.dll 的 SHA-256 为
3beee26d65963b87ec7dcf0bd8d352e6430d986433b52778f631f47beb077ef1。
19,177 条入口与外部站点组合对应 14,270 个位置、4,239 个声明。
保留前版全部托管声明，主组新增 403 项，两个独立探针合计再增 16 项。
总增量 419 项，含 332 项公开声明及 87 项受保护的异常序列化构造函数。
共 40 个来源、4,755 条记录。主组、显式探针与两个 DomainRefs 对照入口
合计 2,046 个入口实例，每个宿主验证 10,230 行。混合与错误访问用例另行验证。

TASK-024 至 TASK-033 的直接索引缺口依次为 18、0、0、0、0、0、0、0、11、17。
46 项均为常量字段，反射标志、取值、装箱类型、内联和强制加载失败另见语义索引。
不把它们列为直接加载成功，不能据此推断所有行为已经兼容。

委托错误签名的历史诊断在 .19 为 unsupported external signature。本版绑定器在找不到
匹配声明时返回 unbound external method。两组旧断言首轮拒绝了新诊断。
delegate_refs 和 delegate_protected 驱动默认逐字核对本版诊断，历史 .19 复跑使用 --b19。
仍核对状态 5、调用方、偏移、次数及未执行的轨迹，不能任选两种诊断之一。
正例 DLL、输入、目标站点及轨迹与 .19 逐项相同。

独立重放 tests/compat/priority/wide_catalog/verify.py，指定 --native、--plain 和
--output 新目录。每个宿主通过 WideAccess 的 700 行及 WideLoads 的 345 行。
两组独立重放共 21 份 DLL、输入输出和轨迹与主线逐字节一致。它们不增加 46 项
优先常量语义的分母，不计入直接调用成功清单。

此前 dev.20261218.19 的快照

2026-12-18 dev.20261218.19 的 Windows x64 作者自检和同机隔离复跑。
两个宿主分别验证主组 1,567 个入口、7,835 行。主线和独立采集的 Priority.dll、
cases.tsv、raw.tsv、trace.tsv 逐字节相同。Priority.dll 的 SHA-256 为
9facb799a9f395e8a542226ba8ec3bf6410096bde35e44fdbe36b3f2bfd6288c。
15,266 条入口与外部站点组合对应 12,244 个位置、3,836 个声明。
保留上版所有托管声明，主组新增 129 项，独立 DecimalRefs 再新增 2 项。
共 38 个来源、4,335 条记录。主组、显式探针与两个 DomainRefs 对照入口
合计 1,803 个入口实例，每个宿主验证 9,015 行。混合与错误访问用例另行验证。

TASK-024 至 TASK-033 的直接索引缺口依次为 18、0、0、0、0、0、0、0、11、17，
合计 46 个常量字段。每个字段的反射读取和加载异常记录均可独立核对。
Decimal 五个静态只读字段存在实际存储，属于 TASK-034。用例索引不能证明全部行为兼容。

额外核对 tests/compat/priority/async_depth/verify.py 和 async_cases/verify_async.py，
均以 --native 指定插桩宿主、--plain 指定普通宿主、--output 指定各自新目录。
首组每个宿主通过 45 行，拒绝 5 次未完成操作返回。第二组每个宿主验证 30 个回调结果、
45 个任务结果及 5 个异常，另拒绝 20 次读取未完成任务。两组的 DLL 与 TSV 共 14 份，
独立重放和主线逐字节相同。异步组及拒绝路径均未额外计入此表。

此前 dev.20261218.18 的快照

2026-12-18 dev.20261218.18 的 Windows x64 作者自检和同机隔离复跑。
两个宿主分别验证主组 1,469 个入口、7,345 行。主线和独立采集的 Priority.dll、
cases.tsv、raw.tsv、trace.tsv 逐字节相同。Priority.dll 的 SHA-256 为
fc9f6aabd1064118207894862b38f89e79bae6d4e900d7cc585793ebf0dcb9d6。
14,066 条入口与外部站点组合对应 11,193 个位置、3,689 个声明。
保留上版所有托管声明，主组新增 210 项，独立 ContractRefs 新增 1 项。
共 37 个来源、4,183 条记录。主组、显式探针与两个 DomainRefs 对照入口
合计 1,700 个入口实例，每个宿主验证 8,500 行。混合与错误访问用例另行验证。

TASK-024 至 TASK-033 的直接索引缺口依次为 18、0、0、0、0、0、0、0、11、17，
合计 46 个常量字段。每个字段的反射读取和加载异常记录均可独立核对。
其余声明各有用例，不能由一次调用推断所有输入、异常及平台语义兼容。

此前的 47 项快照

2026-12-18 dev.20261218.17 的 Windows x64 作者自检和同机隔离复跑。主组两份宿主分别通过
1,374 个入口、6,870 行。主线与独立采集的 DLL、cases.tsv、raw.tsv 和 trace.tsv 均一致。
Priority.dll 的 SHA-256 为
1969ab71130388c682b7466b670634daf42beab2182236a6d5d5bdc82796a4b2。
13,126 条入口与外部站点组合对应 10,286 个位置、3,479 个声明。前版主组的 2,847 个声明
全部保留，主组新增 632 项，独立探针新增 12 项。净增 644 项，其中公开 632 项、
受保护 12 项。新增声明中 TASK-033 占 11 项，其余 633 项属于后续任务。
36 个来源共 3,972 条记录。主组、显式探针与两个 DomainRefs 对照入口合计
1,604 个入口实例，每个宿主验证 8,020 行。混合与错误访问用例另行验证。

TASK-024 至 TASK-033 的直接索引缺口依次为 18、0、0、0、0、0、1、0、11、17，
合计 47 项。常量验证保持独立，未证明的非常量声明是 ContractHelper.TriggerFailure。
日期常量属性的访问器属 TASK-050，不能据此归入字面量字段的反射验证。

此前的 58 项快照

2026-12-18 dev.20261218.16 的 Windows x64 作者自检和同机隔离复跑。两份宿主各通过
1,235 个入口、6,175 行。主线与独立采集的 DLL、cases.tsv、raw.tsv 及 trace.tsv 均相同。
Priority.dll 的 SHA-256 为
2b41db9dd4aeca8e4fcce3b78cff3fa629cc63512fc5cc363bd6577ec146f159。
11,580 条入口与外部站点组合对应 8,767 个实际位置、2,847 个声明。主组保留前版
2,762 个声明，新增 85 个。独立探针增加 6 个来源记录，其中 Delegate.GetObjectData
和主组重合。净增 90 个声明，含公开 77 个、受保护 13 个。优先项净增 51 个，
后续新增 39 个。35 个来源共 3,328 条记录。

TASK-024 至 TASK-033 的直接索引缺口依次为 18、0、0、0、0、0、1、0、11、28。
合计 58 个，其中 46 个为具有 Literal 标志的常量。计入显式探针和两条虚槽对照后，
每个宿主共 1,453 个入口实例、7,265 行，另行验证 195 行拒绝。
受保护扩展包含 System.ValueType 和 System.Enum 的构造、MemoryManager<T> 的构造和
四个方法、Exception.SerializeObjectState、AssemblyLoadContext.Finalize、StringComparer 和
FormattableString 构造，以及 CallSiteBinder 的构造和 CacheTarget。

常量的独立验证

以下命令使用同一批的两份宿主、引用清单和预检结果。$gate 指向 preflight.py 的输出目录，
必须保留 members.csv、TASK-024-033.csv 和 summary.json。$work 内的两个输出目录均须不存在。

    python -B tools/compat/coverage/literal_evidence.py capture --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --out "$work/literal-run"
    python -B tools/compat/coverage/literal_evidence.py audit --replay "$work/literal-run" --surface "$surface" --gate "$gate" --out "$work/literal-index"
    python -B tests/compat/coverage/test_literal_evidence.py --replay "$work/literal-run"

捕获步骤调用 tests/compat/priority/literal_access/verify.py 对比 .NET 10.0.14、插桩和普通宿主。
独立核对时 LiteralFields.cs 从引用程序集 Constant 表读值，检查声明身份、字段签名和属性。
每项检查 LiteralAccess.dll 的 ldtoken 类型、ldstr 名称、GetTypeFromHandle、GetField、
GetRawConstantValue 调用、拆箱类型及异或结果。另在 LiteralLoads.dll 读取 LoadXX 的
ldsfld 操作和直接调用该方法的 FXX，核验捕获区域和 MissingFieldException。
常量没有字段存储。捕获路径返回 1 与输入的异或，加载成功路径返回 0 与输入的异或，
可区分两种结果。每项要求同一声明的两路证据各 5 次。本地常量和 String.Empty 只做对照。

literal-fields.csv 记下 46 个声明及两路证据，remaining.csv 仅保留表头。
审计逐项核对优先缺口、字段归属及去除这 46 项后保留的每一条记录。
remaining.csv 没有数据行时仍须有完整的九列表头。零字节文件、替换表头、缺行、
插入额外记录、重复缺口、改动字段可见性或任务编号都应被拒绝。
summary.json 记录与此批宿主、DLL 和预检结果的关联。三份表以 literal-fields.csv、
literal-remaining.csv 和 literal-summary.json 归档在 tests/compat/coverage 下。
只认可反射读值和加载异常两项行为。
两路轨迹共 710 和 460 条，不增加 MANAGED_CASE，不从 46 项直接缺口中删除常量。

常量字段语义索引

在相同的 Windows x64 主机、固定的 .NET 10.0.14 引用包和本轮两份宿主上复跑。
先按上节得到 $work/literal-run 和 $gate。将双证据审计的输出指定为 $gate/literals，
目录需尚不存在。已有该目录时直接复核，不覆盖其它批次。以下命令从仓库根目录运行。

    python -B tools/compat/coverage/literal_semantics.py capture --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --surface "$surface" --out "$work/semantic-run"
    python -B tools/compat/coverage/literal_semantics.py audit --replay "$work/semantic-run" --raw-replay "$work/literal-run" --gate "$gate" --surface "$surface" --out "$gate/semantics"
    python -B tests/compat/coverage/test_literal_semantics.py --replay "$work/semantic-run" --surface "$surface"

capture 重跑 literal_info 和 literals 两个驱动。两份宿主二进制、源文件摘要、控制台记录、
DLL 及输入输出表都保存在采集目录。audit 先依据已固定的元数据重新建立两路基础证据，
逐字节比对预检中的常量补充表，再读取 LiteralInfo.dll、Inline.dll 的真实方法体。
按程序集完整标识、声明类型、字段类别、名称和签名配对。相同数值不能代替字段身份。

每个字段以五个输入分别检查 IsLiteral、IsStatic、IsInitOnly、Attributes、GetValue(null)
和装箱对象类型。要求标志为 0x8056，前两项为真，第三项为假。枚举的 GetValue 返回
声明枚举类型，GetRawConstantValue 返回 Int32。字符两种读取均返回 Char。
被拒绝的普通只读静态字段与后续成功控制入口另行核验。断言 46 个字段的强制 ldsfld
抛出 MissingFieldException。内联组只关联 5,577 个常量中的这 46 个，核对编译器折叠后
的 IL、输入及两个宿主的全部通过记录。额外辅助调用不增加字段访问计数。

输出 semantic-fields.csv 和 semantic-summary.json，按原名归档到 tests/compat/coverage。
表内方法编号按各程序集解释，LiteralInfo 的六个方法列对应 Literal、Static、Init、
Flags、Value、Type。raw_method 属于 LiteralAccess，inline_method 属于 Inline，
load_method 属于 LiteralLoads。此表仅描述上述语义，直接成功字段加载贡献恒为零。
变异检查包括伪造 DLL、错误宿主、声明错配、标志或数值替换、轨迹删行与重排、
重算摘要后伪造内联输出，以及旧版不支持操作的结果冒充成功。

内联常量、无执行轨迹的元数据校验和其他程序集的独立汇总均不参与该表。

此前的 109 项快照

2026-12-18 dev.20261218.15 的 Windows x64 作者自检及同机隔离复跑，两个宿主分别
通过 1,164 个入口、5,820 行。Priority.dll 的 SHA-256 为
c622eabca34a7353151ee806638ee1709ab8918ced01755222ebffbff093420d。
主线与独立采集的 DLL、cases.tsv、raw.tsv、trace.tsv 逐字节一致。10,917 条入口与
外部站点组合对应 8,153 个实际位置和 2,762 个唯一声明。主组保留前一批的 2,683 项，
净增 79 项，五个独立探针另增 35 项。新声明中公开 106 个，受保护 8 个。
优先范围净增 94 项，后续新增 20 项。32 组来源共 3,237 条记录。
TASK-024 至 TASK-033 缺口依次为 30、0、0、0、2、0、4、12、17、44，合计 109 个。
计入独立探针后，每个宿主共执行 1,374 个入口实例、6,870 行，另行验证拒绝 110 行。

按声明键将 TASK-024-033.csv 与引用程序集清单关联。109 个缺口含 47 个字段、
42 个方法、11 个构造、6 个属性和 3 个事件。字段中有 46 个设置了 Literal 标志
（0x40），TASK-024、TASK-032、TASK-033 各占 18、11、17 个。
其余一个为 CallSite<T>.Target 实例字段。常量采用独立验证，直接调用索引中保留缺口。

ActiveArgCases 六个可变参数调用点的 MemberRef 以本模块 MethodDef 为父级。
Calls.cs 检查调用约定、名称、返回类型和固定参数，按调用方、指令位置和令牌
与轨迹配对后排除这些本地调用。它们不贡献 BCL 声明。独立的窄槽、异步、
语言混合及内联常量用例也不按入口数、输出行数或常量数增加索引。

此前的 203 项快照

2026-12-18 Windows x64 作者自检及同机隔离复跑。两个宿主分别通过 1,094 个入口、
5,470 行。Priority.dll 的 SHA-256 为
95a45fe72843963828c39f7ae61e0c10628d465c700e6e8903fda693e164f3a3。
主线与独立采集的 DLL、cases.tsv、raw.tsv 和 trace.tsv 摘要逐一一致。10,245 条入口与
外部站点组合对应 7,534 个实际位置和 2,683 个唯一声明。前批主组的 2,484 个声明均保留。
与此前全部托管来源重叠 2,487 项，主组净增 196 项，独立探针再增加 19 项。
共新增 215 个声明，其中公开 154 个、受保护 61 个。优先范围新增 206 个，后续新增 9 个。
27 组来源共 3,123 条记录。TASK-024 至 TASK-033 缺口依次为 41、0、1、0、6、0、
13、40、23、79，合计 203 个。计入独立探针后，每个宿主共执行 1,269 个入口实例、
6,345 行，另行验证拒绝 110 行。

新增的 61 个受保护声明含 13 个动态绑定器构造和 48 个异常序列化构造。后者在
evidence.csv 中均为 protected 构造，签名依次接收 SerializationInfo、StreamingContext。
按调用方 MethodDef、IL 位置、操作码和元数据令牌与原始轨迹相连，可核实每个派生类
直接调用基类构造 5 次，共 240 次。TASK-030 占 46 个声明，TASK-033 的两个运行时绑定器
异常另占 2 个。这些调用不能证明完整对象序列化或反序列化流程已经支持。

TASK-030 受保护字段的元数据与验证

在 Microsoft.NETCore.App.Ref 10.0.14/ref/net10.0/System.Runtime.dll 上用 PEReader
重读 System.MissingMemberException 的 FieldDef。该引用程序集的 SHA-256 为
83718200954acb9052d8ff716053bca0fb8f591cacd59d5fe821ae8a19565382。
下列令牌仅用于定位此程序集内的定义，三项 FieldAttributes 均为 0x0004（Family），
是实例字段，未设置 Static 或 Literal。

    04000089  ClassName   String
    0400008A  MemberName  String
    0400008B  Signature   Byte[]

原 203 项缺口快照未命中上述字段。新增补表 protected-fields.jsonl 固定 .NET 10.0.14
引用集的 61 个受保护 FieldDef，保留完整程序集身份、声明类型、名称、签名、类型路径、
可见性、令牌和存储标志。文件采用 UTF-8 和 LF，共 19,923 字节，SHA-256 为
8dfd0ef1dce018e19971d926013fc50fc7d01990ffb98bbf96957b03224cc291。
另增 protected-semantics.tsv，用引用程序集 MethodSemantics 关联 116 个受保护属性、
4 个受保护事件和它们的 162 个访问器。列分别是程序集名、属性或事件令牌、方法令牌。
文件采用 UTF-8 和 LF，共 6,937 字节，SHA-256 为
68b8796f02efdd4c0892faaacf8f056954c370edc588c1b823f0214996de0b30。
原 protected.jsonl、protected.json 和 protected.csv 未发生变化。对未包含补表的旧清单，
校验器使用仓库内固定摘要的补表，按模块和令牌逐行核对所有声明信息。提供补表时，
其内容也必须相同。test_protected.py 另行检查实例、静态与常量标记及篡改拒绝。
对受保护实例字段，只有真实命中的 ldfld、ldflda 和 stfld 位置可以作为相应操作的证据。
不从可见性推断存储形态，不根据构造函数或属性调用推断直接字段访问。

本次在同一 Priority.dll 内按调用方 MethodDef、IL 偏移、操作码、令牌回连 raw.tsv。
ClassName 读取及写入各 25 次，MemberName 读取 30 次、写入 20 次，Signature 读取
50 次、写入 25 次，共 35 处、175 次执行。TASK-028 公开字段 StrongBox<T>.Value
访问另有 13 处，读取 35 次、写入 15 次、取址 15 次，按开放签名 !0 仅计一项。

此前的 409 项快照

同日较早一批作者自检及同机隔离复跑，两个宿主分别通过 959 个入口、
4,795 行。Priority.dll 的 SHA-256 为
3ed92014efdd985bea31901431bb710b34142cb4474e9837fcc87a32d8e19136。
两次采集的 DLL、cases.tsv、raw.tsv 与 trace.tsv 摘要逐一一致。8,148 条入口与外部
站点组合对应 6,434 个实际位置和 2,484 个唯一声明。原主组的 2,287 个声明均保留，
新主组净增 197 项，其中公开 196 项，受保护 1 项。TASK-024、031、032、033 分别
增加 35、16、56、34 项，后续任务增加 56 项。ValueRefs 和 TextRefs 再分别增加 13 和
5 项，均与主组和历史记录无重叠。合计新增 215 个托管声明，其中优先任务 159 个。
26 组来源共 2,905 条记录。TASK-024 到 TASK-033 未建立托管索引的成员依次为
47、0、9、0、6、0、69、61、54、163，合计 409 个。含独立探针每个宿主共执行
1,115 个入口实例、5,575 行，另拒绝 110 行。常量内联证据不计入这份托管调用索引。

此前的 568 项快照

同日较早一批作者自检及同机隔离复跑，两个宿主分别通过 875 个入口、
4,375 行。Priority.dll 的 SHA-256 为
c4d566be8265b40063ef5cbe8414d6b94f9e2b38ae41602cc37207da0ee38f00。
两次采集的 DLL、cases.tsv、raw.tsv 和 trace.tsv 摘要逐一一致。
7,340 条入口与外部站点组合对应 5,658 个实际位置和 2,287 个唯一声明。
与 1,353 项缺口快照的全部托管来源重叠 1,451 项，包括原主组全部 1,440 项。
主组净增 836 项，独立组新增 65 项。24 组共 2,690 条记录，保留此前全部
1,616 个托管声明，新增的 901 个声明均为公开成员，优先任务增加 785 个、后续 116 个。
TASK-024 到 TASK-033 未建立托管索引的成员依次为 82、0、9、0、14、0、69、82、115、197，
合计 568 个。视图、委托、指针和元组独立探针合并计入时，每个宿主共执行 1,013 个
入口实例、5,065 行，并另行验证拒绝 110 行。不同的入口实例可以有相同的声明键。

中间候选

同日较早一批独立运行两个宿主，分别通过 737 个入口、
3,685 行。Priority.dll 的 SHA-256 为
96d7dbbe4b1c3da0fa2a15bf374993b2724e7db41f069ce19a831ff9d4fe8d8f。
两次采集的 DLL、cases.tsv、raw.tsv 和 trace.tsv 摘要逐一一致。
5,996 条入口与外部站点组合对应 4,367 个实际位置和 2,002 个唯一声明。
前次主组的 1,440 个声明均保留。与此前所有托管来源重叠 1,447 项，新主组净增 555 项。
终版相较此前 723 个入口的中间版本多 14 个枚举、字符视图、异常和内存视图入口，
原入口参照结果均未变化。增加的 70 个调用位置未产生新的声明键。
System.Enum 的泛型与非泛型方法按各自声明解码。String.Empty、两个指针类型的 Zero
和 BindingRestrictions.Empty 均有字段操作轨迹。不能从枚举值内联推断对常量字段的访问。

前一批记录

同日较早一次作者自检及同机隔离复跑，两个宿主分别通过 507 个入口、
2,535 行。两轮 Priority.dll、cases.tsv、raw.tsv 和 trace.tsv 摘要逐一一致。
4,102 条入口与外部站点组合对应 2,589 个实际调用位置和 1,440 个唯一声明。
与前次所有托管来源重叠 968 项，其中前批 Priority.dll 的 962 个声明全部保留。
新主组净增 472 项，另有 51 项来自显式 Span 组。此次新增 523 个声明，
其中公开 522 个、受保护 1 个，按任务分为优先范围 517 个、后续任务 6 个。
20 组来源共 1,778 条记录，托管记录 1,661 条。与上次快照相比没有新增缺项。
优先范围从 1,870 降至 1,353，按 TASK-024 至 TASK-033 排列依次剩余
122、0、23、0、162、0、136、278、257、375。仅有调用证据不能判定整项验收。

元组返回值和第八个元素副本写入修正后，另用重链的两个宿主复跑 Priority、
NativeOps、ObjectRefs 和 SpanRefs。每个宿主共执行 584 个入口、2,920 行，
另分别拒绝 50 行错误签名。四份 DLL、参照值、原始轨迹与调用位置均与修正前一致。
三份宿主摘要更新为当次程序标识，未累加重复命中的声明。混合语言特性另行验证。

使用同一份可信 Release 构建的两个 C11 消费者。在启用 NOVACLR_COMPAT_TESTS 的
构建目录 $build 完成 compat_priority 和 priority_plain 两个目标。使用空输出目录。

    $bin = Join-Path $build "tests/compat/priority"
    python -B tools/compat/coverage/priority.py --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --out "$work/priority"
    python -B tests/compat/coverage/test_priority.py
    python -B tools/compat/coverage/evidence.py --surface $surface --family "$work/family" --candidate-priority "$work/priority" --out "$work/candidate"

priority.py 将两个程序复制到临时目录，运行 tests/compat/priority/verify.py。
参照由 .NET 10.0.14 对同一 Priority.dll 的公开静态入口各执行五个 Int32 输入得到。
普通版和启用轨迹版均须逐行通过。保留 run.txt、raw/Priority.dll、raw/cases.tsv、
raw/raw.tsv 及去重后的 raw/trace.tsv。仅采集已执行的调用和字段操作。
Calls.cs 按 IL 指令边界复核调用方、MethodDef、偏移、操作码和原始元数据令牌。
外部声明匹配完整 AssemblyRef、名称和签名。实例化信息另列，属性按 MethodSemantics
确定归属，多个入口命中同一声明只产生一个来源索引。分支中没有执行的调用点不计入。
init 属性的写访问器返回值在方法签名中带有 modreq(IsExternalInit)，属性声明本身没有。
按实际方法签名核对完整修饰符，拒绝更换程序集、去除修饰符或改为 modopt。
字段按实际的静态或实例读写、取址指令校验存储标志，拒绝以常量字段冒充存储。
事件的 add 和 remove 访问器同样核对 MethodSemantics。编译器生成的辅助方法和
终结器按其自身 MethodDef 与偏移定位，只有真实执行到的外部成员才计入。
本地泛型类型也可能用 MemberRef，本地泛型方法可能用 MethodSpec。对这两种引用
以及多维数组的逐形状构造和 Get、Set、Address，逐站点核对元数据后排除。
不由源码中的方法名、常量折叠、委托取址或编译器生成的比较指令推定外部调用。

tests/compat/coverage/priority-summary.json 保存输入、宿主、DLL、参照表及轨迹摘要，
priority-sites.csv 保存入口与实际命中的外部站点及绑定摘要。evidence.py 重新编译
DLL，对照归档摘要并再次解析外部引用。预检离线核对归档及索引，不重新执行宿主。
只包括优先任务根项目与 oracle 目录的输入，另行修改元数据的探针不并入这里。
候选命令使用新输出目录，检查其他来源与已有 evidence.csv 完全一致，允许本组
条数和受保护成员执行状态变化。managed-changes.csv 按完整声明键列出托管索引新增
和失去的声明，重复命中过往已有来源的声明不会算作增加。先核对这些变化、
源文件、DLL、行数和逐站点差异，
再同步两个 priority 归档文件与候选中的 evidence.csv 和 family-tasks.csv。
同时复核 evidence.py 的 SUITE_COUNTS 和 family-members.csv 摘要，完成常规
test_coverage.py 与预检，按下文把 counts.csv 和 summary.json 归档到
tests/compat/coverage，文件名前加 preflight-。候选输出不能代替常规回放。
测试程序二进制摘要可能随重新链接变化。不同构建的报告应分别留存。

显式引用程序集

NativeOps.dll、NativeNull.dll、ObjectRefs.dll、TupleRefs.dll、ValueRefs.dll、TextRefs.dll、MemoryRefs.dll、
DynamicRefs.dll、ExceptionRefs.dll、AttributeRefs.dll、BinderRefs.dll、SearchRefs.dll、
DomainRefs.dll、BaseRefs.dll、DelegateAccess.dll、DateRefs.dll、ContractRefs.dll、DecimalRefs.dll、
DecimalOperatorRefs.dll 和 PlatformRefs.dll
由 System.Reflection.Metadata 分别生成，保留
C# 编译器可能改写成其他 IL 的方法调用。沿用上文双宿主和新的输出目录。

    python -B tools/compat/coverage/srm.py --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --out "$work/explicit"

该命令调用 native_ops、native_null、object_refs、tuple_refs、value_refs、text_refs、memory_refs、
dynamic_refs、exception_refs、attribute_refs、binder_refs、search_refs、domain_refs、base_refs、delegate_protected、date_refs、contract_refs、decimal_refs、
decimal_operator_refs 和 platform_refs
各自的 verify.py，将原始输入、轨迹、参照、
错误签名反例和宿主输出按模块分开保存。两份宿主均与主组使用同一二进制。
NativeOps 的 18 个入口各 5 次，实际调用 IntPtr 和 UIntPtr 的 16 个运算符重载，
每个宿主另拒绝 20 次错误签名。Addition 和 UFrom32 保留标量诊断，带异常处理的
NarrowOverflow 与 UNarrowOverflow 核对带类型验证的失败位置。四组均无执行轨迹。
ObjectRefs 的 8 个入口各 5 次，实际调用一个
Object.ReferenceEquals 声明，同时拒绝 40 次错误返回类型。拒绝结果不计入调用索引。
NativeNull 的 4 个入口只测空指针，覆盖 IntPtr 和 UIntPtr 在两个方向上的 void* 显式转换。
非空指针的 40 次输入与 10 次间接加载均须拒绝，不外推到非空指针或任意地址的内存访问。
TupleRefs 的 51 个入口对 Tuple 和 ValueTuple 的 Equals、GetHashCode、ToString 发出直接调用。
raw.tsv 含 735 次操作。按 sites.tsv 的完整六列筛选后须与 target.tsv 的 255 次命中逐行一致。
ValueRefs 按同样的规则从 190 次操作中选取 80 次目标调用，其中 Nullable 和 Enum 归
TASK-028，ArraySegment、Index 和 Range 归 TASK-031。TextRefs 从 140 次操作中选取
45 次目标调用，含 Rune、String、StringBuilder 和插值字符串处理器。
StringToString 入口的目标明确使用 callvirt，其他目标沿用 call。
MemoryRefs 从 210 次操作中选取 60 次目标调用。DynamicRefs、ExceptionRefs、
AttributeRefs 和 BinderRefs 分别从 830、120、40 和 70 次操作中筛选 130、20、10 和 5 次。
ExceptionRefs 和 AttributeRefs 的目标使用 callvirt。四组仅计实际筛出的 33 个声明。
同一 SDK 的 111 项快照再追加 SearchRefs，从 50 次操作中筛选 10 次目标调用。
ContainsAny 和 IndexOfAny 各命中 5 次，完整声明形参为 Span<Char> 与 SearchValues<String>，
均使用 System.Memory 中的直接 MemberRef。两项独立归入 TASK-031，去重后仍各新增一项。
DomainRefs 两个精确 ToString 声明与两个 Object 虚槽包装分开运行，只计前两项。
BaseRefs 从 20 次操作中选取 10 次针对 System.ValueType 和 System.Enum 的受保护基类构造调用。
调用者必须是 ValueTypeBase::Exercise 和 EnumBase+Inside::Exercise，保留嵌套类型全名。
DelegateAccess 保留 DelegateSerialize 和 MulticastDelegateSerialize 的 callvirt 操作，
对应 MethodDef 06000002、06000008。再读取 family-sites.tsv 和 family-raw.tsv 里
Callback+Nested 的四个基类构造调用及七个受保护方法调用，对应 MethodDef 0600002C
至 06000036。只选 Allow 前缀入口的 55 次目标调用。错误访问的 55 行、混合的 5 行、
错误指令和错误签名的 20 行单独验证。复用同一个 MemberRef 时仍核对调用方和入口。
DateRefs 从 25 次操作中选取 5 次对 DateTimeConstantAttribute.get_Value 的直接调用。
DecimalRefs 分别读取 System.Decimal 的 Zero、One、MinusOne、MaxValue、MinValue。
每个入口以 IL_0000 处的 ldsfld 读取对应静态只读字段，五个字段标志均为 0x36。
MethodDef 为 06000001 至 06000005，MemberRef 为 0A000002 至 0A000006。每次调用
GetBits 检查位模式，辅助调用不计入该组字段声明。50 次操作中选取 25 次加载。
One 在前版主组已有证据，按声明键去重。
DecimalOperatorRefs 从 95 次调用中筛出 45 个目标调用，核对 Byte、Char、Int16、
Int64、SByte、UInt16、UInt32、UInt64 转换及一元正号的静态运算符签名。
PlatformRefs 从 110 次调用中筛出 40 个目标调用，声明覆盖 OSPlatform 三个、
OperatingSystem 一个、Version 四个方法。Version.CompareTo(Object) 在主组也已命中，
由完整声明键合并，保留两条见证。两个探针的辅助构造和结果转换均不重复计入。
ContractRefs 仅验证用户注册的监听器抛出异常时的传播路径。驱动先核对
Windows x64、.NET 10.0.14、CoreLib、TraceSource、受测 DLL 和监听器状态，
再在独立子进程中调用参照。只能使用 tests/compat/priority/contract_refs/verify.py
的 --reference-only 或 --native 和 --plain 参数组合，两种命令都必须指定新的
--output 目录。不得直接运行 ContractRefs.dll 或自行调用参照程序。
从 97 次操作中选取 ContractCases::ListenerFailure 的 5 次 TriggerFailure 调用，
验证 MethodDef 06000002、IL_003D、操作码 28、MemberRef 0A000012 及完整声明。
辅助构造、异常信息访问和结果转换只用于准备测试，
不在相应来源下重复计数。每个入口每次输入只调用一次
目标成员，固定五次。模块间存在同号令牌，禁止跨模块合并站点。

tests/compat/coverage/explicit-refs.json 保存各探针的源文件、DLL、参照、原始轨迹和
调用点摘要。离线预检按各模块内 MethodDef 行序重建每个站点五次调用的摘要。
evidence.py 通过一次 MSBuild 顺序构建十九个常规生成器，逐一执行参照。
ContractRefs 只通过独立驱动重建。统一静态读取这二十个 DLL 的实际指令与签名。
在每次更新归档时复核声明变更、各自的测试输出和负例，再同步重跑覆盖与预检。

历史结果以最初 16 组为基线。此前三版 Priority.dll 的入口数分别为
247、343、361，对应 697、936、962 个声明，与基线托管来源重叠 22、22、36 个，
净增 675、914、926 个。显式引用程序集新增的 17 个声明与这些来源均无重叠。
当时 19 组共 1,249 条来源记录，其中 1,132 条为托管来源记录。
合并后的优先范围新增 646 条，缺口 1,870 条。按任务编号排列的剩余数量为
147、1、47、1、249、0、156、455、373、441。即使某任务在此表中的差额为零，
仍需分别验证泛型实例、异常分支、平台和实施单规定的其他行为。

委托声明的独立轨迹

    python -B tools/compat/coverage/delegate_refs.py --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --out "$work/delegate-refs"

tests/compat/priority/delegate_refs/verify.py 用相同的入口和输入分别运行 ordinary.dll、
base.dll 和 multi.dll。三个映像各在 .NET 10.0.14 取得参照，两个 NovaCLR 宿主均需
逐行通过 15 次调用和 10 次拒绝。原始映像用于对照，错误签名和取消虚分派的映像必须
在执行前被拒绝。三个正常映像的原始轨迹必须相同，delegate-refs.json 只保存一份。
每个映像独立解析元数据。base 的 3 个改写位置覆盖 Delegate.Equals 与 GetHashCode。
multi 的 6 个改写位置覆盖 MulticastDelegate 的两个比较运算符、Equals、GetHashCode 和
GetInvocationList。每个位置必须命中 5 次。GetHashCode 各有两个调用位置，按声明去重。
两个映像使用相同令牌和偏移，绑定摘要按实际声明类型与签名分别保存，不跨映像替换。

delegate_refs 的输入摘要递归包含 open 下的 C# 源码和工程文件。改动开放委托夹具后，
按上面的命令重新采集，另用 delegate_refs/verify_open.py 验证开放委托行为。
只替换 tests/compat/coverage/delegate-refs.json 时，先确认两份宿主的 SHA256 均与
priority-summary.json 相同，再逐项比较输入、DLL、参照、令牌、调用位置和原始轨迹。
换宿主须按下文整批重采。docs/evidence/bcl-signed 下保留该批原始的七份 JSON，
与当前归档共用字节完全相同的 priority-sites.csv。若调用点表变化，先独立保留旧表。
verify_boundaries.py 对历史和当前归档分别核对固定联合摘要。复验命令从仓库根运行。

    python -B tests/compat/coverage/test_priority.py
    python -B tests/compat/bcl_audit/test_boundary_coverage.py

可写 Span 的独立轨迹

    python -B tools/compat/coverage/span_refs.py --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --output "$work/span-refs"

tests/compat/coverage/span_refs/Program.cs 用 System.Reflection.Metadata 产生
SpanRefs.dll，显式调用首参为 Span<!!0> 或 Span<char> 的 System.MemoryExtensions 方法。
以同一 DLL 在微软 .NET 10.0.14、NovaCLR C11 普通宿主和轨迹宿主分别执行。
每个入口固定 5 个 Int32 输入。前 51 个入口中，44 个验证普通形状，另 7 个仅验证传入空
IComparable<int> 或 SearchValues<int> 后捕获 ArgumentNullException 的路径。
第 52 个入口传入 Comparer<int>.Default 验证接受 IComparer<int> 的 BinarySearch。
另外两个入口验证 EnumerateRunes 与 EnumerateLines，分别读取首个 Unicode 标量与首行长度，
包含代理对与空首行。未验证非空自定义比较器或 SearchValues 实例。

span-refs.json 记录 133 个命中位置、输入及输出摘要。按每个方法的执行顺序
为五次输入恢复 665 行完整轨迹。72 个数组支持的视图构造、1 个默认比较器获取和
6 个枚举访问位置单独核对，不增加本来源的声明数。其余 52 个目标 MethodSpec
及 2 个字符视图 MemberRef 各自指向可写视图声明。
离线重建时重新生成输入和参照，检查 DLL、cases.tsv、sites.tsv 及绑定摘要。
归档时不得把可读与可写视图视作同一个重载。

TASK-034 · 数值成员的 CLI 直接调用

    python -B tools/compat/coverage/numeric_refs.py --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --output "$work/numeric-refs"

从 tests/compat/coverage/numeric_refs 重建独立输入。将本次生成的
numeric-refs.json 与同一批宿主生成的其余显式探针归档一起放入
--candidate-priority 指定的目录。两套宿主摘要必须与 priority-summary.json
一致。缺少任一显式归档或混用其他批次的宿主均拒绝导入。
compat_priority_numeric_refs 对 41 个入口各执行 5 组输入，检查 330 条原始
轨迹和去重后的 66 个外部站点。其中 41 个目标站点对应 29 个唯一声明。
汇总时与主组及其余探针取并集。辅助调用、参照结果和重复执行均不增加声明数。
复验较早版本时，应使用该版的输入、归档和检查脚本。

TASK-034 · .26 软件后端的 ISA 异常路径

独立套件 compat_priority_isa_refs 仅记录 7,258 个在 .NET 10.0.14 的
DOTNET_EnableHWIntrinsic=0 环境中抛出 PlatformNotSupportedException 的直接调用。
每个参数用对应类型的默认值，五个 Int32 输入用于核对进入异常处理程序后的结果。
这不验证开启加速后的硬件计算。CpuId、带指针或引用参数的签名不属于本组。

    python -B tests/compat/priority/hardware/isa_direct.py build --directory "$work/isa-reference"
    python -B tools/compat/coverage/isa_refs.py --folder "$work/isa-reference" --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --out "$work/isa"

第二条命令会重新执行普通和插桩宿主。必须核对完整标准输出、36,290 条原始轨迹，
并把取证的程序集、签名、方法令牌和指令位置逐项绑定到重建的成员表。缺失调用、
错误跳转、两个宿主不同批次、重复或额外轨迹均不能通过。审查完成后可运行
python -B tests/compat/coverage/test_isa_refs.py 复验归档。全表重建还会重新生成
DLL 和独立 .NET 参照，重读元数据并核对摘要。缺口和覆盖率以去重后的声明键为准。

独立套件 compat_priority_isa_pointer_refs 另取 hardware/isa_pointer29.csv 的 1756 个
指针重载，来源及空指针对照见 tests/compat/priority/hardware/README.txt。
两套宿主须在新目录重放全部 8780 个输入。AVX2 Gather 的 192 行非法 scale 对照抛出
ArgumentOutOfRangeException，其余 8588 行抛出 PlatformNotSupportedException。
变异对照必须在调用前拒绝非空指针。不得把这组结果计入实际内存访问或硬件执行。
两个 ISA 组的 DLL 名、入口名可以重复，独立 SRM 解码和签名摘要按各自套件验证。

上述独立采集都保留在新目录。同步更新时用同一套宿主重跑主组及六个独立组的七条采集命令。
把显式程序集的摘要复制到主组候选目录，重跑上文带 --candidate-priority 的命令。

    python -B tools/compat/coverage/isa_pointer_refs.py --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --out "$work/isa-pointer"
    Copy-Item "$work/explicit/explicit-refs.json","$work/delegate-refs/delegate-refs.json","$work/span-refs/span-refs.json","$work/isa/isa-refs.json","$work/isa-pointer/isa-pointer-refs.json","$work/numeric-refs/numeric-refs.json" -Destination "$work/priority"

若主组宿主与原归档相同，候选目录可不带这六份摘要，沿用原归档的全部独立组。
带其中任何一份时必须六份齐全，且双宿主标识与该目录 priority-summary.json 一致。
审阅原始轨迹、签名与执行结果后再将独立摘要与主组结果同时更新到 tests/compat/coverage。
正式重建和预检始终要求同批宿主。只更换宿主时，应确认原有参照与命中记录保持不变。
实际声明集合变化时先核对新旧声明，不直接替换通过条件。

宿主与组件的独立复跑

2026-12-18 作者自检在 Windows x64 使用复制到临时目录的 Release 测试程序。
该批十个来源的摘要当时存入 tests/compat/coverage/replay.csv，按 suite 关联到 evidence.py
的 SUITES 和 evidence.csv 的 source。Span、整数沿用 106 项构建的程序，
GC 使用 compat-first 构建，公历为单独构建。最新数组从主线新构建复制。
动态串、LINQ、虚委托和委托列表来自四份独立程序，委托列表 static_test.exe 复制时命名为
compat_typed_delegates.exe，沿用七列对照数据。
RemoveAll 同时有独立组件和真实托管调用两类记录。组件中用于描述结果的
GetInvocationList 未单独计数，公开调用由虚委托宿主验证。
Monitor 按 tests/compat/monitor/README.txt 的独立编译方式，使用 /MD /O2 构建
monitor.cpp、coordinator.cpp、monitor_test.cpp。中断测试选取主线程对工作线程
执行的 Interrupt 调用点，未将辅助的线程启动、同步及关闭操作列作独立证据。
每个来源单独调用 run_suite，未将多次构建合称一次整套通过。

  compat_span_slice       14 个入口，864 行，其中 744 个异常，仅数组支持的 Int32 视图
  compat_array_ops        45 个入口，7,020 行，其中 5,994 个异常，限下界为零的 Int32 数组
  compat_dynamic_strings  12,082 行和相同数量的批次，6,090 个异常，含序号比较和空白判断
  virtual_delegates       232 行，其中 40 个异常，含扩展方法组与开放静态入口
  compat_calendar_exec    4 个入口，139,986 个合法组合，64 个边界样本，18 个异常
  compat_linq_exec        23 个入口，506 行，45 个空源、48 个非法序列、4 个溢出及 11 个下标错误
  compat_numeric_test     显式传向量文件，比较 78,336 行，防止只跑边界检查
  compat_typed_delegates  66,640 对列表及 3 个类型错误
  monitor_differential    3 轮各 22 条观察及原生根检查，含中断与恢复
  managed_gc_lifetime     全量与增量各 24 条，另有 16 条代际值和 3 个拒绝决定

使用 x64 Developer PowerShell、CMake、Ninja 和已安装的 Microsoft.NETCore.App
10.0.10（虚委托、GC）与 10.0.14（其余）。保留 $work，或按前文生成新的临时目录名。
若已有同配置构建可复用 $b。请只指定可信构建。复跑命令依次为

$b = Join-Path $work "native"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build $b --target compat_dynamic_strings virtual_delegates compat_span_slice compat_array_ops compat_calendar_exec compat_linq_exec compat_typed_delegates compat_numeric_test monitor_test gc_lifetime_test --parallel 1
python -B tools/compat/coverage/replay.py --build $b --out "$work/replay"

复跑部分套件时可以重复指定 --suite。局部报告只含本次实际测试的条目，不能替代
归档的完整十套记录。以下命令按顺序运行四个公开宿主。

python -B tools/compat/coverage/replay.py --build $b --out "$work/changed" --suite array_ops --suite dynamic_strings --suite linq_exec --suite virtual_delegates

replay.py 先将各程序复制到隔离目录，调用对应的 verify.py。整数项直接生成向量并把
路径交给同名本机测试。每项必须退出 0 且报告该套件的完整结果，才能产生汇总文件。
每套件保留原始日志，所有项完成后生成 replay.csv。重编译可令本机程序摘要改变，
须独立审核输出。归档记录含编译输入及驱动源码摘要、程序摘要和 DLL 或向量摘要。
源摘要按相对路径排序，忽略 bin 和 obj 并统一文本换行，运行前后摘要必须一致。
GC 生命周期只核对 verify.py
及该驱动复制的三个文件，另一个代际交互测试有独立驱动，未计入本表。
离线清点重建各 DLL，核对对应的 DLL 摘要，整数及委托列表则重新生成并核对逐行向量摘要。
清点命令不启动本机宿主。

如需在安装树另行联测 LINQ，宿主仅使用公开头和静态库。从 x64 Developer PowerShell
把 $sdk 指向该构建安装的 SDK，使用前文 $work。在项目根执行

$dir = New-Item -ItemType Directory -Path (Join-Path $work "linq-only")
Copy-Item "$sdk/include/novaclr.h","$sdk/lib/novaclr.lib","tests/compat/linq_exec/consumer.c" $dir
Push-Location $dir
try {
    cl /nologo /TC /std:c11 /MD /O2 /utf-8 /W4 /WX /I. consumer.c /Fe:compat_linq_exec.exe /link novaclr.lib
    if ($LASTEXITCODE) { throw "C11 build failed" }
} finally { Pop-Location }
python -B tests/compat/linq_exec/verify.py --native "$dir/compat_linq_exec.exe"

上一版九签名 LINQ 安装树复验输入的 SHA-256 如下。该宿主属于旧夹具，不能用于
当前 22 个签名的判定。当前公开宿主与参考 DLL 的摘要见 replay.csv 的 linq_exec 行。
novaclr.h    c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68
novaclr.lib  60d86ea7f2828f3e5f5ab718f23a77640f23144bd9649dbb9b01eb6b5eb974f2
consumer.c   1b52e65992a776e409cbcc52720a81c2a38b2a066614391a8f385e451b187e9b

其他来源沿用 tests/compat/windows-x64-typed.txt 的 CTest 记录及 tests/compat/guid/README.txt
的源集摘要和两组 9,235 行差分。当前构建需另行编译对应目标再运行

ctest --test-dir $b -R "^(compat_intrinsics|compat_typed_strings|compat_text|compat_atomic)$" --output-on-failure
python -B tests/compat/guid/run.py --runtime 10.0.14

Calls.cs 按 IL 指令边界读取测试 DLL 的 call、callvirt、newobj、ldfld 和 stfld。
evidence.py 只选择受测操作，排除语料辅助操作，核对引用标志、声明程序集完整身份、
类型、成员及签名。静态与实例 getter 分别保留调用约定，公开属性还核对 MethodSemantics
关联。Span 只接受以 Int32 构造的 TypeSpec，instantiation 列保留具体实例，声明键保留
!0 及只读索引器的 modreq。Object.ToString 只在字符串接收者上验证，Object.Equals
只验证委托接收者。表中保留一个代表调用点，原 TASK-016 内建表未填偏移。

数组非泛型索引包括两个 Int32 长度的 Copy、两个 Clear 和两个 Reverse。泛型索引包括
Reverse、Fill 各两个，IndexOf、LastIndexOf 各三个及 Empty。沿 MethodSpec 解码到原始
MemberRef，在声明键保留 arity=1、!!0[] 和 !!0，实例化列记录 method<Int32>。Empty 的
返回类型为 !!0[]，选取公开的 EmptyIdentity 调用点，排除私有辅助方法 CachedEmpty。
按包装方法核对声明全签名，拒绝两种查找方向互换、返回类型或实参漂移。

String 新增三个带 StringComparison 的 LastIndexOf、字符串和字符两个 Contains、
静态与实例两个 Equals、单字符 StartsWith 与 EndsWith、IsNullOrWhiteSpace。
前七项只验证 Ordinal。Contains(String,StringComparison) 和静态 Equals 已有组件对照，
合并时按声明键去重。四串拼接增加用例，未增加声明。委托扩展同样沿用原有公开声明。

LINQ 仅验证 Int32 数组作为源的无谓词调用。18 个泛型声明保留 IEnumerable<!!0> 参数，
实例化列为 method<Int32>。Contains 和显式默认值使用 !!0，ElementAt 和
ElementAtOrDefault 使用 Int32 下标。SequenceEqual 有两个序列参数，
TryGetNonEnumeratedCount 的第二个参数为 Int32&。LongCount 返回 Int64，ToArray 返回
!!0[]。Sum、Min、Max 和返回 Double 的 Average 选择非泛型 IEnumerable<Int32>
重载。caller 列保留包装方法参数表，以区分 FirstOrDefault、LastOrDefault、
SingleOrDefault 的同名入口。Caught 验证异常捕获，不增加签名数。
不外推到谓词、比较器、其他来源、查询管线或异步枚举。
测试程序集与现有夹具由固定 SDK 构建。更换编译器导致偏移变化时需独立复核。
回归拒绝版本、分母、摘要、签名、访问器、错误实例化、引用标志、用例来源和用例总数漂移，
以及缺套件、重复套件、宿主未通过、把纯参考输出当作宿主结果等情况。

范围限制

尚未证明其他重载、泛型实例或接收者具有相同行为。其余受保护成员的 NovaCLR
调用、继承与接口映射、类型转发的行为、内部调用、平台差异和各专项仍待验证。
TASK-049 整体验收仍未满足。未进行独立接手验收。

TASK-053 成员预检

沿用上文生成的 $surface、$work/family 和委托、动态字符串等组别的证据。
先执行原有 test_coverage.py 和 test_protected.py 核实调用来源。若复用之前
生成的参考数据，先确认 summary.json 和 protected.json 对应同一个补丁版本。
建立新目录时运行

    python -B tests/compat/coverage/test_preflight.py
    python -B tools/compat/coverage/preflight.py --surface $surface --family "$work/family" --out "$work/preflight"

成员明细 members.csv 使用程序集身份、类型、种类、名称和签名的组合键。
同一声明存在多个实际调用来源时只计一次。预检核对每组声明条数、调用方筛选条件、
属性访问器与签名，拒绝保持条数的来源互换。LINQ 另核对同名包装方法的参数、
调用点和泛型实参。COMPONENT_ONLY 表示仅组件有索引，
REFERENCE_ONLY 表示仅微软运行过，NO_CASE_INDEX 表示两者都没有建立索引。
TASK-024-033.csv 保存十项优先任务的同格式明细。summary.json 中
priority_without_managed_index 为此表的数据行数。by-task/index.csv 给出每个
有缺口的任务、行数及同目录 TASK-NNN.csv 的 SHA-256。按任务编号顺序拼接各文件
的数据行应与 members.csv 一致。没有成员行的任务仍可能缺少后端或场景验收。
counts.csv 按任务、可见性和证据层次汇总。summary.json 记录清单摘要、同一
安装头库的标识及尚未识别的 IL 编码和静态出现次数。预检还核对语言基线、三组扩展和四组值回放的退出码、头库及包标识。
不能混用不同清单或将安装树报告与包报告拼接。test_preflight.py 另核对独立安装和 ZIP 两套消费者
的完整 23 组套件集合（含 struct_array_exec、generic_owner_exec、fnptr_local 和
generic_static_exec）、退出码、驱动及宿主源码摘要、运行参数、包和头库标识。
预检读取已归档的证据，核对十组复跑记录的参考输入摘要及已有 CTest 和 Guid 记录。
Guid 的四份输入按 tests/compat/guid/README.txt 约定顺序计算 SHA-256。
只读取与当前摘要相同且唯一的 sources 分段，要求该段 .NET 10.0.14 记录
的 Debug 与 Release 差异均为 0 / 9235。保留早期分段供追溯。旧分段中的
通过记录不能用于新源码。测试覆盖了差异数错误、补丁版本不符和重复来源，
并交换新旧分段的顺序。
预检不会执行被测方法，也不会推断实现是否存在。旧目录不覆盖。

退出 3 表示有效报告仍有缺口，1 表示输入或文件操作失败，2 表示命令格式有误。
退出 0 只表示所检查的索引和解码项没有空缺。发布批准始终单独记录，
还需落实 TASK-053 的目标平台、真实应用、回滚、符号、许可和性能要求。

对照前后两次预检

    python -B tools/compat/coverage/compare_runs.py --previous $previous --current $current --out "$work/delta"
    python -B tests/compat/coverage/test_compare_runs.py

$previous 和 $current 为两次已经独立复验的预检目录，均包含 summary.json
和 members.csv。先核对参照包和清单来源相同，保留原始输入。默认使用本次
tests/compat/coverage/evidence.csv，可用 --evidence 指定同一份归档索引。
比较程序验证两次缺项列表及本次证据的摘要，再按程序集、声明类型、成员种类、
成员名和完整签名逐条求差。两次清单均须核实公开、受保护以及优先十项的缺项数。
公开与受保护声明各自核对托管索引净增和缺项减少数量。对消失的缺项要求可追溯
到同任务和可见性的托管调用记录，同一键的多份见证也必须具有一致任务与可见性。
遇到新增缺项、换包、重新分组、计数不符或缺少证据时停止并报告，
不要将此类变化当成覆盖改善。此命令不验证二进制或替代执行回放。

输出目录必须不存在。comparison.csv 给出每个任务的缺项变化，added.csv 给出
每个新增声明的首个见证、关联记录数和上次证据等级，added-024-033.csv 限定
优先任务。只统计已有调用索引的声明，完整行为仍按验收集验证。

新增主组调用站点的跨版本核对

保留 priority.py 的两次完整采集目录，分别记作 $previousPriority、
$currentPriority。每份必须包含 run.txt、priority-summary.json、
priority-sites.csv 及 raw 下的 Priority.dll、cases.tsv、trace.tsv。
在仓库根目录运行，$delta 必须为新目录。使用上述锁定 SDK 和参考包。

    python -B tests/compat/coverage/test_compare_sites.py
    python -B tools/compat/coverage/compare_sites.py --before $previousPriority --after $currentPriority --output $delta

先检查输入摘要和宿主报告，再分别用元数据读取器解码两个 DLL，按各自映像内
的 MethodDef、IL 偏移、操作码及引用令牌复核轨迹。跨映像不比较裸令牌，
而按入口、调用方显示名、IL 偏移、操作码和绑定摘要统计位置，保留重载同名
同位置时的重复次数。已有入口消失、输入结果变化或丢失旧位置都要求人工复核。
若有意重构测试导致偏移变化，也要审查差异，不可据此直接判定运行时回归。
summary.json 和 sites.csv 只列出增量，不增加直接成员覆盖数，也不代替重新执行。

显式调用采集可给 srm.py 追加 --jobs 3。范围 1 到 4，默认 1。每组使用独立
的构建与解码目录，所有组结束后再次核对两份宿主摘要，全部通过才生成总档。
单组执行限制和合同失败的隔离参照约束保持不变。

dev.20261220.31 采集记录

按前文顺序从 3921 个主组入口重新执行 priority.py、显式引用、委托、跨度及两个 ISA 组。主组 11593 个唯一声明，44163 个外部调用与入口的对应关系。测试程序集由 tests/compat/priority 顶层 288 个 C# 文件编译，扩展测试是同批输入的子集。不要将独立扩展结果追加计数。相对 .29 指针补录版多 376 个公开声明，所有旧键保留。公开和受保护直接索引合计 20911 个。预检仍应退出 3，缺 33691 个直接索引。

dev.20261220.32.1 采集记录

沿用上述生成顺序，使用同一对 Windows x64 的 compat_priority 和 priority_plain，将 numeric_refs.py 生成的 numeric-refs.json 与显式引用、跨度、委托、两组 ISA 等独立归档一起交给 evidence.py。主组 7114 个入口和 90922 个入口与调用点的配对，对应 21087 个不同声明。主组相对 .31 增加 9494 个完整声明键，另有 29 个数值声明。旧键全部保留，禁止按调用次数、声明简称或新增用例行数计分。

    python -B tests/compat/coverage/test_priority.py
    python -B tests/compat/coverage/test_preflight.py
    python -B tests/compat/coverage/test_coverage.py

预检退出 3 表示生成了缺项明细。公开 30219、受保护 215，合计 30434 条具备托管调用证据，仍缺公开 22223 和受保护 1945 条。交叉核对 preflight-summary.json 和 all_literals/partition32.json 的工作清单摘要。缺口中的 5577 个字面量有独立行为证据，18591 个非字面量按 other.csv 的完整键推进。

2026-12-26 · 原版 BCL 第二阶段复采

Windows x64、MSVC 14.44、SDK 10.0.403。用同一对宿主重新采集 priority-summary.json、
delegate-refs.json、explicit-refs.json、isa-pointer-refs.json、isa-refs.json、
numeric-refs.json 及 span-refs.json。七份报告仅涉及宿主和输入摘要变化。
priority-sites.csv、Priority.dll、cases.tsv 和常规轨迹的字节摘要未变。

用第二次独立构建运行 replay.py --build $b --out "$b/coverage" 复采十组。
replay.csv 中所有参照摘要和结果均未变化。numeric 除宿主外还更新了源码摘要。
compat_numeric_test 接收输入向量及 System.Private.CoreLib.dll，直接由 NovaCLR
解释其中 13,824 组 Int32 至 Math 的方法体，其余 64,512 组走保留的操作。
tests/compat/numeric/verify.py 单独编译时只核验后者。

本次按上文运行 preflight.py，退出 3，与 .32.1 工作清单只有 installation_sha256
不同。tests/compat/coverage/preflight-summary.json 仍与 all_literals/partition32.json
成对冻结，当前安装复验的输出见 docs/evidence/bcl-phase2/preflight-summary.json。
真实执行来源另见 docs/evidence/bcl-phase2.md。

独立核对同一版本的八份 SDK 报告

从对应源码根目录运行，要求 Python 3.11 或更高版本。以下三项通过时均退出 0。

    python -B tests/compat/coverage/test_sdk_reports.py
    python -B tools/compat/coverage/sdk_reports.py --kit . tests/compat/typed_sdk
    python -B tools/compat/coverage/sdk_reports.py --artifacts --kit . "$work/kit"

前两项只读源与精简报告。第三项还需该次普通安装、独立制包及解压后的原始产物。
使用 --kit SOURCE REPORTS 多次可核对不同构建，不能混接头文件、库、清单或语言夹具。
提供 --expect FILE 按给定顺序校验已存的 UTF-8 JSON。报告不一致退出 1，参数错误退出 2。
这里核对证据一致性。运行时行为仍需由 C11、C++17 独立消费者实际执行后记录。
