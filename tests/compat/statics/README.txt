TASK-027 · 静态整数、类型初始化与字段地址

当前的 CTest 项 compat_statics 还会通过 --limits 传入内部 initializer_limits.cpp 可执行文件。
同一个 Statics.dll 先由 C11 消费者核对两条微软参照，再用内部状态预填节点或文本预算。
Cycle.Cause(0) 调入外层和内层初始化器后，失败缓存超限应返回状态 7。每项预算连续调用
三次，ReadOrder 必须始终返回 34，两个初始化状态都记为失败，计费不增长。
旧行为会在重试时得到 343、3433。内部测试不变更 C ABI，不能用它代替普通宿主差分。
加入 Cascade 之前，Windows x64 Release 复验为 4 次重放、280 次调用、404 行和 40 个预期异常，另有 6 次预算拒绝。
Cycle.Pair 先读字段，再从静态方法触发初始化失败。比较两次捕获的异常对象、相互的
InnerException 和 GetBaseException() 引用。微软参照对 0 到 5 依次返回 9、10、12、9、
10、0。Outer 和 Holder.Inner 首次失败后，改变除数再按正序和逆序访问。Sibling 依赖
同一个 Outer，Twin 独立抛出同类异常。读取 Cycle.Order 检查失败后没有重复初始化。
C11 宿主还检查重复创建与销毁、上下文重建后新旧映像和方法句柄混用的拒绝、失败输出
保留与新上下文读写隔离。
Cascade 检查 Recover → Top → Middle → Bottom → Recover 循环。Bottom 先读到
Recover 的中间值 37，再除零。Recover 捕获错误后完成，最终值 42，顺序及中间值
合并为 123437。除数改为 1 后，Top、Middle、Bottom 的失败必须保留。Relay 只重抛
Bottom 捕获到的内部异常。它与原失败不共享外层包装对象，但必须共享原始根异常。
Compare(0..4) 的微软结果依次为 9、42、28、56、40。正反两条轨迹用不同顺序触发
Relay，再在新调用中先后还原两条异常链。顺序及中间值必须为 1234537，Recover
可继续更新至 43。加入 Snapshot 前四次重放合计 312 次调用、460 行和 40 次未捕获异常。

Snapshot 在不同调用中重复访问七个初始化失败的类型。RangeFault<int>、RangeFault<long>
和 RangeFault<char> 分别保留首次装箱的 -71、46 和 31。更改输入和切换首次访问顺序
不得使它们重试或互相覆盖。TextFault 检查字符串 Ω🦢。BoxFault 中四个异常依次保存
同一装箱对象的两个引用、独立的同值对象和 null。清空静态引用并显式 GC 后继续读取。
GroupFault 使用四个成员，其中两个是同一个嵌套聚合异常，另两个消息相同但对象不同。
核对 InnerException、GetBaseException、Flatten 后的消息、顺序与重复引用。GroupRelay
只重抛末成员，在两个方向核对其身份。原行为在重放时丢掉 ActualValue 和所有聚合成员。
加入 MetadataState 之前，四次重放共 380 次调用、568 行、40 次未捕获异常。未覆盖任意用户对象的异常载荷。

内部预算测试按根和每个成员槽计费，普通 InnerException 与首成员重合时只计一次。
GroupFault 的四个不同对象共占六个节点额度。消息按不同对象保存，包括聚合异常的
原始消息，单位为 UTF-16 码元，异常种类按标识字节数计算。三个独立状态分别检查
刚好足够、少一个节点、少一个文本单位，各调用三次，后两组均须拒绝且计费不增加。
七个类型的测试只证明这些夹具的行为，不能推断完整运行时或跨线程初始化已通过。
MetadataState 对比初始化失败后可修改的属性。OuterFault<T> 的静态构造器读取
LeafFault<T>，后者抛出带内部异常的 InvalidOperationException。T 取 int 和 long，
两条参照先后次序相反。读取根异常上已有的 Data、Source 和 HelpLink，再修改根异常
和两层 TypeInitializationException。跨批次验证两个引用仍指向同一装箱值，整型键
与字符串键都可读。Divide 输入 3、0、99，每行先修改计数再除法。第二行在 IL_0007
除零时整批输出必须保持调用前的哨兵值，计数只保留前两行的写入。显式 GC 后从
LeafFault 的独立入口读取，两个闭合类型各自保持 102 和 200。最后删除或清空属性并
复读，四个构造器均只执行一次。加入 Journal 之前四次 C11 重放共 420 次调用、652 行、44 次预期异常。

内部 mutable_limits 在独立状态中核对写入、替换、清除以及节点或文本预算耗尽。
可变字段由同一异常对象的所有快照共享，按 Data 条目数和文本长度计费。重复观察
不追加额度，清除后释放相应计费。若初始化器在更新另一个缓存异常时耗尽预算，
MetadataPressure 的前置写入也不得重复。此处没有覆盖并发初始化、任意异常成员、
自引用字典或依赖调用内临时对象的 Data 载荷。

Journal 对比 Exception.Data 的异常键和值。JournalFault<int>、JournalFault<long>
各自创建同消息的两个独立异常。一个是 InnerException，另一个只能通过 Data 访问。
通过异常本身作键、子异常回指父对象、自引用和两个类型初始化异常的相互引用来核对
身份。显式 GC 后正反读取两个闭合类型，Journal.Follow(1) 和 Follow(-1) 应得 49 和
51。JournalRelay 只重抛经由 Data 访问的异常。在先访问和后访问 JournalRelay 两种
顺序中，Journal.Relay 都应得 11。单侧解除引用后检查另一侧，重新连接，再双侧解除。
Journal.Attach 在失败被捕获后才创建带内部异常的新对象。用它作为字典值和键，令它
回指包装异常，跨调用读取应得 17。移除两项后再读应得 0。两个泛型构造器共执行两次。
加入异常图回收测试之前，四次 C11 重放共 496 次调用、788 行、44 次预期异常。

内部 link_limits 单独核对首次捕获、写入和解除引用。Data 条目、异常键和异常值分别
计费。仅通过字典发现的异常节点也占用不可变快照额度。连接和解除两个包装对象三次
不得累积条目或文本。捕获额度不足时连续拒绝三次，不重跑初始化器。连接额度不足时
不发布新引用。后加的异常图超额时连续拒绝三次，旧属性、节点和文本计费都应保持原值。
删除字典项立即归还该项和关联引用的额度。同一调用仍可从局部变量读回对象或重新挂接。
正常返回后，按全部失败类型的可达关系回收失去最后一个引用的节点、文本和托管根。
异常退出保留当前诊断所需对象，下一次调用开始时再处理。原始初始化失败仍按映像缓存。

Journal.Lifetime 在两个别名指向父异常时移除其中一个，再临时移除最后一个引用、触发
GC 并挂回。单独保留子异常时，Journal.Drain 应只观察到父节点的 JournalWatch 执行
终结器，累计 1。移除剩余引用后应为 11。第二轮在子节点仍存活时重用空槽，再通过
Journal.Divide 的首行在 IL_0007 除零，确认未执行后续行，收集后累计为 22。
Journal.Fork 核对两个父节点共用子异常，删除一支后检查另一支的身份，再将引用改写
为 null 并删除键。Journal.Drop 移除两个闭合类型中原有的字典引用。只有 int 的异常曾被
JournalRelay 单独重抛，所以累计应为 122，Journal.Survives 仍能读取权重 1000。
加入 Startup 前四次 C11 重放共 564 次调用、904 行、48 次预期异常。

Startup 对比普通静态方法、静态字段和 RuntimeHelpers.RunClassConstructor 三条触发路径。
LazyParent<T> 具有 BeforeFieldInit，调用 Pure 不触发初始化。EagerChild<T> 初始化时
再次显式请求同一个闭合类型，应读到正在执行的状态。两条轨迹最终顺序都是 231123。
FaultedStart<int> 在第一次显式请求时除零。之后的字段读取和显式请求应共享缓存的
TypeInitializationException，FaultedStart<long> 仍可成功初始化。LazyFault<int>
的静态字段初始化失败后，普通方法仍可运行。InvokeOn<T>.Ensure<U> 在两个实例中
读取相同的 TypeSpec，把 !0 与 !!0 分别替换为所属类型和方法的实参。正反顺序读取
PairStart<int, long> 和 PairStart<long, int> 时，各自的字段应保留首次初始化的序号。
Begin.Cycle 先写 Ring<T>.Value，再由 Peer<T> 显式重入 Ring<T>，应读到该轮中间值。
int 和 long 的构造器各两种，共执行四次。后续调用改变输入时仍应读取首次写入的值。
Begin.Inspect 仅读取元数据，不应为两个闭合类型准备可执行的构造器。Begin.Reflect
通过 typeof、GetElementType 和显式请求观察同一闭合身份，int 与 uint 各初始化一次。
Begin.Scope 和 Begin.Read 将 Red、Blue 两个空类以及 int[] 作为实参，先后以相反
顺序直接访问和通过泛型方法访问，既核对同一类型共享状态，也核对三者不会合并。
Begin.Indirect 仅通过向量与二维数组的元素类型请求 Ready<byte>，总次数从 5 升到 6。
Begin.Nominal 对比两种双实参排列。运行时类型身份应当不同，但 MetadataToken 都指向
原 TypeDef。Ready<Red> 与 Ready<int> 也应共用定义令牌。通过 Ready<T[]> 和
Ready<T>[] 的元素再次请求已有类型，再显式请求无初始化器的 Passive<int>，总次数
仍为 6。参照程序另从 Ensure 的 ldtoken 读取 TypeSpec，分别按两个作用域还原目标。
加入 WrappedState 前，两条轨迹分别在两份映像上运行，总计 640 次调用、1136 行、
48 次预期未捕获异常。
内部验证另外拒绝八种闭合绑定错误和两种数组维度互换，核对两个仅反射的类型没有
引入初始化方法。泛型初始化首次缓存耗尽时，连续三次应返回状态 7，确认没有重复写入。
未覆盖跨映像的泛型类型实参、任意嵌套泛型、并发初始化或通用反射。

WrappedState 在两条轨迹中交换 Envelope<int> 和 Envelope<long> 的首次请求顺序。
Signal<T> 分别抛出包装 Int64 与 UInt32 的 RuntimeWrappedException。Read<T> 捕获并
重抛，finally 仍须运行。经由 RunClassConstructor、静态字段和另一层初始化器重复
观察时，外层 InnerException 和直接捕获的内层异常必须相同。读取 WrappedException
应保留首次装箱类型与数值。独立的 Resume<T> 可以捕获失败并完成初始化，int 和 long
都返回 36，byte 返回 90。Count 应为 33893，确认成功、失败和恢复路径的执行次数。

PackageState 在移除原静态引用后强制 GC，检查用户对象与 int[] 仍能从包装器读取。
TransferFault<T> 仅重抛根异常，新包装与原包装应共享根和后续修改，末值为 13、-1198。
ChainState 把两个包装器和同一异常放进聚合异常，在异常 Data 回指第一个包装器。
WrappedException 必须指向共享成员，包装器自己的 InnerException 为空，两个闭合类型
的可变 Data 互相隔离。Late 在下一次调用中移除部分节点后，剩余的载荷仍应返回 71。

内部测试预留一个节点。内层失败刚好可缓存，外层连续三次返回状态 7，内层仍须保留
首个输入 37，计数为 11110。另核对带回指的图在 7 个节点时拒绝，8 个时通过。重复
挂接、删除、压缩、复读和释放八次，节点与文本用量都应回到初值。加入 Pulse 前，两条轨迹
各 177 次调用、320 行、12 次预期未捕获异常。四次重放共 708 次调用、1280 行、
48 次预期未捕获异常。范围限于同一映像，可持久化的装箱值、用户对象、int[] 及异常
引用。未覆盖任意帧局部值、跨程序集静态初始化和线程竞争。

Pulse<T> 的静态字段由 Start 初始化，Start 通过所属类型参数 !0 请求显式初始化。
FirstPulse 和 SecondPulse 在赋值期间交叉读取对方的静态字段，PulseState.Read
又经由方法参数 !!0 请求相同类型。先进入前者时记录 12156434，后者先进入时为
15123464。两次读取的中间值分别合成为 2207 和 1712，最终值均为 1222。
BrokenPulse 的初始化失败须沿两层异常还原。GoodPulse 仍可成功。ScopeCheck 仅
比较两种作用域产生的类型，不应运行构造器。

PulseNest 交换内外层首次访问的顺序。先触发 PulseLeaf<int> 再读
Pulse<PulseLeaf<long>> 时，两份最终值为 13 和 -12。交换进入顺序后为 18 和
-17。PulseSwap<T>.Read<U> 将相同的 !0 和 !!0 放到嵌套的类型实参中，核对直接
字段访问、类型句柄和反向实例的身份。范围限于同一映像内，内层为顶级、直接继承
Object 的普通泛型类，实参采用现有的单个基本类型标记。

ClockState 先调用带 BeforeFieldInit 的实例构造器，再分别用静态字段取址和
newobj 触发两个交叉读取的初始化器。字段优先时更新中的值为 0。对象优先时
RequiredNode<long> 的初始化失败应保留 DeferredNode<long> 的内层异常。改变除数
并重试仍应见到同一失败。RequiredNode<uint> 独立成功，最终计数 3362 对应三次
字段初始化、三次显式静态构造、六次延迟类实例构造及两次成功的精确类实例构造。
ClockArrays 分别在前后请求一维、二维、三维数组，元素的构造器和缓存失败都不
应传播到数组本身。

内部检查拒绝八种错误句柄绑定和四种错误嵌套实参。元数据查询不引入可执行的
初始化器。预算只剩一个节点时，内层失败仍可缓存，外层三次均须返回状态 7。
随后访问带 BeforeFieldInit 的实例构造器应成功，八次数组请求都不改变初始化
状态。加入 ArrayCross 前，两条参照各 203 次调用、378 行、12 次预期未捕获异常。四次宿主重放共
812 次调用、1512 行、48 次预期未捕获异常。未覆盖跨映像实参和多线程争用。

ArraySlot<T>.Touch<U> 在两次闭合时交换 T 和 U，先后请求 T[] 和 U[,] 的数组句柄。
两种实参分别是 RequiredNode<long> 和 DeferredNode<int>。数组请求与元素查询都
不应触发构造器。出现失败后，数组请求仍可执行，状态计数保持 3362。显式通过
GetElementType 取 T[] 或 U[,,] 的元素再请求初始化，应捕获与直接读字段相同的
异常。内部检查交换两个作用域的数组目标或去掉维度时，四项都须拒绝。两条参照
各 206 次调用、385 行、12 次预期未捕获异常。四轮共 824 次调用、1540 行、
48 次预期未捕获异常。

内部预算检查在同一状态的剩余额度内重复挂接和移除 16 次，节点和文本都应恢复。
link_lifetime 另测五轮分段释放、异常返回后的清理、共享子异常去重计费和重抛后的
保活。没有覆盖字典本身作为递归载荷、线程竞争、跨程序集类型解析或任意时刻的提前回收。

下文保留早期夹具及其独立计数。

独立 C# 14 Release 程序集只持久化普通 static int。Ledger 的计数器由
Counter 的显式静态构造器递增。先从另一类型读取计数器，再调用只做整数
运算的 Counter.Pure 或由另一类型调用它，检查首次调用前后的计数。
微软参照为两种首触发路径各启动一个进程。参照进程只生成结果和核对 IL。

同一组调用检查后缀自增、后续读取、跨批次保留和整数回绕。Divide 先写字段
再做除法。标量和批量异常均要求状态 6、输出保持原值、类型与原 IL 一致。
批量额外核对从 0 开始的首错行，后续读取必须包含出错行的写入，后面的行
不得执行。静态和实例字段分别两次取址传给同一 ref int 辅助方法，交替读写，
检查两个参数及字段本身是否指向同一存储。另测空接收者的 ldflda 异常。

Broken 的静态构造器先增加 Ledger.Failures，再读取另一类型的零值字段
执行整除。连续两次调用 Broken.Read，只有第一次实际运行该构造器。
微软参照由外层进程核对 TypeInitializationException、类型名及内部除零异常。
C11 两次均检查 System.TypeInitializationException 及最初的 .cctor 错误位置，
并在每次失败后从 Ledger 独立读取执行次数。最后回到 Counter 写入并读回。

C11 宿主只依赖公开 novaclr.h。在同一上下文加载同一 DLL 两次，各重放
一条轨迹。按 ABI v1 销毁上下文后再创建，逆序重放。两条路径在最后一次
写入时使用不同增量，以便复读旧映像时发现串写。此范围不含线程静态、静态引用、
跨线程初始化竞争或显式布局。不得据此宣布 TASK-027 全部通过。

复验使用 Python 3.11+、.NET 10 SDK 和 Windows x64 开发环境，从仓库根执行
  python -B tests/compat/statics/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_statics
  ctest --test-dir <build> -R "^compat_statics$" --output-on-failure -V
  python -B tests/compat/statics/verify.py --native <exe>
微软参照、C11 编译和运行库联测分别记录。撤回涉及本目录和上级测试注册。

2026-12-18 语料作者自检
  基线 3b234c8 及工作区新增语料。SDK 10.0.403、Microsoft .NET 10.0.14、
  C# 14 Release。direct 与 forward 两进程各 39 次调用、55 行输入。首错后
  3 行跳过，实际触发 52 行。7 次异常中有 3 次除零、2 次空引用和 2 次
  类型初始化异常。实际核对 Divide、Broken..cctor 的 div 均在 IL_0012，
  InstanceAlias 第一次取址在 IL_0014，另检查静态字段指令及间接读写。
  Statics.dll SHA-256 为
  5e47de2de3c4a66107a3eda6e5bdff7ebb3f96e09b20b4d28b7e0be1363f15ae。
  MSVC x64 19.44.35229 /std:c11 /W4 /WX /Zs 检查通过。
  首次联测在首个上下文内两份映像通过后，测试试图保留旧上下文并创建
  第二个上下文，触发 consumer.c 第 42 行 novaclr_create 成功断言失败。
  核对 ABI v1 单活动上下文约定后，改为先销毁再重建，保留两次加载复读。
  MSVC x64 /std:c11 /W4 /WX /O2 /DNDEBUG /MD 将修正的 consumer.c 单独
  链接 F:/nclr-build/compat-first/novaclr.lib，运行 verify.py --native，
  实测 NovaCLR C11 replays=4 calls=156 rows=220 errors=28 OK。rows 统计
  提交的参数行，含 12 行不可执行的后缀。另有 4 次映像隔离复读单独断言通过。
