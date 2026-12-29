TASK-025 与 TASK-026 · 跨程序集标量调用帧

设计与判据

保持 ABI v1 的 i32(i32) 入口。用 C# 14 编译 FrameEntry → FrameMiddle →
FrameLeaf 三个独立映像。FrameEntry 还直接调用 FrameLeaf 的外部 MethodSpec。
单独的 FramesOracle 在 .NET 10.0.14 上调用相同映像，生成输入、返回值与异常
分类。原生端只链接 novaclr，释放每份加载输入，在同一显式方法句柄上重试。

1. 先加载入口，再加载中间层，最后补齐底层。依赖缺失、同身份重复、实际
   定义缺少精确重载或方法约束不满足时须拒绝且不得写入输出。
2. 通过 void 帮助方法中的受检加法观察正常返回和溢出展开。捕获后继续执行，
   未捕获返回 6。失败批次须保留每个哨兵并指出首个失败行。
3. 比较 nint/nuint、64 位整型、Single/Double、同名重载和同一泛型定义的
   不同实参。选值依赖输入，以便区分参数次序、宽度、符号与调用帧混用。
4. 在新的上下文中换用同名同版本底层库，其签名和约束各有一处不同。
   被拒绝的方法不能污染仍可运行的相邻调用，另以独立 CLR 进程核对拒绝原因。
5. 将同一条跨程序集 MethodSpec 置于本地泛型方法中，在一个可达图中使用
   多组闭合实参。另用泛型声明类型的方法交换 !0 与 !!0。每组从真实调用点
   取出同一 Token，交给微软 Module.ResolveMethod 比较目标声明及有序实参。
6. 只提供较低版本的底层程序集，复查拒绝状态和输出哨兵。保留低版本后
   补载正确版本，再用最初的方法句柄运行。微软参照只比较独立进程中的
   缺失与旧版拒绝，不对同名多版本共存的加载方式作一致性要求。

此组只检验内部调用的标量和 void。对外没有添加签名类型、异常对象或宿主指针。
不覆盖静态初始化、跨帧引用、AOT 或非当前进程位宽的执行。

入口和容易误判的情况

Caught 与 Uncaught 在 FrameEntry 中分别捕获、放行 FrameMiddle.Check 下的
FrameLeaf.Guard 溢出。两次调用均从 void 返回后继续计算。Uncaught 的第 4 行
（从零起）遇到 int.MaxValue，标量诊断和批次诊断都要保留原始 Guard 位置。
Signed 与 Unsigned 检查本机整数右移。Wide 与 WideUnsigned 带三种不同类型
的值穿过两个同名重载。四个入口均要保留高于 32 位的有效部分。

Direct 调用 Pick<long,int>。Nested 位于中间层的 Both 一次调用中，依次闭合
Pick<long,int>、Pick<double,long>、Pick<long,double>，不可只用第一个实参
标记闭合实例。Swapped 先用 Swap<long,double> 再转到同模块的私有方法
Select<double,long>。Owner 分开使用声明类型 long、方法参数 int。OwnerRelay
从 GenericOwner<long>.Forward<int> 转到 GenericOwner<int>.Take<long>，
OwnerEcho 只提供声明类型实参，检查长整数结果的高半部。

Local 和 LocalOwner 让一个可达图多次进入同一个本地方法定义，每次该定义
调用外部方法的位置与 MethodSpec Token 均保持不变。Relay<T,U> 调用
Leaf.Pick<U,T>，Caller<T>.Forward<U> 调用 GenericOwner<U>.Take<T>。
三组有序参数为 (double,long)、(long,double)、(int,long)。sites.txt 记录
独立反射解析的六组结果，以及原始方法定义的 Token 与 IL 偏移。
编译器使指令形状变化时须检查 IL 后再改判据。

外层 Local 和 LocalOwner 的多类型局部变量可能使标量验证器在入口处拒绝。
若类型化验证器已走到本地方法中调用外部依赖的位置，缺件、错版、重复
映像以及 Local 的约束拒绝须保留该处的调用指令。两个位置分别为
FrameEntry.dll!Linked.Entry.Relay 的 0x0600000D IL_0004 与
FrameEntry.dll!Linked.Caller`1.Forward 的 0x06000011 IL_0004。
单次、批量两路都要验证。运行期溢出另核对 Uncaught 调用点和 Guard 原点。

Widths 直接及经过 Middle.SizesFor 调用同一 Sizes<T>.Combine<U>，其原始
IL 包含 sizeof(!0) 和 sizeof(!!0)。用 byte/long、long/byte、short/float、
nuint/char、bool/double、char/byte 区分声明与方法作用域、实际存储宽度、
求值栈宽度和本机宽度。只为叶项目启用 unsafe 以编译受 unmanaged 约束的
sizeof。运行时按当前依赖映像中 TypeSpec 和已闭合的实际实参计算宽度，
保留指令位置和预算。

SizesFor 还以 int/short 和 short/int 两组调用本地 Step<T,U>。Step 在同一
MethodSpec 处转到叶映像的 Sizes<U>.Stride<T>，交换类型实参与方法实参。
Stride 同时读取自身的 !0、!!0 以及 System.Runtime 中 IntPtr、UIntPtr 的大小。
本机整数使用运行目标的指针宽度。普通 C# 源码中的 sizeof(枚举) 会被编译为
常数。为直接验证 sizeof 指令，参照程序另行输出 Stride 原始 IL 及叶映像
中 Narrow、Wide 两个枚举的真实 TypeDef Token。脚本确认两处操作数身份、
指令形状和方法体唯一性，仅在副本中将两个本机整数操作数替换为两个枚举。
此变体与原文件 MVID 相同，内容摘要不同。由各自独立进程重新执行，要求
Widths 结果有区别且所有其他行不变。原始参照、枚举参照分别保存到
reference.txt 和 enum-reference.txt，原生两组分别见 native.txt 和
enum-native.txt。stride.txt 保存修改前的 IL 与两个目标 Token。

该组使用同一依赖模块内公开、非嵌套、非泛型且具有标准 value__ 实例字段的
整数枚举，限制每个枚举至多 4096 个字段。SizesFor 另从中间映像向叶映像
传入 Narrow 和 Wide 两个枚举，分别作为声明实参与方法实参，再交换顺序。
闭合身份与帧图保留目标映像内的枚举 TypeDef 和实际存储标签。Forward
将 Narrow 传给有 System.Enum 约束的 Measure，若丢失枚举身份再传入 byte，
该约束应失败。GenericOwner 的 Echo 分别按值传递和返回 byte、ulong 底层的
枚举，其中 ulong 的高 32 位参与计算。该组只含对目标映像内枚举的
直接引用。两个定义库的情况见下文。含枚举的继承投影、任意命名结构布局
和指针解引用尚未覆盖。

脚本另将叶映像副本中唯一的 value__ 名称改一个字节，保持方法签名、
枚举名称、TypeDef 和底层宽度不变。原生消费程序应退出 1，Widths 在
SizesFor 的 IL_0019 拒绝并保留输出，相邻 WideUnsigned 仍为 540，其他
入口逐行不变。bad-enum.txt 为此拒绝测试，不计入微软行为差分。

MISMATCH 构建改 FrameLeaf 的 Guard 和 Sizes<T>.Combine<U> 返回类型、
Mix 参数顺序和 Pick 的 U 约束，另改下文两组同宽枚举约束，不重新编译
调用方。微软参照要求
Uncaught、Wide 和 Widths 抛出
MissingMethodException，Direct、Nested 和 Local 抛出 VerificationException。
NovaCLR 在计划阶段对这六个入口返回 5，保留
相同库中的 WideUnsigned 调用能力，两边都核对该入口在输入 -3 时的值。

复验

从仓库根运行，使用 .NET 10 SDK、10.0.14 实现包和 Python 3.11 或更高版本。
第一条仅跑微软参照。其后使用启用了 NOVACLR_COMPAT_TESTS 的构建目录。

    python -B tests/compat/linked_frames/verify.py --reference-only
    cmake --build $b --target typed_linked_frames_test
    ctest --test-dir $b -R '^typed_linked_frames$' --no-tests=error --output-on-failure

需要保存原始输入和失败记录时，在新的目录运行。下例使用 Windows x64 Ninja。

    $exe = "$b/tests/compat/linked_frames/typed_linked_frames_test.exe"
    $frames = "$b/tests/compat/linked_frames/typed_linked_enum_frames.exe"
    python -B tests/compat/linked_frames/verify.py --native $exe --frames $frames --output "$b/linked-frames-replay"

消费程序顺序接收入口、中间层、正确叶映像、同版本错签名叶映像、低版本
叶映像。脚本打印 SDK、运行时、映像摘要及对照结果。输出目录保存各组
DLL、编译日志、参照与 NovaCLR 的原始文本。退出码 0 表示所选模式通过。

原始与枚举两组的判据各为 15 个入口、每入口 10 行单次调用，含 Uncaught 的一行异常。每个入口
执行一次批量调用，Uncaught 另用同一方法句柄重试首错之后的五行。计划阶段
拒绝计 132 次，分别为四轮全入口拒绝与另外六个错签名或约束拒绝，每项
各试单次和批量。最后用相邻的 WideUnsigned 核对错签名后的恢复结果。
每组 132 次拒绝不计为执行成功，也不包含运行期的溢出。两组含大量相同
输入，不能按两倍独立声明计算。

可选的 Stride 负例可在上面的原始方法体副本中把 IL_0008 的 sizeof
操作数（从 IL_000A 开始）替换为 0x02000002 或 0x0200FFFF。按下节
顺序运行消费程序，Widths 应在 Stride 的 IL_0008 分别报告状态 5 和 3，
相邻 WideUnsigned 仍为 540。

可选的 sizeof 操作数负例

先保留上面的 --output 结果。仅在 FrameLeaf.dll 的副本中定位
Sizes<T>.Combine<U> 的首条 sizeof，核对 IL_0001 为 FE 1C，在 IL_0003
替换四字节小端操作数。分别使用 TypeDef 0x02000002 与越界 TypeSpec
0x1B00FFFF。按原参数顺序执行同一消费程序，仅将第三个路径换成副本。
两次消费程序均应退出 1，Widths 在输入 7 分别报告状态 5 和 3，位置均为
FrameLeaf.dll 的 Sizes 类型 Combine 方法 IL_0001。其余入口仍应匹配，
最后的 WideUnsigned 仍为 540。这是对 NovaCLR 拒绝策略的检查，不计作
微软行为差分。若编译器更换了方法体布局，先复核原始 IL 与元数据表。

TASK-026 同宽枚举的跨库闭合与约束

verify.py 另以四个映像路径调用消费程序，省去低版本叶映像。两个不同的
byte 枚举都定义在 FrameLeaf，FrameMiddle 同时将其作为声明类型和方法
实参，FrameLeaf 再互换 !0 与 !!0 转发。原库允许两种枚举组合。换入
MISMATCH 库后，Relation<T>.Forward<U> 要求 U 满足 T。两对相同类型仍
通过，Mixed 的第一对异种实参在微软运行时触发 VerificationException。
NovaCLR 应在 FrameMiddle 的 Pairs.Mixed IL_0014 报状态 5，单次和批量
输出保留哨兵，随后用同一 Same 句柄复跑。两组共 50 次成功单次、5 次
成功批量和 2 次拒绝。成功结果逐行对照 twins.txt 与 twins-mismatch.txt。
本例验证闭合和约束，仅传递 int 数值，未覆盖枚举对象或不同定义库。

TASK-026 两个叶程序集的同名枚举

FrameLeaf 与 FrameMirror 由相同源码构建。两个 Linked.Narrow 均为 byte
枚举且 TypeDef 均为 0x02000005。FrameBridge 使用 extern alias 区分两库。
Choice<T>.Take<U> 的 MethodDef 编号也相同，两库按相反条件选取枚举值。
Across 把第一库的枚举结果显式转换到第二库的枚举类型，按值传入、返回，
将两次结果分别置于高、低字节。每次调用的 T 与 U 都属于本次目标库。

Foreign 将 FrameMirror 中的 Linked.Narrow 作为 FrameLeaf 中同名枚举的
配对类型。原版叶库允许 U 为任意枚举，输入 7 返回 18。保持调用方不变，
仅替换 FrameLeaf 为 MISMATCH 构建，使 Choice 的 Take 约束变为 U 满足 T。
此时微软参照抛 VerificationException，Across 和 ReturnPath 保持原结果。
NovaCLR 在该约束版本中由 FrameGate 调入 FrameBridge，验证 Foreign 的
0x06000002 IL_0009 报约束失败，单次与批量均返回 5 并保留哨兵，批次首错
为第 0 行。每轮最后再用最初的 Across 句柄验证恢复。

ReturnPath 在同一调用图中进入 FrameLeaf 的 Choice<T>.Return<U> 两次，
第一次 !!0 来自 FrameMirror，第二次 !!0 来自 FrameLeaf。另两次进入同一
Choice<T>.Choose<U>，改为交换 !0 的来源。微软参照检查 Return、Choose
各有一个方法泛型局部、声明泛型局部。按值传入的枚举经条件赋值后返回，
四次结果各占一个字节。

FrameRelay 既没有两个枚举的定义，也没有 Narrow 的 TypeRef。ForwardMixed
从 FrameBridge 调入 FrameRelay 的 Route<T>.Forward<U>，在同一模块内进入
Route<U>.Reverse<T>，再跨库到 FrameLeaf 的 Choice<U>.Take<T>。两次分别
使用 (FrameLeaf, FrameMirror) 和相反顺序。逐步核对声明与方法实参，防止
把上一帧的 TypeDef 当成本帧同编号类型，或在两个同宽实参之间丢失顺序。

ForwardSame 从 Route<T>.Same 调用 Choice<T>.Take<T>，两个位置都明确取
自同一 !0。ForwardAlias 则给 Forward 和 Reverse 的独立 !0、!!0 传入相同
的 FrameMirror 枚举。换为 MISMATCH 叶库后，目标 Take 要求 U 满足 T。
ForwardSame 仍通过，ForwardMixed 和 ForwardAlias 都应在 Reverse 中拒绝。
后者证明恰好相同的闭合值不能代替调用方声明的参数约束。微软参照为
VerificationException。NovaCLR 在 FrameRelay 的 0x06000002 IL_0004
返回 5，核对单次、批量输出哨兵及批次首错，然后重试同句柄 ForwardSame。

原生消费者在两个版本中各交换一次叶库加载顺序，逐行核对十项输入，
共 260 次成功单次、26 次成功批量和 12 次约束拒绝。参照见 leaves.txt、
leaves-mismatch.txt。原生输出见 leaves-regular-native.txt、leaves-native.txt。
命令行依次为 --regular-leaves 或 --leaves（更换叶库），随后给出
FrameGate.dll、FrameLeaf.dll、FrameMirror.dll、FrameBridge.dll 和 FrameRelay.dll。

CTest 同时运行内部检查程序 typed_linked_enum_frames，使用原版五库。
它从 FrameGate 的真实 MemberRef 绑定 ReturnPath 和 ForwardMixed，核对
四个局部与返回值调用点，以及两条路径在每层各三个闭合的定义映像、
TypeDef 与转发次序，也核对中间库中确实没有 Narrow 的 TypeRef。互换
帧图和闭合目标各拒绝十次，原始调用仍通过校验，见 leaves-frames.txt。
单独运行 verify.py 时需提供 --frames 才执行该项，单用 --native 仅检查
公开调用。

转发范围是已核验的外库公开整数枚举和标量。只在同一显式加载目录内
重用定义映像。泛型调用方转发外部枚举时，参数必须为单层类型，跨程序集
调用目标须为直接声明。

继承投影

FrameBridge 按原始 FrameRelay 编译，MemberRef 指向 Lookup<T,U>.Pick<W>。
只替换 FrameRelay 为 REBASED 版本后，Lookup 不再声明 Pick，而是通过
FrameLeaf 中的 Step<U,T,Edge> 继承 Root<byte,T,Edge,Wide>.Pick<W>。Edge 来自
中间库，底层为 Int16。Wide 来自叶库，底层为 UInt64。目标 IL 用三个
sizeof 的和选分支。byte 和 Narrow 的存储类型相同，但只有后者是枚举。
T 和 W 分别由调用方传入，正例先用 FrameLeaf.Narrow，再用同名同行的
FrameMirror.Narrow。U 是包裹另一个 Narrow 的 Packet<Packet<Narrow>>，
在 Step 之后不再进入实际方法帧。

微软参照见 inherited-contract.txt、inherited.txt、inherited-strict.txt。
检验替换中间库后数值确有变化。Dropped 的 U 为 string，违反新 Lookup
上的 struct 约束，虽在投影后消失，仍须触发 TypeLoadException。再替换
FrameLeaf 为 MISMATCH，Root.Pick 要求 W 满足 T，Different 的两个同名
枚举分别来自不同叶库，微软参照为 VerificationException。

原生消费者使用 --hierarchy，五库顺序同上，最后追加 MISMATCH 叶库。
新组核对 50 次成功单次、5 次成功批量、6 次拒绝。Dropped 和 Different
分别在 FrameBridge 的 0x06000009 IL_000A 与 0x06000008 IL_0009 返回 5，
核对输出哨兵和批次首错，随后再次运行 Inherited。见 inherited-native.txt。
内部检查程序用替换后的五库并在最后追加 --hierarchy，检查实际声明、
五个实参槽的定义映像与存储类型、交叉帧图和目标互换，见 inherited-frames.txt。

本组只执行最终参数为扁平枚举和标量的闭合。嵌套值类型仅用于继承查找
和约束检查。未覆盖嵌套值类型进帧、装箱、按引用传递或 AOT。

框架键值对的闭合实参

FrameBridge.PairValue 以同一对 KeyValuePair<int,int> 先后调用两种方法。
Holder<Pair>.Select 以声明类型变量 !0 传值，Holder<int>.Rotate<Pair>
以方法变量 !!0 传值。FrameBridge 按原始 FrameRelay 编译，再改用同名
同版本的 REBASED 库，使两次调用都继承 FrameLeaf.Selection<T> 的实现。
两个方法各通过泛型局部回传结果，调用方混合键和值，以区分分支和高位
丢失。参数由原有 IntMap 构造和读取，这组不证明键值对构造器或属性
已执行微软原版 IL。

三份继承参照中，版本和下述五行转发结果后输出 PairValue、WrongPair、
WrongImage，再输出原来的枚举继承结果。WrongPair 的值类型为 UInt32。
WrongImage 使用 FrameMirror 里命名空间、类型名和实参相同的另一结构。
二者对微软 CLR 均合法，超出本次支持的精确框架类型，NovaCLR 均须在
IL_0001 拒绝。内部探针直接绑定这两处 MemberRef，确认在投影阶段拒绝。
MISMATCH 叶库要求 Selection<T> 的 T 为枚举，CLR 得到 TypeLoadException，
NovaCLR 在 PairValue 的 0x0600000A IL_001E 返回 5。

原生消费者的 --pair 后依次给出 Bridge、替换后的 Relay、Leaf、Mirror、
MISMATCH Leaf 和原始 Relay 的 DLL。见 pairs-native.txt，30 次成功单次、
3 次成功批量、6 次拒绝，含两次拒绝之后的原句柄重试。内部 --hierarchy
还核对两份帧图的形参、局部、返回、定义映像、闭合槽和归属。逐图核对
保留的 frame_bytes 与唯一帧图的 storage_bytes，核对 IL 字节数。相同
宽度的 Int64 闭合不能复用该图。见 inherited-frames.txt。

此组只传递经 System.Runtime 精确 TypeRef 校验的 KeyValuePair<int,int>。
键和值放在现有 IntPair 的两个 32 位字段，按一个无托管引用的值槽传递。
不支持任意结构、嵌套键值对、按引用调用或装箱。

两次跨程序集转发键值对

FrameBridge 以 KeyValuePair<int,int> 调用 FrameRelay.Shift<T>。中间映像
没有 KeyValuePair 和 Narrow 的 TypeRef。Move<U> 和 Mirror<U> 把 T 递给
叶库方法变量，Back<U> 把 U 递给叶库类型变量，Same 则在两个位置复用
同一个 T。Turn<T>.Transfer<U> 在 FrameLeaf 和 FrameMirror 里名称、
签名和方法行号相同，分支相反。键和值都参与最终计算。

微软参照 inherited-contract.txt、inherited.txt、inherited-strict.txt 的首行
给出版本。随后五行依次是 PairSame、RoundTrip、MixedPair、PairAlias 和
恢复时的 PairSame。MixedPair 让同一 Move<...> 收到两个叶库中同名同行
的 Narrow，键值对的来源仍为 FrameBridge。更换叶库收紧 Transfer 的 U:T
后，中间三次应为 VerificationException。PairAlias 的两个独立形参在本次
调用中恰好闭合为同一个键值对，仍不满足开放调用时的约束。PairSame
明确使用同一个类型变量，仍应通过。

原生消费者参数为 --transfer，随后为 Bridge、替换后的 Relay、Leaf、Mirror、
MISMATCH Leaf 的 DLL。见 pair-transfer.txt，70 次成功单次、7 次成功批量、
6 次拒绝。检查失败位于 FrameRelay 里 Shift.Move 的 0x06000006 IL_0004，
状态 5、输出哨兵和批次首错，核对同句柄恢复。内部 --hierarchy 检查本组的
七个闭合与下文六个混合宽度闭合，核对两帧保留的字节数、原始 TypeRef
与定义映像，并拒绝不同叶库或不同枚举闭合的目标互换。

转发的是已核验的泛型变量。上述用例使用直接声明的下一跳静态方法。
中间库不需要包含具体键值对的引用，不凭同名类型重建来源。

继承声明中的键值对转发

verify.py 保持 REBASED FrameRelay 及原始 FrameBridge 不变。另编译启用
VIA_BASE 的同名 FrameLeaf 和 FrameMirror，镜像库同时启用 MIRROR。
中间库的原始 MemberRef 仍请求 Turn<T>，替换后它经过 Permute<T,Wide>
继承 InheritedTurn<Wide,T,Narrow,T>。首个枚举来自第一条基类边，第二个
枚举来自下一条边。两个复制位置须保留调用方的同一实参，方法变量独立。
Transfer 与 Restore 继续调用 Finish 中的 Pick，由其声明类型变量局部回传
值。中间库和继承声明转发返回值，最终调用方同时读取键和值。

微软 .NET 10.0.14 参照为 via-base.txt 和 via-strict.txt，前五行调用结果
按上组顺序。替换后成功数值必须与直接声明组有差异。严格组在替换后的
FrameLeaf 同时启用 MISMATCH，继承声明增加 U:T 约束。即使闭合实参恰好
相同，独立的开放变量也不能互换。PairSame 在严格组仍应通过，两次
PairSame 中间的三项应抛出 VerificationException。

公开消费者仍用 --transfer，后接 via-base 下的 Bridge、Relay、Leaf、Mirror
和 via-strict 下的 Leaf。见 via-native.txt，70 次成功单次、7 次成功批量、
6 次拒绝。仍须核对 Shift.Move 的 0x06000006 IL_0004、状态 5、输出哨兵、
批次第零行和原句柄恢复。内部探针用 via-base 下的 Gate、Leaf、Mirror、
Bridge、Relay 及 --inherited-transfer，见 via-frames.txt。逐图核对三个方法
的 IL 和帧图字节总和、实际声明、每个命名槽的映像及令牌。对后两帧各自
交换同令牌的不同叶库和同宽枚举闭合，检查目标回放和帧图归属均拒绝。

该链只接受能以整槽复制的转发变量。尚不支持在泛型基类复合实参内部
嵌入待转发变量，也未扩展任意结构、按引用参数、装箱或普通 BCL 方法。

签名中显式写出的键值对

FrameBridge.WrittenPair 针对 RecordLeaf.cs 中的用户静态方法，调用方与叶库
属于两个不同的映像。RecordPipe<K,A>.Route<B,V> 在入参、局部和返回值
上使用 KeyValuePair<K,V>，对应 !0 和 !!1。它转调 RecordEnd<V,A> 的
Finish<B,K>，同一个值改由 !!1 和 !0 表示。两个位置之外还传递 Int16 与
Byte 以检查索引。RecordPipe<byte,long>.Fixed 直接写出两个 Int32 元素，
不使用该类型的两个声明实参。键和值同时参与最终结果。

同一 .NET 10.0.14 参照进程的 records 模式输出版本、实现库路径和十个
结果，另核实 Int32 作为底层的枚举键与 UInt32 值在参照侧均可使用。
verify.py 按该路径取得 System.Runtime.dll 和 System.Private.CoreLib.dll，
对两份实现映像列出 SHA256。跨库显式签名按原有类型转发规则解析，
需要注册上述两份元数据。测试只执行用户程序集里的这些通用方法；
它不提供框架类型构造器和属性已经迁移到原版 IL 的证据。

两个原生程序均用 --records，依次传入 FrameBridge、FrameLeaf、
System.Runtime 和 System.Private.CoreLib 的 DLL。公开消费者分别先装
门面库和核心库，均在未加载及只加载一个时核对状态 5、FrameBridge 的
0x06000011 IL_0025、批次首错和全部输出哨兵。补齐后用原句柄核对
单次和批量。见 records.txt 与 records-native.txt，20 次成功单次、2 次
成功批量和 8 次拒绝。内部探针逐图核对局部与返回值、调用边和帧图
计费，无所属映像的签名读取函数仍须拒绝。两个等宽反例由探针直接
绑定，须在目标签名投射处拒绝。见 records-frames.txt。

显式声明只在已闭合用户泛型静态方法中投射。上组使用两个 Int32 元素。
下组另核对 Int64，使用同一套有序元素识别。值元组有单独的 tuple_frames
夹具。键值对不支持嵌套、装箱或传址。

键值对的字段顺序与 Int64 高位

复用上文 VIA_BASE 的两份叶库和替换后的 Relay。执行 FrameBridge.dll
时传 wide-pairs。微软参考见 via-base-wide.txt 与 via-strict-wide.txt。
LongKey、LongValue、LongBoth 分别将 KeyValuePair<long,int>、
KeyValuePair<int,long> 和 KeyValuePair<long,long> 经同一个 Shift<T>.Same
传到继承声明及 Finish，再沿三帧返回。每个 Int64 都使用高低两部分，
避免只比较截断后的 Int32。Ordered 同时传入相反字段顺序的两个值，
通过 Move<U>、Mirror<U> 调用两份叶库相反的分支，再由 Back<U>
按另一字段顺序返回。严格叶库增加约束后，
Same 的重复槽仍合法，Ordered 在 .NET 得到 VerificationException。

WrittenLong 使用相同的 RecordPipe<K,A>.Route<B,V> 和 Finish<B,K>，
依次携带三组长整型字段。显式声明的两个槽在每一跳须保留字段顺序。
另在 .NET 验证 UInt64 值和以 Int64 为底层的顶层枚举键可以合法执行。
它们的整数宽度都不能充当当前支持的 Int64 身份。

公开消费者使用 --wide-pairs，随后依次传入 via-base 下的 FrameBridge、
FrameRelay、FrameLeaf、FrameMirror，实际 System.Runtime 和
System.Private.CoreLib，再传入 via-strict 下的 FrameLeaf。见
wide-native.txt。两组各用一次新的运行时上下文，先执行泛型转发。
严格 Ordered 在 Shift.Move 的 0x06000006 IL_0004 拒绝。WrittenLong
先在缺少全部及任一框架库时拒绝，补齐后重用原句柄，最后重试 LongKey。
共计 110 次成功单次、11 次成功批量和 10 次拒绝，失败须保留输出哨兵，
批量首错在第零行。两组依次调换框架注册顺序。

内部 --inherited-transfer 和 --hierarchy 所见均为十三个转发闭合。
前者逐图核对三帧，后者逐图核对两帧。另检查同一 MethodDef 和相同
TypeRef 上的字段反序、同令牌不同映像均不能交换调用目标和帧图。
--records 在上组基础上增加三个正例及两个反例，共五个成功入口、
九帧，四个拒绝。
所有新增承载方式均沿用原有值槽尺寸，未扩大集合、数组、格式化、
Deconstruct 或工厂方法支持范围。此处验证用户方法的 IL 执行。
键值对构造与读取未作为微软框架原版方法体的执行证据。
