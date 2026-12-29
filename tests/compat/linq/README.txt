TASK-040  整数延迟查询组件

设计
  IntQuery 持有源工厂和按声明顺序排列的 Where、Select、Take 阶段。
  查询构造时只检查参数。首次推进才取得源，Take 的计数只消耗到达
  该阶段的值。每次枚举有独立的位置、当前值和剩余额度，同一查询的
  回调与捕获状态共享。对非正 Take，整个查询不得接触上游。

  skip(count) 跳过开头的元素，负数按零处理。列表和只读数组保留下标
  访问，普通源逐项推进以找到边界。连续 Skip 的位置在 Int32 可表示时
  合并。Take 已使剩余数量为零时，无须接触上游。检查跳过后的计数、
  输出、读取次数及异常清理顺序。

  IntList 适配器持有 TASK-039 的集合，使用原有枚举版本检查与 GC 根。
  自定义源实现相同的整数枚举接口。for_each 负责在自然结束、提前退出、
  谓词、选择器、源访问或消费者异常时释放枚举器。直接使用枚举器时
  调用方应显式 dispose，以便接收释放异常。堆须比所有集合和查询长寿。

  微软 .NET 10 与 C++ 客户端分别读取相同的操作描述，按次记录建查询、
  取得源、推进、读取、回调、消费、释放与异常。测试逐事件核对日志，
  避免最终数值相同而读取次数、闭包或释放时机不同被误算为通过。

行为和边界
  src/vm/linq/query.h 提供 IntQuery::from_list 或自定义源工厂，随后
  串联 where、select、take，最后 enumerate 或 for_each。visit 返回
  false 时停止。回调可捕获共享状态，借用对象必须覆盖所有查询与枚举。
  析构只做兜底清理，无法传出释放异常。for_each 在异常退出时执行显式
  清理，清理本身失败时传递最后的异常。

  直接列表在第一个 Where 前已有 Take 时，按实时 Count 和索引访问。
  Select 保留该能力。其他列表路径走版本检查，包装为普通可枚举源
  后也走源自己的检查。例子中列表为 2、4，第一次消费后追加 75。
  Take(4).Select 在这组输入读到 75，Where.Select 在继续推进时报
  InvalidOperationException。Take 在最后一个值被下游拒绝时同样停止。

  自然结束时，LINQ 迭代器先在推进内部释放源。若该次释放失败，外层
  foreach 仍在 finally 再次清理。提前停止或回调异常直接进入外层清理。
  这两点通过扩充首轮差分发现并修正，定向用例固定在 verify.py。

终止操作
  first、last、single 在无元素或无匹配时抛 InvalidOperationException。
  对应的 first_or_default、last_or_default、single_or_default 在此时
  返回零或指定的回退值。last 与 last_or_default 不提供谓词重载。
  first 在首个匹配处退出。single 即使有回退值，在找到第二个匹配时
  也会失败。无谓词的 Single 对普通源无需读取第二项的 Current。
  首项操作可穿过正数 Take。对普通源 Take 后的投影，先释放上游再调用。

  contains 使用整数相等，第一次命中即退出。element_at 按零起始的
  Int32 下标读取。负下标和超出范围抛 ArgumentOutOfRangeException，
  参数名为 index，element_at_or_default 对相同输入返回零。普通源会
  跳过非目标项的 Current。复合查询仍需调用决定位置的 Where 和上游
  选择器。min、max 使用有符号比较，空序列抛 InvalidOperationException。

  any、count 支持无谓词与带谓词两种形式，all 需要谓词。空序列的
  Any、All 分别返回假、真。列表上的 Select 不改变数量，Any 可跳过
  投影。Count 要执行投影以保留副作用与异常。对普通源，裸 Count 与
  仅有 Take 的 Count 只调用 MoveNext。最后一段 Take 达到上限就结束
  计数，没有额外推进。对分区再做投影时，由投影枚举器负责推进到末尾。
  两者在释放抛错时有可观察的调用次数差异。

  long_count 返回 Int64。try_get_non_enumerated_count(out) 只查询可知的
  数量，不执行上游谓词与投影，无法确定时返回 false 并写零。average
  对 Int32 序列以 Int64 受检累加，再按 Double 求商。空源抛
  InvalidOperationException。跟踪使用 Double 的完整 64 位模式比较。
  未构造足以触发 Int64 累加或计数溢出的超长序列。

  sequence_equal(other) 对两个直接列表或数组先查长度，再按对应下标
  读取，首个不同值即停止。普通来源先取得左侧枚举器，再取得右侧，
  退出时逆序释放。to_array 返回独立的 std::vector<int32_t>。宿主负责
  创建托管数组、核对资源限制和写回 byref。Distinct 和 Union 转数组
  逐源完成，按首次出现顺序收集结果。

集合运算
  distinct(heap)、union_with(other, heap)、intersect(other, heap)、
  except(other, heap) 返回可继续串联的查询。heap 由调用方提供且必须
  比所有派生查询与枚举器长寿。构造查询不遍历源。每次枚举独立使用
  TASK-039 的 IntDictionary 记录键，默认 Int32 相等与哈希规则。
  只在插入新键时分配或扩容，受该字典的 8419 个不同键的限制。
  超界抛 std::length_error，该资源边界独立于微软源的行为。

  Distinct 按首次出现顺序输出。Union 按输入顺序去重，连续 Union 共用
  一次遍历。常规遍历在旧源耗尽后先取得下一源，再释放旧源。
  直接 Count 逐个完整读完并释放各源。直接 Contains 可在首个匹配处
  停止。取首项无需创建去重表，各空源在继续尝试下一源前已释放。
  Intersect 和 Except 先完整读取并释放右侧，再按左侧顺序取元素。
  Intersect 成功移除右侧键时输出，Except 成功插入新键时输出，
  两者都不会重复返回同一个值。当前没有自定义比较器或泛型元素支持。

  sum 和逐项 count 使用同一检查加法，先以 64 位求和再检查 Int32 范围。
  Sum 对空序列返回零。正负溢出均在越界的加法上停止，后续抵消项不执行。
  验证了 Sum 的两端边界、越界及释放异常覆盖原异常。未实际枚举超过
  Int32.MaxValue 个元素来触发 Count 溢出。异常对比包括类型和参数名，
  不核对本地化消息与栈跟踪。

数组接入
  VM 通过 IntQuery::from_indexed(length, read) 创建只读视图。length 是
  Int32 长度，read(index) 返回该下标当前的 Int32 值。数组根和读回调
  借用的状态由调用者保持到查询及其枚举器不再使用为止。不会复制整段
  数据。读回调抛出的异常原样传出。负长度先报 ArgumentOutOfRangeException
  的 length，空读回调报 ArgumentNullException 的 read。托管空源需由
  调用方在构建查询前按 source 参数处理。

  直连数组的 count 和 any 只看长度。first 和 last 各只读首项和末项。
  single 及 single_or_default 先检查长度，多项时不读内容。sum 依次读
  每个值并检查加法。组件传递 QueryError.type 的完整类型名和 parameter
  参数名，缺省参数名为空字符串。数组与列表的前置 Where 后取 Last 可
  从末尾反查，普通可枚举来源需要顺序推进。测试中的 indexed 来源使用
  实现只读 IList<int> 的测试包装器，记录每次成功读取的下标。索引器
  转调真实 int[] 的 IList<int> 实现，确认下标有效后再发出 index 事件。
  包装器的 Contains 经同一索引器遍历，便于核对终止位置。另有未包装
  的真实数组作对照。

  CMake 测试客户端仅链接 novaclr，由主库编译 query.cpp。此处只验证
  内部组件，托管方法绑定、数组根管理和公开 ABI 需要宿主独立联验。
  仅覆盖串行 int 到 int 的无索引谓词与选择器。未覆盖通用 LINQ 提供
  程序、并行查询、表达式树、动态方法、Reflection.Emit 或不同目标的
  动态代码限制。

复验
  从仓库根使用 Python 3.11+、.NET 10 SDK 和按开发指南配置的 x64 构建
  目录，启用 NOVACLR_COMPAT_TESTS=ON。

    cmake --build <build> --target compat_linq --parallel 1
    ctest --test-dir <build> -R "^compat_linq$" --output-on-failure
    python -B tests/compat/linq/verify.py --native <exe> --out <new-out>

  第三条可独立运行，省略 --out 时使用临时目录。成功退出 0 并记录
  summary.json，差异或工具失败退出非零，保留原始目录。cases.txt 中
  每行依次为来源、故障或变更方式、触发序号、消费上限、重复次数、
  捕获值初值、阶段、整数输入、可选终止操作与整数参数。W 与 P 为两种谓词，S 与
  A 为两种投影，T 后接额度，K 后接跳过数量，下划线表示无阶段或空输入。缺少终止
  操作时执行 foreach。终止操作后缀 P 表示显式谓词，Or 表示指定回退值，
  未传参数时测试使用 -777。集合用例再附右侧整数输入和来源。D、U、
  I、E 分别表示 Distinct、Union、Intersect、Except。带 right. 前缀
  的事件来自右侧，其他源事件来自左侧。
  参考实现见 Reference.cs。reference.tsv 和 native.tsv
  按输入行号对应，每个事件一个字段。测试客户端另查两个枚举器交错、
  状态共享、手动释放、遗弃后清理、无限源截断和每次回收后无残留根。

2026-12-18 Windows x64 首轮枚举作者隔离复验
  HEAD 3b234c8 加工作区修改。MSVC 串行 /EHsc /O2 /MD /W4 /WX /utf-8
  /std:c++17 直接编译 query.cpp 与 linq_test.cpp，链接 Release novaclr.lib。
  微软参照为 SDK 10.0.403 与 .NET 10.0.14 X64。本目录的 summary.json
  归档输入、制品、计数和摘要。完整记录在 F:/nclr-build/linq-run-40/run2。

  46 条定向与种子 40017 的 480 条组合跟踪全部逐事件一致。开始枚举
  862 次，执行谓词 929 次、投影 918 次、消费 677 次，144 条以异常结束。
  只对带跟踪的源统计，247 次请求枚举器，6 次在取得前抛错，241 次
  成功取得，另有 5 次释放异常后的再次清理，共 246 次释放调用。
  两份 TSV 的 SHA-256 相同。独立改写日志副本，缺行、增行、删除释放
  事件和改写消费值均被拒绝。

2026-12-18 Windows x64 终止操作作者隔离复验
  沿用首轮编译选项与环境。输入保留 526 条原枚举跟踪，增加 7438 条
  终止操作跟踪。种子 4040 的 6000 条额外组合中，初测有 7 条 Count
  在 Take 已达上限且释放抛错时多调用一次 Dispose。改正计数停止条件
  后，7964 条逐事件匹配。3509 条预期异常包括 5 条 Sum 加法溢出。
  原有 526 条的输出不变。归档为 terminal-summary.json，原始记录在
  F:/nclr-build/linq-run-40/run4。

2026-12-18 Windows x64 只读数组作者隔离复验
  沿用首轮编译选项与环境。原 7964 条的输出保持不变，增加 558 条，
  包括数组和只读索引器的九个直接终止操作、指定次数的读回调异常，
  以及在列表、数组和普通源上组合 Last、LastOrDefault 和自定义默认值。
  另外只在组件内验证负长度、空回调、Int32.MaxValue 长度的查询快捷
  路径和查询创建后更新数组内容。无须分配 Int32.MaxValue 个元素。

  8522 条逐事件完全一致，包含 3617 条预期异常、9 条受检加法溢出。
  归档为 indexed-summary.json，完整记录在 F:/nclr-build/linq-run-40/run5。
  另用 MSVC lib 将 query.obj 与隔离目录的既有 novaclr.lib 打包，再只用
  linq_test.obj 链接该静态库，回放 run5/cases.txt。static-output.tsv 与
  run5/reference.tsv 摘要一致。此步单独核对静态链接，不是根构建复验。
  对外调用链另见 ../linq_exec，组件差分不代替该宿主测试。

2026-12-18 Windows x64 查找与极值作者隔离复验
  同一工作区与工具链，MSVC 串行编译 query.cpp 与 linq_test.cpp，
  将 query.obj 加入隔离目录中的静态库后单独链接客户端。参照构建使用
  -maxcpucount:1。归档为 lookup-summary.json，原始跟踪保留在
  F:/nclr-build/linq-run-40/run6。

  新增 1802 条查找、极值和显式默认值跟踪，含 Int32 两端值、重复值、
  索引器故障、命中后提前退出、跳过无关投影与释放抛错。原 8522 条
  的输出不变。全部 10324 条逐事件匹配，包含 287 条带 index 参数的
  越界异常。另改写输出副本中的下标、异常参数或 Int32.MinValue 返回
  值，三种差异均被拒绝。此轮仍仅核对内部组件及其静态链接。

2026-12-18 Windows x64 集合运算作者隔离复验
  HEAD 3b234c8 加工作区修改，工具链和编译参数同上。串行编译 query.cpp
  和 linq_test.cpp，将 query.obj 加入隔离的 novaclr.lib，客户端仅以
  linq_test.obj 和该库链接。未修改宿主绑定。参照为 SDK 10.0.403、
  .NET 10.0.14 X64。归档为 sets-summary.json，完整输出保留在
  F:/nclr-build/linq-run-40/run9。

  run7 初测发现连续 Union 的三处打开与释放顺序差异，合并连续并集后
  run8 的 11080 条均通过。再对空左侧和终止操作做独立组合，发现
  Distinct 与 Union 的 Any、First 有十条清理时机差异。分别核对首项
  与正常遍历语义后扩充至 11600 条，原 10324 条输出不变。新增 1276 条
  包括两侧输入、重复值、空源、碰撞、两次枚举、提前停止、组合查询、
  源访问与清理异常。混合输入种子为 39040。完整跟踪逐事件匹配，改写
  右侧打开顺序、释放、读取或消费事件时均能检测出差异。

  另在组件内验证两个枚举器交替推进、独立去重表的 GC 根及提前释放。
  8420 项含 8419 个不同键可完成去重，8420 个不同键在资源边界拒绝，
  退出后强制回收无残留根。该项为组件资源测试，不计入 .NET 差分。

2026-12-18 Windows x64 数组终止操作与 Skip 作者隔离复验
  沿用集合运算的工具链与独立单作业静态链接方式，微软参照使用
  SDK 10.0.403 与 .NET 10.0.14 X64。归档为 array-summary.json，
  原始记录保留在 F:/nclr-build/linq-run-40/run13。

  首轮 run10 找到 Union.ToArray 的源切换顺序差异。改为逐个源读完后
  再打开下一个。run11 的 12404 条全部通过，随后补充 880 条 Skip 组合，
  其中 59 条在连续 Skip、LongCount、Last、释放异常等路径存在差异。
  run12 仍有 7 条 Last 和 ToArray 的释放次数不符。为两个操作增加直接
  遍历的清理逻辑后，run13 共 13284 条跟踪逐事件一致，含 4824 条预期
  异常。此前 11600 条输出保持不变。

  本轮 467 条数组终止操作跟踪和 1217 条 Skip 跟踪，检查两侧长度和
  首个不同值、获取两侧和逆序释放、TryCount 的成功标志及 out 值、
  Int64 计数、平均值的双精度位模式、ToArray 的内容和复制后隔离。
  此记录仅对应内部组件。公开 C11 的签名、异常位置和真实数组分配
  另在 ../linq_exec 测试。
