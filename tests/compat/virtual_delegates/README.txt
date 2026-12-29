TASK-033  虚方法委托的公开宿主差分

设计和失败条件
1. 以 .NET 10 SDK / C# 14 构建独立 DLL。参照在微软运行时检查实际 IL，须存在 ldvirtftn、
   ldftn、Delegate.op_Equality、op_Inequality、Combine 和 Remove，否则拒绝将结果计入覆盖。
2. 以同一个 DLL 比较真实程序集内的虚调用和委托调用。检查相同签名但不同接收者、不同目标、
   重新绑定、列表顺序和重复订阅。闭包跨调用保留状态，不同闭包实例独立。
3. 多播中间监听器在写入可观察状态后触发异常。由宿主调用的托管代码捕获异常，
   返回状态区分前序监听器、故障前副作用和后续监听器是否运行。正常路径核对最后一次返回值。
4. 本机程序只用公开 C ABI，逐行比较数值和未捕获异常。失败必须保持结果槽，后续调用仍可执行。
   单元列表比较详见 ../typed_delegates。动态绑定和通用委托适配不在本测试的证明范围内。
5. 委托检查扩展从真实 C# 编译结果核对 MemberRef。Target 按最后一项的目标对象返回，
   静态方法返回 null。HasSingleTarget 检查调用项个数，重复同一目标仍计为多项。
   Equals(object) 检查等价重绑、异型、不同目标和空实参。闭包对照包括同一捕获环境中不同方法、
   同一方法的独立捕获环境、按输入动态订阅及解绑。空接收者必须报 NullReferenceException。
6. 用真实 Delegate.RemoveAll 调用检查最右重叠、独立多次命中、删除后新命中、未命中引用复用、
   空源及空模式、不同委托类型，以及大列表移除后残余项顺序和真实调用结果。
7. 调用列表副本按 System.Delegate[] 处理，禁止借用 Int32[] 行为。核对独立数组和单播身份，
   从数组读取后显式转换并调用，改写副本后组合，观察顺序和闭包共享。核对克隆对象引用和结构相等。
8. 用同一真实静态方法分别构造开放静态和首参绑定的扩展方法组，覆盖普通对象、派生对象与 null。
   通过签名区别空绑定和无绑定。另在循环嵌套帧内创建快照，分别经正常返回和异常退出，
   累计使用量超过单帧上限，检查外层快照仍可调用。

从仓库根的 x64 Developer PowerShell 复验
cmake -S . -B build/virtual-delegates -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
cmake --build build/virtual-delegates --target virtual_delegates compat_typed_delegates --parallel 1
ctest --test-dir build/virtual-delegates -R "^(virtual_delegates|compat_typed_delegates)$" -V

需要 Python 3、.NET 10 SDK 和 Microsoft.NETCore.App 10.0.10。verify.py 将同名 cs 和 csproj
分别复制到临时目录的 Fixture、Oracle 子目录。仅编译这些副本，避免两个项目互相包含源码。
Oracle 通过反射读取已编译的二十九个公开入口，按实际指令边界核对调用，并对每个方法运行八个输入。
输出逐行记录方法名、十进制输入、返回值或完整异常名。消费程序仅向 C ABI 传递 Fixture.dll，
同一上下文内调用 232 次。若不匹配，报告首个方法、输入及诊断，并非零退出。

判读示例
Virtual 经 Receiver 静态类型绑定。负数选择基类，其余选择覆盖。NullTarget(0) 绑定空接收者。
Compare 的八个正向条件对应低八位，两个反向条件对应更高位，额外验证不同委托类型相比较。
Remove 从 ABBAB 移除重新绑定的 AB，应余 ABB。首次匹配移除会得到 BAB，可从 Trace 区分。
Catch(0) 返回 -23。2 表示派生方法执行，3 表示除法前已写入，除法后与最后一个监听器不应写入。
Catch(1) 返回 234494，追踪字段为 2345，最后一次方法返回 -6。Propagate(0) 的异常不得被吞掉。
Closure 两次调用 Capture 创建不同接收者，委托移除后分别累加并暴露状态。
Inspect 返回 207，核对多播末项、静态末项、重复订阅和退回单播后的属性。
ObjectEquals 返回 3，只有同一对象上的等价重绑和相同顺序的列表相等。
CaptureTargets(0) 返回 817，共享捕获对象但方法不同，分别创建的同构闭包不共享对象。
Dynamic 按输入低三位交替追加闭包和虚方法，负数移除最后一个闭包，比较结果、轨迹及末项目标。
Empty 通过删除唯一项得到空委托，按符号分别访问 HasSingleTarget、Equals 或 Target，均须抛空引用。
RemoveOverlap 从 ABABA 删除所有 ABA，余 AB。RemoveCascade 核对 AABB 移除所有 AB 得到 null，
并验证空源、空模式、未命中与单项恢复的对象身份。RemoveRepeated 从两个 B 之间移除
256 至 2048 个 A，必须仍执行两个 B。RemoveMismatch 的不同委托类型必须报 ArgumentException。
Snapshot 读取两份数组并改写第一份，返回 30333。SnapshotDispatch 从 ABB 逆序取出并调用 BBA，
输入 0 时为 55217。ListRecombine 从含空项的数组组合多播，改动原数组不影响已组合的委托。
Cloned 检查单播、多播克隆的相等、原订阅对象、捕获环境及实际调用。ListBounds 覆盖负数、
上界和两端有效索引；ArrayMismatch 允许往 Delegate[] 写入不同委托类型，重组时须报错。
ArrayLengths 核对 null 数组、零长数组、全空数组及唯一非空项。NullSnapshot 核对空实例错误。
OpenStatic 使用开放静态委托显式传入接收者和整数，ClosedStatic 将派生对象预绑定至同一方法，
验证克隆、相等、组合和删除。NullStatic 闭合到 null 时仍须传入首参数。ObjectStatic 绑定到
object 首参。SnapshotScopes 的内层方法在正常和异常路径各退出 80 次，每次创建 4096 项的
快照。两种路径各累计使用 327680 项，均超过 262144 项的同时存活上限，最后仍须能调用外层项。

2026-12-18 初版七入口作者自检
3b234c8 加本轮工作区改动，Windows x64、MSVC 19.44、Ninja Release，Python 3.14.6、
.NET SDK 10.0.403、微软参照 10.0.10。初始独立构建因 value_layout.cpp 的 C4127 中止，
模块修复后复用主线 compat-first 目录的 virtual_delegates.exe 实测，未另建第二份本机库。
公开静态入口合计 10 处 ldvirtftn、6 处 ldftn、4 处 op_Equality、6 处 op_Inequality、
16 处 Combine、3 处 Remove。两次均完成 56 个调用，含两个未捕获异常，错误结果槽均未改变。
故意将 Catch(0) 的参照改为 -235，观察到实际值 -23，测试程序退出 1。
初版 DLL 跨路径摘要不同。关闭 Fixture 的调试制品并映射构建路径后，在两个新临时目录分别
调用 verify.prepare 和本机消费程序，两份 DLL 与参照文件均逐字节相同。以下是本次 SHA-256。
f67fd36cb2f6167af7e50ab9738e19288baa8a80fe51c40e8320c5cac1eb97dc  Fixture.dll
bf11ba0d48a0ae7bf3606c9188504b9cd942ee60edbb87a28953588d0d662e62  cases.txt
c076f3b027bcbd9d4c1435c42bc71dc84dd7c3f28d8184b536ed4ee81d105ca3  virtual_delegates.exe

2026-12-18 扩展十二入口
初版程序执行新增 Fixture 时，在 Inspect(-2147483648) 报 0x0600001A IL_0000，
诊断为 unsupported method, sections or locals，原值 305441741 未改写，测试程序退出 1。
独立 .NET 10.0.10 参照检查三个 callvirt 目标的声明类型和完整签名字节。
System.Delegate.get_Target 为 20001C，System.Delegate.get_HasSingleTarget 为 200002，
System.Object.Equals 为 2001021C，限定于委托实例。各有 13、6、9 个调用点。
十二个入口另有 18 处 ldvirtftn、9 处 ldftn、4 处相等、6 处不等、26 处组合及 6 处移除。
两次临时目录重建的 SHA-256 均如下。
fc2dac4027d156ecd025784f5d6992d0fee9382d6e6d474dd4adae8b81e5d250  Fixture.dll
f00be19a6db4dd977056c32301f1577fed0bb92b9a2b3e8460e2a2f19c9573fb  cases.txt

Windows x64、MSVC 19.44 /std:c++17 /EHsc /W4 /WX /O2 /MD，consumer.cpp 仅包含 docs/contracts/novaclr.h，
单独链接主线 Release 静态库。先运行上面的固定 DLL 和参照，再执行 verify.py --native 指向同一程序。
两次各 96/96 通过，含 10 个未捕获异常且结果槽未改写。该扩展未实现 Delegate[]，不覆盖
GetInvocationList().Length，也不把数组长度替代为调用项个数来绕过数组类型校验。
361e692044e6f02cbd4814c253bc577e45a48369dfc628e61f78824782c23adf  novaclr.lib
8e295713d0077db8f16164ceec523cd8a6f28ac1648eb69c0da329b07f08d766  inspect.exe

2026-12-18 RemoveAll 扩展十六入口
上一轮 inspect.exe 运行新增 DLL 时在 RemoveOverlap(-2147483648) 拒绝执行，首错为
0x0600001F IL_0000，原值 305441741 未改变。新 DLL 有 9 处 System.Delegate.RemoveAll 静态调用，
MemberRef 为 0A000015，签名字节 0002124D124D124D。参照按声明类型和解析后的参数、结果类型校验，
不依赖行号固定。全量计数另含 25 处 ldvirtftn、12 处 ldftn、41 处 Combine、6 处 Remove、
4 处相等、6 处不等、13 处 Target、6 处 HasSingleTarget 和 9 处 Equals。
Windows x64，SDK 10.0.403，参照 10.0.10。主线 compat-images 的 virtual_delegates.exe
直接运行同一 DLL 和 cases.txt，再用 verify.py 在新临时目录复验，均通过 128 次调用。
18 个未捕获异常均保持结果槽，新增 8 个均为异型 RemoveAll 的 System.ArgumentException。
RemoveOverlap(0) 为 2493，RemoveCascade 全部为 63，RemoveRepeated(0) 为 5493。
bc8bb0c753685ad41a6637f1aaf3778c2a936de875546d4a17659ce33564d1f7  Fixture.dll
064551b89db6ea7fa773fd0bf72f2422b54dce75adbd37c8e84b4f77cd868027  cases.txt
a0f85a5bd3bf684df4f47e8151ad8fe0810945509d1869906881e5b41be98290  virtual_delegates.exe

2026-12-18 调用列表、数组组合和克隆扩展
在 3b234c8 加本轮改动上使用 Windows x64、MSVC 19.44、Ninja Release，.NET SDK 10.0.403，
微软参照 10.0.10。主线程序直接运行真实程序集，另在隔离目录用 --target virtual_delegates
--parallel 1 构建并执行同名 CTest，1/1 通过。两个程序各执行 192 次，40 个未捕获异常均保留结果槽。
新增异常为 6 个索引越界、8 个异型组合、8 个空委托调用。改错 Snapshot(0) 预期为 31333，
实得 30333，测试程序退出 1。

参照在 24 个入口内核对 10 处 GetInvocationList()、6 处 Combine(Delegate[])、3 处 Clone()。
三者声明类型都是 System.Delegate，对应签名字节分别为 20001D1249、000112491D1249、20001C。
日志中的 CombineArray 表示该数组重载，另有 49 处二元 Combine。按指令边界检查到 3 处
newarr System.Delegate、9 处 ldelem.ref、8 处 stelem.ref 和 6 处 ldlen。
支持范围为局部变量或求值栈上的精确 System.Delegate[]。字段、用户方法签名中的数组、具体委托
派生类型数组、协变转换和动态调用不在本次范围内。数组容量按所属堆累计，尚不回收单个数组句柄。
9db070ae455076ec9bfed4242180aa7b8619b5968046fac71acafba2c1501234  Fixture.dll
f9a5c0bc75da609f264f9ac53bfc7eab266120db86106eaf3a53273fecddd8a6  cases.txt
cebbce3542fbfaf0ffbb3f631c4bc1631e23abae8cda38ae983eae15f37d5f73  virtual_delegates.exe（隔离目录）

2026-12-18 静态首参绑定和方法退出时回收数组
上一版宿主在 ClosedStatic(-2147483648) 报 delegate target signature mismatch，
首错 0x06000032 IL_000D。新版本在 3b234c8 加本轮改动、Windows x64、MSVC 19.44、
Ninja Release 的隔离目录按 --target virtual_delegates --parallel 1 构建，CTest 通过 1/1。
SDK 10.0.403、微软参照 10.0.10，29 个入口各运行 8 组输入，共 232 次，含 40 个未捕获异常。
直接用同一可执行文件对照另一临时目录的 DLL 和参照也通过。将 NullStatic(0) 的预期改成 3135，
实际返回 3137，测试程序退出 1。

参照按真实 ldftn 及其后的 newobj 定位 Invoke 签名并检查目标声明，共 1 个开放静态和 6 个闭合
静态扩展方法组。其他方法组不计入这两数。OpenStatic(0) 为 23320，ClosedStatic(0) 为 3219，
ObjectStatic(0) 为 59。SnapshotScopes(0) 为 -571，验证两种退出路径均释放内层数组并保留外层数组。
这里仅覆盖普通本地类、object 和 null 首参，未覆盖任意装箱、其他引用池、开放实例和完整方差。
Delegate[] 仍不可跨帧逃逸。离开方法帧后按帧回退数组占用，保留底层容量；同帧内不逐项释放。
92ca149ae8647560fdea0ec5197fdb830b437e022fadb0f17511c04774576ca8  Fixture.dll
6f7359e6d85d81c3abfa496f8724f9fc054493623351d67df9f5cf4e7a3275b6  cases.txt
b00fac731cfc6d0b10f505d8ac86ea3f103172e6f71533c29b02adc3989b6c95  virtual_delegates.exe（隔离目录）
