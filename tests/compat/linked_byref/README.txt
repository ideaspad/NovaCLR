TASK-026 · 静态跨程序集托管引用

用 C# 14 编译 ByrefEntry → ByrefMiddle → ByrefLeaf 三个程序集，保持公开
入口 i32(i32)。微软 .NET 10.0.14 独立执行相同的三个映像，检查方法签名、
引用别名与写入顺序、异常位置及实际输出。C11 宿主只调用 NovaCLR 的公开 ABI。

1. 先只加载入口，再补中间层，最后补叶映像。缺件时检查状态 5、原始调用
   位置、未提交的单次与整批结果，补载不重新签发方法句柄。
2. 核对可写 ref、out 和只读 in、ref readonly 逐层转发。两参数可以借用同一位置，第二次
   读取须见到第一次写入。调用者和中间层的参数、局部以及数组元素分开验证。
3. 对外部 void 方法，先通过引用写入再执行受检加法。溢出时捕获者仍见前次
   写入。未捕获时标量和批量都返回 6，分别核对外层调用点与最内层抛出位置。
4. 同名叶程序集换成不同签名，只改定义，保留调用者。按值替代引用和引用
   元素宽度不一致时，计划阶段必须拒绝。相邻匹配方法应继续运行。
5. 返回托管地址由微软参照证明其合法语义。当前 NovaCLR 的跨程序集子集
   只借出调用期间有效的地址，返回地址的入口仍须拒绝，保护输出哨兵。

观察点

Direct 从入口直接调 Leaf.Step，Argument 经 Middle.Step 转交入口参数。
Local 通过 Middle.Edit、Leaf.Edit 同时传递 ref、out、in 三个位置。Nested
由 Middle.Owned 在中间帧新建两处局部并借出参数。Aliased 以两个可写引用
借用同一位置，ReadOnlyAlias 要求写后立即从只读别名观察新值。Element
对按输入选择的数组元素读写，OutElement 分别借出同一数组的三个元素。
LocationAlias 将同一局部分别作为 ref 和 ref readonly 传到中间层和叶方法，
两层第二个参数均有 RequiresLocationAttribute，叶方法另有返回值特性行。
写入首参后应能从次参立即读到新值，且只读权限沿两层调用保持。
UnsignedAlias 用 UInt32 局部在三个程序集间转发 ref、out 和 in。首参和
末参指向同一位置，叶方法保存原值后更新首参，再从末参无符号右移。
调用方同时使用新值、保存值和观察值，覆盖符号位变化及无符号回绕。
检查帧图时 UInt32 地址保留 U4 元素标记，不能与 Int32 地址换用。
WideSigned 与 WideUnsigned 分别借出两个 Int64 或 UInt64 局部，调用同名
Wide 重载。首尾参数共用一个位置，out 保存原值，in 须见到高 32 位也被
修改后的结果。叶方法分别进行算术和逻辑右移，入口组合三个观测值。
验证器从局部签名追踪 I8 或 U8 标记，沿两层调用验证每个实参。帧图核对
参数声明、地址的内部根、借用寿命及只读权限。此处不使用 CoreLib 的专用
BigMul 输出地址。错误调用点分别替换入口或中间层的 MemberRef，检查
即使元素宽度相同也会拒绝不匹配的符号。
MixedAlias 经两层 Mixed 调用借出两对别名。ref long 与 in long 共用 cell，
out ulong 与 ref ulong 共用已初始化的 history。叶层先保存原始有符号位型，
更新 cell 后通过只读别名取新值，再用 peer 读写 history。叶层从 out 参数、
中间层从 peer、入口从两个局部取值，检查写入在三个帧之间立即可见。
全部正向调用都取决于输入。数组引用只在这条受检调用链内存活。

Caught 和 Uncaught 使用同一条 Middle.Fault → Leaf.Fault 调用路径。
在零起第 4 行，先写 slot = x ^ 61，再计算 checked(x + 1)。溢出时 Caught
读取此前写入，Uncaught 的诊断必须同时指向入口 call 和叶方法 add.ovf。
批次失败后原句柄再执行第 5 行起的后缀。sites 模式检查两处原始偏移、
Edit 的三个参数标记和转发 IL，以及两个错签名所对应的实际调用点。

FilterRoot 在三个程序集之间只转交数组第 2 个元素的地址。Watch 返回后调用者
通过 WeakReference<int[]> 观察原数组。输入为 0 时正常返回，finally 写入后
结果应为 107。其余九次在筛选器内触发 GC，必须先看到叶方法写入的 x ^ 61。
八次接受筛选器，一次由后续处理器接管。两者都应看到 finally 加 5 后的值。
Search 返回后再回收，弱引用不应保活该数组。Search 中有供 TryGetTarget
使用的数组槽，进入外部调用时它们仍为空，帧图中保留其声明。

MISMATCH 仅重编叶方法，改 Edit 的首参为按值 int，Pair 的首参为 ref long。
Unsigned 仅把第一个 ref uint 改为 ref int，返回和其余参数不变。
两个 Wide 重载仅交换首个参数的符号，返回和其余参数不变。
Mixed 只把第二个参数从 out ulong 改为 out long。
微软参照应在八个受影响入口报 MissingMethodException。NovaCLR 应当拒绝执行，
且不会影响相同上下文的 Argument。Returned 通过合法的返回引用写入原参数，
在微软参照中执行，NovaCLR 当前应返回 5。两条路径不共享结果生成代码。

复验

从仓库根运行。使用 Python 3.11 或以上、.NET 10 SDK 与 10.0.14 运行时。
$b 为已开启 NOVACLR_COMPAT_TESTS 的构建目录。第一条只运行微软参照与
输入检查。保存日志时指定全新目录，以下可执行文件路径以 Windows Ninja 为例。

    python -B tests/compat/linked_byref/verify.py --reference-only
    cmake --build $b --target typed_linked_byref_test
    ctest --test-dir $b -R '^typed_linked_byref$' --no-tests=error --output-on-failure
    $exe = "$b/tests/compat/linked_byref/typed_linked_byref_test.exe"
    $probe = "$b/tests/compat/linked_byref/typed_linked_byref_frames.exe"
    python -B tests/compat/linked_byref/verify.py --native $exe --frames $probe --output "$b/byref-replay"

主场景的 C11 宿主依次接收入口、中间层、正常叶映像与错签名叶映像。
16 个入口各执行 10 行单次调用、一次整批调用。单次宿主参数不得被内部写入。
Uncaught 额外重试一批后缀。Argument 和 Uncaught 分别再让结果区向输入区
偏移一格，核对成功提交不会污染下一行、失败不改动任何重叠位置，共 19 批。
缺中间层与叶、仅缺叶、同身份重复各检查全部 16 个入口，另有八个错签名
与一个返回引用，共 114 次单次或批量拒绝。
这些拒绝不计为正向能力。错签名组额外执行 Argument 作为恢复检查。

frame_probe.cpp 直接核对实际计划中的根种类、借用寿命、转交位置及权限。
首十五个入口各自建图，含 29 个外部方法图、64 个实参交接处。另查 FilterRoot
的 4 个本地方法与 2 个外部方法，区分外部存储与帧内借用，沿正常和异常路径
检查 Leaf.Raise 的清理区。2026-12-27 使用 MSVC 19.44 和 SDK 10.0.403
分项复跑，前组观察 532 个指令位置，后者 131 个，含清理区 7 个。160 行
typed 与 C11 使用同一份 DLL 和微软进程输出。不同构建或编译器产生的
指令数可能变化，复验以原始 IL、槽类型、结果和失败位置为准。

变异检查独立生成副本。bodies 模式读取原始方法体，--reject 检查变异入口的
单次与批量拒绝、原始位置、未写输出及相邻 Direct。--control 使用关闭
InitLocals 标志的合法副本，复验 Local 和 Nested 的全部输入。对照数值
仍来自微软执行。变异检查不扩大 ABI，不以无效 IL 在其他运行时上的偶然输出
判定 NovaCLR 合法。本组不覆盖返回地址的执行、UInt32 或 64 位整数的数组和字段地址、
本机整数引用或跨线程共享。

mutations.py 的 CASES 记录每个变异字节、预期状态与失败指令。覆盖只读引用
被写或转交可写位置，out 在赋值前被读、分支漏赋值、参数别名、错误间接访问
以及未初始化局部的参数顺序。每个变异单独装载，期望单次与批量诊断除批次
行号外完全一致。--reference-only 仅生成这批负例，不报告 NovaCLR 检查通过。
若编译器改变原始方法体或指令位置，先复查 mutations/bodies.txt 和 sites.txt，
再更新判据。不要用 NovaCLR 自身输出改写对照。
