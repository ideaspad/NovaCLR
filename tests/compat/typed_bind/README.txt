TASK-024、TASK-025、TASK-027、TASK-028、TASK-030、TASK-031、TASK-032、TASK-033、TASK-038、TASK-040、TASK-042、TASK-051 · 受检调用绑定

从仓库根的 x64 Developer PowerShell 或 x64 Native Tools Command Prompt 运行
python -B tests/compat/typed_bind/verify.py

需要 .NET 10 SDK 和 MSVC。脚本在新目录中编译原始 tests/compat/csharp14/suite、
追加 Extra.cs 与 ../priority/ThrowHelpers.cs 的扩展版本，以及独立的
Extensions.cs 和 Async.cs，输出四个 DLL 的 SHA-256。另在临时目录运行
../priority/delegate_protected 的 Probe，它生成 DelegateAccess.dll 并在参考
运行时检查委托调用。随后用 C++17、/O2、/DNDEBUG、/W4、/WX 独立编译
和运行 bind_test.cpp。C++ 绑定检查只读取五份输入的元数据和 IL。
构建使用 MSBuild -m:1 和 MSVC /MP1。仅扩展样本启用 AllowUnsafeBlocks，
用以生成 ReadOnlySpan<int>(void*, int) 构造器与 ThrowIfNull(void*,String) 的元数据。
预期退出 0 并输出 Original 和 Expanded 两条 typed bindings and rejections OK。
第三个程序集另输出 Extension dispatch and rejections OK。
第四个程序集输出 Protected delegate signatures and rejections OK。
第五个程序集输出 Async source, builder, awaiter and MethodSpec checks OK。
失败时保留构建目录。初次链接漏掉异常层，已纳入 handlers、exceptions 和 heap。
扩展分派接入后还曾报告 12 个 LNK2019，分别来自 Storage、StringPool 与
numeric_unary。独立目标现同时编译 storage、strings、numbers 和 wide。
接入程序集事件后，assembly_context 又需要委托合并、移除、类型检查和调用列表，
独立目标已纳入 delegates.cpp，避免遗漏这四个链接符号。
2026-12-26 在 3b234c8 的工作区复验 TASK-054 第三阶段。先复现监听器目标
调用缺少分派模式以及独立链接漏源，补齐现有程序集标识、帧内存、GC、路径、
颜色、几何和 XML 编译单元。同步已支持的构造器和签名断言，并保留变异拒绝。
在 Windows x64、Python 3.14.6、SDK 10.0.403、.NET 10.0.14、
MSVC 19.44.35229 下按上方命令作者自检，五组通过。原始、扩展、独立扩展、
异步和 DelegateAccess 输入的 SHA-256 依次为
d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429、
ca5ac14aed613f44a14a0aa27a37e21160d651311822745b31c454980de8c128、
a294f3e78c1c3fc6132ea49fa9e32960bc84388cfa95b771540cbc469f8ad868、
ae5202edbea71d3483893052ab543837c3a59b22fef343642e19d061a28e766c 和
5193731374772f972c72bc2b4c0e2e73e00cb3db2af4cb773eace935c9744c20。
隔离副本中分别恢复 Math.Abs(Double) 或 Math.Abs(Int64) 的旧原生绑定，
对应拒绝断言均能捕捉回退，分别报 0x0a0000e2 与 0x0a00007a。

2026-12-18 在 Windows x64、SDK 10.0.403、MSVC 19.44 下新建目录自检，五组检查均通过。
该次原始、扩展、独立扩展、异步和 DelegateAccess DLL 的 SHA-256 依次为
88c94f1fd87127f1a9bd1f3a2f61b4108b477df8bbc6ffaff01f634fbfed8b34、
d6a9e983e2c666c2638fa38644aac86d01a37d84e3ee0c3cb493c5d330494363、
c60b53bb227d308c635c78fbb334d694c6ca90a7aadd99a88691ddfd5c0209e6、
d59bfb3ebb80ea9de86255f1326204c9bec98f0bdf4d09e4ef3d7c65b6d9cb8e 和
5193731374772f972c72bc2b4c0e2e73e00cb3db2af4cb773eace935c9744c20。

原始样本按 .NET SDK 10.0.403 的 PEReader 结果核对。SelectFirst<T> 的调用点以
ReadOnlySpan<!!0> 为接收者，只有经过 Int32 闭合的上下文允许该成员。MemberRef
内数组转换与索引器保留 !0，ReadOnlySpan 索引器保留 modreq(InAttribute)。
另在隔离副本把已闭合的 Int32 跨度改为 Byte。两种索引器都必须返回 ByteAddress，
拒绝 Span<Byte> 以值返回 !0，也拒绝 ReadOnlySpan<Byte> 返回未加 modreq 的 ref !0。
CreateSpan 的签名仍使用 !!0，方法实参来自单独的 MethodSpec 表。
用户委托 Invoke 的四个参数都是 Int32 托管地址，构造器签名为 2002011C18。

原始与扩展程序集分别包含 21 和 22 个可绑定的特性构造器引用。扩展样本多出
UnverifiableCodeAttribute。NullableAttribute 有 Byte 和 Byte[] 两个重载。
DebuggableAttribute 检查诊断元数据分派与嵌套枚举，其他构造器核对 AttributeCtor、
所属 TypeRef、实例签名与参数。将构造器名改成类型名、把枚举改成引用类型，
或将其他参数或数组元素改成 UInt32 都应拒绝。
Roslyn 会在 MethodDef 和 MemberRef 间共享部分签名，因此改名变异只修改 MemberRef。

扩展样本中的 IValue.Read 和 AbstractValue.Read 保留各自的 TypeDef 标识和
实例签名。校验无方法体的声明时要求 abstract 与 virtual，禁用 static、final
和 P/Invoke。带方法体的 IValue.DefaultRead、Pair 的构造器和实例方法保留各自
的声明类型。StructValue<int> 通过元数据约束校验，将 struct 改为 class
后拒绝。bind_call 直接处理指向本地 MethodDef 的 MethodSpec 时只接受单个 Int32 实参，外部 CreateSpan
另按签名绑定。计划层通过 close_method 关闭其他受支持的本地静态泛型方法。

PrivateFailure.GenericFactory<string> 和 FailureOwner.GenericNestedFactory<string>
由真实 MethodSpec 闭合，分别验证同类私有构造器和私有嵌套类型。绑定器保留
调用方法的 MethodDef，用于判断是否可访问同类私有构造器。另传 int_context
决定是否允许将 Span<!!0> 视为 Span<int>。String 实参仍有同类访问权限，
但不能绑定调用方泛型参数对应的整数视图。显式 Span<int> 和 ReadOnlySpan<int>
不依赖这个开关。缺失调用方身份或改为无关泛型调用方时，私有构造器必须拒绝。
首次联验中，派生自 System.Exception 的声明类在 close_method 阶段报告
unknown framework constraint type。失败输入是只包含第一个泛型工厂的扩展 DLL，
SHA-256 为 f668fd30cbd09cb2625dcb6fbe2b49a0f972301d69313e862384acd25c0fc8c2。
此检查发生在方法绑定前，复跑必须同时保留正确的框架程序集约束与调用方身份。
修复后在 Windows x64、SDK 10.0.403 和 MSVC 19.44.35229 上按上方命令复跑，
两个泛型工厂均通过，当时扩展 DLL 的 SHA-256 为
5541a5b4a2074e402f76dd19dab741fc1aad46e4dc9f59b2598663a1ec90456f。

Span<int> 和 ReadOnlySpan<int> 各验证两种数组构造器、两种 Slice 及 IsEmpty。
另测两种视图的 void* 构造器，绑定参数限定 StackPtr 与 I32。动态 stackalloc
转只读视图还会调用声明在 Span<T> 上的单向隐式转换。拒绝篡改为 int*
参数、错误的泛型变量或将只读 Slice 的返回类型改成可写 Span。
Array.Copy 绑定三、五个参数的 Int32 索引版本，Array.Clear 绑定一、三个参数。
另测三参数长整型 Copy 和两参数 IndexOf(Array,Object)，分别保留 I64 索引与
Object 参数。Array.Empty、Fill、IndexOf、LastIndexOf 覆盖九个 Int32
闭合调用。检查开放调用、UInt32 实参和错误泛型变量的拒绝路径。
Array.Reverse 测试 Array 和 Int32[] 两类接收参数，均覆盖整个数组和指定范围。
泛型 Reverse<T> 只允许通过 MethodSpec 以 Int32 闭合。

Array.Sort、MemoryExtensions.Sort 各取单数组或单视图及键值对重载。
Tuple.Create 取 1、2、8 个 Int32 实参。每个实参单独替换成 UInt32 后都应拒绝。
双实参的第二个形参改成 !!0、八元组返回值中的 Tuple<!!7> 改用 !!6
也必须拒绝。当前实参虽全为相同类型，仍按原始泛型变量序号核对。
所有七个调用另测开放 MemberRef 和将对应 AssemblyRef 主版本改为 9 的拒绝路径。

IsNullOrEmpty 和 IsNullOrWhiteSpace 的静态 Boolean(String) 声明只走已登记的
CoreLib。独立绑定器应拒绝两条真实 MemberRef 及改成实例、Int32 返回或 Object 参数
的变体。运行期真值、空值短路和补齐依赖后的恢复见 bcl_audit/string_whitespace.py。
其余字符串覆盖相等和不等、两到四个字符串的 Concat、两种 Substring、静态和实例
Equals、IndexOf(char)、包含 StringComparison 的 StartsWith 和 EndsWith、字符与
字符串重载的 Contains、Replace。另测
StartsWith(char)、EndsWith(char) 与带 StringComparison 的 LastIndexOf、
Contains 和静态及实例 Equals。另测 IndexOf(string)、LastIndexOf(string)
和单参数 StartsWith(string)、EndsWith(string)。枚举值是否为 Ordinal
由执行层判断。bool 和 char 在求值栈上表示为 I32，绑定时仍核对原始签名。
按 .NET 10 参考程序集核对两种静态 CompareOrdinal，另测包含 StringComparison
的两种静态 Compare 与三种实例 IndexOf。CompareTo(string)、Compare(string,string)、
Compare(string,string,bool) 与 IndexOf(string,int,int) 连同前述四个单参数重载
都应绑定为 StringExtra。对这八个重载核对实例与静态调用约定，逐一替换形参
为 UInt32 或将方法名改成类型名都应拒绝。显式 StringComparison 改成 Int32 也应拒绝。
此处只核对元数据绑定，区域性行为须单独验证。
字符版 IndexOf 和 LastIndexOf 均覆盖单字符、指定起点以及指定起点和数量。
两个单字符声明保留原绑定，四个范围声明须由原版 CoreLib IL 实现。
独立绑定器对四个范围声明、以 UInt32 代替任一 Int32 边界、以 UInt16 代替
任一 Char 均须拒绝。可单独运行 typed_bind.exe --string-ranges extended/bin/CSharp14.dll
检查这六个 MemberRef。正常五文件驱动仍包含此组核对。
另测 IndexOf(char, StringComparison)，拒绝把 Char 改成 UInt16。
另测 Remove、Insert、PadLeft、PadRight、
Trim、TrimStart、TrimEnd 共十三个重载。另核对 Trim(char[]) 接收字符数组，
把字符数组改成 Byte[] 或用 Int32 替代填充字符时拒绝。

委托覆盖相等与不等、Target、
HasSingleTarget、Combine、Remove 和 RemoveAll。RemoveAll 的两个参数与返回
类型分别替换为相邻 TypeRef 后必须拒绝。Roslyn 对字符串 ToString 和
委托 Equals(object) 引用 System.Object 的槽位，前者限定字符串接收者，后者与
普通对象共享 Equals 实例槽。实际调用指令与接收者的匹配由独立的验证器检查。
GetInvocationList 与单参数 Combine 之间使用独立的 DelegateArray 描述，
需要精确的 System.Delegate[] 元素身份。Clone 返回 Object。

另测 Object.Equals、ReferenceEquals、MemberwiseClone、TypedReference 的
ToObject、GetTargetType、TargetTypeToken、SetTypedReference 和 Type.GetTypeFromHandle。
将 Object 形参改为 String、TypedReference 改为 Int32 或 RuntimeTypeHandle
改为相邻 TypeRef 均应拒绝。该测试只验证调用描述，未执行 SetTypedReference。
实例 Equals(Object) 与 GetHashCode() 分别要求 Boolean 与 Int32 结果。
互换结果类型、改变 Equals 的实例调用约定或改成 String 参数均应拒绝。

ThrowHelpers.cs 覆盖 ArgumentOutOfRangeException 九个闭合为 Int32 的 ThrowIf*
泛型方法、ArgumentNullException.ThrowIfNull(Object,String) 与 ArgumentException
的 ThrowIfNullOrEmpty 和 ThrowIfNullOrWhiteSpace。两个字符串检查、三个正负与零检查
以及四个大小和两个相等比较均需登记 CoreLib，独立绑定器拒绝其原签名。只保留
ThrowIfNull 的 0 号入口。../bcl_audit/range_guards.py 验证九个原版泛型
方法的 Int32、UInt32、Int64、UInt64 实例、参数名、ActualValue 的类型和值、HResult
和消息哈希。每次捕获还会排除同宽但符号不同的装箱类型。四个 EqualityComparer<T>
闭合实例应分别只初始化一次。独立绑定器拒绝以上四种整数实例，另测拒绝开放
MemberRef、把 !!0 改为 !0、把参数名改为 Object、错误程序集版本。Extra.cs 另核对
ThrowIfNull(void*,String) 的 StackPtr 形参，拒绝替换成 int*。
对照执行使用 ../priority/verify.py，五组输入取零、正负一和两个 Int32 极值。
该组验证有无异常及异常类型。../bcl_audit/string_argument_guards.py 对两个字符串
检查另验 HResult、消息长度、显式参数名、编译器代填参数名和 null 参数名。
2026-12-18 自检时，普通与插桩 C11 宿主分别通过 ThrowHelperCases 的 12 个入口、
60 组输入。该次 Priority.dll 的 SHA-256 为
380066f0222329224df3436426cb3f99dff3bbeb97f435b87b74b52b4b6405c4。
参考端为 .NET 10.0.14。新增其他样本会改变整个 Priority.dll 的摘要。

扩展样本覆盖 32 个框架异常构造器，含 18 个 System.Runtime 无参形式、
Exception 的消息与消息加内异常、InvalidOperationException 的消息加内异常，
以及 System.ComponentModel 的三个异常类各三种构造。每个构造器都要拒绝对应
AssemblyRef 主版本改为 9 的输入。另测 Message、HResult、InnerException 和
GetBaseException。ArgumentNullException(string)、ArgumentException(string,string)
另按参数名语义绑定。拒绝伪造的 TypeInitializationException()，该类型无公开无参构造器。另测
System.Runtime.AmbiguousImplementationException 的正确命名空间，拒绝将
Runtime. 前缀放入 System 命名空间内的类型名。

本地异常在绑定时保留叶类型的 TypeDef。独立测试覆盖公开、程序集内和同类私有
无参构造器、私有嵌套类型的可见性，以及经由受保护抽象父类构造器的调用。
每层访问权限按该次调用的直接调用者检查。每一层只允许顺序加载 this 和各实参、
call 直接父类同签名构造器、ret。FieldFailure 的公开可写实例 Int32 字段允许由
异常分配器置零。将该字段改成私有、静态、只读、UInt32 或 String 都应拒绝。
拒绝额外调用、类型初始化器、整数参数、
无法访问的私有成员、直接创建抽象类、跳到同级构造器和错误的框架基类。
异常抛出及捕获行为由执行测试核对。

Extensions.cs 中的 BindExtensions 通过 189 个静态包装方法及另一个类型的终结器调用，
单独核对 Object.Finalize 和 GC 的九个入口、Type.GetField、
TypedReference.MakeTypedReference、AppDomain、StringBuilder、Rune、ArraySegment、
Byte Span、BinaryPrimitives、ValueTuple 与 Action<int>。从每个包装方法末尾
的 call、callvirt 或 newobj 读取真实令牌，检查绑定类别。替换成员名和直接
TypeRef 的程序集版本后应拒绝。GC.GetGeneration(WeakReference) 检查弱引用根操作，
带 BindingFlags 的 GetField 检查单成员查询。两者分别拒绝值类型冒充弱引用、
引用类型冒充 BindingFlags。另拒绝 StringBuilder.AppendJoin<decimal>、
ArraySegment<long>.Count、混合 Int32 与 UInt32 的 ValueTuple.Create。
Span<byte>.Length 和 Action<int>.Invoke 分别与原扩展程序集中的 Span<sbyte>
和 Action<double> 负例对应。本地消息、消息和内异常构造器必须原样转发，
将消息改成 this，或同签名转发给需要参数名的基类构造器，均须拒绝。
初次 /O2 编译时，补充本地异常样本前的独立 DLL 在 0x0a00001e 拒绝了
Rune(Int32)，其签名是 20010108。Rune 绑定器将参数描述改为固定数组后通过，
避免静态 initializer_list 引用的存期问题。后续 Rune(Int32) 已迁移至 CoreLib 原版
IL。Scalar 保留对 newobj、类型、签名、成员名与程序集版本的核验，独立原生绑定器
必须拒绝该声明及其变异。Rune.ToUpper(Rune,CultureInfo) 与
StringComparer.Create(CultureInfo,bool) 应保留区域性参数，替换其 TypeRef 后拒绝。

SerializationForward 的本地构造器仅将 this、SerializationInfo 和 StreamingContext
转发给直接框架基类的受保护构造器。核对本地 MethodDef 和反序列化操作标识。
单独绑定基类 MemberRef（包括指定调用方）、将 call 改成 newobj、重复第一个实参，
以及再经一层本地基类转发均须拒绝。这里只验证调用形状，不执行反序列化。

另测 AppDomain.BaseDirectory 与 Microsoft.VisualBasic.Core 中的 NewLateBinding.LateIndexGet，拒绝将命名参数的
String[] 改为 Object[]。ArgIterator.End、GetRemainingCount 和 GetNextArgType
分别返回 Void、Int32 和 RuntimeTypeHandle。
Enumerable.ToArray 的引用类型实参覆盖 Assembly 与 AssemblyLoadContext，拒绝 Type。

常量目录以 StringComparison 的真实 TypeRef 查找 OrdinalIgnoreCase，核对六个字段，
拒绝错误大小写、其他枚举的字段与 TypeDef 冒充的 TypeRef。另测
FieldInfo.GetRawConstantValue 与 Decimal(Int32)，拒绝 Decimal(Byte)。
FieldInfo 另核对 IsLiteral、IsStatic、IsInitOnly、Attributes 和 GetValue(Object)。
三个标志必须返回 Boolean，Attributes 必须返回 FieldAttributes 值类型。
用扩展程序集的 StringComparison 引用生成字段表，按名称查找 OrdinalIgnoreCase，
验证大小写、原始数值 5、枚举类型身份及公开静态常量标记 0x8056。
按 TASK-054 第三阶段核对 Math.Abs(Double) 与 Math.Abs(Int64) 的原始 MemberRef。
独立原生绑定器不装载 CoreLib，这两个精确重载以及把返回值或参数改成 Byte
的变体都必须拒绝并报告状态 5。原版方法体的正向执行另见 ../bcl_audit/math_cases.py。
MathF.Sqrt(Single) 仍核对 MathScalar 绑定，另测泛型参数为 Byte 的 AsSpan 和
BinarySearch。将 Byte 变成 SByte 或替换数学运算参数类型后应拒绝。
测试还覆盖 StringBuilder.Append(decimal)、ICustomFormatter.Format、
AssemblyDependencyResolver(String)、AppDomain 的处理器时间与兼容性开关。
Roslyn 为域及加载上下文的 ToString 生成 Object.ToString 的 callvirt。除了
核对该引用，另在内存副本中将 MemberRef 父项改成两个类型各自的 TypeRef，
以核对显式重写，拒绝静态签名及错误程序集版本。

MemoryManager<Int32>.GetSpan、IMemoryOwner<Int32>.Memory 和 IPinnable 的
Pin、Unpin 保留各自接口与返回类型。IObserver<Int32> 的三项通知和
IObservable<Int32>.Subscribe 保留观察者、订阅对象的不同身份。
拒绝 MemoryManager<UInt32> 和 IObserver<String>。CallSite 的 Create、Update
与 CallSiteBinder.BindDelegate<T> 使用 Func<CallSite,Object,Int32>，替换为
返回 UInt32 的委托后必须拒绝。以上仅核对绑定，不执行这些回调。

SiteCache 直接派生自 CallSiteBinder。核对编译器生成的无参基类构造调用和
CacheTarget<Func<CallSite,Object,Int32>> 的闭合调用。声明签名为 300101011E00，
其中 1E00 指向方法的第一个类型参数。改为 !0 或 !!1、直接使用开放声明、
将委托结果改为 UInt32、替换程序集版本均应拒绝。受保护成员的调用权限由
指令验证层另查，这里不将签名匹配视为已通过权限核验。

Task 的 FromResult、FromException、WhenAny 和 WhenAll 测试单个 Int32 的泛型方法实参。
WhenAll 另核对 Task<Int32>[] 与 ReadOnlySpan<Task<Int32>> 两种输入。
TaskBuffer.Packed 的 Task.WhenAll(t, t, t) 触发编译器生成两种本地辅助方法。
核对内联数组容量为三，两个调用分别产生元素地址和只读跨度。将 MethodSpec
末项改为 Task<UInt32> 或把辅助方法的第一条 ldarg.0 改为 ldarg.1 均应拒绝。
ContinueWith 的委托参数为 Func<Task<Int32>,Int32>，将任务结果或委托返回值
改成 UInt32 均应拒绝。另测 List<Int32>.ConvertAll、DateTime(Int64)、
DateTime.Ticks、TimeSpan.Parse(String) 与 TimeSpan.ParseExact 字符跨度重载。
拒绝 UInt64 冒充日期刻度，ParseExact 静态方法签名不可改为实例调用。

Async.cs 只编译为 Release 类库。验证 TaskCompletionSource<Int32> 的无参构造、
带状态对象的构造、Task 属性和完成、故障、取消方法。拒绝 UInt32 投影和用
String 替换构造器的 Object 参数。
Direct 和 Configured 分别生成普通与 ConfigureAwait(false) 状态机。All 和 Any
使用 WhenAll 与 WhenAny，分别需要 TaskAwaiter<Int32[]> 和
TaskAwaiter<Task<Int32>>。核对
AsyncTaskMethodBuilder<Int32> 的方法、嵌套等待器身份，以及 Start 与
AwaitUnsafeOnCompleted 的封闭 MethodSpec。将 !!n 改为 !n、将结构体改成
引用类型、互换两个等待器字段不同的合法状态机，均应拒绝。这里没有运行
MoveNext 或调度继续任务，执行结果由异步执行测试给出。
Relay 和 Race 使用非泛型 Task 输入，区分 TaskAwaiter、TaskAwaiter<Task>，
以及无结果和有结果的构建器。另验证非泛型完成源的构造、Task 属性、
SetResult 和 TrySetResult。async_negative.h 对六个状态机各做八项隔离变异，
覆盖类型可见性、四个字段的静态标记、重复的 MethodImpl 实现或接口槽，
以及失效的源方法特性。

TraceListener 样本只检查元数据。Extensions.cs 为保留 Debug.WriteLine 的调用点
定义 DEBUG，不执行任何 Trace、Debug 或 ContractHelper 入口。核对监听器基类构造、
Trace.Listeners、集合 Add 与 Clear、Debug.WriteLine(String) 以及 TriggerFailure。
仅接受直接派生、已密封且同时重写 Write(String) 和 WriteLine(String) 的类型。
直接调用与集合调用都检查 Write、WriteLine、Flush 和 Close 四个重写槽。验证开放类、额外
MethodImpl、Equals(Object) 重写、newslot、缺失 virtual 或 Object 代替
String 均无法参与监听器分派。核对 Debug.WriteLine(Object) 的独立签名，
不推断任意对象转换及输出行为。

Task<Int32> 的 Result、GetAwaiter 和 ValueTask<Int32> 的值构造器从 TypeSpec
恢复接收者类型。拒绝 UInt32 替代 Int32。另测 List<Int32>.Add 的 !0 参数、
Convert.ToInt32(String)、Uri(String)、Uri.Port、TimeSpan.FromTicks、
Environment.CurrentManagedThreadId 和 RuntimeHelpers.IsReferenceOrContainsReferences。
后者核对本地值类型的 GC 字段布局、枚举、引用类、数组与 ValueTuple，
拒绝未实现的 KeyValuePair 投影。GetSubArray 核对 Byte、Char 与 Boolean 数组，
拒绝同宽 SByte 替代。另查 Type 的 Name、FullName、Namespace、IsEnum、
IsValueType 以及 Guid.Parse(String)、Memory<Byte> 和 ArraySegment<Byte>。
Roslyn 将 Type.Name 发射为 MemberInfo.get_Name，保留与异常来源方法共享的
MethodName 槽，其他四项使用 TypeProperty。接收者范围仍由执行验证器检查。

TASK-051 的运行时证据独立于本绑定器。2026-12-18 在 Windows x64 用
../priority 的 Priority.csproj、oracle 和 verify.py 仅纳入 Runtime21.cs，
生成 Priority.dll 的 SHA-256 为
1de522b321f3676dd2f8f3de88b1976b6bd5486a0a7a299f476b6ad747da1af7。
用相同 DLL 及 .NET 10.0.14 的 cases.tsv 比对，上一候选对六个方法均返回状态 5。
本轮普通宿主和追踪宿主均匹配六个方法的三十行结果，覆盖嵌套结构体、
枚举、数组、可空值和元组的引用分类，另查切片复制隔离、UTF-16 单元与范围错误。
该组未验证动态代码生成能力或任意外部泛型布局。
Expression.Lambda 的类型实参使用 Func<Int32,Int32>，拒绝返回 UInt32 的委托。

DelegateAccess.dll 包含 Delegate 与 MulticastDelegate 的两组构造器、
CombineImpl、RemoveImpl、GetMethodImpl、GetObjectData，以及 Delegate 的
DynamicInvokeImpl，共 13 个不同签名。另改成静态调用约定或 UInt32 返回值，
检查原引用不能继续绑定。仅 Probe 在参考运行时执行这些委托，
NovaCLR 的运行行为由 priority/delegate_protected 另行验证。

同一文件的 VarargBindings 包含三个静态 __arglist 声明和五个调用点。读取 IL 中
call 的真实操作数。SDK 10.0.403 在 Empty 方法中直接调用 MethodDef，即使
MemberRef 表还存在签名 05010808。Pair 调用的 MemberRef 以 MethodDef 为父，
签名 05030808410808 中 41 分隔一个固定参数与两个可选参数。Call.method 保留
目标 MethodDef，Call.id 是固定参数数目，调用签名包含全部参数。另测零固定参数、
同类型访问私有成员，拒绝缺失或重复分隔符、错误名称、UInt32 参数或结果以及
缺少调用者身份的私有访问。该入口不运行可变参数栈帧。

另测 StrongBox<int> 构造器和 IStrongBox.Value，拒绝 StrongBox<uint>。
ReadOnlySpan<object>.CastUp 仅允许 String 实参，拒绝 Type。
String.Create<TState> 在缺少具体回调类型的样本中只接受空回调，验证状态类型
Int32、String、Object 与本地类，拒绝 UInt32。

扩展分派保留 MethodSpec 的原始实参种类。只有目标允许时才可传入非 Int32
实参。测试覆盖字符视图、格式化、枚举、委托枚举与字节视图的特定类型，
另核对 Array.Exists、ConvertAll、Resize、Memory、Nullable、AssemblyLoadContext
和 DynamicInvoke。String.Join<string>、String.Concat<string> 接受指定的
字符串序列声明。负例包括 String.Concat<int>、底层类型为 Byte 的枚举、Nullable.Compare<uint>、
格式化 Decimal、混合 Int32 与 Int64 的 ConvertAll，以及不受支持的内存转换。
泛型参数超过八个时只允许 System.TupleExtensions 的三个指定方法，
此处用 9 个和 21 个 Int32 的 ToTuple 调用复验。
对 TypeDefOrRefEncoded 解码器另用隔离的字节片段核对第 1、32 行、
行号零、截断、过长编码、非 TypeRef 标记、超范围引用和保留前缀。

另测 BitConverter 字节与整数转换、Buffer.GetByte、数组只读视图、StringComparer、
字符串字符枚举器、ITuple.Length、CSharpArgumentInfo.Create 和 StringBuilder.AppendJoin<int>。
AsMemory<char> 与 AsMemory<int> 保留不同的数组来源和视图类型，拒绝以同宽 UInt16
冒充 Char。Span 排序与二分查找接受末项为 IComparer<int> 的特定 MethodSpec，
拒绝 Comparer<int> 实参及将接口实参改为 IComparer<uint>。这些测试只检查调用描述，
比较器运行期是否为空或确属受支持的默认比较器由执行测试确认。

负例只改隔离副本。System.Object 的无参构造签名与业务 MethodDef 共用同一
#Blob。初测写入共享字节会在加载阶段出现 Invalid MethodDef calling convention，
现只替换 MemberRef 的签名索引，确保进入绑定器后才拒绝。

LINQ 的 Enumerable 来自 System.Linq，参数中的 IEnumerable`1 来自
System.Runtime。两个引用均要求版本 10.0.0.0、中性区域、公钥标记
b03f5f7f11d50a3a 和零标志。First、Last、Single、三个 OrDefault 变体、
Count、Any、Contains、ElementAt 和 ElementAtOrDefault 的 MethodSpec
只能使用单个 Int32。Sum(IEnumerable<int>) 和 Sum(IEnumerable<long>) 直接绑定
非泛型 MemberRef，后者要求 LongArray 与 I64 结果。
Min 和 Max 各验证普通 Int32 与显式泛型两种形式。三个 OrDefault 变体
分别验证省略和指定默认值两种重载。Int32 序列的首个参数投影为 IntEnumerable，
Int32 索引与查找值和显式默认值的 !!0 参数分别核对。另测 LongCount
返回 I64、Any 与 FirstOrDefault 的谓词、Contains 与 Min 的比较器、
Max 的选择器，以及两个 ElementAt 系列的 System.Index 重载。
拒绝开放调用、长整型求和的 Int32 结果、错误实参及跨程序集类型冒名。普通签名和局部变量
仍不接受任意 IEnumerable。此处只验证绑定，不验证枚举或异常语义。

日历静态方法按 System.Runtime 10.0.0.0 的声明签名核对。DateTime.IsLeapYear
返回 Boolean，ISOWeek.GetWeeksInYear 返回 Int32，两者交换签名后均应拒绝。
DateTime.DaysInMonth 另带月份参数。绑定后直接调用 C++ 日历组件，验证年份
1 至 9999 中的世纪年、闰年二月和 ISO 长短年样本。ISO 年的总周数可由该年
12 月 28 日所在的 ISO 周次独立核对。超出年或月的范围应返回
System.ArgumentOutOfRangeException 且保留原输出。未使用宿主系统时钟或时区。

范围限模块内绑定描述、拒绝路径及日历组件。其余泛型约束、未列出的 BCL 重载、调用执行、
对象寿命、虚派发与委托副作用须用各自的执行测试验证。
