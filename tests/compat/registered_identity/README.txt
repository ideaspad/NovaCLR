TASK-024 · 宿主显式登记的程序集名称绑定

设计与失败预期

用相同的 C# 14 调用程序集验证 Assembly.Load(string)、Assembly.Load(AssemblyName) 和
AssemblyLoadContext.Default.LoadFromAssemblyName(new AssemblyName(...))。
输入使用 TASK-054 锁定的 Windows x64 Microsoft.NETCore.App 10.0.14
System.Runtime.dll 和 System.Private.CoreLib.dll。独立 .NET 参照先核对
真实模块 MVID、完整名称和有序 AssemblyRef，再执行调用程序集。
公开 C11 宿主只装载给定的 DLL，按调用方、单独加入一份依赖、加入两份、
重复登记和销毁后反序重载区分解析环境。缺件补载复用原方法句柄。

正常读取要求 Assembly.FullName、GetName().FullName 和引用程序集的名称、
顺序、数量与真实映像一致。简单名按 ASCII 不区分大小写。独立 .NET 可以
从共享框架隐式装载，NovaCLR 要求宿主显式登记。无解析器时，对未登记、
指定版本不符和公钥标记不符的动态请求检查未捕获的 FileNotFoundException，
歧义检查 FileLoadException。普通调用和批量调用均返回状态 6，输出哨兵保留。
微软默认绑定器的实际选择另行记录。静态调用的验证拒绝与此处的动态异常分开。

复验

准备 Windows x64 Developer PowerShell、MSVC C11、CMake、Ninja、Python 3.11
及以上版本、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14 win-x64。
从仓库根目录选用新的仓库外构建目录，每条命令均应成功。

    $b = Join-Path $env:TEMP "NovaCLR-registered"
    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $b --target registered_identity_test --parallel 1
    ctest --test-dir $b -R "^loading_registered_identity$" --output-on-failure --no-tests=error

若已有同工具链的静态库，也可单独链接 C11 调用方。$lib 为库的完整路径，
$out 为已建立的独立目录，run 子目录须不存在。

    cl.exe /nologo /W4 /WX /O2 /MD /std:c11 /utf-8 /TC /Idocs/contracts tests/compat/registered_identity/consumer.c "/Fo$out/consumer.obj" "/Fe$out/registered.exe" /link "$lib"
    python -B tests/compat/registered_identity/verify.py --host "$out/registered.exe" --out "$out/run"

结果判读

inventory.tsv 来自独立 .NET 程序。它按文件读取 AssemblyDef、MVID 和 AssemblyRef，
然后核对默认加载上下文实际返回的对象。System.Runtime 依次引用
System.Private.CoreLib（23000001）和 System.Private.Uri（23000002），CoreLib
无直接引用。枚举引用不要求装入 Uri。由 verify.py 按这份清单生成 C# 14
调用方，成功时返回输入异或 81，身份或顺序错误时返回另一值，不能仅凭没有
抛出异常计入通过。requests.tsv 列出方法、目标映像、检查种类与请求字符串。

oracle.tsv 保存 .NET 默认加载器对每个入口的两个输入结果或异常。native.tsv 保存
阶段、入口、调用模式、状态、两个输出及诊断。每阶段先用 17 单次调用，再用
17 和 -9 批量调用。第一代使用 bare、runtime、both、duplicate-runtime 四个阶段，
第二代使用 reset、core、reloaded、duplicate-core 四个阶段。两代均先装入调用方，
一次解析所有方法句柄，此后不因依赖变化重新查找方法。第二代还须拒绝第一代的
旧句柄并保留输出。

policy.tsv 的 dotnet 列显示实际 .NET 结果类别，explicit 列按本次显式登记的
映像判定。对可比的成功调用要求两边均返回精确名称检查通过后的值。对微软
默认加载器允许而显式策略拒绝的请求，分别记录选择。failures.tsv 只列出不符合
显式策略的行。脚本退出 0 要求全部检查通过，失败时保留生成源码和比对现场。
inputs.sha256 保存宿主、两份托管 DLL 和两份微软实现 DLL 的摘要。

2026-12-26 初始失败

Windows x64、MSVC 19.44 Release，原库 SHA-256 为
233ebf7868f09b693aabd12dc09ce7b5148f9dd0480fd6704a2c103d65033d03。
三个 API 共 58 个入口，微软默认加载器 116 次调用的结果中有 104 次返回值、
12 次 FileNotFoundException。两份实现收到错误公钥标记时均可命中，
请求 11.0.0.0 时仅 CoreLib 可命中。两份实现均已由默认加载器预载，
该观察仅对应本次微软参照。NovaCLR 的受控目录按已登记身份严格匹配。

原库 928 行中符合显式策略的有 400 行。调用 Assembly.Load(AssemblyName)
时有 304 行在参数核验时报状态 3，首个 RuntimeLoadByNameSimple 位于
0600000B IL_000A。另两条路径中 160 行显示名称和 64 行引用枚举报状态 5。
其中仅装入调用方和 System.Runtime 时，RuntimeLoadSimple 位于
06000001 IL_000A，原始诊断为 unsupported assembly display name。
全部符合预期需要 352 行成功、492 行未找到、84 行歧义，且每行状态、
诊断和结果都正确。上面的初始失败数据用于定位回归，不计作通过记录。

独立组 · Default 流装载与显式登记

原来的 verify.py 仍执行 928 项。新组复用同一个 C11 宿主的 --streams 模式，
每种装入顺序都启动新的宿主进程和微软参照进程。按前面的命令重新编译
registered_identity_test，或者重链新版 consumer.c。在仓库根任选一种命令。

    ctest --test-dir $b -R "^loading_registered_streams$" --output-on-failure --no-tests=error
    python -B tests/compat/registered_identity/streams.py --host "$out/registered.exe" --out "$out/streams"
    python -B tests/compat/registered_identity/streams.py --reference-only --out "$out/reference"

每次 --out 指定一个未创建的目录。脚本复用 stream_contexts 的 DLL 构建函数
和普通字节数组赋值生成器。两份无签名 RegisteredPayload.dll 都是 1.0.0.0，
资源 Neutral.bin 各有一个字节，左侧为十六进制 23，右侧为 6A。StreamOracle.cs
读取程序集定义，要求两份映像的完整名称相同、MVID 不同，且 StreamCalls.dll
没有对载荷的静态引用。身份判断同时检查程序集对象相等性和实际资源字节。

missing 先按简单名、AssemblyName、Default.LoadFromAssemblyName 观察缺件，
再验证自定义上下文。empty-stream 在空登记目录中直接装入右侧。
对左右两份分别执行 names、stream、conflict，第一次查询依次为按名、相同流、
冲突流。首次冲突须直接抛出 FileLoadException，随后原登记仍可按名和按流取回。
RecoverLeft 与 RecoverRight 在同一次托管调用内保留原对象，核对相同内容的
单参数与双参数流重载、捕获不同内容冲突、流位置以及错误后返回的对象和内容。
WithDefault 同时保留 Default 与两个同名可回收上下文，按名查回各自对象，
卸载其中一个后另一个仍能按流和按名取回原对象。CustomOnly 不查询 Default。

两套绑定规则分别记录。微软参照用 Default.LoadFromStream 预装第一份映像，
第二次送入完全相同内容时复用，送入另一份同身份映像时拒绝。两种情况下
Default 都只留下第一份。NovaCLR 宿主用两次 novaclr_load 分别登记，ambiguous
为内容不同，duplicate 为内容相同。两条独立登记都产生歧义，Default 按名或
按流查询均须报 FileLoadException，自定义上下文仍可装入两份映像。
每种场景的 Control 检查普通调用在错误后可继续执行。

单独的 oracle-after-miss.tsv 记录同一微软进程中的 10 次额外观察。
先用简单名查找缺件，装入左侧流，再用原简单名查找，仍得到 FileNotFoundException。
首次使用完整名称则已经能读取左侧的 23。随后两种简单名查询仍报告缺件。
当前 .NET 10.0.14 参照出现了这种顺序差异，NovaCLR 受控目录可以在查找失败后
补充登记。这里将同进程多次调用的参照单独记录，不据此推导宿主的登记约束。

oracle-*.tsv 首行记录预装结果和两个 MVID，其余行按输入 17、-9 记录托管结果。
native-*.tsv 保存单次及批量状态、输出和诊断。policy.tsv 的 dotnet 与 explicit
两列为异或掩码或完整异常名。仅在核对微软实测行为后才检查显式目录。
错误行要求状态 6、输出哨兵不变、诊断指向真实的托管方法与异常。
本组只检查可观察到的身份与资源内容，不将卸载通知等同于进程内存释放。

2026-12-26 流装载自检

Windows x64，MSVC 19.44 Release，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
12 个场景共 162 条单次与批量判据。微软预装与显式登记有 32 条不同选择，
全部来自双登记场景。显式策略要求 108 条成功，48 条 FileLoadException，
6 条 FileNotFoundException。额外的 10 次缺件后查询仅在微软参照执行。

以旧库重链 C11 宿主，24/162 符合预期，138 条在外部方法绑定时报状态 5。
首个差异为 missing 的 ByString，06000003 IL_0010，unbound external method。
另用最初验证带签名映像的库对比扩展宿主前后结果，原 928 行逐项相同。

从 build5 单独复制静态库与 join5 对应头文件，在独立目录重链同一份 C11 调用方，
完整运行 streams.py 得到 162/162，failures.tsv 为空。两次独立生成的 13 份
微软结果逐字节一致，其中常规 162 条有 140 条成功、16 条 FileLoadException、
6 条 FileNotFoundException。复用前面原版映像组的已生成调用程序集与微软
参照，由新版宿主复跑原生部分，得到 928/928。本次使用独立链接路径，
未执行根构建和 CTest。

静态库与载荷的 SHA-256

旧库 31fbf0b887b74568e2fd935cab15297ebe2fc9687e44113278ac738e63789121
新库 6bb15c401ca1dfd7092aee7c945199bdc92d2b34611f9144be6943cb9c94e244
头文件 c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68
新宿主 92b8063574fbb1dbc99afd8694311088a84060fbbe5fba65481c870f4c870a71
左侧 68191cc19a81aa2f3dc6583077260fd1e0ee44e1d88feff8f0cedadfa3139839
右侧 2159b7ff7d4b82bf006bc24735ffad186d277755538aa499c1947af463cec271

显式登记的双向程序集引用

从仓库根复跑，使用 C# 14、.NET SDK 10、Microsoft.NETCore.App 10.0.14，
原生目标需启用 NOVACLR_COMPAT_TESTS。输出目录应尚未创建。

python -B tests/compat/registered_identity/cycles.py --reference-only --output <新目录>
python -B tests/compat/registered_identity/cycles.py --native <registered_cycles_test.exe> --output <另一新目录>
ctest --test-dir <build> -j 1 --no-tests=error --output-on-failure -R "^loading_registered_cycles$"

CycleOracle.cs 直接生成两对互相引用的标准 DLL 和两份版本 2 的对照映像。
两对 DLL 具有相同的程序集身份、方法行号和签名，MVID 和整数常量不同。
微软进程分别关闭和开启分层编译，各创建两个可回收 AssemblyLoadContext，
按相反顺序装入两对 DLL。每次卸载后检查弱引用已经失效。两个进程生成的
六份映像须逐份同摘要。每个方向各执行 Run、Relay、Leaf、Bounce、Advance，
每项五个输入。先按独立算式验算全部结果，再用实际观测值生成 expected.tsv。
版本 2 的映像用作显式登记时的错误版本对照。

cycles.cpp 对同一批字节顺序创建两代宿主，先登记一端，加入版本 2，
补齐版本 1，再加入同身份不同内容的副本和完全相同的副本。宿主调用均走
公开 ABI，仅通过内部 cached_program 观察程序缓存。失败的装载保留缓存，
成功装载使旧程序失效，原方法句柄及已经发生的静态写入仍有效。
在只有一个 Left、多个 Right 时，显式指定某个 Right 调用 Left.Leaf
应成功。若调用链再通过 Left.Relay 返回 Right.Leaf，应在回程报告歧义。
下一代交换两侧。检查单次及批量的故障模块、Token、IL 偏移、行号、状态和
结果哨兵。Bounce 互递归 63 次进入 64 个活动帧，64 次递归在批次第 2 行
失败后仍可用原句柄重试。两代合计比较 100 行微软结果。重复调用、缓存观察、
错误码以及失效句柄按 NovaCLR 契约另行验证。

另用两个同时存活的 NovaCLR 内部 LoadContext 对照 20 次 Run 的结果。
卸载第一方后以另一方的相同字节重载，验证 MVID 可相同、类型身份仍独立。
六次失效或跨上下文调用必须拒绝且保留哨兵。内部卸载、公开宿主销毁和微软
弱引用回收是三项不同的观察，不据此推断任意托管对象图或并发卸载能力。

闭合泛型调用的来源与声明者

同一测试另生成 closed 下的三份 DLL。Left 的三个入口都通过 MethodSpec<int>
引用 Right。Direct 定义在 Right，Inherited 和 Return 定义在其基类 Owner，
其中 Return 再通过 AssemblyRef 调用 Left.Leaf。两种分层编译配置下，
微软参照均检查闭合实参、实际声明类型和输入 3 的三个结果 72、94、57。
三份映像须逐份同摘要。此组只检查绑定与执行，不计入前面的弱引用回收次数。

NovaCLR 首先以唯一登记执行三项。再次登记同一份 Left 后，分别使用两个
显式方法句柄调用 Direct 和 Inherited，结果都须保持。两次 Return 调用
须在 Owner.Return 的 IL_0001 报身份歧义，保留输出哨兵。再登记同一份
Owner 后，两次 Inherited 都须在 Left.Inherited 的 IL_0002 拒绝。
内部绑定另查 Inherited<int> 的引用模块 Right、声明模块 Owner、方法行号
和实参类型。目录内的两个独立快照可按各自来源定位，目录外同字节副本
在存在重复登记时仍须报歧义。

两级转发与源模块内的枚举实参

forward 和 alternate 各有一份 CycleLeft.dll，程序集身份、类型名和行号相同，
MVID 与计算常量不同。两个调用方各以 TypeDef 和以 Module 为作用域的 TypeRef
表示本地 Ring.Tag。四个入口经 CycleHead、CycleMiddle 的 ExportedType
引用 closed 中的 Ring.Right，直接调用 Direct<Tag> 或调用从 Ring.Owner
继承的 Inherited<Tag>。独立微软进程在不同上下文中核对每个实际声明者、
枚举实参所属程序集和输入 3 的结果。两种分层配置逐份比较全部十三份映像。

NovaCLR 在一个宿主中同时显式选择两份调用方，先缺少 CycleMiddle，再补齐，
再登记相同字节的调用方，最后重复登记 CycleMiddle。各阶段复用八个入口句柄，
依次要求拒绝、成功、成功和拒绝。缺件和歧义均需保留结果哨兵。元数据层另验
闭合结果保留原始实参令牌和源 MVID，声明只计 Right 与 Owner 之间的继承边。
以 Module 为作用域的 TypeRef 不能借用当前模块的 ExportedType 跳到外部定义。
