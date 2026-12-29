TASK-025 闭合泛型约束

1. 先用同一 .NET 10 DLL 上的 MakeGenericMethod 和 MakeGenericType 获取独立结果。
   比较普通与重载方法、类、结构、接口、继承、多形参依赖和构造函数。
2. 以本模块的 TypeDef 或 MethodDef 和有序 TypeNode 实参为入口，核对 GenericParam
   的数量、编号与标记，再解析所属的 GenericParamConstraint。同模块定义从原表读取。
   跨模块声明和约束按显式绑定的不可变映像解析，保留每个 TypeDef 的真实归属。
3. 对资格标志、直接约束、继承关系和接口闭包分别检查。遇到未支持的类型拒绝，
   不以简单名称或相同大小替换类型。限制访问总量和递归深度。损坏标记、循环、
   跨映像表及非法索引另用负例验证，失败不发布实例，也不执行构造函数。

仅比较闭合资格。完整签名、行为兼容和反射仍由 TASK-025 其他阶段验证。

接入

在 read_method_spec 完成且目标为本地 MethodDef 时，将 pe、tables、spec.method_token、
spec.arguments 依次交给 metadata::validate_generic_constraints。TypeDef 可直接传
本地类型 Token 和已经解码的实参。传入的实参须来自同一模块。同一检查不适用于
外部 MemberRef 或尚未闭合的声明类型。ParseError 的 3 表示格式或关系损坏，
4 表示身份缺失、视图不匹配或多义，5 表示不满足或尚不支持，7 表示触及
单次构造 64 个参数、64 层继承或 2^20 次访问等限制。未使用的宽泛型声明
不会占用本次构造的形参数量。

泛型声明类型上的本地泛型方法改用 validate_generic_method_constraints，
依次传 pe、tables、MethodDef Token、声明类型实参、方法实参。方法表的所属类型
由 TypeDef.MethodList 确定。两个接口均在当前调用内验证构造出的本地闭合类型。
旧接口若缺少泛型声明类型实参会拒绝。每个调用独立保留最多 4096 个类型描述、
每个已访问模块最多 65536 个 GenericParam 行和全局 65536 对比较结果。不会缓存
到其他加载实例或后续执行。new() 检查只读取公开实例无参构造的标记和签名。

元数据覆盖 14 个 CLI 基本标量、string、object、部分标准类型、本地与外部普通
或闭合泛型类型。数组保留向量与多维的区别、秩、大小和下界。数组赋值允许
引用元素协变及约化后等价的整数或枚举元素，普通泛型实参仍按实际身份比较。
集合接口区分只读协变与可写不变，IComparable<T> 按逆变检查。类型与方法的
泛型约束、继承、接口声明和变体位置均在所属模块中解析。

只有声明了 allows ref struct 的位置可以传入受支持的引用样式结构。
数组或无相应许可的嵌套实参仍拒绝。C# unmanaged 的特定 modreq 按 .NET 10
MakeGenericMethod 的运行时值类型约束检查。该判定不能证明没有托管字段。
指针和函数指针不能直接作为泛型实参，指针数组的约束对照见第十二轮。
任意修饰符、完整框架接口图和引用样式结构的执行仍未验证。

跨程序集闭合的补充设计

对同一份 Caller 和 Remote 同时走直接查找和只登记两份映像的目录。目录必须
确认目标映像、方法及类型归属。仅在签名比较中，未登记的外部范围可按完整
AssemblyRef 和类型路径逐项比较。已登记的同名程序集、版本冲突、转发失败
和依赖共享均遵守实际绑定。方法签名相符不授予执行资格，泛型实参仍需核对
声明类型和方法各自的约束。检查窄整数、无符号数、原生整数、数组和标准
数值接口时，使用 .NET 10 反射给出的闭合结果，保留有符号性和数组形状。
通过元数据检查的非 Int32 实参不得冒充内部标量执行器的 Int32 投影。

嵌套声明的变体位置

返回值为输出位置，参数为输入位置。进入泛型实参时按该声明对应序号的
GenericParam 继续组合方向。两个逆变位置组成协变位置，不变位置保持不变。
已绑定的框架声明与其他声明一样经实际 TypeDef、GenericParam 复核，并将其加入
本轮待检队列。只有未绑定而且 AssemblyRef 完整身份符合受支持框架时才使用
有限的标准位置规则。真实构造的类型仍须独立核对实参及其约束。检查变体位置
不授予执行权限，已占用但不匹配的身份和缺失转发目标均不能降级到符号规则。

目录用法

1. 在 close_linked_method_spec 的第八参数传 AssemblyCatalog 指针。调用方与
   目标的 PE、Tables 必须来自各自同一份字节。目录的 add 可用于声明映像
   和仅参与类型转发的外观。需要读取其他程序集的继承、泛型形参和接口表时，
   对定义所在程序集调用 add_view。短期输入的 add_view(pe, tables) 保存有界
   快照，宿主持有的不可变映像可用共享所有者重载。仅 add 的第三方条目
   没有可读定义时返回 4，不从文件系统补齐，也不凭 MVID 复用其他上下文。
2. 受支持的系统类型只按完整标准身份归一。System.Runtime 的公钥标记为
   b03f5f7f11d50a3a，System.Private.CoreLib 为 7cec85d7bea7798e。两者版本均为
   10.0.0.0，区域性为 neutral，完整公钥归一后标志为 0。已登记的同名范围
   必须能按真实绑定和转发链解析。List<T> 等声明从显式提供的真实定义表读取。
   集合测试同时提供 System.Collections、System.Runtime 与 System.Private.CoreLib。
3. 成功后 origin 属于调用方，method_token 和 declaring_type 属于目标。
   declaring_origins 为空且 arguments_from_source 为真时，两棵实参树都用
   调用方 Token，包括第三程序集 TypeRef。为假时都用目标 Token。调用方需保留
   原始加载关系，不能把别的模块的同号 Token 当成本模块定义。使用
   MethodTypeResolver 重载时按既有加载上下文决定共享关系。该回调只提供
   调用与目标两个可读视图，其他加载代际的同名定义不得代替其中任一视图。
4. 继承成员的 referenced_type 是原 MemberRef 指向的目标类型，declaring_type
   是实际持有 MethodDef 的类型。两者不同则先检查原类型全部约束，再将基类
   的类型参数表达式代入原实参，最后验证实际声明与方法约束。基类没有使用
   的原实参仍须满足派生类型约束。普通 MemberRef 的父级若是非泛型 TypeRef，
   只有查找到已构造泛型基类上的公开静态成员时才从本入口闭合。限定在同一
   目标模块内沿基类查找。方法声明改动的对照见相邻 method_identity 测试。
5. 混合来源的基类投影保留调用方方法实参。声明实参按列表顺序连续先序遍历，
   下标从零开始，每个节点都占一个位置。declaring_origins 为 Class、
   ValueType 和自定义修饰符记录位置、完整 Token 及 Source 或 Target。GenericInst 的
   第一个子节点也须登记。解析每个命名类型时单独核对记录，不能用同号 RID
   替换定义。原始派生类型和投影后的实际声明均须通过约束检查。结果只提供给
   元数据消费者，单一范围的执行投影遇到非空来源表返回 5。

独立复跑（仓库根目录的 x64 Developer PowerShell）

$root = $PWD.Path
$work = Join-Path $env:TEMP ("novaclr-constraints-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
$sources = @("assembly_refs","linked_generic","method_identity","generic_constraints","pe","tables","signature","type_spec","image") | ForEach-Object { Join-Path $root "src/metadata/$_.cpp" }
$sources += "$root/src/base/sha256.cpp"
Push-Location -LiteralPath $work
try {
    cl.exe /nologo /std:c++17 /utf-8 /EHsc /W4 /WX /O2 /DNDEBUG /MP1 /I"$root\src" /I"$root\include" @sources "$root/tests/compat/constraints/constraints_test.cpp" /Fe:generic_constraints_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'compile' }
    python -B "$root/tests/compat/constraints/verify.py" --native "$work/generic_constraints_test.exe" --out "$work/cases"
    if ($LASTEXITCODE -ne 0) { throw 'compare' }
} finally { Pop-Location }

集成后可执行 ctest --test-dir $b -R '^managed_generic_constraints$' --output-on-failure。
独立驱动每次重建本地和跨程序集夹具，以同一份字节产生 .NET 参照和原生输入。
--out 接受尚不存在的目录并保留全部输入。省略时只在失败后保留临时目录。

第十二轮指针与函数指针数组

直接把指针或函数指针传给泛型形参是不合法的。包含此类元素的数组本身是
引用类型。先在合法 C# 数组上用 ResolveMethod 和 MakeGenericMethod 核对
闭合资格，用同一 DLL 中的无参静态调用验证参照。NovaCLR 依次检查签名解码、
类型和方法变量替换、约束、命名节点来源。未支持的执行投影必须明确拒绝。

替换保留数组形状、指针层级、每个函数指针的调用约定、返回位置、参数位置与
有序修饰符。实参树中的类型令牌和修饰符令牌都应指向实际引入它的模块。
约束按运行时类型身份检查，不能把指针元素当作可装箱的整数或对象。保留既有
的深度、节点数量和遍历预算。用直接指针、非法嵌套位置、错误修饰符及超深
类型作负例，失败后再检查原始合法调用。

复跑入口沿用上方命令。linked/Caller/SignatureArrays.cs 在真实调用点获得
MethodSpec，再用运行时反射构造每组 Assign<X,Y>，约束是 X 可以赋给 Y。
linked.txt.arrays 首行是调用点数量和约束方法的 Token。后续逐个记录入口名、
MethodSpec 与命中的 MethodDef，再按源类型、目标类型的顺序写出判据矩阵。
末三行记录本地调用和同一泛型调用位置的两次相反替换。

例如 int*[] 既不能赋给 uint*[]，也不能视为 object[]，但可以赋给 Array。
int*[][] 的直接元素是数组，因此允许赋给 object[]。对于元素是函数指针的
数组，运行时类型区分托管与非托管函数指针，并比较返回和各个参数类型。
Cdecl、Stdcall 或携带 SuppressGCTransition 的非托管签名可以得到同一运行时
类型。ref、in、out 在本组调用中也可以对应同一 ByRef 类型。这些相等关系只
用于约束。原签名树仍逐节点核对每个调用约定、位置、修饰符和令牌。

linked.txt.lift 来自替换后的 Remote。同一调用点经 ArrayLift<ClientMarker>
解析到 PairSlots 中的 Read。嵌入的两个调用约定修饰符和 Native 来自目标，
两个 ClientMarker 来自调用方，两个类型都使用本模块的 0x02000002。按树的
先序位置逐个核对五个来源。ResolveMethod 的 ReflectedType 为派生类型，
重新闭合的方法以基类为 ReflectedType。核对实际声明、模块、方法令牌、泛型
实参和两次调用的值，不要求两个反射对象相等。

2026-12-27 作者自检。Windows x64、MSVC 14.44、/W4 /WX /O2 /MP1、
SDK 10.0.403、运行时 10.0.14。最初的 15 个样本均能解码，两个普通数组
闭合，另 13 个合法指针数组在实参替换时返回 5。修复后 15 个均命中相同
的 MethodDef。正式夹具从独立快照重新编译，31 个站点在两个绑定入口分别
核对，961 对约束有 146 对接受、815 对拒绝。另验本地闭合 1 项、同一令牌
替换 2 项、继承投影 1 项、独立反例 10 项及恢复。负例包括直接指针和函数
指针、坏调用约定、void 参数、错误程序集身份、修饰符越界或缺失及过深的
指针链。投影只提供元数据。包含这些实参的闭合结果不能进入 Int32 执行器。
暂不支持含实例调用约定或变参的函数指针数组闭合。

linked.txt.arrays   c6df78e16bde531c4d5f4df7a5bbfdc0c85fa11a9150bb0aa3f03cf8c4a94c39
linked.txt.lift     366ca24a1836a07325da255d61818ed585ea90811084526472783f93e41f9f8a

第十一轮嵌套框架变体

沿用上方独立复跑命令。Variance.cs 的本地类型逐个改写 GenericParam 的
不变、协变、逆变标记。每组用新的 .NET 10 加载上下文分别执行 ResolveType
和 MakeGenericType，然后让 NovaCLR 对同一份字节验证声明位置。原实现即便
已经绑定了框架定义，遇到仅凭简单规则无法判断的嵌套声明仍会返回 5 和
unknown nested generic declaration。Comparison、Predicate、Converter、
IObservable、IObserver 的合法位置在接口和委托中都可能受影响。

未登记框架时，仅对完整标准身份、命名空间、名称和元数吻合的受支持声明
使用符号规则。Comparison、Predicate、IObserver 各有一个输入，IObservable
有一个输出，System.Converter 依次为输入、输出。这些规则只检查变体位置。
同一程序集内的 VarianceCases.Converter<T,U> 按它自己的声明检查。
新加 42 组含两个方向组合、双重逆变、本地同名声明及委托。连同已有的
150 组共 192 组，.NET 10 接受 102 组，另 90 组抛出 TypeLoadException。
对一个合法逆变声明分别改变程序集名、版本、区域、公钥标记、标志或类型
命名空间，六个变体分别拒绝，再分别恢复到原始映像验证。

跨程序集参照见 linked.txt.declarations。首行为开放的 MethodSpec。其余各行
依次为调用点、闭合令牌、真实目标方法及代入 Exchange<T> 后的目标方法。
末列为 0 表示 .NET 10 拒绝代入。五个调用点均核验真实程序集、闭合参数和
调用结果。IHandlers 检查上述五种声明。IStream 还使用仅能通过真实定义
确认的 IAsyncEnumerable。IChannel 的三组输入检验 IObserver<string>、
IObservable<object> 的赋值方向，引用类型参数符合，任一处换成 Int32
就无法应用相应的变体转换。

两个跨程序集入口都要通过带有完整视图的五个调用点，检查非标量实参未获
执行许可。未提供框架映像时仅 IHandlers 可用符号规则通过。分别缺失转发
目标、仅登记目标索引时各有五次拒绝。另在独立副本中去掉真实 IObserver
的逆变标记或增加值类型约束，分别以状态 3 和 5 拒绝，切回原目录应恢复。

2026-12-26 作者自检。Windows x64、MSVC 14.44、/W4 /WX /O2 /MP1、
SDK 10.0.403、运行时 10.0.14。独立快照从源文件重建，本目录和相邻
linked_constraints 的 verify.py 分别通过。本轮 192 个声明位置结果与参照
一致，六项身份反例均拒绝并恢复。
五个闭合调用分别走两个入口，Exchange<T> 的代入一次接受、四次拒绝。
缺视图和只登记索引的十项拒绝，以及两项改写框架声明的拒绝与恢复均通过。
按第十轮 Wasm32 命令的选项编译两个入口。使用相同 DLL 和参照文件比较
Windows 与 Node，基础 9 行、跨程序集 9 行、相邻约束 4 行、上下文 18 行
逐行一致。相邻检查的三个错误输入分别以相同的诊断退出 1。该自检只覆盖
元数据解析、约束和签名投影，未运行根目录 CTest、浏览器或公开 ABI 调用。

本目录的历史输入与新 DLL 不可混用。另从快照生成时 DLL 摘要会变化。
两份参照文本的摘要在这两次构建中相同。以下是从仓库目录生成的 SHA-256。

Constraints.dll           fb0c1f88882494fa78bf91d000623c4f1dbb29e1f42e77fcb65e87a541cd849f
oracle.txt.variance       cf659e251e37446b9cd61edd5910311f8e56c0f8c7164c7a8951798b5a7b7d2e
Caller.dll                9590cbd68377093e91279a5517c61a4f33ce465fff72091d532aa10e5dd0b8f6
Remote.dll                ea50e383e6ef4d6fcaa5b7957638801facc9f3bc2bbe95c858cad71caea656a6
linked.txt.declarations   2e0c3b33f0374cfc56e2e35a23f6d5814d7599735bc6008621d04144cbd39284

第十轮跨程序集泛型基类设计

原双视图入口 close_linked_method_spec 只在同一目标模块内查找声明。要沿不同
程序集的泛型基类查找，调用 close_method_hierarchy 并显式提供 AssemblyCatalog
或 MethodHierarchyResolver。目录中的原始调用方和起查模块必须与输入匹配，
额外定义模块必须提供有所有者的视图。加载器回调按本次加载代际返回只读视图，
不得在闭合中探测文件系统。缺失、同名冲突、模块键和视图不匹配均拒绝。

1. 确认传入的 MemberRef 或 MethodSpec，保留调用方 !n 和 !!n 两组实参。
   记录起查和实际声明的模块键及 TypeDef。沿每条继承边用当前声明参数
   代入 !n，方法参数只取自外层调用。每层原始实参都要经过约束检查，
   包括后续投影没有保留的实参。用 TypeDef.Extends 独立计算实际基类，
   与查找返回的路径、实参投影及最终声明逐层核对。
2. hierarchy 保存起查类型至实际声明的有序模块与类型。声明树命名节点的
   Hierarchy 来源用 step 指向引入该常量的继承边，Token 属于该层的模块。
   被代入的子树保留各自原始来源。未混入继承边常量时仍可使用单一来源。
   结果的目标 MVID、程序集、类型和方法均指向最终声明。结果中的模块键
   不得脱离实际提供它们的目录或加载代际解释。
3. hierarchy_has_non_scalar 检查路径中每一次实际构造和最终方法实参。
   任一非基础标量都不能授权标量执行，即使在最终声明里已经被擦除。
   调用者未使用的上下文参数不算入这次投影。方法体、静态初始化、签名
   和调用帧的执行许可仍由实际执行入口独立检查。
4. 首先用原始 Remote 编译 Caller。替换时以 REBASED 同时构建本地继承和
   经过 Contracts、Depth 的三层声明。再以 STRICT_MIDDLE 仅替换 Contracts，
   Caller、Remote 和 Depth 的运行输入字节不变。类型与方法实参来自已检查
   的调用方上下文，闭合接口不读取调用方 MethodDef 的全部开放声明。

第十轮对照与定位

与上方复跑命令使用同一目录。保留目录后单独重放跨程序集部分可执行

& "$work/generic_constraints_test.exe" "$work/cases/bin/Caller/release/Caller.dll" `
    "$work/cases/bin/Caller/release/Remote.dll" "$work/cases/linked.txt"

linked.txt.rebased 为起查模块，.middle 为中间模块，.root 为最终声明模块。
.strict.middle 仅替换中间层。两组参照分别在 .paths 和 .strict.paths。
每行依次为入口名、源 Token、实际 MethodDef，失败用 0 结束。成功行随后
记录实际 TypeDef、声明实参和方法实参。S、T 和 M 分别指调用方、起查和
中间模块的定义，减号为无实参。Distinct 的三个模块都有同号 0x02000002，
嵌套结构和数组不能丢失来源。Combined 以 !0 = Int32、!!0 = UInt32 验证
调用点重排。Ordinary 是普通 MemberRef，仅中间层为泛型。

2026-12-26 作者自检，3b234c8 工作区，Windows x64，MSVC 14.44 /W4 /WX /MP1
Release，SDK 10.0.403，运行时 10.0.14。目录和加载回调分别运行两版各 16 行，
共 64 次与 .NET 一致。普通版合计 26 接受、6 拒绝，接受中 14 次为标量实参。
严格版合计 12 接受、20 拒绝，接受中 2 次为标量实参。旧双视图 32 次拒绝越过
模块查找，缺少根定义、仅提供中间层索引、重复登记中间层的 96 次检查均为 4。
保留前序同模块与混合来源断言。实际托管调用只在 .NET 端执行，成功均返回 42。

ErasedName 的当前实参虽为引用类型，原派生类型的 !0 没有提供 class 保证。
仅以实参判断会误放过。现在对直接转传的类型变量同时核对引用类型、值类型、
无参构造和允许引用样式结构的标记。ReferenceFlag 的 class 约束与
ReferenceBound 的具体基类约束都能保证引用类型，严格替换后仍成功。
替换后的 Relation<X,Y> 要求 X 实现 IComparable<X>。只看当前 int 实参会
把 MissingProof 和 DifferentVariable 都判为合法。开放声明检查在独立图中
按定义与位置区分类型变量，沿原始继承表达式代入变量及声明给出的上界。
MatchingProof 给出 IComparable<!0>，DifferentVariable 只有 IComparable<!1>，
即使 !0 与 !1 当前都传了 int，仍须分别接受和拒绝。约束图沿用每次 4096 项、
64 层和 2^20 次访问等限制。完整的开放约束蕴含、所有泛型调用者的 IL 验证和
非标量执行不在本轮结论内。以下 SHA-256 属于仓库目录构建的一组输入。
另从单独快照编译时 DLL 摘要有变化，.mixed、.paths、.strict.paths 摘要
保持一致。重放必须使用同轮生成的 DLL 与参照文件。

Caller.dll                87d290ef6db469a3a4f23563febb9b612a574ce03b9a92bf4ea9e174e2c184e4
Remote.dll                577ae8b39872f8ca5f328cbad2fde134d1755f3bad2dc9f8cd96d674c6e59aa0
Contracts.dll             3f1d76fe8fd54ff759f014e0692ed7574562c160da34f893ed132b23713ca0c5
linked.txt.rebased        8513d59435b1f8ea705c3922bc1b7ce9903e47a639fd3062680cde64777131a5
linked.txt.middle         dafdf2f276049a0c976645cf212f1536d761b41cc570ffdd54e692e9950983c1
linked.txt.root           a2c3caaee7d3edf22a5159415cdd20918e904ff4c2cdfa446f80a652b1343374
linked.txt.paths          076f336cf83dab920cd0cb1772b0dfcd4250ca176f052729e66c74081fad0dd5
linked.txt.strict.middle  b3899dd48c00058a4bb40caffb74628f06cd1d9e99b0338870af3d765d522e26
linked.txt.strict.paths   d1ac0caa95e9670aeeb24aada5766fd10d1e38dc457d51201b3424a91b7aaf7c

第十轮 Wasm32 元数据复验

先运行上方 x64 命令并保留 $work/cases。继续在仓库根目录设置 $packs，
指向可写的 .NET 10.0.14 Emscripten 3.1.56 的独立 packs 目录，包含
Sdk、Cache 和 Python 的 win-x64 包。Node 位于 PATH。以下检查使用 Node
直接读取同一批测试文件，仅验证 Wasm32 元数据与约束逻辑。

@'
import os, sys, subprocess
from pathlib import Path
root, out, packs = (Path(p).resolve() for p in sys.argv[1:])
sys.path.insert(0, str(root / "tests/compat"))
from typed_sdk.wasm import Toolchain
os.environ.update(EMCC_CORES="1", BINARYEN_CORES="1", TEMP=str(out), TMP=str(out))
tool = Toolchain(packs)
units = ["assembly_refs", "linked_generic", "method_identity", "generic_constraints",
         "pe", "tables", "signature", "type_spec", "image"]
files = [root / f"src/metadata/{name}.cpp" for name in units] + [root / "src/base/sha256.cpp"]
flags = ["-std=c++17", "-fexceptions", "-O1", "-Wall", "-Wextra", "-Werror", "-I", root / "src"]
subprocess.run([*tool.cxx, *flags, "-c", *files], cwd=out, env=tool.env, check=True)
js = out / "constraints.js"
subprocess.run([*tool.cxx, *flags, "-sENVIRONMENT=node", "-sNODERAWFS=1", "-sALLOW_MEMORY_GROWTH",
                "-sSTACK_OVERFLOW_CHECK=2", *(out / (p.stem + ".o") for p in files),
                root / "tests/compat/constraints/constraints_test.cpp", "-o", js],
               cwd=out, env=tool.env, check=True)
for args in (["bin/Constraints/release/Constraints.dll", "oracle.txt"],
             ["bin/Caller/release/Caller.dll", "bin/Caller/release/Remote.dll", "linked.txt"]):
    native = subprocess.check_output([out / "generic_constraints_test.exe", *args], cwd=out / "cases")
    wasm = subprocess.check_output([tool.node, js, *args], cwd=out / "cases")
    if native.splitlines() != wasm.splitlines():
        raise RuntimeError("different constraint results")
    print(wasm.decode("utf-8"))
'@ | python -B - $root $work $packs
if ($LASTEXITCODE -ne 0) { throw 'wasm compare' }

2026-12-26 作者自检。上方同组 C++ 代码在 Windows x64 和 Node v26.13.0
分别运行，使用同一批 DLL 和 .NET 10 参照。基础 9 行和跨程序集 8 行结果
一致。包括本轮 64 次闭合和 96 次依赖拒绝。另用同十个对象文件重链相邻
linked_constraints/linked_constraints_test.cpp，按该目录 verify.py 传入其
原始及替换程序集，4 行约束汇总和 --scopes 的 18 行结果同样一致。重复、
未知调用点、错配 Token 三项输入在两端均返回进程码 1 且诊断相同。
测试使用 NODERAWFS，未验证浏览器、公共 ABI 或非标量托管执行。

以下为各轮当次夹具和验收范围的记录。当前完整复跑按上方独立命令及
第十轮 Wasm32 命令执行，变体和框架声明的最新结果见第十一轮。

第九轮跨模块继承投影

verify.py 先把 Caller 编译到原始 Remote，再以 MIXED_REBASE 重编 Remote。
保留 Caller 与 Contracts 的原字节，替换的 Remote 把静态方法移至泛型基类。
两份模块中的第一个公开类型分配到相同的 TypeDef Token 0x02000002。
调用方的 ClientMarker 与目标的 Native 必须分别解析。原始派生类型的约束、
闭合后基类的声明和方法的形参约束都须通过检查。

同次生成的 linked.txt.rebased 是替换后的目标，linked.txt.mixed 每行给出
调用点、原始操作数和目标 MethodDef。目标为 0 表示 .NET 拒绝。其余各行
继续给出实际声明 TypeDef、声明实参和方法实参。S 和 T 分别表示调用方和
目标模块，后跟十进制定义 Token。竖线分隔实参，方括号给出数组形状。
反射成功的调用须在 .NET 中实际返回 42。原生重放命令与第八轮相同，驱动会
自动读取本次附加文件。未生成附加文件的旧夹具须重新运行 verify.py。

2026-12-26 作者自检，3b234c8 工作区，Windows x64，MSVC 14.44 /W4 /WX /MP1
Release，SDK 10.0.403，运行时 10.0.14。直接和目录各 12 次对照均通过。
每种路径 9 接受，其中 6 个混合来源，另 3 个仍为单一来源。反转顺序、嵌套
泛型、交错数组和多维数组均核对实参树、逐节点位置和定义。左右方法约束
和被基类丢弃的派生实参约束合计 3 个拒绝，状态均为 5。附加的 7 个损坏
来源记录均返回 3，恢复后通过。所有接受项进入 Int32 投影时均返回 5。
本轮对照只验证元数据闭合，尚未支持跨目标模块的泛型继承和混合来源执行。
前八轮的本地与跨模块验收一并复跑。当前确定性输入的 SHA-256 如下。

Caller.dll          805677764688c16550d48ca72f63e043cbcb05bb8c7b12373e60f4bb4a22c0dc
Remote.dll          c17032d18f99006be3d60672b48e34eb8fe6b5502858dcbe6936b00786a879cb
Contracts.dll       3f1d76fe8fd54ff759f014e0692ed7574562c160da34f893ed132b23713ca0c5
linked.txt.rebased  554dd6013d3a0337d5013930fa4701308a245892475d72c8528e7df028a97e07
linked.txt.mixed    85737695d00fe371951367e2a0fece9b80261f51806a4686d97f9ac47a8a9e2b

第八轮对照与定位

linked.txt.closed 首行为调用点数，随后每行给出源 MethodSpec、目标 MethodDef 和
闭合类型全名。其余每行按方法名、方法 Token、参数个数、两个实参索引和判定排列。
linked.txt.third 对照调用方、目标和第三程序集的类型及同名接口冲突，含两个
方法上下文。linked.txt.lists 首行为带 !!0 的调用点，后续每行给出集合调用点
名称、原操作数、目标定义及用同一实参替换 !!0 的结果。0 表示 .NET 拒绝闭合。
linked.txt.core 是 PersistedAssemblyBuilder 生成的直接 CoreLib 引用，.core.txt
记录原始调用点和实测目标。保留同一次构建的完整产物目录树后即可单独复跑。

& "$work/generic_constraints_test.exe" "$work/cases/bin/Caller/release/Caller.dll" `
    "$work/cases/bin/Caller/release/Remote.dll" "$work/cases/linked.txt"

2026-12-26 作者自检，3b234c8 工作区，Windows x64，MSVC 14.44 /W4 /WX /MP1
Release，SDK 10.0.403，运行时 10.0.14。37 个真实调用点的 2331 次反射判定中，
410 接受、1921 拒绝。框架错版本和缺转发目标共 8 次拒绝并恢复。直接 CoreLib
引用的名称、版本、区域性、标志和完整公钥分别改变后均拒绝，恢复后均通过。
三程序集 9 接受、1 同名接口拒绝，8 次保留调用方实参范围。缺少依赖、只有索引、
重复登记共 40 次拒绝。7 个实际集合调用点闭合，转发为 IEnumerable<int> 的约束
时 3 接受、4 拒绝。移除依赖、转发目标或可读视图共 21 次拒绝。

第七轮的 60 个跨模块闭合、14 个严格 Int32 投影、18 个负例及前序本地对照
一并复跑。这里验证 NovaCLR 元数据与投影。实际托管调用只在 .NET 参照端执行。
本次确定性输入的 SHA-256 见下表。动态生成的直接 CoreLib 夹具每次构建的
模块标识可能不同，应与同次生成的 .core.txt 配套使用。

Caller.dll    11e3291e44f80cfa04c7c375bcd7a4b9ea3805f7aabef74934f0386141fd222f
Remote.dll    b60a9d1a08497e1462e07f1350eca40fee06e964187e3b898d10a28699015f24
Contracts.dll 3f1d76fe8fd54ff759f014e0692ed7574562c160da34f893ed132b23713ca0c5

下列各轮是当次夹具和验收范围的历史记录。

2026-12-18 第一轮作者自检（扩展前的夹具）

3b234c8 工作区，Windows x64，MSVC 14.44，.NET SDK 10.0.403，运行时 10.0.14。
Constraints.dll SHA-256 为 509baaa2d21add9d03e20371bb775e4476356a701d9e7e673c59b5223cfb81b7。
532 组闭合资格全部对齐，124 接受、408 拒绝。另通过 1 个真实 Scalar<int> 的
MethodSpec 及 11 个反例，含表与映像错配、行号与数量、预算、形参编号、特殊
约束、程序集版本、基类环、接口环和约束自引用。Entry=42 仅是 .NET 参照值。
此处使用独立编译命令，未跑根目录 CTest 或公共 ABI。

第二轮设计

先用 .NET 10 反射增加闭合泛型基类、重复或交换实参、协变、逆变、不变、
值类型实参与嵌套接口的参照，再在同一 DLL 上验证原生检查器。类型表达式
按声明与有序实参驻留在本次检查内，沿基类和接口边用当前类型实参替换 !n。
方法约束的 !!n 从独立方法上下文取值。变体比较仅用于接口和委托的引用类型
形参，值类型实参要求身份一致。对构造出的本地类型也验证声明上的约束。
限制类型总量、继承深度、参数数量与元数据访问量，循环和不完整上下文拒绝。

第二轮作者自检与交接

2026-12-18，同上工作区及工具链，独立 /MP2 复编和 verify.py 通过。
当时 DLL SHA-256 为 e6bda8a9269890a164625a640b38c15caf21f1c609d27bf9d733ed3d10022654。
保留原 532 组，另对照 9234 组，后者 297 接受、8937 拒绝，合计 9766 组一致。
两条真实 MethodSpec 是 Scalar<int> 和 Accept<Mid<Child>>。原 11 个负例通过，
新增 9 个覆盖声明实参缺失、数量错误、类型约束失败、内层类型约束失败、开放类型、
开放变量、深嵌套、错误基类形参编号和类的非法变体。Entry=1 仅是 .NET 参照值。

首次构建夹具的 CS0701 源于直接以密封委托作约束，已改以 where T : U 比较
两种闭合委托。MSVC C4701 已通过显式初始化参照读取变量修正。若再次出现差异，
在失败保留目录中查 oracle.txt.shapes 的报错行。每行依次为方法 Token、声明实参
数、方法实参数、参照是否接受，之后是声明实参和方法实参的前序树。各节点依次为
定义 Token、子参数量、是否值类型，-1、-2、-3 分别表示 Int32、String、Object。
先核对 .NET 输出和原始签名再检查继承替换及变体方向。未执行宿主泛型方法或将
本次自检当作完整 TEST-025 通过。

第三轮设计

从编译合法的 C# 14 声明开始，只变更 GenericParam.Flags 的变体位。用单独的
AssemblyLoadContext 从字节加载每个版本，强制解析目标类型及闭合实参，记录
真实加载结果。原生侧依相同文件偏移重放更改，沿签名嵌套组合返回值、形参、
接口继承、方法泛型约束及泛型声明的方差。任何变体冲突应在闭合资格发布前拒绝。

第三轮自检及接手

首个失败为 oracle.txt.variance 第 3 行。Read<in T> 的 Next 方法返回 T，原生侧
曾接收这一声明，.NET 抛 TypeLoadException。现在逐个检查本地接口和委托虚方法，
包括静态抽象成员。普通静态成员不参与。返回值和继承接口以正向开始，参数和方法
类型参数约束以负向开始。嵌套泛型按声明变体组合方向，数组保持原方向，byref
要求不变。方法形参 !!n 与类型形参 !n 分开。先校验真实 MethodDef 签名，再用
已有有界类型树解码器读取其返回值与参数列表，各槽保留原始文件偏移。单个方法
签名上限为 65536 字节。

Variance.cs 先按同模块 GenericParam 行与实际行宽定位 Flags，再建立相互独立的
可卸载 AssemblyLoadContext，逐次 LoadFromStream、ResolveType 和 MakeGenericType。
oracle.txt.variance 记录类型名、完整 Token、加载结果、参数个数和各形参的文件
偏移及变体值。0 为不变、1 为协变、2 为逆变。原生测试读取完全相同的字节变更，
要求 .NET TypeLoadException 对应 ParseError 3，其他状态不计通过。

2026-12-18，3b234c8 工作区，MSVC 14.44 /W4 /WX /MP2，SDK 10.0.403，
运行时 10.0.14。使用前述独立编译及 verify.py 命令，当时 Constraints.dll
SHA-256 为 691280ea2c5693bca62bd2908b7041b98b307b486190ba770c2a350f60247c7f。
150 个真实加载版本中 77 个加载成功，73 个拒绝，全部对齐。另复跑前两轮
9766 组闭合资格、2 个真实 MethodSpec 和 20 个反例。未跑根 CTest 和宿主执行。

仅检查已到达的声明。框架嵌套声明限精确 System.Runtime 引用和已列入检查器的
Func、Action、IComparable、IEquatable 及部分集合接口。指针和函数指针按不变
处理，未与 CLR 完整差分。后续需覆盖一般跨程序集声明、修饰符和完整指针语义。

第四轮设计

从真实 IL 调用操作数提取 MethodSpec，保留来源，先按调用方类型与方法实参
分别替换 !n 和 !!n，再以闭合后的声明类型实参和方法实参检查被调用方法。
同模块 MemberRef 必须在原声明内按方法名与完整开放签名唯一命中 MethodDef。
检查嵌套类型及其声明约束，失败不得发布部分结果。以独立 .NET 10 的
Module.ResolveMethod 和 MakeGenericType / MakeGenericMethod 对照结果与反例。

第四轮接入

对同模块静态泛型调用，先从调用指令取得完整 MethodSpec Token，再调用
metadata::close_method_spec(pe, tables, token, caller_type_args, caller_method_args)。
非泛型调用方可省略最后两个参数。调用方自身资格已由上一级验证，传入同模块
闭合 TypeNode 列表作为替换上下文。不要把目标方法的实参当作调用方的替换列表。
成功结果保留 origin 中原始 MethodSpec 的 Token、MVID 与签名文件范围，
method_token 和 declaring_type 为本地 MethodDef、TypeDef 完整 Token。
declaring_arguments 和 arguments 是已分别替换并检查的声明与方法实参。
多个闭合实例不能只按 MethodDef Token 复用。调用绑定还须检查 MethodDef.Flags
的 Static 位 0x10、可见性、具体调用约定、初始化、签名投影以及方法体执行资格。

限本地 MethodDef 或同模块 TypeDef、构造 TypeSpec 所属的 MemberRef。
不做外部程序集探测、跨基类成员查找、签名等价重写或共享实例。缺失或多重
命中报 4。声明与方法实参合计展开不超过 4096 个节点，最大深度 64。
支持精确 System.Runtime 身份的 Nullable<T>。可空值类型可通过 new()，
不能通过 struct，Nullable 的实参必须是非可空值类型。

Calls.cs 从 12 个真实静态包装方法末尾的 call 指令读取 MethodSpec，不从表
的固定行号推测。对每个操作数遍历 14 × 14 个替换上下文。该差分只验证目标
闭合资格，不声称每组上下文都是合法的调用方实例。oracle.txt.calls 每行给出
调用点名、原始 Token、调用方 !0 和 !!0 表达式及是否成功。成功行还给出目标
MethodDef 与 TypeDef、两组实参数量及其前序树。表达式编码同第二轮，-4 表示
Nullable<T> 的 System.Runtime 引用。对照失败时应先核实目标 Token、两个
变量来源和嵌套层次，再检查约束与重载选择。

第四轮作者自检

2026-12-18，3b234c8 工作区，独立临时目录，MSVC 14.44 /MP1 /W4 /WX，
SDK 10.0.403，运行时 10.0.14，dotnet build -maxcpucount:1。该轮 DLL
SHA-256 为 9b551fb721a5f5708545f328369ef92ee7e1144169c3db17e3a234319dcd2032。
2352 个 MethodSpec 闭合结果与 .NET 一致，601 通过、1751 拒绝。另通过 8 个
负例，覆盖两类实参缺失、数量超限、未闭合变量、重复或缺失方法、非本地
MemberRef、声明类型类别错误。9766 组闭合资格、150 个变体版本及前两轮的
2 个 MethodSpec 与 20 个反例均复跑通过。未跑根 CTest、公共 ABI 或方法体。

第五轮设计

用真实调用方和独立类库建立两张表，读取远端 MethodSpec 或 MemberRef 的
TypeRef 路径和 AssemblyRef RID。只在调用方指定的目标映像中按完整程序集
身份与嵌套类型名定位声明。目标必须是可公开访问的静态本地定义。不能直接
比较两个不同模块的签名 blob，应将命名类型按声明范围重新定位，保留其余
槽结构和泛型变量序号。声明实参和方法实参分别替换，约束在目标映像中检查。
另外复用本地泛型声明类型参数解析，支持其未声明方法实参的 MemberRef。
以 .NET 10 的真实调用点、方法元数据和闭合结果复验，错配版本、重载、标记
和约束均需拒绝。

第五轮接入

1. 在源映像调用 read_linked_generic_ref(source, from, token)，结果 assembly_ref
   是 AssemblyRef 的行号，type 是包含命名空间和嵌套名称的声明名。这里只定位
   依赖，尚未检查调用方的实际泛型上下文，不能据此直接执行。
2. 由加载器提供目标映像及同源表，调用 close_linked_method_spec(source, from,
   token, target, to, caller_types, caller_methods)。末两项可省略。返回值的
   origin 始终属于源模块，method_token、declaring_type 及结果实参中的命名类型
   属于目标模块。保留 target_assembly 与 target_mvid，调用方必须继续使用同一份
   不可变目标映像。不能以 MVID 替代镜像内容或加载上下文的完整身份。
3. 第五轮仅投影单 Int32 方法实参，第七轮扩展到 1 至 8 个。对非泛型公开
   声明类型，validate_linked_i32(image, closed,
   method, arity) 返回 0 时才提交原始 Method 指针和形参数量。只接受 public
   static，返回值与所有形参均须为 I4 或已闭合为 I4 的 !!n。不改变开放方法的
   supported 标志。已有 PE 与表的调用方也可使用 generic_i32_parameter_count
   获取相同的槽检查结果。调用方仍负责检查 IL、初始化、缓存寿命与执行资格。
4. 同模块 Ops<T>.Identity(T) 一类方法使用 close_method_spec 的 MemberRef
   入口，父级必须是构造 TypeSpec。此时 origin 是 MemberRef，arguments 为空，
   declaring_arguments 非空。声明类型的全部约束仍会验证。

绑定仅检查显式提供的目标，不探测文件系统或隐式接受版本重定向。其他模块中
的类型实参、跨模块继承搜索及一般转发链尚不支持。签名中的命名类型须能定位为
目标 TypeDef 或精确 System.Runtime 下的目标 TypeRef。真实测试中 AssemblyRef
使用 PublicKeyToken=null，未签名 Assembly 定义使用 PublicKey=null。首轮测试
直接对两个字符串做等值比较，在 Direct 调用点报 constraint expectation failed。
现按各自格式核对，实际绑定始终通过 AssemblyCatalog 规范化身份。

第五轮作者自检

2026-12-18，3b234c8 工作区，独立临时目录，MSVC 14.44 /MP1 /W4 /WX，
SDK 10.0.403，.NET 10.0.14。上述独立编译与 verify.py 命令通过。使用
Remote, Version=3.4.5.6, Culture=neutral, PublicKeyToken=null。两个测试项目
关闭调试文件以避免不同临时路径进入测试映像。SHA-256 如下。

Caller.dll 8c6407ed484d69281cd340efbab3f80bd62c3eb4534c9303498a8686eb2ac5e7
Remote.dll cf5880c94631b26f42d595c7fb13f1e10cd81b09d2045d45fc9fc31238e5634c

真实模块间 46 组闭合与 .NET 参照一致，31 接受、15 拒绝；另有同模块普通
MemberRef 1 组。11 组满足严格 I4 签名，包括零参、一参和二参。13 个负例涉及
目标与引用版本、重复签名、UInt32 与 Int32 区分、可见性、约束、模块视图及
MVID 错配等。linked.txt 的前三列是调用点名、源 Token 和是否本地，后续是
两类调用方实参、是否成功；成功行包含目标方法、类型、完整类型名、两组参数
数量和表达式树。失败按文件行和站点名定位，可从保留的临时目录执行
generic_constraints_test.exe Caller.dll Remote.dll linked.txt 并传入对应完整路径。
已复跑前四轮差分与反例。本组件未执行跨程序集方法体，未跑根目录 CTest。

第六轮异常派生类型复验

tests/compat/typed_bind/Extra.cs 中的 PrivateFailure 继承 System.Exception。
其私有静态 GenericFactory<string> 的 MethodSpec 在闭合时会检查声明类的基类。
在实际扩展版 CSharp14.dll 上修复前报 5 at 3998 unknown framework constraint type。
该输入 SHA-256 为 f668fd30cbd09cb2625dcb6fbe2b49a0f972301d69313e862384acd25c0fc8c2。
保留此类测试产物时可用以下命令单独复验，$dll 为完整路径。

& "$work/generic_constraints_test.exe" $dll --factory

修复后得到 private exception factory=1 identity mismatches=2。只在 System
命名空间及 System.Runtime 10.0.0.0、neutral、b03f5f7f11d50a3a、Flags=0
全部匹配时识别框架 Exception。分别修改版本或公钥标记后均拒绝，状态为 5。
该框架类型本身具有公开无参构造。派生类仍须自行声明符合条件的构造才能满足
new()。这一步未增加其他框架异常类型或完整框架接口图。

无需保留上述扩展版 DLL 即可复跑前述 verify.py。Calls.cs 的 LocalFailure
复现相同的私有工厂，并用 .NET 10 MakeGenericMethod 对照 Exception 与
Exception, new() 两组约束。oracle.txt.calls.exceptions 中 -5 表示框架
Exception，另有私有构造的本地派生类、Impostor.Exception 和 object。
8 组中 3 组符合、5 组拒绝，与 .NET 一致。实际工厂的闭合和两项身份反例
也在该入口复跑。此处 NovaCLR 仅验证元数据，未执行工厂方法体。

2026-12-18 作者自检，3b234c8 工作区，MSVC 14.44 /MP1 /W4 /WX，SDK 10.0.403，
.NET 10.0.14，独立临时目录编译，verify.py 含前五轮差分及反例全部通过。
该轮 Constraints.dll SHA-256 为 3f71b46bcfedf298f1223619824477cfb87e1ed188749f034a831d675132466c。
未运行根目录 CTest。

第七轮设计

先通过远端库及调用方编译真实 2、8、9 形参方法，按 .NET 10 解析及反射闭合
验证方法、声明类型、约束与实参顺序。限定执行所需的 I4 投影为非泛型公开
声明类型的公开静态方法，接收 1 到 8 个全 Int32 泛型实参。以实际形参数量
解码返回和参数，复用现有解析器验证局部签名。仅额外接受闭合为 I4 的 !!n
局部量，且数量须与原映像一致。未满足投影要求时不发布方法或参数数量。

本地方法与类型的数组实参按元素完整身份区分。先限于一维零基 Int32 数组
和本地非泛型结构数组，验证引用类型、无约束、值类型、new() 及跨参数依赖。
不将局部量中的数组或混合泛型实参视作 I4。

第七轮接入及作者自检

调用次序沿用第五轮。generic_i32_parameter_count 只检查方法和签名，执行前仍须
调用 validate_linked_i32 检查原始映像的局部变量。局部量沿用 I4 和 U4 存储，
并按 StandAloneSig 中 !!n 的序号验证每个泛型局部量。该函数不改原始 Method
上的 locals_i32、supported，不缓存闭合结果。执行端须将验过的结果与同一目标
方法和模块绑定，并另行验证指令。9 个 Int32 方法实参可通过一般闭合，投影返回
5。未使用的形参也须满足全 Int32 要求。

本地闭合时用 ElementType::SzArray 和唯一子节点表达数组。外部实参、方法
声明和嵌套构造复用同一形状替换。oracle.txt.shapes 和 oracle.txt.calls 内
数组写为 -6 1 0 后跟元素表达式。当前只允许 Int32 或本地非泛型值类型作为
元素。未覆盖引用元素、交错或多维数组、通用数组接口与 System.Array 约束。
其中若干形状在 .NET 10 合法，本实现按未支持返回 5。缺失数组子节点返回 3。

2026-12-18，3b234c8 工作区，Windows x64，MSVC 14.44 /MP1 /W4 /WX，SDK 10.0.403，
.NET 10.0.14。独立临时目录按上述命令复跑旧测试通过，再加入新样本。首次扩展
后测试按简单名称查找 Accept 时误选新增的同名方法，已将夹具入口区分为
AcceptArray。重新独立编译，verify.py 退出 0。SHA-256 如下。

Constraints.dll c2372a78920c2ca8f78818204fdfad66663f496c63817399636fb9e36d0f3bd0
Caller.dll df250d8698b1c50d56b3cf001839cb8894c34ac764d963dadd22b16ff27c7761
Remote.dll 6309d00dd174261ae1b55f901fce5943e435607a5e2602d47ed1ced7ed31b6b3

跨模块 60 组闭合，38 通过、22 拒绝，与 .NET 10 反射一致。另有同模块普通
MemberRef 1 组。14 组符合 I4 投影，包括带 !!0、!!1、U4 局部量的两实参方法和
带 !!7 局部量的八实参方法。18 个单列负例覆盖前述 13 项及新加的局部量数量
不符、序号越界、pinned、byref 和 I8，输出参数均保持原值。真实 C# 方法用
ref 传参保留局部量，方法体只在 .NET 10 端运行。

本地 11214 组形状对照通过，317 接受、10897 拒绝。3872 组实际 MethodSpec
对照通过，1517 接受、2355 拒绝，包括 32 组 !!0[] 元素替换、int[]、Data[]
及声明类型和方法实参同为 int[] 的调用。额外的数组结构及范围负例 4 个。
此前普通约束、变体声明、异常类型、损坏元数据等测试一并复跑。此入口只验证
元数据和签名投影，未运行根目录 CTest，未验证 NovaCLR 调用执行。
