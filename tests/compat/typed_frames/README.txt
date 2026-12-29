TASK-026 · 已验证调用帧的类型与根

设计

用同一份可重建的 .NET 10 / C# 14 程序驱动三条路径。微软进程给出数值和
受检溢出的独立参照。NovaCLR 内部测试检查 compile 后每个可达方法的验证
结果并调用 typed::execute，另由 ABI v1 宿主执行相同方法的单次及批量调用。
测试输出分别核对，不从执行结果推断帧图正确。

在真实调用、被调入口、返回、catch、finally 处按 C# 声明和指令语义检查
接收者、实参、局部及求值栈。数组和字符串为对象根，借入的 ref int 与
当前帧的局部地址均为内部根但生命期不同。void 调用不留下返回槽。指针
位宽相同的 nint 和普通整数仍需区分。跨帧的类型投影不得依赖数值碰巧相等。
NativeApi 依次核对 IntPtr 构造、Add、Zero、DivRem 元组及其 Item1，以及
ToInt64。最后一项返回固定宽度 I8，前三项和 Item1 必须保留 native int。
同一入口还调用 NativeField，实际写入并读取私有结构体的 nint、nuint、
Int32、Int64、UInt64 五个字段。测试从 FieldDef 签名独立核对这五次
ldfld 的求值栈顶，预期依次为 NativeInt、NativeInt、I32、I64、I64，
均不含 GC 根。字段运算保持原输入值，数值对照本身无法证明类型保留。

Run 通过 FrameScope<int>.Select<int> 检查声明类型参数 !0 和方法类型参数
!!0。复制整个计划后，帧图仍应匹配副本。分别把两个作用域的 I4 换成同宽
R4，或把参数从两个作用域改为全部归属声明类型，旧图均须拒绝匹配。
最后一种情况的有序参数仍为 [I4, I4]。这些修改仅用于检查帧图的归属。

另在解析完成的副本中构造有限控制流图，单独检查分支合流、未赋值局部、
悬挂地址和不可达指令。只调用验证器，不把这些图交给执行器。失败必须保留
方法 Token、原始 IL 首错和已验证计划。随后复跑同一合法程序。

合流用例在两种分支顺序下交叉检查 native int 和目标等宽整数，同时检查
托管数组地址的读写权限。所有前驱都是 native int 时保留类型，否则同宽
普通整数投影到 I4 或 I8。任一前驱只读时，合流后的读操作合法，写操作
必须在 stind.i4 拒绝。两个 leave 和异常展开共享同一 finally 时，在清理
入口保留对象根并按最保守的赋值状态扫描，返回到各自后继时仍需区分
哪条路径已经赋值。把未赋值分支改到读取后继时必须在首次 ldloc.0 报错。

WideJoin、UnsignedJoin、SingleJoin 与 DoubleJoin 各从两个已初始化的局部
取同类地址，按输入选择其中之一再间接读写。检查 dup 前后都是可写的帧内
内部根。合流可以丢弃具体局部编号，之后的间接写不能凭空证明某个局部已赋值。
旧版仅 Int32 的类似用例能够执行，Int64 版本在合流处拒绝。
Weigh 保留 Int64、UInt64 和本机整数实参。保留该方法的真实签名另建受控图，
两个 Int64 参数的地址允许合流。改为 Int64 和 UInt64、本机整数与 Int64
则在目标 IL_0009 拒绝。末项只在同宽的 64 位进程运行。关闭 InitLocals
并只初始化左侧或右侧局部，两个版本均在目标 IL_000C 拒绝。

32 位目标另取 Run 和 Native 的真实参数与局部声明构造受控图。两者的
Int32 参数均已赋值，首个局部分别为 Int32 和 native int，显式写入后再
取址。两条边指向同一个位置，或指向不同的 Int32 位置时，合流保留可写
的帧内地址和内部根。Int32 与 native int 的地址即使物理宽度相同，也须
在两个分支顺序下都于 IL_000C 返回状态 5。合流后仅执行 pop，故拒绝点
不依赖后续读取或写入。该组共六个合法图和两个重复验证的拒绝图。

另对 NativeField 的副本用 ldflda 选择两个字段之一。两支取同一字段时，
五种字段地址合流都保留可写的帧内内部根。物理宽度相同、声明不同的字段
按两个分支顺序各测一次，均须在 IL_0013 的 pop 前以状态 5 拒绝。64 位下
等宽集合为 nint、nuint、Int64、UInt64，共 12 种有序错配。32 位下分为
nint、nuint、Int32 和 Int64、UInt64 两组，共 8 种有序错配。这些字段
取址图只验证合流，与上面实际执行的字段读写分开统计。

真实 GC 和调用恢复

Cleanup 在 catch 和 finally 内分别触发 GC.Collect，结束清理前读取同一个
数组局部。Aggregate 的辅助方法返回一个包含数组的结构体。随后调用另一个
方法触发 GC.Collect 时，只有求值栈上的结构体持有该数组。测试核对返回、
暂停、恢复及接收结构体时的 TypeDef 和根布局，并同时检查纯整数结构体不含根。

Suspended 与 Interior 在调用栈上保留已计算的第一个实参，随后在第二个实参
的求值过程中调用 GC.Collect。前者保留整个数组，后者只保留它的元素地址。
测试检查调用者没有额外局部根，核对暂停与恢复两侧的类型以及后续实际读数。
对 Suspended 单独传入 Int32.MaxValue - 1，在受检加法处抛出 OverflowException。
NovaCLR 内部检查 Read 的 MethodDef 和 add.ovf 的原始 IL 位置。C11 宿主检查
状态 6、模块和方法名，以及批量第 2 行失败时所有输出哨兵不变。接下来同一
方法句柄的合法单次和批量调用仍要成功。

Windows x64 的 Varargs 另检查一个固定参数与零个或三个可选参数的两条边。
已验证的固定布局只包含方法声明实参、局部和栈。执行时在固定实参与局部
之间插入额外 Int32。被调方法中的数组局部跨 GC 读取，GetNextArg 返回的
类型化引用必须保留当前帧的寿命。非 Windows 的本组用例不执行托管变参。

程序集数组和枚举

Sequences 在同一程序集内分别返回 Assembly[]、AssemblyName[]、
IEnumerable<Assembly> 和 IEnumerable<AssemblyLoadContext>。调用者将返回值
直接传给下一个方法，不留局部副本。每个被调方法的第一条指令调用 GC.Collect。
验证器检查返回槽、交接时唯一的序列根、被调实参和数组元素或 Contains 搜索值，
并从 TypeRef 表核对元素名称与命名空间。该测试只检查托管调用帧的持有路径，
可回收加载上下文的卸载另由 tests/compat/stream_contexts 验证。

真实数组分别在索引等于 Length 和负索引处捕获 IndexOutOfRangeException。
判断依据为当前程序集出现一次、声明了 System.Runtime 引用、默认上下文的
枚举能找到当前程序集、全部上下文的枚举能找到默认上下文。成功时返回
input ^ 15，避免比较两个进程中加载的程序集总数。

序列负例只修改已解码的函数副本。四种容器各有五个无效用法，包括错误表、
越界行、误用普通 Object 及不支持的数组操作。六对有方向的容器替换分别在
合流、调用和返回处拒绝。跨容器反例选择 AssemblyName[] 和 IEnumerable<Assembly>，
避免把 Assembly[] 到 IEnumerable<Assembly> 的合法转换当作元素错误。另检查
两个错误元素返回、两个错误 Contains 搜索值及一个未支持的 AssemblyName 枚举。
当前只读数组在 stelem.ref 返回状态 5，其余反例在首个非法位置返回状态 3。
这些状态描述 NovaCLR 现有的类型投影边界，不能据此推断微软运行时会拒绝
一般的 Object 赋值或数组写入。

Adapt 将 Assembly[] 和 AssemblyLoadContext[] 直接传给元素类型相同的
IEnumerable<T> 形参。另两条路径按输入奇偶，分别将数组或实时查询赋给同一
接口局部，合流后收集，再使用该局部。被调方法检查 Any、Contains、ToArray
和 Count，复制后再次收集，最后遍历副本。测试检查直接调用前的数组根、
被调入口和合流局部的接口根、第二次收集时的副本根。预期仍为 input ^ 15。
将两种数组互换时，直接调用与局部赋值都必须在首次使用处以状态 3 拒绝。

ContextViews 单独区分相同接口类型下的两种行为。调用者先创建上下文数组
快照，再取得实时查询。接收方法用两个相同的 IEnumerable<AssemblyLoadContext>
形参持有它们，新建临时上下文，触发 GC 后分别调用 Any、Contains、Count
与 ToArray。两者均非空，只有实时查询能看到新上下文，其计数和复制出的数组
长度都比快照多一。方法最后卸载临时上下文，成功时返回 input ^ 15。测试
检查取得第二个参数时的数组根和被调帧中的两个接口根与临时上下文根。

SuspendedViews 在可回收上下文装入一份 StreamPayload 后，偶数输入保留
owner.Assemblies.ToArray() 的快照，奇数输入只保留 owner.Assemblies 的实时
查询。两者都在 Unload 后以 IEnumerable<Assembly> 返回。调用方没有局部
副本，第二个实参在独立方法内调用 GC.Collect、WaitForPendingFinalizers、
GC.Collect。帧图逐槽核对两次收集期间挂起的调用方，唯一对象根是第一实参。
恢复后，偶数路径还能读到 StreamPayload，奇数路径应为空。Any、Count、
ToArray、Contains 各检查一位，快照还要核对程序集全名。另用空引用逐项调用
四个 LINQ 方法，只有捕获 ArgumentNullException 且 ParamName 为 source 才
分别置高四位。微软参照须在八行均返回 input ^ 255。

PassArray<int> 和 PassView<nint> 分别用固定的 Assembly[]、IEnumerable<Assembly>
作第一形参和返回值。第二形参才是标量 !!0。检查编译后元素身份、标量实例、
入口和返回处对象根。另两个真实方法将固定容器换成 Module[] 和
IEnumerable<AssemblyName>，微软参照均能传递空值。NovaCLR 对这两种未支持
的签名在 IL_0002 调用处各拒绝两次，检查状态 5 及调用方 Token。此处检验
现有投影范围，不把这些输入归类为非法元数据。

verify.py 与 wasm_replay.py 共用 build_fixture。两者在独立目录中复用
../stream_contexts/verify.py 生成 StreamPayload.dll 和普通 C# 数组赋值，
写入 SequencePayload.cs 后再编译 TypedFrames.csproj。载荷项目位于
obj/payload，调用方没有指向载荷的程序集引用。复跑应使用下述脚本生成
完整输入，保留的 TypedFrames.dll 已含所需字节。

复验

从仓库根在已启用 NOVACLR_COMPAT_TESTS 的构建目录运行。$b 取 Ninja 单配置
输出目录，Windows x64 使用 x64 Developer PowerShell、.NET 10 SDK 及 Python 3.11
或更高版本。

    cmake --build $b --target typed_frames_test
    ctest --test-dir $b -R '^typed_frames_verifier$' --output-on-failure --no-tests=error

需保留成功样本时另用下列命令。$out 必须是新目录，失败时会保留原始产物。

    $p = Join-Path $b 'tests/compat/typed_frames'
    $out = Join-Path $env:TEMP ("novaclr-frames-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/typed_frames/verify.py "$p/typed_frames_test.exe" "$p/typed_frames_host.exe" --keep $out

退出码应为 0。Windows x64 上的十六个入口分别使用八个整数输入，oracle.txt、
typed.txt 和 abi.txt 的每组键须完整且唯一。abi.txt 后两列是单次与批量值。
每个入口独立编译计划，日志按计划累计可达方法的帧图数量。Collect 被
Aggregate、Suspended、Interior 分别引用，因此在该计数中出现三次。
ContextViews 在十个入口的 41 张图、80 行上增加 4 张图和 8 行。宽数值
取址合流再增加 5 张图和 32 行。NativeField 另增加 1 张图，复用原来
Native 的 8 个输入。SuspendedViews 增加 8 张图和 8 行，共 59 张方法帧图和
128 行结果。
三个独立进程在各自日志中报告 OverflowException。合成图有 12 个基础拒绝场景、
43 个序列拒绝场景和 4 个数组到接口错配场景。64 位加 4 个宽数值地址和
12 个字段错配，共 75 个。32 位加 3 个宽数值地址、2 个 Int32 与 native int
地址错配和 8 个字段错配，共 72 个。
每个场景验证两次，另测合法恢复。合成图不计入与微软参照对照的 128 行。
本组不验证公开非标量入口、外部程序集方法执行、AOT 或通用 GC 完整性。

Wasm32 的单独复验

使用与源码同版的 Wasm32 静态库和头文件。可按 ../typed_sdk/wasm.py 的
Toolchain.build 准备库，使用同一组 Emscripten 3.1.56 工具与环境变量。
在独立目录分别用 C++17 编译 frames_test.cpp、flow_cases.cpp、
sequence_cases.cpp，用 C11 编译 host.c。编译选项为 -O1 -fexceptions
-Wall -Wextra -Werror，包含目录为仓库的 src 和 docs/contracts。将三个
C++ 对象与 libnovaclr.a 链接为 typed.js，再将 C 对象与同一库链接为
abi.js。两次都使用 em++，保留默认栈，链接选项如下。

    -O1 -fexceptions -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH -sSTACK_OVERFLOW_CHECK=2

复制上面 --keep 输出的 bin/Release/net10.0/TypedFrames.dll 到这个目录。
$x86 指向 32 位 .NET 主机，先用 --info 确认架构。仅运行受信任的测试输入。

    & $x86 --fx-version 10.0.14 TypedFrames.dll
    node typed.js TypedFrames.dll
    node abi.js TypedFrames.dll

微软 Windows 参照中排除 8 行 Varargs 后，按方法和输入逐项比较剩余
120 行与两个 Node 进程的三组结果。内部测试应检查 57 张方法帧图，并
打印 32 位地址合流和字段检查成功的消息。Native(Int32.MaxValue) 在
32 位下的 IntPtr.Add 加一发生回绕，最终返回 -1431655768，64 位返回
1431655764。不要用 64 位参照替代 32 位实跑，也不要把另两条执行路径的
相同结果累计为新输入。
