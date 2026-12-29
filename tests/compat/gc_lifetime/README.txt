TASK-035 GC 生命周期内核验证

字符串固定设计
按真实 .NET 10 动态 new string(char[]) 核对可达性。堆中用单独类别持有
不可变的 UTF-16 小端副本和额外一个零码元。逻辑长度不含结尾零，读取
不得越过逻辑长度。pinned_bytes 给出含结尾零的只读存储字节数。禁止用
普通字段或数组写入接口修改字符串。不对非空动态串做驻留，同内容的两次
构造是不同对象。空串按堆延迟建立常驻实例，区别于 null 句柄和空字符数组。
每轮核对原始字节、地址稳定性、同值身份、弱引用、换绑和最终回收。

原始元素数组设计
统一 i32[] 及其余原始元素数组的堆表示。按确切元素类别和本机宽度决定
1、2、4、8 字节存储，访问按元素下标进行，传递无符号原始位。旧 i32[]
入口继续用字节偏移，仅接受原来的对象与 i32[]，不将其他类型按 i32 重解释。
数组内容没有托管引用，标记不扫描数值位。数组中仅原始元素数组可以固定。
针对零长度数组，在非移动对象内保留独立对齐的地址标记，与空目标
的零地址区分。有效字节数仍为 0，不允许对标记进行读写或取得内部引用。
核对 .NET 10 的原始存储、跨回收稳定性、不同空数组地址、换绑和最后一个
固定根释放后的弱引用。含引用的数组即使为空也拒绝固定。

可变句柄设计
沿用 retain 和 retain_dependent 对非空根的要求。另设受控句柄分配入口，
以便区分已分配但没有目标、尚未分配和已释放。GCHandle 的强、短弱、长弱、
固定四种目标可换绑或清空。更新强根或固定根先完成校验，再经增量屏障替换，
弱根更新不标记目标。内部静态根和异常根不开放换绑。固定支持原始元素数组、
不可变字符串或空目标。只读借用在成功换绑、释放或销毁堆时结束。空固定
句柄返回空指针和零长度。

依赖句柄允许替换从对象。只在主对象已标记时更新增量标记，另记代际屏障。
主对象只允许清空，清空同时从所属对象摘链。无主对象时写入从对象仍成功，
读取两端均为空，不得因此延长从对象寿命。保留原有证据入口，另用 .NET 10
GCHandle 和 DependentHandle 实际操作核对生命周期与错误决策。

分代与终结交互设计
实测 Microsoft.NETCore.App 10.0.10 在同一可终结对象上重复重新登记时保留
多次调用。原内核以布尔值表示登记，丢失后续调用。改用每对象登记与已排队
次数，队列仍按每对象一个节点维护。抑制标志只消费一次，连续抑制幂等。
一个任务执行期间新登记的次数留待后续不可达时处理，不马上递归执行。
跨代场景核对终结次数、代次、短弱、长弱、复活根和依赖边。另用精确根
在增量标记中插入、移除与复制引用，再用局部收集验证代际屏障仍然有效。
原参考程序集与原生入口继续保留。独立的 interactions 入口核对新增序列。

分代实验设计
依照 ADR-0006 保留默认全量回收与增量对照，增加独立显式请求 0、1、2 的
非移动分代实验。每次请求仅回收不高于指定代的对象。老对象本轮保活，只有经
代际写屏障记录的老对象需要扫描字段。数组批复制、实例字段和依赖句柄共享屏障。
存活的小对象每次被收集时最多晋升一代。普通增量收集在完成时才计数与晋升。
先跑真实 .NET 10 的 GC.GetGeneration、GC.Collect 和 GC.CollectionCount，
再比对小对象、旧代父对象写入、断开引用、负代次及超大代次。

调用约定
Heap::get_generation 返回单个存活对象的代次。Heap::collect_generation(g)
将大于 2 的请求按 2 处理。Heap::collection_count(g) 统计覆盖该代的完成次数，
g 大于 2 时返回零。计数为内核的无符号 64 位累计值。负数、空或过期引用等
无效输入返回 false，输出区保留。受调度器控制的堆必须在所有线程已暂停后传入
当次外部根快照。增量进行中拒绝局部收集，显式全量可以取消先前标记。

代际屏障仅记录可能指向年轻代的老对象，下次扫描按当前字段和依赖边刷新。
覆盖旧引用或晋升后标志可能保守多留一轮，不会因此保留已经移除的引用。
每轮仍要遍历全部对象元数据，不承诺暂停、吞吐或内存改善。未实现自动分代
策略、压缩移动、独立的大对象堆、固定对象堆、分代通知或自适应升级。
仅验证本文件小对象序列，不能将平台的分代策略或其他 GC 模式视为等价。

范围和设计
在单执行权、非移动堆上，VM 通过 register_finalizer 传入已经绑定的非零方法标识。
全量和增量最后一次暂停共享以下顺序。先追踪普通根，再清理短弱引用。所有本轮
不可达的待终结实例一起入队，完成它们的传递闭包后清理长弱引用并清扫。入队
使用登记时已有的记录，收集器不调用宿主。终结图超过工作链预算时转全量重扫。

终结执行权
VM 在收集之外用 FinalizerScope 领取一个任务，任务作用域内不能嵌套领取。
队中和执行中的实例保活完整对象图。离开作用域或 C++ 异常展开时确认本次已执行。
只有显式重新登记才能产生额外任务。抑制尚未执行的终结会撤销一个任务，
不会中断已经执行的任务。已有多次登记时，pending_finalizers 按待执行的
次数计数。相同对象的多次调用只占一个队列节点。先耗尽当前批次，再等待
后续收集判断新登记的对象是否不可达。复活需要发布独立强根。短弱引用一旦
清空不因复活自动恢复。
收集器不指定多个终结任务的先后。关闭前由 VM 负责显式排空。堆寿命须长于任务。

句柄
RootKind::Weak 是短弱根，WeakTrackResurrection 是长弱根。读取弱根后如要跨越
安全点，需显式发布强根。Pinned 允许原始元素数组和字符串。pinned_bytes 返回内部只读借用，
更换目标、解除句柄或销毁堆时结束。依赖句柄按主对象串起条件边。主对象标记后次对象
保活，未标记的主对象死亡时清空两个编号。依赖句柄要另行释放。

证据边界
微软参考程序使用真实 .NET 10 终结、GC.Collect 和 WaitForPendingFinalizers，
独立原生程序调用 GC 接口并模拟 VM 消费已排队任务。逐步核对次数、长短弱引用
状态及子对象值，另验非法调用和压力收集。原生验证不执行参考程序集，不代表
通用 Finalize 方法调度、真实终结线程、SafeHandle、IDisposable 或分代通知。

复验
Windows x64 Developer PowerShell，仓库根运行以下命令。输出目录须独立。

    $root = (Get-Location).Path
    $dir = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("nclr-lifetime-" + [guid]::NewGuid()))
    Push-Location $dir
    try {
        cl /utf-8 /EHsc /std:c++17 /W4 /WX "/I$root\src" "$root\src\gc\heap.cpp" "$root\tests\compat\gc_lifetime\lifetime_test.cpp" /O2 /DNDEBUG /Fe:lifetime.exe
        if ($LASTEXITCODE) { throw "compile failed" }
        cl /utf-8 /EHsc /std:c++17 /W4 /WX /O2 /DNDEBUG "/I$root\src" heap.obj "$root\tests\compat\gc_lifetime\handle_targets.cpp" /Fe:targets.exe
        if ($LASTEXITCODE) { throw "compile failed" }
        cl /utf-8 /EHsc /std:c++17 /W4 /WX /O2 /DNDEBUG "/I$root\src" heap.obj "$root\tests\compat\gc_lifetime\primitive_pins.cpp" /Fe:pins.exe
        if ($LASTEXITCODE) { throw "compile failed" }
        cl /utf-8 /EHsc /std:c++17 /W4 /WX /O2 /DNDEBUG "/I$root\src" heap.obj "$root\tests\compat\gc_lifetime\string_pins.cpp" /Fe:string_pins.exe
        if ($LASTEXITCODE) { throw "compile failed" }
    } finally { Pop-Location }
    python -B tests/compat/gc_lifetime/verify.py --native "$dir/lifetime.exe"
    python -B tests/compat/gc_lifetime/verify_interactions.py --native "$dir/lifetime.exe"
    python -B tests/compat/gc_lifetime/verify_targets.py --native "$dir/targets.exe"
    python -B tests/compat/gc_lifetime/verify_primitive_pins.py --native "$dir/pins.exe"
    python -B tests/compat/gc_lifetime/verify_string_pins.py --native "$dir/string_pins.exe"

CMake 目标 gc_lifetime_test 与 CTest managed_gc_lifetime 归 NOVACLR_COMPAT_TESTS。
2026-12-18 作者自检，MSVC x64 19.44.35229，优化版与 /Od /MDd 调试版均退出 0。
SDK 10.0.403、Microsoft.NETCore.App 10.0.10。初版生命周期 Reference.dll
SHA-256 为 14cb84bdc51d0ade2adb553da0a6cbb1746bd2602d1f5722f4f0b970bfd517c9。
五个场景分别观察四轮。输出列为场景、轮次、终结次数、读值累计、短弱、长弱、
复活强根。另四行对应固定、释放和依赖链保活与回收。全量与增量各 24 行相符。
原生负例包括一字节回退、重复释放、错堆、排队后抑制、嵌套领取与异常退出。
原 heap_test、thread_roots_test 和 typed_storage_test 单独优化编译复跑通过。
增加 Generations.cs 后两个独立目录构建的 Reference.dll SHA-256 均为
8400568b554cac95a45adb2cb705eec2999479e0a11d9eb96e5893605df7acdc。
同一验证命令以 generations 参数另起进程。微软参考使用真实 GetGeneration、
CollectionCount、Collect 与 WeakReference。内核只验证数值和拒绝决策，脚本
另行核对微软的异常类型。尚未验证托管 System.GC 方法绑定、IL 或异常分派。
本次 /O2 /DNDEBUG 和 /Od /MDd 均匹配 16 条数值记录和 3 条拒绝决策，原有
生命周期的两组各 24 行也相符。初始对象为 0 代，连续请求 0、0、1 后依次为
1、1、2 代。2 代父对象写入的 0 代子数组依次晋升到 1、2 代，解除引用后请求
0、1 时仍可观察到，收集 2 后弱引用清空。超过 2 的请求对三个计数各增加一次。
原生随机图另以种子 35027、80 槽、120 轮验证。独立遍历所有旧代边，对照每个
槽的存活状态与晋升。覆盖批量复制、依赖边、排队和执行中的终结、错堆、缺少
暂停和增量中拒绝局部收集。上述三项既有优化版回归在分代改动后再次通过。
未进行独立接手抽验。失败时保留脚本报告的参考目录，按首个不同行定位。

交互复验
新增 CTest managed_gc_interactions，以 verify_interactions.py 在独立目录开启
GC_INTERACTIONS 构建 Interactions.cs，不改变既有 Reference.dll 或输出行数。
七组依次为重复登记、重复抑制、执行中重新登记两次、复活并重新登记、
抑制剩余排队任务、抑制后恢复当前批次，以及保留当前批次并登记下批次。
每组依次请求 0、0、1、1、2、2 代。列顺序为组号、请求代次、终结次数、
目标代次（消亡为 -1）、主对象短弱与长弱、从对象短弱与长弱、依赖句柄主从
两端、复活强根。interactions-incremental 只将第 2 代请求改为增量全堆收集。
参考程序使用同步等待终结的 .NET 10.0.10，内核在每次请求后显式排空队列。
重复登记两次的首轮终结次数实测为 3，先重复登记后连续抑制两次则为 2。
首次执行内部重新登记两次时，0 代请求后共执行 1 次，1 代请求后累计 3 次。
没有据此推定并发调度顺序、其他平台的晋升策略或未测试的抑制时机。

作者自检使用上述 Windows x64 环境，交互参考程序集 SHA-256 为
5698cb928f6fa44ab43f76cd8515ea58bb99e5d056714cd3cada4631bc8b7bf8。
/O2 /DNDEBUG 和 /Od /MDd /D_DEBUG 两种模式各匹配 42 行。
原有两组各 24 行与分代 19 行仍通过，原摘要
保持 8400568b 开头。额外无输出断言覆盖已扫描的老对象批复制新引用、下一次
局部收集、删除边后的重扫、终结执行期间复活及写入、解除强根、1 字节回退。
独立编译 heap_test、thread_roots_test 与 typed_storage_test 优化版均退出 0。

换绑复验
gc_targets_test 和 CTest managed_gc_targets 只增加独立入口。verify_targets.py 在
临时目录内单独编译开启 GC_TARGETS 的 HandleTargets.cs。使用真实 GCHandle、
WeakReference、DependentHandle、GC.Collect 和 WaitForPendingFinalizers。
32 项观测包括四类句柄的空目标、首次赋值、替换、清空、固定地址读取的两个
数值、复用长短弱句柄后两轮终结以及依赖边变化。另有 8 项拒绝决策，先检查
微软异常类型，再比对内核 false。原生端未执行托管程序集或异常分派。

使用 allocate_handle 和 set_handle_target 操作普通、固定、短弱和长弱句柄。
通过 allocate_dependent_handle 分配可空依赖句柄。set_dependent_target
仅接受 0，set_dependent_value 允许赋值或清空。resolve 与 resolve_dependent
返回 true 且目标为 0 表示仍持有有效的空句柄。所有操作均要求独占执行权。
额外的原生断言覆盖错堆、过期对象、内部根禁止换绑、代际屏障、已标记根换绑
后的重扫和清空主对象后的从对象回收。不支持任意对象固定或导出跨 ABI 指针。

作者自检在独立临时目录中仅将 src/gc/heap.cpp 编为静态库，加入本目录的
CMakeLists.txt。使用 MSVC x64 19.44.35229、Ninja Release、/W4 /WX、
cmake --build build -j1 与 ctest --test-dir build -j1 --output-on-failure -V。
三项均通过。原有生命周期、分代及交互测试保持原协议。换绑新测试的全量
与增量各核对 32 项数值和 8 项拒绝决策。SDK 10.0.403，运行时 10.0.10，
HandleTargets 参考程序集 SHA-256 为
e6e9a366725d5671f613b28267f6408ea6fccee720c3dfeaf621098739375da8。
本次只验证单模块，未执行整库链接、托管绑定或其他平台复验。

原始元素数组复验
独立目标 gc_primitive_pins_test 和 CTest managed_gc_primitive_pins。通过
allocate_primitive_array 指定 PrimitiveElement 和元素个数，数组负载沿用
64 MiB 上限。primitive_array_length、read_primitive_bits 和 write_primitive_bits
均要求元素类别匹配。原始位用 uint64_t 零扩展，调用方提供目标宽度内的位，
Boolean 写入只接受 0 和 1。IntPtr 与 UIntPtr 按当前构建的本机宽度处理。
地址只由 pinned_bytes 作为内部只读借用提供，不能作为公共句柄跨 ABI 传递。

PrimitivePins.cs 单独定义 GC_PRIMITIVE_PINS 编译，按下列顺序使用真实
GCHandle.Alloc、AddrOfPinnedObject、Marshal.Copy、WeakReference 和 GC.Collect。
Boolean、Byte、SByte、Char、Int16、UInt16、Int32、UInt32、Int64、UInt64、
Single、Double、IntPtr、UIntPtr 各有三元素及零元素两种输入。每个数组持有
两个固定根，收集第 0 代后释放一个，再做全量收集。首行核对编号、字节数、
弱根是否有效、地址非空、地址未变化、独立数组地址不同及完整字节。只对
正长度数组读取字节。第二行核对最后一个固定根换绑后的新旧对象存活及读值，
第三行核对释放后新对象是否回收。内核另以增量全堆收集重复相同步骤。

微软端空和非空 object[] 均产生 ArgumentException，参数名 value，内核核对
分配被拒绝。另验超限长度、错类型和过期对象、拒绝在空数组上取得内部引用、
旧 i32[] 接口互通、整数内容不作为托管根以及对象表扩容后地址稳定。未覆盖
引用字段结构体、任意用户结构体、字符串、多维数组、固定对象堆和托管分派。

作者自检用 Windows x64 MSVC 19.44.35229、Ninja Release、C++17 /W4 /WX、
Python 3.14.6、SDK 10.0.403 与 Microsoft.NETCore.App 10.0.10。独立临时
CMake 项目只构建 heap.cpp、tests/gc/heap_test.cpp 及本目录测试，构建和
CTest 均用 -j1，5/5 通过。全量和增量各匹配 84 项观测与 2 项拒绝决策。
未进行本轮 Wasm32 和整库联验。PrimitivePins 参考程序集 SHA-256 为
8df20999b22295c9fe7533e4ebd5960bbf3463135c7b2e6aa689511cf8c69b0b。

字符串固定复验
gc_string_pins_test 和 CTest managed_gc_string_pins 使用独立程序集。
Heap::allocate_string 接受显式长度的 std::u16string_view，string_length 和
read_string_unit 按 UTF-16 码元索引。沿用 64 MiB 上限，包含末尾的零码元。
嵌入零、结尾零和未配对代理项原样保存。空串的固定地址非零，存储为两个
零字节。空目标句柄则返回零地址和零长度。借用在成功换绑或释放后结束。
当前实测 .NET 10.0.10 的 string.Empty 为冻结对象，GC.GetGeneration 返回
Int32.MaxValue。内核只对常驻空串返回此值，收集代次上限仍为 2。堆一旦
创建空串，此实例计入 live_count 并保留到堆销毁。

StringPins.cs 使用 GC_STRING_PINS 单独编译，构造空、嵌入零、代理项对、
单个高代理项、单个低代理项、单个零码元、中文并以两个零码元结束这七组输入。
每组各四行，依次比较长度、初始代次和身份，固定地址关系与全部字节，
换绑后的新旧弱引用与新值，清空后的弱引用和地址。原生端另测构造输入
改动、写入拒绝、错堆、过期对象、引用字段与内部引用单独保活、增量期间
创建空串及换绑、1 字节回退和压力收集。此处只涉及 GC 内部的字符串负载。
src/vm/text/string.cpp 的私有 i32[] 仍由其自身管理，尚未接入本组件。
没有实现通用驻留池、冻结堆、托管方法分派或原生可写的字符串指针。

作者自检环境与上一组相同。独立 CMake/Ninja Release 只构建 heap.cpp、
已有 heap_test 及本目录测试，构建和 CTest 均用 -j1，6/6 通过。全量和
增量各 28 项观测与 .NET 10.0.10 相符，之前五项回归保持通过。未做整库
或 Wasm32 复验。StringPins 参考程序集 SHA-256 为
f95edf2d4e67e0e457e16a9b83b5c26415f5c126b146927831d9d3412a82f7ac。

2026-12-18 Wasm32 GC 复验

从仓库根使用新目录运行
    python -B tests/gc/wasm.py "$work/gc-wasm" --packs "$env:ProgramFiles/dotnet/packs" --pins

Windows x64、Emscripten 3.1.56、SDK 10.0.403、Node v26.13.0。
每档均重新编译 heap.cpp、四字节槽和基础堆测试，另对照两组固定测试。
Microsoft.NETCore.App 10.0.10 在 x64 上生成实际观察值。Wasm32 的两个
非空本机宽度向量按 32 位小端独立计算长度和载荷，其余观察保留原值。
完整和增量模式各有 84 行数组观察、2 项拒绝和 28 行字符串观察。
该项仅验证 GC 组件，未调用浏览器或托管线程。两档都返回零。

    primitive_pins-O0  1bd49676127a8175ea66ea3915ffecee0f3150e214407d370bdd9b58584c236b
    primitive_pins-O2  b259092e4ed24a53575a2f4f8dea2d7e67b2128fe859cfecef5eda8f1c15e98c
    string_pins-O0     9940e99c5b15c074bbbe0f753ee4e05dd5c87d62063a07e67694f964508393d0
    string_pins-O2     f312f4347b538c7f4576ec7acf05eae68043ff28e0f1f056a1618528cffb1c0c

2026-12-18 混合字段区间复制与内部引用保活

TASK-026、TASK-027 与 TASK-035 共享的堆内原语 Heap::copy_fields 只接受
普通对象。调用者负责值类型身份，堆校验对象归属、范围、完整引用槽和
相对引用布局。零长度可指向末尾。非空区间禁止切开引用槽。所有校验在
首次写屏障之前完成，随后基于覆盖前的两个区间登记每条引用边，最后用
memmove 一次复制数据。该过程不分配内存，不进入收集。借用只到返回为止。
本试验移动字段内容，堆本身保持非移动，未增加公开 ABI。

配置 BUILD_TESTING=ON 和 NOVACLR_COMPAT_TESTS=ON 后可构建
gc_field_copies_test 并用 ctest -R managed_gc_field_copies -V 复跑。
在 x64 开发 PowerShell 的仓库根也可独立编译。以下命令中 $d 指向新建
的临时输出目录。单独启动测试用 PowerShell，最后两行会改变该会话的环境。

    cl /nologo /std:c++17 /EHsc /W4 /WX /permissive- /utf-8 /O2 /MP1 /Isrc src/gc/heap.cpp tests/compat/gc_lifetime/field_copies.cpp "/Fo$d/" "/Fe$d/field_copies.exe"
    $env:Platform='AnyCPU'; $env:LIB=''
    python -B tests/compat/gc_lifetime/verify_field_copies.py --native "$d/field_copies.exe"

FieldCopies.cs 生成五个值元素，每个元素含两个各自成环的节点引用和
一个整数。Span<T>.CopyTo 遍历长度 0 至 5 的全部 91 对合法源和目标，
含首尾、双向重叠、自复制、空区间和不相交区间。第一次强制收集时用内部
引用访问元素，比较字段与十个弱引用。离开调用帧后再次收集，十个节点
均应释放。原生端只用 Frame::set_byref 保留所属对象，分别在全量、增量
已扫描后、1 字节预算回退三种模式复跑，帧退出后统一全量收集。

原生附加断言包括跨对象不同起始偏移、两次分代收集保留新对象、标记后
空槽写入不依赖重扫、压力分配期间的唯一内部根、拒绝错堆与过期引用、
引用布局错位、拆分槽位、数组负载和区间溢出。拒绝后检查目标和屏障计数。
未验证通用值类型的托管调用、Wasm32 和真实 AOT 根帧的组合。

作者自检基于 3b234c8 加工作区改动，Windows x64、MSVC 19.44.35229、
Python 3.14.6、SDK 10.0.403 与 Microsoft.NETCore.App 10.0.14。
独立 CMake/Ninja Release 项目只构建 heap.cpp、tests/gc/heap_test.cpp
与本目录目标，串行 CTest 基线 6/6，更新后 7/7。另用上述 cl 命令直编复跑。
每种模式的 182 行观测与微软参照一致。FieldCopies 参照程序集 SHA-256 为
5e56e253b002cc0566c4f60c513ec0e499a9e9de4aeb87d6d4006cb829ee5593。

显式根快照和终结队列

TASK-027、TASK-035 的 check_snapshot_finalizers 复用 gc_lifetime_test，无额外
测试开关。对象发布时由 VM 绑定非零终结方法并调用 register_finalizer。
对象索引不拥有强根。每次暂停传入当次有效的局部量、参数、临时值、
内部引用所属对象和静态引用集合。队列和正在执行的接收者由堆自动跟踪。
用 FinalizerScope 在收集之外逐个领取，object() 返回零即停止，避免在
终结方法嵌套等待时根据 pending_finalizers 反复尝试领取。

构造互相引用且共享一个整数数组的两个实例，只保留短弱和长弱句柄。
分别用全量、增量切换快照和增量超预算回退，核对以下原生断言。
重复根、空槽不影响存活。外堆、已过期和未暂停的快照被拒绝且不改变
待执行数。切换根集合后两个实例均入队，领取次序任意，每个方法标识
必须与接收者匹配。嵌套收集保留共享负载，嵌套领取失败。第一种类型
重新登记自己并发布另一对象作为复活静态根。断开最后一条返回引用后
该实例再次入队，仅运行一次。清空快照后全堆存活数和长弱目标均为零。

同一 x64 隔离项目运行 cmake --build "$b" --target gc_lifetime_test -j 1，
再运行 ctest --test-dir "$b" -R "managed_gc_lifetime|managed_gc_interactions" --output-on-failure -j 1。
两项通过，既有 .NET 对照输出保持不变。本节新增断言只验证原生堆调用
协议，托管栈的根提取和真实终结方法的执行需要另外通过 typed 宿主验证。
