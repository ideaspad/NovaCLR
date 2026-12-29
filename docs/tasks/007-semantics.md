# TASK-007 · 泛型实例、内部引用与异常展开

[任务状态](TASKS.md) · [REQ-007](../product/PRD.md) · [ADR-0002](../adr/0002-net10.md) · [BR-007](../domain/business-rules.md) · [DESIGN-007](../design/007-semantics.md) · [TEST-007](../development/acceptance.md)

## 目标与边界

P3 由 VM 维护者提供内部语义服务。先以托管包装器复用 Probe 的 C04，验证数组、闭合泛型与 finally 的单项行为。宿主只传标量。微软参考输出、原生单元测试、真实 DLL 经 NovaCLR 执行分别判定。

## 前置与现场

先执行 `python scripts/check_docs.py`。Windows x64 工作树 3b234c8 加未提交上下文库，初次检查打印 Docs OK。按[内核指令](../../src/AGENTS.md)、[测试指令](../../tests/AGENTS.md)与[开发指南](../development/DEVELOPMENT.md)准备 x64 Developer PowerShell、Python、Ninja 和 .NET 10 SDK。联合复验还需要 Microsoft.NETCore.App 10.0.10 win-x64 实现及相同补丁的引用包。

核对本次快照内 TASK-003 的 [Image](../../src/metadata/image.h)、TASK-005 的 [CoreLib](../../src/bcl/net10/corelib.h) 和 TASK-006 的 [Heap 与 Frame](../../src/gc/heap.h)。TASK-004 标量 IR 尚不承载内部引用，C04 从单独的 VM 内部入口接入。只检出起点提交将缺少这些依赖。

## 文件与契约

- [包装器](../../tests/semantics/Wrapper.cs)编译时直接包含[原始 Probe](../examples/Probe/Program.cs)。`Pair(int,int)`、`Empty()`、`Null()` 经 ViaSpan 调 First，另有按长度及索引读取的 Indexed。测试驱动读取 DLL 和实现类库字节，运行库不访问路径。公开 C ABI 无变化。
- [绑定](../../src/vm/semantics/binding.cpp)核对 System.Runtime 身份、TypeSpec 的闭合 `ReadOnlySpan<int>`、参数和索引器返回的必需修饰符。[执行器](../../src/vm/semantics/execute.cpp)再次要求已激活的 CoreLib 精确方法签名。只接受返回 i32 的非泛型静态方法，入口只传 i32。先验证可达方法并生成带原始 IL 偏移的类型化寄存器指令，后执行。支持读参数、常量、dup、null、newarr int、stelem.i4、静态调用、只读 Span 参数取址、转换与索引、ldind.i4 和 ret。递归、一般分支、类型初始化和 MethodSpec 调用仍拒绝。
- 含异常区的方法可用初始化过的 i32 局部变量短指令、同类型普通静态 i32 字段、非受检加法与乘法、前向 leave、endfinally 及 catch 入口的 pop。调用者为同一上下文和不可变模块保留一份 StaticFields，按 FieldDef 保存值。未传存储时拒绝访问静态字段。传入其他模块的存储报 2。发生失败时保留已完成的字段写入。
- [执行接口](../../src/vm/semantics/execute.h)在一次调用中借用已解析映像、已激活的类库和独占堆。限制 128 个方法、单方法 4096 字节 IL、8 个参数、48 个寄存器、64 层调用、累计 64 MiB 数组元素负载，默认一百万条原始指令。返回非零时只消费状态、位置、原因与计数。已发生的操作不重跑，帧析构后由堆回收。
- [共享计划](../../src/vm/semantics/plan.h)供 TASK-008 离线生成器读取。`compile(core, image, entry)` 复用同一验证器，以模块内 MethodDef 为键返回全部可达函数，不接受静态字段访问。输入只借用到返回。消费方另验入口 ABI、指令集、根图和目标绑定。验证失败抛出 ir::Error 或 metadata::ParseError，不返回部分计划。
- [Span](../../src/vm/semantics/span.h)保留整个 int32 数组的基对象。null 转空 Span。索引按元素计，内部引用按字节计。引用只能来自同一堆的活数组。调用者在每个安全点登记所有活副本。ldarga.s 只允许不可变 Span 接收者，禁止写回或返回引用。
- [实例表](../../src/vm/semantics/instances.h)按上下文持有规范键，分开声明类型实参与方法实参。上游提供模块内定义、完整签名、约束和根图等非零规范身份并验证约束。共享实例缺字典时拒绝。驻留结果仅在表存活期间有效，不提供[跨版本复用资格](../contracts/method-routing.md)。
- [泛型会话](../../src/vm/generics/execute.h)是独立内部入口。`Session::invoke` 接收模块内 MethodSpec 和已标注类型的参数。映像与独占堆须在会话期间有效。支持同模块静态泛型方法，允许泛型声明类。两处实参均限 i32、object 或 int[]，无约束或 class 约束。每个会话至多缓存 128 个方法定义和 4096 个调用点。声明类型与方法各最多 8 个泛型参数，方法最多 16 个普通参数、4096 字节 IL。拒绝局部变量、EH、类型初始化、嵌套调用和显式类型约束。
- [泛型执行](../../src/vm/generics/execute.cpp)从 MethodSpec 直接定位 MethodDef，或通过 MemberRef 与 TypeSpec 取得本模块 TypeDef，在其方法范围按名称与完整开放签名唯一定位。先区分声明类型变量 `!0` 与方法变量 `!!0`，再分别核对 GenericParam、约束和实参。复用标量 IR 的指令、栈高度及分支检查，额外要求基本块入口栈为空，支持参数读写、复制、常量、显式 i32 条件分支和返回。引用寄存器保存根槽索引，完整引用保存在 GC 帧中。调用者须在下一安全点前接管返回引用。未接入 C04 包装器的泛型调用指令或公开 ABI。
- 会话内同一定义复用受检计划。纯 i32 实例按专用身份驻留，含引用时以定义、声明类型实参和方法实参顺序编码字典身份。字典和 Token 只在所属会话内有效。`invoke_cached` 要求原会话代次和缓存项同时有效。即使两版 DLL 对应行号完全相同也不得共享旧调用。新会话从自己的映像重新验证方法体。
- [分派服务](../../src/vm/dispatch/dispatch.h)要求已激活的 CoreLib 和同一只读模块持续有效。`Site::bind` 验证调用点、候选接收者、目标签名与转发 IL，再用 `Site::invoke` 执行已绑定目标。范围为无字段接收者、单模块简单覆盖或接口、静态单播委托和 i32 装拆箱。虚调用和接口传入 TypeDef 身份，委托使用已绑定静态目标，未构造完整托管接收者或委托对象。MethodImpl、泛型分派、多播和通用虚表未覆盖。
- [异常区与展开](../../src/vm/semantics/exceptions.h)接受单段 CLI 小或大 EH 表，最多 256 个 catch 或 finally 子句。执行器验证指令边界、转移、处理器入口栈与 catch 类型，要求 leave 目标位于全部异常区外。按最内层到外层搜索，同级 catch 保留表顺序。Unwind 登记异常根并逐步给出 finally、catch、传播或 leave 目标。根随计划析构释放，接收者先接管根。finally 中的新异常放弃旧计划，从新抛出点重新搜索。
- 当前只精确匹配 System.Runtime 的 IndexOutOfRangeException、OverflowException、NullReferenceException。各帧分别处理自己的异常区。过滤器和处理器内再嵌套 try 均拒绝。异常使用 GC 保活的内部类型标记，catch 入口必须立即 pop，无法检查完整 System.Exception 对象、调用栈或基类。资源耗尽与 VM 故障不可由托管代码捕获。

## 实施顺序

1. 在 `tests/semantics` 生成 .NET 10 包装器，先固定空数组抛错和嵌套 finally 顺序。
2. 区分泛型实例、字典与约束。验证数组越界和内部引用唯一保活。使用包装器的真实 EH 数据验证展开。
3. 联合加载器、解释器和类库绑定，再按标量入口差分，核对实际进入次数及拒绝路径。
4. 另建 [GenericCases](../../tests/generics/Program.cs) 与 [Dispatch](../../tests/dispatch/Dispatch.cs)。先取得微软运行结果和独立反射导出的闭合调用点，分别验证泛型方法体和受限分派。功能断言通过后才采集单项诊断。

## 验收与失败

| 项 | 输入、断言与证据 |
| --- | --- |
| S01 | 微软 .NET 包装器输出 7 和 −19，空数组与 null 均为 System.IndexOutOfRangeException。两个泛型闭合调用分别返回 −15 和 37。Nested 正常返回 0、轨迹 12，异常返回 −1、轨迹 123，1、2 为两个 finally，3 为 catch |
| S02 | [原生测试](../../tests/semantics/semantics_tests.cpp)核对身份驻留、实参互换风险、字典缺失、约束变更和 EH 根图差异。无效实例不发布。数组只留内部引用跨回收，仍读到 8。释放最后一根后拒绝旧引用，输出哨兵不变 |
| S03 | 用反射独立比对原始 EH 表。测试正常 leave、异常根、同级 catch、跨帧、替代异常、未捕获传播和一次性消费。交叉区间、截断、无效类型行号不得破坏先前的表。过滤器拒绝 |
| S04 | [内部执行测试](../../tests/semantics/c04_test.cpp)经加载器读取真实 Wrapper.dll。强制分配和调用点回收。Pair(7,8) 得 7，分配一次、静态调用两次、转换、取索引和间接读各一次。换值与顺序得 −19、8。空数组和 null 在相同位置返回 6 与完整异常类型名。Indexed 的末位成功，负索引与尾后位置报越界，负长度报溢出 |
| S05 | 类库未激活、非标量入口、缺少静态字段存储或泛型方法调用拒绝。叶方法的 ldind.i4 换成 stelem.i4 报 3，换成 ldind.i8 报 5，均零执行、零分配。短一条预算报 7，足额重试成功。每次退出根帧深度恢复，回收后无残留 |
| S06 | 给同一模块传入 StaticFields。Nested(2) 返回 0，字段为 12。Nested(0) 捕获内部调用的越界，返回 −1，字段为 123。负长度溢出不匹配 catch，报 6，字段为 12。三条路径每个 finally 各一次。将内层加数从 1 改到 4 后字段分别为 42、423。leave 跳入处理器或指令内部、删除 endfinally 均报 3，零执行、零静态写入。两条预算耗尽时只保留第一次静态写入 |
| S07 | [泛型测试](../../tests/generics/generics_test.cpp)从基线 DLL 直接消费 19 个 MethodSpec，对照反射给出的 MethodDef。驻留 18 个实例，long 报 5。Id 返回 −17，GenericInt 返回 −15。交换声明类型与方法实参后字典不同。两次强制回收后选择的对象保持身份，清场后旧引用报 2。预算一条报 7，两条成功。破坏任一侧 class 约束、实参数量、开放返回类型或参数索引均报 3，零执行且不驻留。把返回右参数改为左参数后结果从 8 变 3 |
| S07 版本隔离 | 以 NEXT 重新编译同一程序集，19 组 MethodSpec 和 MethodDef 编号保持，MVID 与 SHA-256 改变。Route 从返回左对象改为右对象。原会话和新会话分别执行各自版本，两方向使用对方缓存均报 2。原会话销毁后再传旧调用仍报 2，不增加实例，当前调用仍可成功 |
| S08 | [分派测试](../../tests/dispatch/dispatch_test.cpp)按直接、虚、接口、委托、装箱五组各执行 262144 次，目标每次进入一次，结果和依次为 4325376、−393216、−393216、−131072、33423360。仅装箱组逐次装箱。替换接收者得到 26 和 4。空接收者报 6，无关或重复接收者、拆箱类型不符报 4，未激活类库或委托绑到实例方法报 5 |

误回收、重复副作用、隔离失败或错误复用立即停止对应能力交付。S03 只核对区表和展开服务，S04 的 6 表示未处理异常，S06 验证真实处理器指令。

### S09 集合与字符串

用 `ctest --test-dir "$work/build" -R managed_collections -V` 运行[驱动](../../tests/collections/verify.py)。运行前按开发指南打开 NOVACLR_CORELIB_TESTS 并构建 collections_test。Microsoft .NET 10.0.10 和 NovaCLR 的五组输入逐值及异常类型相符。NovaCLR 解释真实包装器 IL，绑定 CoreLib 方法，对固定容量 List<int>、Dictionary<int,int> 和字符串采用[内部调用](../../src/vm/collections/collections.cpp)。覆盖容量 4、四次 Add 和索引器，及含内嵌零、中文与代理对的六个 UTF-16 码元。不支持自动扩容，不执行上述库方法自身的 IL。

[BM-302 集合诊断](../../tests/collections/diagnostic-20261218.json)使用 MSVC 19.44.35229 x64 /O2，三个进程每批 4096 次调用。ListAt、Lookup、Scan 分别为 481.01、792.24、443.12 ns/包装器调用，GC 负载为 32、88、0 字节。字面量首次分配 24 字节。数据含集合构造和四次写入，不含回收，不用于 CLR 性能排名。

## 复验命令

从仓库根运行。前两条仅验证旧样例和新包装器的微软参考组。开启 CoreLib 测试才会运行联合入口。

```powershell
python scripts/check_docs.py --probe
python tests/semantics/verify.py
$work = Join-Path $env:TEMP ("novaclr-semantics-" + [guid]::NewGuid().ToString("N"))
cmake -S . -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_CORELIB_TESTS=ON -DBUILD_TESTING=ON
cmake --build "$work/build" --target semantics_tests c04_test generics_test dispatch_test -j 3
ctest --test-dir "$work/build" -R '^(semantics_tests|managed_semantics|managed_generics|managed_dispatch)$' --output-on-failure -V
```

如需单独重跑联合项，执行 `python tests/semantics/verify.py --native "$work/build/semantics_tests.exe" --c04 "$work/build/c04_test.exe"`。驱动在临时目录编译包装器，打印 DLL 哈希和实际运行时，导出原始 EH 区与反射结果，再调用独立进程测试。任何一步失败即非零退出。

S07、S08 可独立复验。泛型驱动省略 `--native` 时只生成微软参考结果。两个驱动均锁定 .NET 10.0.10。

```powershell
python -B tests/generics/verify.py --native "$work/build/generics_test.exe"
python -B tests/dispatch/verify.py --native "$work/build/dispatch_test.exe"
```

2026-12-18 作者自检，Windows x64，MSVC 19.44.35229，C++17 /W4 /WX /O2，SDK 10.0.403。初测默认 .NET 10.0.14，锁到与绑定一致的 10.0.10 后复跑。并行接入时 CoreLib 旧调用缺 PeView::method_body 第三个参数，配套源码同步后重编。独立 cl 链接与驱动两轮通过，Wrapper.dll SHA-256 为 `54a5d14d5babb571c0cc88dd868b34683e0780f4174f6edd721715b140c5b513`，Nested 的 IL 长 74 字节，三个区间与反射相符。C04 内部执行如 S04，越界位置为 0x06000011 的 IL_0003。偏移和 Token 仅用于本次制品取证。

同一作者另建空目录按上面 CMake Release 命令复跑。CTest 的 `semantics_tests` 与 `managed_semantics` 两项通过，退出 0，DLL 哈希和失败位置一致。首项只使用合成区表和内部值，第二项才有真实程序集和 CoreLib。S01 的轨迹来自微软运行时，S02、S03 是原生服务，S04、S05 经 NovaCLR 内部入口执行或拒绝。

S06 在上述初验后扩充，沿用 c04_test 与 managed_semantics，未增加构建目标。接入时 Verifier 构造参数未同步导致 C2440，更新调用后重编。旧堆对象文件缺少 collect() 重载导致 LNK2019，重编配套堆与调用者后直接链接通过。相同 DLL、MSVC Release 和验证驱动输出 `NovaCLR Nested: 0/12 -1/123 overflow/12, modified finally 42/423`。负长度与修改 IL 是补充原生断言，未加入 S01 微软输出。

S07 在相同 SDK 下由作者单独用 MSVC x64 C++17 `/W4 /WX` 编译，首次根位图左移触发 C4334，改用 64 位操作数。加入泛型声明类型后，[泛型驱动](../../tests/generics/verify.py)同步五行微软输出，并将实例计数断言移到全部调用点经过验证之后。双版 Release 和另建目录的 Debug 均通过，各记录 18 个实例和 3 次全量回收。GenericCases.dll 基线 SHA-256 为 `1ea21dc485ce465e070b21aceb6458775a22f3ea45640afc10b760eb7f426127`，NEXT 为 `6fd7ec0a706c6f97cf3809977623d1528dd3b891247d0825adb1f1c57aa2f0b6`。微软执行外层包装器，NovaCLR 从导出的 MethodSpec 进入具体泛型方法体。S01 的 Wrapper.dll 泛型调用和 long 路径仍只在微软组运行。

S08 的[分派驱动](../../tests/dispatch/verify.py)先核对微软结果，再由独立原生程序加载 Dispatch.dll 与 CoreLib，核对 NovaCLR 各项输出。[采集记录](../../tests/dispatch/bm301.json)中的 Dispatch.dll SHA-256 为 `bdac746dad89d80fb81208c4a4ea2ee02f64b69859d40a65ee40b76982a4f6e7`。以上分项记录与后续整套 CTest 分开判定。

### BM-301 至 BM-303 单机诊断

2026-12-18 Windows x64、i9-13900K、MSVC Release，起点为 `3b234c8` 加工作树修改。精确制品与源码摘要见各记录。以下命令从根目录复核原始记录和统计，不会重新执行 DLL。

```powershell
python -B tests/dispatch/diagnose.py verify tests/dispatch/bm301.json
python -B tests/generics/diagnostic.py tests/generics/diagnostic-20261218.json
python -B tests/semantics/metrics/diagnostic.py tests/semantics/metrics/diagnostic-20261218.json
```

**BM-301**　见[采集说明](../../tests/dispatch/README.txt)。7 个独立计时进程各预热 1 轮、测 3 轮，每项每批 262144 次，先取进程内中位数再取进程间中位数。按 S08 顺序为 29.29、17.74、17.68、17.52、198.17 ns/调用。另一个进程测得装箱组每次请求 GC 负载 4 B、普通 C++ new 108 B，二者有重叠，其余组对应两项均为 0。直接调用解释包装器和目标，其余组在绑定时解析固定转发形状。计时包含逐次检查和装箱组每 1024 次的强制回收，排除加载、绑定和 IR 生成。路径工作量不同，不据此排序纯分派开销。

**BM-302 泛型方法体**　[执行诊断](../../tests/generics/diagnostic.cpp)读取 S07 基线 DLL，两个 MethodSpec 指向同一方法定义。7 个独立进程轮换两组的先后顺序，每组新建会话。首次计时覆盖绑定、验证、生成 IR、驻留和执行。随后再调用 65536 次，交替输入两个值，核对每次返回值、定义、实例及累计 131072 条指令。两列分别取首次耗时、各进程重复批均值的中位数，括号内为[原始记录](../../tests/generics/diagnostic-20261218.json)的范围。

| 闭合调用 | 首次 μs/次 | 重复 ns/次 |
| --- | ---: | ---: |
| `Generic<int>.Pick<int>` | 12.20（1.80–15.00） | 54.59（51.32–89.51） |
| `Generic<int>.Pick<object>` | 7.80（1.90–13.50） | 59.45（55.53–69.78） |

计时入口为 `Session::invoke`。重复批包含结果校验，DLL 加载、会话构造和输入对象分配在计时外。期间没有触发 GC，未测原生分配量。首次样本离散且受先后顺序影响，不据此判断引用实例和数值实例的性能差异。

**BM-302 实例表与 Span**　[原生服务诊断](../../tests/semantics/metrics/diagnostic.cpp)用已解析的合成身份。空表首次插入的专用、共享键中位数分别为 700、500 ns，双键表中各重复命中 262144 次，中位数为 32.90、38.32 ns/次。预分配 64 元素数组经 Span 索引和间接读取 262144 次，中位数 20.55 ns/次。此记录未测 S07 方法体、真实泛型首次绑定、托管集合、字符串扫描或分配成本。

**BM-303 子集**　每种频率各 65536 次，使用合成 EH 区表。每次先写入再访问 Span，随后核对两次 finally 和恢复或捕获。每组写入 65536 次、finally 共 131072 次。每次抛错分配 8 B GC 负载，清场回收数与捕获数相等。

| 抛错频率 | 恢复次数 | 捕获次数 | 正常路径 ns/次 | 抛错路径 ns/次 |
| --- | ---: | ---: | ---: | ---: |
| 0 | 65536 | 0 | 135.87 | 无样本 |
| 1/1024 | 65472 | 64 | 134.03 | 528.12 |
| 1/16 | 61440 | 4096 | 136.76 | 305.98 |

[服务记录](../../tests/semantics/metrics/diagnostic-20261218.json)为 7 个进程轮换顺序，每项每进程 1 批，保留全部样本。表中为各路径平均耗时的进程间中位数，含单次读钟和校验，显式回收在计时外。未执行异常构造器和处理器 IL。各组均未控制温度、供电或并行构建，无跨运行时比较或性能提升结论。

重新采集时在 x64 Developer PowerShell 使用新路径，采集器拒绝覆盖既有文件。

```powershell
$capture = Join-Path $env:TEMP ("novaclr-p3-" + [guid]::NewGuid().ToString("N"))
python -B tests/dispatch/diagnose.py collect "$capture-dispatch.json"
python -B tests/dispatch/diagnose.py verify "$capture-dispatch.json"
python -B tests/generics/diagnostic.py --collect "$capture-generics.json"
python -B tests/generics/diagnostic.py "$capture-generics.json"
python -B tests/semantics/metrics/diagnostic.py --collect "$capture-services.json"
python -B tests/semantics/metrics/diagnostic.py "$capture-services.json"
```

### BM-303 真实处理器复验

执行 `python -B tests/semantics/metrics/nested.py tests/semantics/metrics/nested-20261218.json` 回放[真实 Nested 记录](../../tests/semantics/metrics/nested-20261218.json)。MSVC 19.44.35229 x64 /O2、10.0.10，3 个进程每组 65,536 次。抛错比例 0、1/1024、1/16，捕获 0、64、4096 次，finally 均 131,072 次，静态写入 196608、196672、200704 次。正常路径中位约 13.04、12.78、12.92 微秒，后两组捕获异常约 32.27、22.55 微秒。包含每次验证建计划，排除装载和定期显式全量回收。采用内部异常类型标记。仅用于本机诊断。

## 交付与撤回

下一步由 IR 与 VM 维护者补齐 CoreLib 异常类型布局、基类匹配和跨帧对象身份，先用同一异常被捕获后读取字段的样例验证。泛型调用从调用方 IL 绑定 MethodSpec，再扩展显式类型约束。用真实托管负载补齐 BM-302、BM-303。未独立接手，未验公开 ABI、其他补丁或跨版本复用资格。若失败，保存原始 DLL、运行时版本和首个偏差，撤回新增服务与对应测试注册，保持旧标量路径可用。
