TASK-030 · 类型计划的异常处理与多段异常表

设计
    本地异常按同一映像中的 TypeDef Token 匹配。沿 base 最多 64 层，
    只有明确继承受支持的 System.Runtime 异常才归类为异常。与外部
    基类比较时先回溯到已验证的 TypeRef。具有同名的本地类不能凭名字
    捕获系统异常。构造仅测试无参数、无副作用且逐级调用基类的构造链。
    重抛后还要比较原始对象身份，跨帧逃逸时诊断名称须仍有效。

    对方法体中 MoreSects 连接的 EH 段，按文件次序读取小表和大表。
    检查每段长度、标志、保留位和剩余边界。每段分别验证子句关系和
    指令边界，整个方法共用 256 个子句的上限。对照 Windows x64 的
    .NET 10.0.10 只激活首段。后续表中的 catch 不参加类型绑定和搜索。
    用 C# 生成带 21 个子句的大表，保留 IL 与子句次序，把副本原地
    改写为多段，以同一语料核对处理器选择、过滤器和清理的先后关系。

    从 Method 的有界 body 与 il 区间定位对齐的异常表。复用
    vm::semantics::Regions 读取小表或大表、拒绝交叉区间，按最内层
    优先和同层元数据顺序生成处理器。用已解码的 Instruction.il 二分
    查找每个端点，允许方法末端作为右开界限，禁止落入操作数。先在
    临时容器完成整组转换，拒绝时不发布部分 handler。

    沿用 Regions 的约定，判定 filter 或 fault 后，剩余子句中以
    catch_type 为零表示 finally，禁止把零作为异常类型查表。
    leave 离开的每一层保护区依次清理，仍包含
    目标的保护区保留。异常按最内层起逐个匹配，先执行命中 catch 前
    经过的 finally，清理时产生的新异常取代原有传播。测试用十进制的
    一位表示一次副作用，核对顺序和次数。

    仅类型计划使用 Regions::decode_typed。filter 从指定指令边界开始，
    以紧邻处理器的 endfilter 结束，搜索阶段执行。过滤器抛出的异常
    视为拒绝，继续搜索原异常。fault 仅在异常展开时执行。原有 decode
    入口继续拒绝这两种子句，防止原有调用方将零 Token 当成 finally。
    C# when 同时对照类型筛选、同层次序、跨帧搜索早于清理和重抛身份。
    C# 没有 fault 语法，在单独副本中把 finally 标志由 2 改成 4，
    由 .NET 10 与公开 ABI 分别运行该合法 IL。

    过滤器调用辅助方法时，辅助方法可以处理自己的异常。异常逸出
    辅助方法时，原异常的筛选必须继续，并保留已发生的副作用。
    使用同一个数组记录辅助方法、第二个过滤器、原调用的 finally
    及最终处理器的先后顺序。另以局部赋值和 ref 调用检查外层变量，
    确保恢复被中断的求值栈时没有回滚变量。build(root) 仍返回
    (Handlers.dll 路径, 输出行列表)，fault.dll 保留在 root。

    框架异常的 TypeRef 必须明确解析到 System.Runtime 的已知类型。
    Plan.exceptions 保存框架根的完整名称。本地异常另保存最初的
    TypeDef，沿同一模块的继承链比较，不按诊断名称判断相等。
    匹配失败继续搜索。非托管故障和未知诊断即使遇到 System.Exception
    也不捕获。C++ 辅助函数不接管业务调用或重放已发生的操作。

    先以 .NET 10 构建真实 DLL，独立记录输出和 EH 大小。再经纯 C11
    宿主按公开 load / resolve / invoke 入口逐项对照。非法副本仅传给
    NovaCLR 检查拒绝，不在微软运行时执行损坏数据。

执行
    在仓库根目录的 x64 MSVC 开发环境中运行，使用可写的独立输出目录。

    $build = Join-Path $env:TEMP "novaclr-typed-handlers-build"
    cmake -S . -B $build -G Ninja -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release
    cmake --build $build --target compat_typed_handlers semantics_tests --parallel 1
    ctest --test-dir $build -R semantics_tests --output-on-failure
    ctest --test-dir $build -R compat_typed_handlers --output-on-failure -V

    需要 CMake、Ninja、Python 3.11+、.NET 10 SDK 和 Microsoft.NETCore.App
    10.0.10。CTest 中的 verify.py --native <C11 宿主> --plan <内部计划测试>
    将两个项目分别复制到临时目录，复用 csharp14/suite/Spans.cs，生成
    160 次 unchecked 累加以强制使用大表，并编译一次。Oracle 由固定版本
    .NET 执行，通过 PEReader 确定每个方法的实际偏移与子句数。对照进程
    与 C11 进程加载同一份 Handlers.dll，再以隔离加载上下文读取同一
    份 fault.dll，结果必须同时匹配独立预期。此副本含 Cleanup 的
    fault 和 Sections 的多段表两处改写。C11 宿主按批调用验证
    fault 的正常和异常路径，两个程序集使用不同的 NovaCLR 上下文。
    未指定 --plan 时仅跳过内部计划测试。任一差异、拒绝状态不符、哨兵
    被覆盖或子进程异常均返回非零。

已验证
    2026-12-18 作者自检，3b234c8 工作树，Windows x64，MSVC 19.44.35229
    /W4 /WX，Ninja Release，SDK 10.0.403。semantics_tests 与
    compat_typed_handlers 均通过。公开 ABI 的 93 行与 .NET 10.0.10
    一致。包含原始 Language14.SpanEmpty() 返回 41，内层与外层的
    匹配次序，同一 try 的多个 catch，跨帧除零和溢出，catch 内再触发
    除零，null 数组访问，未命中后的异常诊断和恢复。Distinct(0) 在同一
    帧连续两次除零，各自捕获 Exception 后比较引用，返回 1，表示两者
    不同。批调用第 2 行失败时报告 row=1，全部输出不变。

    本地异常的输入依次为 0、int.MaxValue 和 4。ThrowLocal 对应抛出
    LocalFailures.Leaf、OtherFailures.Leaf 和共同的 LocalFailures.Root。
    CustomOrder 分别返回 21、22、23。CustomIdentity 跨帧重抛后再在
    基类 catch 中保存引用并重抛，外层得到 31、32、32，每次调用的
    重抛前后引用都相同。CustomFilter 用 when 观察派生类型，得到 42、41、43。
    CustomFramework 分别抛出本地 ArithmeticException 子类、框架
    ArithmeticException 和本地 Root，得到 51、52、53。CustomEscape(0)
    直接逸出时返回状态 6，保留输出哨兵，诊断包含 LocalFailures.Leaf
    和最初的 Cases.ThrowLocal。

    Cleanup(0) 一次离开两层保护区，按内到外执行两次不同的 finally，
    各执行一次，返回 125。Cleanup(4) 先离开内层，仍在外层时追加 3，
    最终返回 1235。Cleanup(int.MaxValue) 经 throw null 和 catch 返回
    1245。CrossCleanup(0) 跨两帧执行清理后再进入上层 catch，返回
    1234。CleanupReplace(0) 在 finally 中以除零异常替代原异常，
    返回 123。NestedInCleanup(0) 在清理中捕获第二个异常，仍完成
    原异常传播，返回 12345。Rethrow 和 RethrowAfterCatch 比较重抛前后
    的引用，后者还验证嵌套 catch 结束后恢复正确的异常。EscapeRethrow
    的未捕获错误仍指向 Cases.Fault 的 IL_0003，EscapeNull 返回
    System.NullReferenceException，两种失败均保持输出。

    FilterOrder(0) 先拒绝第一个过滤器再接受第二个，
    结果为 1234。FilterThrows(0) 在过滤器调用的子方法中抛出空引用，
    后续处理器仍捕获最初的除零异常，得到 123。FilterLocal(0) 和
    FilterCross(0) 都得到 1324，依次为初值 1、过滤器 3、清理 2、
    处理器 4。ThrowExisting 在另一帧显式抛出原有异常后比较身份。
    ThrowNew 对照三个无参异常构造，包含在 when 中检查异常的动态类型。
    fault.dll 中 Cleanup 只改动内层 finally 标志，参数为 0、int.MaxValue
    和 4 时分别得到 15、1245 和 135。

    FilterRecovery(0) 得到 134526。辅助方法记录 3，在其 catch 中记录
    4 并返回，在其 finally 中记录 5，原调用的 finally 随后记录 2，
    命中的处理器记录 6。FilterCleanupOrder(0) 得到 189324。辅助方法
    记录 8、抛出空引用并在 finally 中记录 9。下一个匹配原异常的
    过滤器记录 3，随后才清理原调用并进入处理器。专为辅助方法异常
    放置的外层过滤器没有执行，否则轨迹中会出现 7。

    FilterWritesLocal(0) 得到 12356。第一个过滤器在拒绝前将外层局部
    变量从 1 改为 12，第二个过滤器通过 ref 调用将其改为 123，原调用
    所在的 finally 再改为 1235。三个方法传入 int.MaxValue 时走未命中
    的备用处理器，分别得到 134527、189325、12357。传入 4 时没有异常，
    只执行原调用的正常清理，分别得到 12、12、15。

    Sections 的原始大表包含 21 个子句。用 18 个附加的短 try/catch
    迫使编译器生成大表，再将副本原地改成 2、1、18 个子句的小表、
    大表、小表，保留每个子句的 IL 区间和次序。新表更短，余下字节
    在最后一段之外，不移动其他方法。两份程序集都交给微软运行时
    和公开 C11 宿主执行。微软运行时反射在分段副本上只报告 2 项。

    参数                原始单段       分段副本
    0                   1324           1324
    int.MaxValue        125            System.OverflowException
    4                   12             12
    27                  126            System.NullReferenceException

    0 触发首段过滤器，依次记录筛选 3、清理 2 和处理器 4。int.MaxValue
    的兜底 catch 落在第二段，27 的最后一个 catch 落在第三段。分段副本中
    二者均未命中，失败调用保留原输出。该结果来自 Windows x64
    .NET 10.0.10 实测。不能据此推断其他 CLR 版本均只使用首段。

    该次构建 Nested、Ordered、Cleanup、FilterOrder 分别有 23、29、56、
    109 字节 IL，使用小表。Large 的 335 字节 IL 使用大表。五个方法
    各自修改四次，分别将端点放入操作数、使 try 与处理器或过滤器重叠、
    用普通分支离开 try、用 leave 进入处理器或过滤器。另测区间交叉、
    同层冲突、非法清理出口、过滤器边界和栈下溢，共 36 例返回 3。
    未知异常名、错误 System.Runtime 身份两例返回 5。另有 8 个非法
    段链返回 3。错误段类型、子句长度未对齐、超长声明和虚假续段在
    加载时拒绝，保留程序集句柄哨兵。错误保留位、端点位于操作数中、
    同段重复处理器和失去首段归属的 endfilter 在调用时拒绝，保留结果。
    另将 CustomOrder 的首个 catch 分别换为非异常类型 Cases 和无效
    TypeDef 行号。前者在调用时返回 5 并保留输出，后者在加载时返回
    3 并保留程序集句柄。共 48 个反例，内部还检查四种截断位置均
    不会发布部分处理器。

    内部计划测试还检查大表 filter 与 fault 解码、旧入口拒绝两种子句、
    第二个处理器解码失败的原子性、异常名的存储寿命与类型继承。
    人为加入与框架异常同名的本地类型验证 token 匹配，并拒绝泛型
    基类、继承环和继承自密封框架异常的本地类型。
    .NET 对照另行确认 System.Runtime.AmbiguousImplementationException
    直接派生自 Exception，EntryPointNotFoundException 继承 TypeLoadException。

范围
    支持单个小表、大表和两者混排的异常表链，最多 256 个子句，
    仅首段参与执行。异常匹配覆盖已知 VM 托管错误、受支持的
    System.Runtime 10.0.0.0 TypeRef 及同一模块中以这些类型为基类的
    非泛型异常。限制本地构造链中每一层只有 ldarg.0、直接调用
    基类无参构造和 ret，最多 64 层。当前 Storage 在堆的生命周期
    内保留对象强根。上述重入用例验证求值栈与变量的可观察行为，
    不作为精确根枚举或移动回收的证据。跨程序集的自定义异常、
    带参数或有附加行为的构造、异常字段、混合后端展开和其他
    平台未由本套验证。
