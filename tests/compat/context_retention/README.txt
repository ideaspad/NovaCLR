TASK-024 卸载请求后的对象与程序集寿命

在仓库根目录执行。原生对照需要启用 NOVACLR_COMPAT_TESTS 的
priority_plain 宿主，参考进程使用 .NET SDK 10 和 Microsoft.NETCore.App 10.0.14。

python -B tests/compat/context_retention/verify.py --reference-only
python -B tests/compat/context_retention/verify.py --native <priority_plain.exe>
python -B tests/compat/context_retention/verify.py --native <priority_plain.exe> --field-boundaries --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^load_context_retention$"

前两条 Python 命令均可追加 --output <新目录>，留存生成的压缩字节、DLL、
两次微软进程输出和 expected.tsv。原生对照另保留 native.out 和 native.err。
省略 --output 时使用独立临时目录，成功后清理，失败时输出保留路径。
报告中记录运行时版本和 DLL、结果表、宿主的 SHA-256。复验时另记源码
修订和工作树改动。失败时先比较两份 reference 输出，再核对原生错误。

输入与判定

Catalog 工程复用 loaded_resources 中的源文件、两组文本和中性资源。
两个独立构建产物的程序集全名相同，Title 和 Neutral.bin 内容各异。
Python 标准库 zlib 将字节 Ox 分别编码为原始 DEFLATE、gzip 与 zlib 流。
两份 DLL 只作为资源嵌入 Retention.dll。每次装载均创建可卸载上下文，
由 LoadFromStream 读取，并在请求 Unload 后检查仍然可达的托管对象。

每个方法使用 0、1、-1、Int32.MinValue、Int32.MaxValue 五个输入。
两个独立的微软进程分别关闭和开启分层编译，均须满足固定的版本、方法顺序
和结果断言。随后原生宿主读取同一份调用方 DLL 和微软输出的 53 行表，
逐项核对 265 次调用，任何缺项、状态异常、结果或计数偏差均失败。

除下列七组订阅弱引用用例外，每个用例先记录当前 AppDomain 中全名为 Catalog, Version=2.0.0.0,
Culture=neutral, PublicKeyToken=null 的程序集数。每次观察前执行两轮
GC.Collect 和 GC.WaitForPendingFinalizers。无内联的独立方法将加载时的
临时 Assembly 引用和持有者隔开。Resources.cs 中直接构造读取器的方法
采用 AggressiveOptimization，避免 Tier 0 让临时构造参数一直存活到方法末尾。
每个应存活的对象都在收集之后再次使用。

UnloadOnce、Resubscribe、AfterUnload、GlobalDelegate、LocalDelegate
返回输入异或 7。三位验证程序集数、通知次数和再次收集后的状态。首次
Unloading 只通知一次，处理器内重新订阅或卸载后才订阅都不应保留程序集。
孤立委托和全局 ResourceResolve 订阅持有派生上下文，仍可处理缺失资源。
处理器自行取消订阅后第二次查询不得再次通知。

SelfSubscription 只观察上下文对象的弱引用及通知，不加载 Catalog。两名派生
上下文都在 Unloading 处理器内重新订阅自身，其中一名还订阅全局资源解析。
收集后自订阅者应已回收，全局订阅者仍存活。触发缺失资源并取消全局订阅后，
再次收集应使两个弱引用都失效。结果为输入异或 15。

PeerSubscriptions 创建三对已请求卸载的派生上下文，每对都在卸载事件中互相订阅。
第一对没有外部引用，第二对的发布者还订阅全局资源解析，第三对除全局订阅外
又显式去掉发布者到接收者的订阅。先收集第 0 代再完整收集，仅第二对的接收者
应存活。请求缺失资源触发两次全局通知并取消订阅，再收集后所有接收者均应
回收。结果为输入异或 15。此例测真实托管弱引用，不要求物理页归还系统。

DuplicateSubscriptions 用四组三个已请求卸载的上下文构成事件环。发布者重复注册
同一处理器两次，分别退订一次、两次、三次。仅第一次仍应沿事件环保活末端对象。
第四组退订两次，但中间对象独立订阅了全局资源事件，末端对象仍应存活。触发缺件时
五个全局处理器各执行并自行移除，第二次请求不再通知。完整收集后四个末端都应失效。

MulticastSubscriptions 注册 A、B、A 后，比较移除单个 A 与完整多播组合 A、B。
两组中只有前者仍应持有 B。全局订阅取消后两组的 B 都应失效。

ResolveSnapshot 和 DomainSnapshot 分别订阅 AssemblyLoadContext.Resolving 与
AppDomain.AssemblyResolve。第一个处理器取消两项订阅，断开指向后一个对象的
普通字段，再主动回收。当前通知仍应执行第二个处理器，同一上下文再次请求缺件时
不应执行该处理器。ResolveFailure 的处理器取消订阅、收集并抛 InvalidOperationException。
调用者应收到包含该内部异常的 FileLoadException，重试时只观察到缺件。
三组都用弱引用检查通知前的保活和通知后的释放，返回输入异或 15。

LoadSnapshot 和 NestedLoadSnapshot 在 AssemblyLoad 的首个处理器内移除两个订阅，
清空指向下一位接收者的字段，再收集并读取事件中的程序集。后者在收集前还嵌套
触发 ResourceResolve 并在内部收集。两者分别要求调用顺序为 145 和 12345，
其中 1 和 4 标记首个处理器的开始和结束，2 和 3 标记嵌套处理器，5 标记
第二个处理器。另一个上下文再次加载时不得重复通知。两个上下文卸载后程序集数
应恢复，第二个接收者的弱引用应失效。结果为输入异或 15。

LoadFailure 和 NestedLoadFailure 在上述首个处理器完成收集和检查后抛出
InvalidOperationException。四位依次要求，通知前第二个接收者仍存活，首轮
加载成功但事件序列停在 14 或 1234 且被跳过的接收者已回收，同一上下文
重载不新增程序集或发出通知且新订阅仍保活，最后换用新上下文时完整执行
145 或 12345 并在卸载收集后恢复原程序集数、释放新接收者。结果为输入
异或 15。这里的 AssemblyLoad 通知异常不会像解析失败那样传给调用方。

FlaggedLoadFailure 和 FlaggedNestedLoadFailure 使用相同的四项断言。首次加载
和恢复加载共用同一种处理器，由派生上下文的 Boolean 实例字段 FailLoad
决定回收后是否抛出异常。第一次置为真，恢复加载时为假。原有固定抛出的
处理器仍单独验证。OwnerFlags 检查两个实例的默认值、收集后的独立值、
改写标记时相邻引用仍指向原对象、空接收者读取字段抛出 NullReferenceException。
三组返回输入异或 15。

OwnerAddress 把已卸载派生上下文的 FailLoad 字段借给两层不可内联的静态方法。
传入两个指向同一字段的 ref bool，内层收集、翻转字段、再次收集，外层从别名
读回，并经别名恢复原值。OwnerAddressPair 并排保留两个实例，分别通过字段
地址改写，确认改动互不影响。OwnerDirected 通过 in、out 和 ref 参数跨方法
传递字段及普通局部布尔变量，核对读取、写回和再次收集。三组返回输入异或 15。

BooleanFields.cs 增加七组结构体和构造函数用例，各返回输入异或 15。
NestedFlags 保留三层嵌套值副本，经过两次回收改变原结构中的一个布尔字段，
检查副本、相邻布尔值、整数和托管引用。ArrayFlagRoot 从临时数组的值元素
直接取字段地址，交给两层方法读写同一字段。NestedFlagLifetime 再用弱引用
检查另一分支关联的对象，只有字段地址保留数组时该对象应存活，借用帧退出
并收集后应消失。ReplaceFlags 先替换叶节点再替换分支，已有别名必须跟随
对应存储位置。PackedFlags 在显式布局结构中将两个布尔字节与 Int32 覆盖，
用直接与间接存储检查每次写入只改变一个字节。

ClassFlagConstructor 与 StructFlagConstructor 分别调用类和结构体构造函数，
交换 ref、in、out 的参数次序。构造时保存原值，回收后读取只读参数、改写目标
并赋值输出参数，检查只读字段和写回结果。调用方按显式参数顺序传参，被调帧
还包含首个 this 槽。

可选的 --field-boundaries 在主组之外生成独立 Retention.dll 副本。要求在
Release 调用方中唯一匹配 OwnerFlags 的字段指令和重复 FieldDef，匹配失败
时停止。byte 直接用 stfld 写入原始 Int32 输入，indirect 则用 ldflda、
stind.i1 和 ldind.u1 间接写入并读回。保留原空接收者检查和异或，两组都应
返回 x ^ ((x & 255) | 8)。例如 -1 应保留字节 255，Int32.MinValue 应读回 0。
address 将空接收者检查中的 ldfld 改成 ldflda 后丢弃地址，仍须捕获
NullReferenceException 并返回 x ^ 15。这三个副本均对照两种 .NET 分层配置。

仅在 --native 下再生成 wide-load 和 wide-store，将上述间接读取或写入改为
错误宽度的 ldind.i4 或 stind.i4。错误宽度副本仅交给 NovaCLR 验证，禁止按
Int32 地址处理布尔字段。两组分别核对拒绝状态和未改动的 Int32.MinValue
结果哨兵。再各自生成两个类和两个结构体构造函数错误副本，唯一匹配对应的
赋值指令，将一次写入重定向到 in 参数，或去掉 out 参数的赋值。仅交给
NovaCLR 验证，分别检查只读写入和未赋值返回的状态 3、具体原因和结果哨兵。
额外九组各有五个输入，均不计入主组的 265 次调用。

其余方法返回输入异或 15，低三位分别记录用例中的所有权和内容检查。
第 4 位要求持有者所在方法返回后，程序集数恢复到用例开始时的数值。

* BaseOwner、DerivedOwner、DeferredQuery 保留上下文对象或延迟查询，
  应可读取名称和 IsCollectible，程序集枚举应为空。Snapshot 与 HeldAssembly
  持有实际 Assembly，仍可枚举该程序集或通过它读取资源。
* MixedOwners 把两个派生实例作为 AssemblyLoadContext 参数传入本地方法，
  各装入一份相同的 DLL。卸载后，左侧快照保留一份映像，右侧延迟查询为空。
  GetLoadContext 必须指向左侧，右侧枚举不得包含该实例。
* Manifest 的清单流在 Close 后仍由调用方访问，程序集应在此时保留。
  ClosedBinary 和 ClosedText 同样保留已关闭的流，继续读取应抛出异常。
* CrossStreams 和 CrossWrappedStreams 从两个同名同版本 Catalog 映像取得
  Neutral.bin，分别只保留清单流或同步缓冲流。非负输入先加载 Original，
  负输入先加载 Replacement。收集后应保留两个程序集，交错读取各自的前缀。
  第二个流关闭并离开辅助帧后，收集应只保留第一个程序集，继续读取时
  第一个流的第二和第三个字节应分别为 ri 或 ep。最后收集应恢复到基线。
* CrossSets 分别取得两个上下文中的 GetResourceSet 结果，检查完整 Title。
  关闭左侧资源集后只保留右侧。CrossManagers 调用 ReleaseAllResources 后
  两个管理器均应能重新取得自己上下文中的内容。
* ClosedSet 和 ClosedReader 检查资源集或读取器关闭时释放底层流关系，
  访问已关闭对象须失败，独立构造的 ResourceSet 仍能读取已解析的字符串。
* 三种压缩流各测普通与同步包装，并分配两种 leaveOpen 取值。仅持有包装器时
  必须能在收集后读取 Ox，关闭后即使包装器仍可访问也要释放其底层流关系。
  BufferedSync 验证缓冲流。ClosedAlias 检查经原对象关闭后的同步包装器。
  LeaveOpen 保留独立的同步底层流，包装器关闭后应仍能读到 gzip 头。

程序集可见性来自 AppDomain 和上下文的公开枚举。本组不测进程内存下降、
物理页回收时刻、任意压缩格式或多线程事件竞态。

首次隔离复验

Windows x64，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
两种分层编译配置得到相同的 expected.tsv，SHA-256 为
c02bafebf3541c3befb406b278bfe2363be7ef41d9868f3d4779099ce22cb8c3。
在冻结的 join11 源码和 build11 静态库上，用 MSVC 19.44 Release
仅替换含 io_compression.h 与 resource_runtime.inc 修正的 typed/execute.cpp
对象。9 个包装器方法从 10/45 通过变为 45/45 通过。

上述隔离宿主未合入后续上下文修改，完整组实测通过 95/130，CTest 返回失败。
输入 0 时，BaseOwner 和 DeferredQuery 实际为 9，期望 15。DerivedOwner
在 ObserveDerived 的 IL_0007 处返回状态 3。Resubscribe、AfterUnload、
GlobalDelegate、LocalDelegate 依次为 2、2、6、0，期望均为 7。完整组保留
这些断言。该次复验限当时的 26 个方法。当前版本需运行本页开头所列全部方法。

普通可收集上下文的隐式卸载

python -B tests/compat/context_retention/implicit.py --reference-only
python -B tests/compat/context_retention/implicit.py --native <priority_plain.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^load_context_implicit_unload$"

独立编译并嵌入 Catalog.dll，对 .NET 10.0.14 分别关闭、开启分层编译。
两次结果必须一致，八种场景各覆盖五个输入，返回值应为输入异或 15。
前两位检查持有期间的映像数量、回调时机及存活对象可用性，后两位检查
退出辅助方法后的映像和上下文数量恢复、回调次数与通知时发送者仍可见。
例如 SavedAssembly 须已收到一次卸载通知，仍能通过程序集取得所属上下文；
SavedContexts 持有 All 的数组快照时须尚未收到通知。另覆盖只保留引用名称、
同名上下文隔离、无监听器、主动连续两次卸载。四轮收集和等待仅用于观察
稳定结果，不约定回收所需的确切轮次或异步调度。仅覆盖普通可收集上下文，
不证明派生实例、跨线程卸载或任意反射对象图均可回收。

可收集派生上下文的继承终结和实际引用

python -B tests/compat/context_retention/implicit.py --inherited --reference-only
python -B tests/compat/context_retention/implicit.py --inherited --native <priority_plain.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^load_context_inherited_unload$"

Inherited.csproj 用独立映像验证派生加载上下文。上下文都加载同一组
Catalog.dll 字节，独立方法切分根的有效期。微软 .NET 10.0.14 开关分层
编译的两次观察都必须满足输入异或 15，再与 NovaCLR 普通宿主比较。
12 个方法各用 5 个输入，返回值低两位覆盖持有或释放期间的可见状态，
第 3 位要求退出辅助方法后映像及 All 数量恢复，第 4 位要求通知与析构
次数正确、回调中发送者可见且重入收集后仍能使用。

* SelfCycle 和 PeerCycle 仅剩自订阅或两个发布者互相订阅。外部弱引用
  不能持有它们。单个发布者应触发 1 次回调，双发布者合计 4 次。
* HeldSnapshot 持有 All.ToArray()，HeldQuery 持有 owner.Assemblies 延迟查询，
  两者均推迟通知。HeldListener 依靠全局 ResourceResolve 保留发布者，
  缺失资源触发回调并退订后，收集才可完成。Mixed 只保留其中一个实例。
* HeldAssembly 仅保留程序集数组，通知应当发生，映像仍然可读，并能
  从 GetLoadContext 取回已退出 All 的上下文。此场景不证明任意反射根。
* Explicit 与 Alias 分别用派生对象和 GetLoadContext 返回的别名重复
  主动卸载，均只通知一次。ReRegistered 先抑制再重新注册终结器。
  Declared 有本地析构方法，应运行一次并由基类通知一次。DeclaredExplicit
  主动卸载后仅有通知，本地析构方法应被抑制。

这些观察限定在单个托管映像内、完整收集并等待终结器的路径，不规定
回调顺序、后台线程或完成卸载所需的确切收集轮数。

多层派生加载器、程序集引用与跨代隔离

从仓库根运行，目标宿主和库应为同一修订。
python -B tests/compat/context_retention/generations.py --reference-only
python -B tests/compat/context_retention/generations.py --native <priority_plain.exe> --recovery <compat_generation_recovery.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^load_context_generations$"

脚本串行编译两个不同载荷的 Catalog.dll、对 Catalog 有真实 AssemblyRef 和
MemberRef 的 Referenced.dll，以及三个入口。两份 Catalog 使用相同简单名、
版本 2.0.0.0 和公钥信息，Read 分别将 Int32 输入异或 19 或 73，
Neutral.bin 的首字节分别为 O 和 R。先用微软 .NET 10.0.14 检查开关
分层编译两种结果，再逐行比较 NovaCLR。输入为 0、1、-1 及 Int32 两端。

Generations.dll 的目录不含相邻依赖，两个载荷和引用方由资源流提供。
14 个方法各有 5 行。每个结果应为输入异或 15。
* Plain、Named 和 Final 检查三层继承的隐式、显式卸载和弱引用。
  Named 的直接基类调用 .ctor(string, bool)，Final 的析构方法沿基类链
  调用继承的终结器。DerivedName 检查实际分配的派生类名。DerivedContains
  检查派生对象作为 All.Contains 实参的身份。SharedToken 让 newobj 和
  基类构造直接调用共用同一 MemberRef。Permanent 验证不可收集上下文。
* Reload 与 NamedReload 从 Referenced.dll 的 GetReferencedAssemblies
  提取 Catalog 请求，通过 Resolving 加载真实目标。仅保留旧 Catalog 映像
  时应收到卸载通知，旧目录仍能访问两份程序集。此时创建同名上下文装入
  新载荷，校验两个目录的命名解析、身份、资源与旧代再次流装载拒绝。
  所有外部引用退出后完整回收及等待，存活映像数应恢复，且每代仅通知一次。
  独立的禁止内联方法切分引用作用域，避免 JIT 临时变量改变可达性。
* 只在 NovaCLR 验证三个独立的非法副本。保留 MemberRef，令非派生方法
  直接调用构造器或让基类构造走 callvirt，分别期待状态 3、5。传 Int32
  给上下文成员检查期待状态 3。每例五个输入，失败输出保持原值。

Overrides.dll 由 C# 编译器产生受保护的 Load(AssemblyName) 重写方法。
13 个方法各 5 行，结果应为输入异或 15。Root 的直接父类 LoaderBase
未实现 Load，Fallback 必须能经它调用继承的框架 base.Load(request)。
另检查继承、最派生重写与隐藏
同名虚方法槽。无私有命中时先运行重写，可在其中再次收集和流装载。
返回空值后才允许 Default 和 Resolving 回退。主动抛错要保留内部异常。
错名称、缺件和主动抛错都要在同一上下文用原请求重试成功。另检查进入
上下文反射范围后的字符串和 AssemblyName 两个静态 Load 重载。最后一项
提前在 Default 装入相同标识的另一份载荷，检查重写方法仍有优先权。
SaveOwner、ProbeSaved、ReleaseSaved 必须按此顺序在同一宿主上下文执行。
第一个入口将实例放入静态字段。第二个入口没有构造加载器的代码，仍应
在回收后调用已有对象的 Load，随后命中该实例的目录。第三个入口卸载并
释放静态引用，验证映像计数恢复。不创建的 Dormant 兄弟类包含独立的
TypedReference 方法体，其存在不能触发不相关的方法验证。
另在独立副本中将 Unloading 的 Retire(AssemblyLoadContext) 方法指针
换成 Inspect(Assembly)，实例、参数数量和返回值相同，五行都应报告
状态 3 和委托签名不匹配。普通方法能接收 Assembly 不改变事件签名。

Registered.dll 用 --load 显式登记 Referenced 和其中一份 Catalog。
两个方法各 5 行，每种载荷都交换登记顺序。执行路径从入口经
Loaded.Referenced.Invoke 到 Loaded.Catalog.Read，私有上下文先后加载
同名旧、新载荷并交替主动和隐式卸载。检查调用前、中、后的绑定和目录。
最终值应为输入异或 28 或 70。入口旁边保留可读依赖，分别省略登记两份、
仅登记 Referenced，验证缺少外部方法和缺少被引用标识分别落在入口及
Referenced.dll，全部返回状态 5。完整登记后在独立宿主进程复验。
不通过路径寻找缺件。上述执行只覆盖已显式登记的定义，流式私有映像仅验证
受管目录、解析和资源。未验证对流式映像任意方法的动态调用或跨线程卸载。

CTest 在同一轮中通过 --recovery 复用上述四份 DLL，另起一个仅调用公开 C ABI
的宿主进程。该进程依次创建、销毁三代上下文，按旧、新、旧顺序登记 Catalog。
每代先解析两个方法，在无依赖、仅登记 Referenced、补齐 Catalog、再登记第二份
同标识 Catalog 四个阶段重复使用原句柄。逐项核对单次调用和五行批量调用的
结果，缺件或歧义时核对错误所指方法和 IL 偏移、批次首行及未改写的结果。
销毁后原上下文不可调用。下一代解析相同入口后，再验证全部旧代的程序集与
方法句柄均被拒绝。手动使用 --native 时可省略 --recovery，仅复验原有对照。
本组只验证单线程宿主上下文生命周期，未模拟并发卸载。

流式私有程序集的方法调用、重试和回收

python -B tests/compat/context_retention/private_calls.py --reference-only
python -B tests/compat/context_retention/private_calls.py --native <priority_plain.exe> --budget <compat_private_budget.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^load_context_private_calls$"

编译两份同名、同版本的 Worker.dll 和引用第一份的 Relay.dll。两份 Worker 的
静态初值不同，Relay.Forward 的外部 MethodRef 指向 Worker 的 Transform.Mix。
PrivateCalls.dll 只嵌入三份载荷，入口旁边不放依赖。微软 .NET 10.0.14 分别关闭、
开启分层编译，输出须符合独立断言，实际观测值再写入 expected.tsv。原生宿主
分别不登记映像、预先登记首份 Worker、预先登记 Relay 和另一份 Worker。
每轮同一进程依次执行 26 个入口，每个入口输入 0、1、-1、Int32.MinValue、
Int32.MaxValue。不得改变 Save、Recall、Drop 的顺序。

单步 Next 和 Local 分别异或 20 与 74。Depth 异或低三位加一，Overflow 仅在
最大值时捕获 OverflowException，否则加一。其他入口每项收集四个条件位，
全部成立才异或 15。检查同字节映像隔离、同名替换、方法与类型身份、签名不匹配、
自定义委托、多播与克隆、方法内部的加载器查询、跨宿主入口的状态，以及最后一个
委托、字段、Type 或 MethodInfo 被清除前后的程序集寿命。Query 仅保留延迟的
Select 查询，收集后两次枚举验证同一静态方法的状态。List 仅保留调用列表数组，
收集后调用属于两个上下文的静态方法。Missing 保留兄弟加载器
中的同名依赖，捕获 FileNotFoundException。Retry 在同一个加载器补载后，使用
原委托重试。预算程序通过内部 typed::execute 逐次调节深度和指令上限，核对
外层多一帧、递归增加后的指令差值相同和不足一单位时返回状态 7。

这里只验证普通公开静态 Int32 参数与结果的调用、选定的反射操作和独立的静态
状态。依赖边只验证同一加载器的标量调用。尚未覆盖任意签名、实例或泛型方法、
任意共享对象图和跨线程回收。被调用图涉及主动 GC 或修改加载器、域状态时，
运行时仍会拒绝。不能据此认定已支持完整 AssemblyLoadContext 或反射调用。

私有程序集委托的弱引用和浅克隆

python -B tests/compat/context_retention/weak_private_calls.py --reference-only --output <新目录>
python -B tests/compat/context_retention/weak_private_calls.py --plain <priority_plain.exe> --audit <bcl_audit_host.exe> --output <新目录>

复用同名同版本的两份 Worker.dll。WeakPrivateCalls.dll 从清单资源加载它们，
Initial 的 Next 首次调用异或 20，Other 的 Next 首次调用异或 74。
先核对 .NET 10.0.14 关闭和开启分层编译时的结果及 IL 位置。18 个入口各执行
五个 Int32 输入，每组都应满足四个条件位并返回输入异或 15。普通和审计宿主各跑
三轮，分别不登记 Worker、预登记 Initial、预登记 Other。不得调整 Save、Recall、
Drop 的先后次序，它们在同一映像中跨调用保留和释放静态委托与泛型弱引用。

Orphan、Implicit 仅保留弱引用，显式或隐式卸载后原映像应消失。Rooted、
Retarget、List、Multicast、Query 和 Overflow 检查原实例、覆盖字段、调用列表、
延迟查询和异常恢复。计数只观察指定程序集全名。用禁内联辅助方法隔开最后一次
读取和死亡检查，避免将 JIT 对临时接收者的保活时间当作固定行为。

Clone、NestedClone 检查仅保留私有开放静态委托的浅克隆时，原委托仍可达。
第二次克隆后只保留最初的分派对象，中间副本应释放。将克隆放进多播列表仍须
追踪该原对象。LocalStatic、OpenInstance 是同映像的开放绑定对照。LocalClosed、
ClosedNull 分别检查实例接收者和静态首参绑定为 null 的闭合委托，克隆不保留原对象。

OutputSlot 在两份 DLL 副本中只替换 TryGetTarget 前 ldloca.s 的局部编号，
改指同签名的 Step 或 Object。每个输入必须在原 callvirt 位置以状态 3 拒绝，
保持输出哨兵、保护字和准确诊断。审计中不得出现被拒入口的分派。随后在同一
上下文执行 Rooted 和 Orphan，均须成功。审计还逐组核对 Drain 中四次 Collect
与 WaitForPendingFinalizers 以及一次 Outstanding 的方法令牌、IL 偏移和操作数。
本组只覆盖当前支持的私有静态标量方法。没有验证并发卸载或任意私有实例方法。

私有加载器的反射调用

python -B tests/compat/context_retention/private_invoke.py --reference-only
python -B tests/compat/context_retention/private_invoke.py --native <priority_plain.exe> --budget <compat_private_budget.exe> --audit <priority_trace.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^load_context_private_invoke$"

与 private_calls.py 共用 Worker 和 Relay 的源码。入口单独嵌入两份同名、同版本、
行为不同的 Worker 与依赖 Worker 的 Relay。每项按 0、1、-1、Int32.MinValue、
Int32.MaxValue 的顺序调用。微软 .NET 10.0.14 的两种分层编译设置必须分别符合
独立算式。Ordinary、Dynamic 把输入异或 20，Virtual 异或 74，其他正常入口
检查四项条件后异或 15。Save、Recall、Drop 按顺序验证只有 MethodInfo 静态根
保留卸载中的程序集、状态连续和最后一个根清除后的释放。

原生对照通过 --load 显式登记同一版 System.Runtime.dll 和 System.Private.CoreLib.dll。
分别验证仅登记框架、先登记原版 Worker、交错登记替换版 Worker 与 Relay。
在指定的私有加载器内，缺少 Worker 时抛出的 FileNotFoundException 由
TargetInvocationException 包装。补载后原方法可以重试，其他域和宿主登记的
同名程序集都不能替代这个依赖。参数检查失败不包装。受检溢出在普通反射和
DynamicInvoke 中包装，在强类型委托或 DoNotWrapExceptions 下直接传播。
DynamicInvoke(null) 验证参数个数，未覆盖编译器生成的 Array.Empty<object>()。

边界输入 --boundary 的 Reject 是合法的布尔形参调用。微软返回输入异或其负号位，
当前 NovaCLR 对这个签名应返回状态 5 并保留输出哨兵。随后在同一个进程运行
AfterReject 和 Drop，核对静态根、计数与回收。每次拒绝都逐行核对输入、期望值、
输出哨兵、状态 5、诊断原因、映像、方法、MethodDef 和 IL 偏移。

缺件场景按顺序调用 Ordinary、Virtual、Dynamic、DynamicThrow、Drop。前两项在
均未登记和只登记 System.Runtime 时报告 unbound external method，单独登记
CoreLib 时报告 assembly: missing identity。两种动态委托调用均应成功。只登记
System.Runtime 时，Drop 经 Drain 调用 Count，IL_001E 的字符串相等比较要从
外观库转发到未登记的 CoreLib，必须报告 assembly: missing identity。此时在同进程
再调用 Dynamic 和 DynamicThrow 验证恢复。另两种缺件组合的 Drop 仍应成功。
缺件拒绝不计作正常支持。

--audit 是可选的带原始和链接轨迹输出的宿主。脚本核对调用方与实际映像摘要、
原始 callvirt 的方法与位置、两参数 MethodBase.Invoke 的进入和退出、该方法
IL_0006 调用的五参数抽象槽，并验证 Relay 实际调用原版 Worker。完整登记时，
还核对 Drop 路径上 Count 的原始 call 与 CoreLib 中 System.String.op_Equality
实际进入和返回的轨迹，确保缺件检查与正向调用指向同一位置。

--budget 保留原始 Ordinary、Virtual 及篡改参数形状后的拒绝检查。另编译独立的
InvokeBudget，嵌入原版 Worker。Prepare 只执行相同的资源读取、装载、方法查找
和卸载。测量它和原始两条 Next 路径的最小深度，低一层时三者必须在 CoreLib
同一方法的同一 IL 位置返回状态 7。Next 的两参数调用仍须多执行五条指令。

为使反射调用深度超过公共装载过程，独立夹具用两种 Invoke 重载调用同一份
Tools.Entry.Walk。递归输入为 8 和 12，两参数包装均须比五参数抽象槽多一层、
多五条指令。输入增加四时最小深度也要增加四。各组在深度和指令下限应成功，
低一单位应返回状态 7。--reference-only 和 --budget 均用微软 .NET 两种分层编译
设置检查独立夹具的 0、8、12 输入，三个入口都应返回输入加一。

当前仅覆盖虚拟机持有的私有 MethodInfo 与公开静态、至多 16 个 Int32 参数、
返回 Int32 的方法。五参数调用只测空 Binder、空 CultureInfo、Default 和
DoNotWrapExceptions。两参数包装由原始 CoreLib IL 执行，抽象槽只分派到私有
方法服务。未验证 RuntimeMethodInfo.Invoke 的完整 IL、任意实例与泛型方法、
跨域自定义异常对象图或并发回收。

空引用数组、闭合静态字段与私有调用

启用 NOVACLR_COMPAT_TESTS 后，在仓库根执行。审计宿主需要显式构建。

cmake --build <build> --config Release --target priority_plain compat_private_budget bcl_audit_host
python -B tests/compat/context_retention/empty_calls.py --reference-only
python -B tests/compat/context_retention/empty_calls.py --native <priority_plain.exe> --budget <compat_private_budget.exe> --audit <bcl_audit_host.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^load_context_empty_calls$"

脚本重建 Worker 和单独的 EmptyCalls 入口。两种 .NET 10.0.14 分层编译设置分别核对
0、1、-1、Int32.MinValue、Int32.MaxValue。Bare 与 Wrong 预期等于输入，其他入口
的四项条件全部成立时返回输入异或 15。普通宿主依次测试只登记指定的 System.Runtime
与 System.Private.CoreLib，然后倒序并在两者之间登记同名 Worker。

Fresh 检查两次 new object[0] 结果不同。Identity、Closed 检查重复调用、不同泛型
实参、显式分配、GC 和引用比较。Save、Read、Drop 需顺序执行，覆盖跨宿主调用的
静态 object[]、清空根后的再次访问。Stored 补测非空数组中的装箱值。Invoke 验证
零参数本地委托。Private 对私有加载域委托使用不传参数的 DynamicInvoke()，让
编译器发出 Array.Empty<object>()。先抓取参数个数异常，再检查卸载后的有效调用。

--audit 核对普通和审计宿主的结果、原始 MethodSpec 调用位置、入口及初始化器的
CoreLib 摘要、令牌和返回配对。两个闭合各有一个只在首次静态字段读取时执行的
初始化器。--budget 检查篡改调用描述、错用字段的 !0 与 !!0、初始化返回前耗尽
预算以及同一静态状态上的重试。复用初始化器结果后少一层调用和四条原始指令。

本组检查直接绑定的 object 和 string 两种实参。Wrong 的 bool 是合法 C#，
当前应以状态 5 拒绝，不能偷用 object 的数组。另测不登记框架、仅登记外观库或
仅登记 CoreLib 的拒绝，随后同进程继续创建普通零长度数组。失败时检查输出哨兵。
本组验证同一调用映像内的共享。跨映像身份与宿主生命周期见下一组。

跨映像的闭合静态数组

启用 NOVACLR_COMPAT_TESTS 后，在仓库根执行

cmake --build <build> --config Release --target compat_array_scope
python -B tests/compat/context_retention/array_scope.py --reference-only
python -B tests/compat/context_retention/array_scope.py --native <compat_array_scope.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -C Release -R "^load_context_array_scope$"

ArrayScope 把 ArrayPeer 嵌入资源，私有调用从流加载。微软 .NET 10.0.14 依次执行
Numeric、Bounds、RejectBytes、RejectInts、Cross、Isolated、Reload、RejectText 和
Reject。在输入 0 时，九项均应为 15。四个 Reject 入口确认普通新建空数组具有独立
身份。Bounds 检查空 byte[] 写、空 int[] 读抛出 IndexOutOfRangeException，并检查
回收后共享的数组身份仍然有效。

原生检查在一个进程中创建并销毁两代宿主。每代都先登记 System.Runtime、
System.Private.CoreLib 和 ArrayScope，首次读取 int 和 object 闭合字段需深度 3。
再显式登记 ArrayPeer，反向交替调用两个程序集。已初始化的字段深度 2 即可
复用，byte 和 string 闭合仍需单独初始化。深度不足必须返回状态 7，诊断应
指向初始化器。每一代首次读取都应重新执行初始化。

Numeric、Cross 通过 MethodBase.Invoke 比较私有映像返回的共享数组和宿主数组。
Isolated 验证同名上下文中的用户静态字段互不影响，并在卸载请求后通过持有的
方法继续访问。Reload 释放方法后执行回收和终结，检查程序集计数回到原值，
再用同名上下文加载。以上入口和 Bounds 在输入 93 时均应返回 82。四个 Reject
入口返回私有映像自己新建的普通数组。此版本只允许显式登记 CoreLib 拥有的
上述四种闭合静态数组通过这条反射边界，因此普通数组须以状态 5 拒绝并保留
输出哨兵，随后同一宿主应能继续读取共享静态字段。未覆盖任意对象图跨堆
传递和任意泛型实参。
