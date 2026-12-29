TASK-026 真实方法的带类型验证

当前构建与复验使用文末“优先组复验”的完整静态库。早期各轮的手工
源文件列表仅记录当时的依赖，新增的绑定模块由根 CMake 工程统一维护。

verify 在不可变模块上消费已绑定的 Function，按指令索引传播状态。
每个状态包含参数、局部、求值栈、构造器 this 初始化事实以及地址权限和
生命周期。复用 ir::stack 的 Access 与 Lifetime，类型身份与可赋值关系
采用 Module。单独记录函数地址来源与 Span 地址种类，避免将地址当整数。

普通控制流只允许在原保护区内跳转，顺序流可以进入 try 的第一条。
leave 清空求值栈，不能进入新保护区。每个可达 try 指令的异常边只保留
变量事实，catch 初始栈只有对应异常引用。合流要求等高，局部初始化取
交集，地址保留最短寿命和最小写权限，事实变化后重新验证后继。
非法 IL 抛出带原始方法 Token 和 IL 偏移的错误 3，未支持形状返回 5，
验证资源限额返回 7。失败不公布部分计划。

嵌套清理的状态按指令和恢复路径共同索引。leave 依次进入退出范围内的
finally，空栈开始，endfinally 用清理后的变量继续。异常路径独立检查，
不能把失效的正常返回目标重新接上。嵌套 catch 若仍位于原 finally 内，
保留外层恢复路径。throw 接受异常或 null，rethrow 必须在 catch 内。
字段地址保留写权限，虚函数指针必须有实例接收者。Span 数组构造支持
newobj 及槽地址调用，其他实例调用必须使用已初始化且同种的 Span。

同一个快照中，求值栈和变量各槽计一份，状态固定成本计八份，另计处理
区域和委托签名扫描。每个方法验证上限为 2 097 152 份。仅按当前模块
支持的静态类型处理，合流需有一个方向可赋值。不推断任意类型的最近公共
基类。只读地址若传给未证明只读的参数，按未支持拒绝。

verify_test.cpp 以第一个参数指定真实 CSharp14.dll。按公开静态无参
Language14 方法逐个调用 typed::compile，在内存中复制部分已解码方法，
逐项改变栈、变量、操作数、控制流或绑定签名。用固定的错误码、方法
Token 和 IL 偏移校验每个变体，随后复验原计划。这些变体仅供验证器读取。
覆盖不同类型合流、未初始化变量、只读地址写入、帧地址直接逃逸和合流
后逃逸、构造器和委托签名、静态字段错用、跨保护区跳转、catch 初始栈
以及未支持指令。测试只证明计划可生成或被拒绝，不执行被测程序集。

独立复验（从仓库根目录，x64 MSVC 开发环境 PowerShell，SDK 10.0.403）

    $repo = (Get-Location).Path
    $work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("typed-verify-" + [guid]::NewGuid()))
    Copy-Item -Recurse tests/compat/csharp14/suite,tests/compat/csharp14/driver $work
    Push-Location $work
    cmake -S "$repo" -B native -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    if ($LASTEXITCODE) { throw 'native configuration failed' }
    cmake --build native --target compat_typed_verify --parallel 1
    if ($LASTEXITCODE) { throw 'native build failed' }
    Copy-Item native/tests/compat/typed_module/compat_typed_verify.exe verify_test.exe
    dotnet build driver/Reference.csproj -c Release -p:Platform=AnyCPU -p:NuGetAudit=false
    if ($LASTEXITCODE) { throw 'managed build failed' }
    .\verify_test.exe driver/bin/Release/net10.0/CSharp14.dll
    if ($LASTEXITCODE) { throw 'typed verification failed' }
    Pop-Location

作者自验使用 Windows x64，HEAD 3b234c8 加工作区变更。初次单独构建
suite 并指定 --artifacts-path 时 DLL 摘要不同，改按上游 driver 的
默认目录布局重建。微软参照程序读取的全部 59 个方法记录与
tests/compat/csharp14/reference.json 相同，DLL 的 SHA-256 为
D1E4E0DE50BB1378CCA5D313E8C0A04128570762BD20A64C670AEBFC42629429。
原生验证器报告 17 entries, 47 reachable methods, 12 rejected mutations。

第二轮仍使用该 DLL 和上述原生驱动。原有 12 个变异计数保持独立。
新增 8 个可通过的合成计划和 16 个拒绝断言，检查同一 finally 的正常与
异常路径、双层清理后地址逃逸、清理中的 catch、非法 rethrow、错误出口、
两类 Span 数组构造、Slice、IsEmpty、实例与静态字段地址和虚方法指针。
首次运行时 Span 变体沿用原方法 MaxStack=1，IL_0002 按预期拒绝第二个值。
该合成方法按最多三个操作数设置 MaxStack=3 后复跑成功，新增输出为
cleanup, span, field address, virtual pointer checks OK。
字段只读性随地址传递，构造器直接写字段的权限不扩展至间接写入。
这里未单独测试真实接口分派、字符串行为或清理的运行时执行结果。

第三轮设计

1. 以本模块 TypeDef 区分 Struct 值与 StructAddress 托管地址。结构体
   实例方法隐式 this 是地址，直接构造、initobj、stobj 和 cpobj 写入
   可写目标，读操作需已初始化。字段地址继承所在地址的权限与寿命。
2. 栈上区分 I32、I64、F32、F64。每个数值指令先核对输入类别，再推导
   结果类型。宽整数移位仍使用 I32 计数，检查带符号和无符号转换目标。
3. filter 和对应处理程序入口具有一个异常引用，endfilter 只接收一个
   I32。fault 入口空栈且只接收异常路径，正常 leave 跳过 fault。
   filter 拒绝或求值出错后，后续同区间子句保留变量写入和地址寿命。

第三轮复验沿用上面的 CSharp14.dll 和 verify_test.exe。驱动按顺序接受
可选的结构体、字符串、数值 DLL。只传第一个参数也运行合成变体。
只要包含字符串 DLL，最后两个参数就必须是 Runtime 和 CoreLib 映像。
Numbers.csproj 的源码目录含独立 Oracle 的 Program.cs，直接在该目录
构建会把顶级语句编入库并报告 CS8805，故仅复制库工程和 Numbers.cs。

    Push-Location $work
    $numbers = New-Item -ItemType Directory -Path 'numbers'
    Copy-Item "$repo/tests/compat/number_exec/Numbers.cs","$repo/tests/compat/number_exec/Numbers.csproj" $numbers
    $projects = "$repo/tests/compat/struct_exec/StructExec.csproj",
        "$repo/tests/compat/dynamic_strings/fixture/DynamicStrings.csproj","numbers/Numbers.csproj"
    foreach ($project in $projects) {
        dotnet build $project -c Release --artifacts-path "$work/latest" -p:Platform=AnyCPU -p:NuGetAudit=false
        if ($LASTEXITCODE) { throw 'fixture build failed' }
    }
    $fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
    .\verify_test.exe driver/bin/Release/net10.0/CSharp14.dll latest/bin/StructExec/release/StructExec.dll latest/bin/DynamicStrings/release/DynamicStrings.dll latest/bin/Numbers/release/Numbers.dll "$fx/System.Runtime.dll" "$fx/System.Private.CoreLib.dll"
    if ($LASTEXITCODE) { throw 'typed verification failed' }
    Pop-Location

当前单独检查字符串时，在 $work 目录运行

    .\verify_test.exe --strings latest/bin/DynamicStrings/release/DynamicStrings.dll "$fx/System.Runtime.dll" "$fx/System.Private.CoreLib.dll"

检查 8 个比较及查找重载，要求 CompareOrdinal(string,string) 和
Contains(string) 都绑定到登记的 CoreLib 实际方法。另检查 IndexOf 和
LastIndexOf 接收 Char、Int32 及可选第二个 Int32 的四个实例重载均绑定到
登记的 Windows x64 .NET 10.0.14 CoreLib。保留原始调用点，按调用签名
逐个变异参数和实例类型并核对拒绝位置。

以下计数是历史结果。Windows x64 MSVC C++17 /W4 /WX /O2 /MP2 作者自验。CSharp14 保持 17 个
入口和 47 个可达方法。原有 12 个变异中，宽转换已支持，未支持负例
现改用浮点数组。第三轮合成测试另有 15 个通过和 19 个拒绝，逐个检查
错误类型、Token 和 IL 偏移。6 条 native int 转换按本机构建宽度验证，
未据此推断 32 位结果。额外三个 DLL 输出如下。

    13 struct entries, 23 reachable methods
    24 string entries, 7 comparison and search overloads
    31 numeric entries, 34 reachable methods

StringCompareOrdinal、StringCompare 和 StringIndexOfString 覆盖 2、2、
3 个重载。复用实际绑定验证 7 个错误参数及 3 个错误实例，保持比较模式
值域检查在执行期。该驱动不测运行时结果、任意结构体布局或跨模块调用。

第四轮扩展与根构建复验

I64、F32、F64 字段只允许 ldsfld 与 stsfld 按声明类型读写。逐类检查
普通和 volatile 读写、只读写入、错宽度、非法前缀、取址及实例字段。
sizeof FE1C 支持整数原语及与当前模块绑定的 Struct，结果为 I32。
本驱动测试验证器的栈效果，布局大小由值类型模块负责。

    $b = Join-Path $env:TEMP ("typed-root-" + [guid]::NewGuid())
    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $b --target compat_typed_verify -j 2
    ctest --test-dir $b -R '^compat_typed_verify$' --output-on-failure

CTest 自动加入 typed_csharp14_fixture。额外三个 DLL 需按第三轮命令
分别构建，随后把三个路径依次传给 tests/compat/typed_module 下的
compat_typed_verify 可执行文件，第一个参数仍为 CSharp14.dll。

本轮 Windows x64、Release Ninja、MSVC 19.44.35229 作者复跑 2/2 通过。
同一可执行文件再加载第三轮四个 DLL，入口计数仍为 17、13、24、31。
新增的宽静态字段与 sizeof 覆盖来自合成计划，不代表真实静态字段的
持久化行为或结构体布局尺寸已经在该驱动中执行。

TASK-029 装箱与默认接口

box 和针对本地结构体的类型测试保留装箱类型身份。只允许将这种引用
赋给 Object 或其实现的同模块非泛型接口。局部、参数及栈合流保留可能
已装箱的事实，用于拒绝已知的装箱委托目标；运行时还需核实实际接收者。
constrained. 的接收方必须是结构体地址，目标可以属于该结构体或它实现的
接口。验证器核对 Module 的方法归属、签名和具体派发结果，不能将同名或
同签名方法当作同一个接口槽。相同声明与结构体的组合在每个函数内仅重新
解析一次。没有唯一默认实现的 constrained. 调用仍按未支持拒绝。

沿用第四轮的 $b 和仓库根路径 $repo，先运行公开接口与受约束调用测试，
再从同一来源生成两个 DLL 供内部变体检查。

    cmake --build $b --target compat_typed_verify novaclr_interfaces_test novaclr_constrained_test -j 2
    ctest --test-dir $b -R '^(typed_constrained|typed_interfaces|compat_typed_verify)$' --output-on-failure -j 1
    $box = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("typed-box-" + [guid]::NewGuid()))
    Push-Location $box
    foreach ($name in 'Interfaces','Constrained/Constrained') {
        dotnet build "$repo/tests/compat/interfaces/$name.csproj" -c Release --artifacts-path "$box" -m:2 -p:NuGetAudit=false
        if ($LASTEXITCODE) { throw 'interface fixture build failed' }
    }
    dotnet bin/Constrained/release/Constrained.dll
    if ($LASTEXITCODE) { throw 'counter fixture generation failed' }
    & "$b/tests/compat/typed_module/compat_typed_verify.exe" --dispatch bin/Interfaces/release/Interfaces.dll Counters.dll
    if ($LASTEXITCODE) { throw 'interface verification failed' }
    Pop-Location

Windows x64、MSVC Release 根构建作者复跑 4/4 通过，包含 C# 14 夹具。
--dispatch 验证 4 个显式装箱入口、3 个默认接口目标和 2 个直接结构体
目标。每个装箱入口另检查裸值、无关接口及通过局部读取的装箱委托目标。
每个默认目标另检查返回签名、所属类型和同接口同签名错误槽。共 21 次
拒绝，逐项核对 Token、IL 偏移和状态码。变体只交给验证器，不执行。

TASK-026/051 栈内存、类型引用与间接调用

分三步验证。先限定 localloc 的控制流、栈深与长度类型。StackPtr 只在当前帧
的求值栈流转，允许相对偏移和指定宽度的间接访问。块操作区分源和目的地址，
写入不能剥离只读性，动态大小、寻址及范围由执行器检查。其次沿用 ByRef 的
生命周期和读写权限传播 TypedRef，禁止将这些临时类型写回局部或跨调用传递。
最后跟踪 ldftn 的具体声明，对 calli 同时校验静态目标、原始签名和实参类型。
宽结构体字段允许读写并继续禁止取址。变体逐条核对首错状态、方法与 IL 偏移。

沿用前述 Release 构建目录，直接运行

    cmake --build $b --target compat_typed_verify -j 2
    ctest --test-dir $b -R '^compat_typed_verify$' --output-on-failure

Windows x64、MSVC 作者自验 2/2 通过，含 C# 14 夹具。驱动新增 15 个通过
断言和 30 个拒绝断言，独立于原有的 12 个变异计数。覆盖 localloc 在 try 和
清理区的差异、指针偏移和分支、字节和字访问、只读块复制、组合前缀、类型
引用的只读性及寿命、句柄比较和临时类型逃逸。部分块写入无法证明整个局部已
初始化，故托管源和目标都需要已初始化。栈内存及临时引用限当前帧的求值栈。

calli 单测在夹具映像的内存副本中复用一行 StandAloneSig，并合成静态调用。
返回类型反例保留 I32 的绑定结果，仅将目标原始类型改成 U4。验证器在调用点
拒绝该变体。此测试不执行变异方法，且不代表绑定器支持这些变异签名。

按前述四个 DLL 参数运行并复跑 --dispatch，既有入口保持通过。第二个 DLL
提供同模块值类型身份，驱动另合成 I64、F32、F64 实例字段，各通过一次读写
验证并拒绝只读写入、取址和错误宽度。合计 3 次通过与 9 次拒绝。追加验证
使用同一构建目录的 novaclr.lib 和 MSVC /MD。运行时边界、间接调用和实际
布局行为分别由 block_exec、typedref_exec、calli_exec、wide_struct 测试覆盖。

TASK-028/029/031 引用槽和接口分派

1. constrained. 始终校验具体接收类型、声明归属与签名，并按相同槽重新解析。
   有唯一方法时核实方法体，默认实现歧义或缺失时核实故障种类。故障只在实际
   到达调用点时生效。歧义标记为零，不能用目标是否为零判断约束是否存在。
2. 顺序布局的非泛型本地结构体可读写对象、字符串、整数数组和委托引用。
   禁止取这些槽的地址。局部赋值与合流保留已知的装箱结构体或异常来源，
   防止先拓宽成 Object 再写入。动态引用仍由执行时检查。显式布局引用、
   结构体数组的复制与寻址在本轮暂不接受。后续结构体数组见下节。
3. 专用 System.Delegate[] 仅允许局部、创建、判空、相等比较、长度、读写和
   已绑定的委托内建。不能用普通整数数组替代，也不能经过字段或 Object 逃逸。
4. Span 指针构造、切片、只读转换及元素地址继承底层存储的最短寿命。取
   Span 局部地址本身并不改变底层存储寿命。initobj 清除旧的底层关联。
   仅由 native int 转换产生的宽槽支持与 I4 的缩放乘法和指针偏移，普通
   I8 不能替代。在合流点必须所有入边都具备这个事实。
5. 闭合静态方法逐次比对实际绑定与闭合体，核对原始 MethodDef、声明类型、
   参数与返回。tail. 限同模块、静态非泛型、非构造器的直接 call 或受检托管 calli。参数是
   I32，返回为相同的 I32 或 void，调用者无 EH，栈中恰好为参数和可选的受检函数标识。
   紧接的 ret 可以有其他入边，各入边均按正常合流规则检查。验证器不执行尾调用。

单线程独立复验

在前述 x64 MSVC 开发环境下，$repo 为仓库根，$b 已通过 C# 14 的夹具构建。
复用现有接口、引用结构体和栈分配源文件。源码与 SDK 产物须置于独立目录。

    $work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("verify031-" + [guid]::NewGuid()))
    Push-Location $work
    New-Item -ItemType Directory fixture | Out-Null
    Copy-Item "$repo/tests/compat/ref_struct_exec/RefStruct.cs","$repo/tests/compat/ref_struct_exec/RefStruct.csproj" fixture
    foreach ($project in 'fixture/RefStruct.csproj',"$repo/tests/compat/interfaces/Constrained/Constrained.csproj","$repo/tests/compat/block_exec/stack/StackProbe.csproj") {
        dotnet build $project -c Release --artifacts-path "$work/artifacts" -m:1 -p:NuGetAudit=false
        if ($LASTEXITCODE) { throw 'fixture build failed' }
    }
    dotnet artifacts/bin/Constrained/release/Constrained.dll
    if ($LASTEXITCODE) { throw 'conflict fixture build failed' }
    $typed = 'bind','decode','dispatch','generic_field','handlers','module','signatures','plan','verify' |
        ForEach-Object { "$repo/src/vm/typed/$_.cpp" }
    cl /nologo /std:c++17 /EHsc /O2 /MT /DNDEBUG /W4 /WX /utf-8 "/I$repo/src" "$repo/src/base/sha256.cpp" "$repo/src/metadata/*.cpp" @typed "$repo/src/bcl/net10/class_layout.cpp" "$repo/src/vm/semantics/exceptions.cpp" "$repo/src/gc/heap.cpp" "$repo/tests/compat/typed_verify/verify_test.cpp" /Feverify_test.exe
    if ($LASTEXITCODE) { throw 'native build failed' }
    .\verify_test.exe "$b/tests/compat/typed_module/fixture/Release/CSharp14.dll"
    if ($LASTEXITCODE) { throw 'baseline verification failed' }
    .\verify_test.exe --references artifacts/bin/RefStruct/release/RefStruct.dll Conflicts.dll artifacts/bin/StackProbe/release/StackProbe.dll
    if ($LASTEXITCODE) { throw 'reference and stack verification failed' }
    Pop-Location

Windows x64、MSVC Release、.NET 10.0.14 作者自验。第一次将包含 Oracle 的
目录直接作为类库构建，出现 CS8805。单独复制类库后，首次将其放入 SDK
产物目录，被排除在编译项之外，驱动检测到 0 个入口后失败。按上面的目录
布局复跑得到 12 个结构体入口，4 个受约束故障和 1 个正常槽，6 个 stackalloc
入口。逐个接口调用另测更换槽、返回签名与接收者。结构体变体覆盖四种
引用的直接读写、null、只读、类型错误、取址及隐藏来源。newarr、ldelema、
ldelem、stelem 在该轮尚未接入结构体数组。后续改用独立的数组类型身份。
基线 17 个入口及 47 个可达方法、第三轮附加 DLL 与 --dispatch 均复跑通过。
新增变体独立于原有 12 个变异计数。该驱动只核对计划、错误状态与位置，
执行结果、受约束故障捕捉、栈内存边界和尾调用深度需用各自执行测试复验。

TASK-027 普通类宽字段

只有非泛型且支持实例存储的普通类才允许读写 I64、F32 和 F64 实例字段。
抽象密封类、显式布局类及取址仍不支持。基线使用真实 Counter 类型身份和
合成字段检查三种类型的读写，并分别拒绝只读写入、取址、错误源类型以及
不兼容的实例接收者。结构体实例与静态字段的既有验证保持独立。

TASK-028/031 结构体数组

数组类型由当前模块的元素 TypeDef 唯一确定。验证时保留完整身份，拒绝
布局相同但声明不同的元素、整数或委托数组及向 Object 拓宽。局部、参数、
方法返回及分支合流只接受同一数组类型或 null，禁止实例和静态字段持有。
ldelem 与 stelem 按元素值类型检查。ldelema 产生受检结构体地址，保留只读
标志。可写元素及其内部字段的地址能返回给调用者，嵌套取址继承原来的
生存期和只读限制。对应真实执行和回收见 frame_roots 的两个返回地址入口。
只支持同模块非泛型顺序布局元素。现有 --references 中 Entry 与 Other
布局相同，新增变体用这两个身份检查合流、取址与装载，并拒绝跨类型赋值、
字段持有和只读写入。只读元素与其字段地址按可写引用返回分别在 IL_0007、
IL_000D 被拒绝。局部值和其字段的地址返回分别在 IL_0002、IL_0007 被拒绝。

函数指针局部、静态委托和泛型类

局部函数指针只支持托管静态 I32(I32)。每次写入以及不同 ldftn 目标合流时
都校验原始 MethodDef 签名 00 01 08 08，合流后仅保留已验证的类型。calli
再次核对 StandAloneSig。执行器仍保留所选方法标识。局部零初始化不能作为
已赋值证明。测试还覆盖未赋值路径、目标和调用点的签名错误及尾调用。

闭合静态委托只允许绑定静态目标的首个对象形参，接受可赋值的普通对象或
null，剩余形参与返回必须匹配 Invoke。开放形式只允许 null 接收者并要求
所有形参匹配。泛型类的静态调用独立检查 TypeDef、MethodDef 及闭合签名，
不能把开放类当作普通实例。T 为字符串时，default(T) 使用的 ldarga 或
ldloca 产生引用槽地址，限定匹配的 initobj 或 pop。测试保留实际槽号并
检查错误槽、非法复制、保存、返回及初始化类型不匹配。

在上节 $work 和 $repo 基础上，使用相同的 x64 MSVC 环境复验。委托夹具
的 Oracle.cs 含顶层语句，直接在原仓库目录构建该类库会触发 CS8805。
只复制夹具本身，另用独立目录保存产物。

    Push-Location $work
    New-Item -ItemType Directory delegates | Out-Null
    Copy-Item "$repo/tests/compat/virtual_delegates/Fixture.cs","$repo/tests/compat/virtual_delegates/Fixture.csproj" delegates
    foreach ($file in "$repo/tests/compat/struct_array_exec/StructArray.csproj","$repo/tests/compat/generic_owner_exec/OwnerExec.csproj","$repo/tests/compat/generic_static_exec/StaticExec.csproj",'delegates/Fixture.csproj') {
        dotnet build $file -c Release --artifacts-path "$work/artifacts" -m:1 -p:Platform=AnyCPU -p:NuGetAudit=false
        if ($LASTEXITCODE) { throw 'fixture build failed' }
    }
    python -B "$repo/tests/compat/fnptr_local/verify.py" --output "$work/fnptr"
    if ($LASTEXITCODE) { throw 'function pointer fixtures failed' }
    .\verify_test.exe --arrays artifacts/bin/StructArray/release/StructArray.dll fnptr/Oracle/bin/Release/net10.0/PointerLocals.dll
    if ($LASTEXITCODE) { throw 'array and pointer verification failed' }
    .\verify_test.exe --bindings fnptr/Rejected.dll artifacts/bin/Fixture/release/Fixture.dll artifacts/bin/OwnerExec/release/OwnerExec.dll
    if ($LASTEXITCODE) { throw 'binding verification failed' }
    .\verify_test.exe --statics artifacts/bin/StaticExec/release/StaticExec.dll
    if ($LASTEXITCODE) { throw 'closed static field verification failed' }
    Pop-Location

泛型静态字段采用 FieldDef 和闭合声明类的联合身份。验证器核实声明类、
原字段静态与只读属性，以及初始化器对应的原方法和闭合类。仅允许 I32 槽。
仅同一闭合类的 .cctor 可以直接初始化只读字段。ldsflda 保留只读性，不能
绕过直接存储的限制。--statics 在真实 Recursive<int> 上修改计划，分别
替换字段定义、只读标志、闭合类和初始化器，另检查间接写入和普通方法写入。

本轮作者复验

Windows x64、MSVC C++17 Release /W4 /WX、SDK 10.0.403、参考框架
10.0.14。所有项目单线程编译。首次泛型类验证在方法 0x06000003 的
IL_0000 报状态 5，原因为字符串默认值缺少受检槽地址。接入后，地址变体中
stloc.0 带有残留操作数 2，在 IL_0002 得到状态 3，改为真实的索引 0 后
按预期拒绝引用地址存储。初次静态字段联编遗漏 generic_field.cpp，产生
LNK2019，已将该源加入上方命令。最终按 15 份 DLL 复跑，原有四个基线
入口组和 --dispatch、--references 均通过，追加组输出为

    14 struct array entries, 4 function pointer entries checked
    6 invalid function pointer methods rejected
    4 static delegate entries checked
    18 closed class entries checked
    19 closed static field entries checked

这些是验证器与方法计划的结果。另行运行 struct_array_exec、fnptr_local、
virtual_delegates、generic_owner_exec 和 generic_static_exec 检查实际执行。

对象、异常和专用内建的验证设计

在已绑定的签名上验证调用形状、接收者和作用域。newobj Object 和普通
基类初始化分开处理，MemberwiseClone 要求当前声明类及接收者满足受保护
访问。异常构造只接收已绑定的消息和内部异常参数。TypedReference.ToObject
只消费受检的 TypedRef，返回独立对象，不把帧内地址传给其他方法。

Tuple 和 Attribute 仅允许同一身份或 null 的局部存储、比较以及指定内建。
不允许拓宽为 object，也不允许经字段或普通方法签名逃逸。平台整数实例
方法只使用参数或局部槽的地址。测试以真实方法计划为起点修改单一条件，
核对拒绝状态、方法 token 和调用处原始 IL 偏移。

优先组复验

扩展内建按每个方法中的原始调用 token 重新核对一次元数据投影，包含
实例标记、所属类型、声明 token、操作编号、参数和返回类型。Tuple 的
第八项包装为 Tuple<Int32>。只允许这个嵌套句柄通过受检构造和 Rest
读取。RuntimeType 可以在专用属性与数组创建中使用，不能转为任意
Object 引用。char 局部在栈上视为 I32，禁止借用其地址。TypedReference
局部须先赋值，存取保留只读和帧寿命，禁止作为普通形参或返回值。

在仓库根目录的 x64 MSVC 开发环境运行。使用独立输出目录和单配置 Ninja。

    $work = Join-Path $env:TEMP ("typed-priority-" + [guid]::NewGuid())
    $b = Join-Path $work "native"
    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $b --target compat_typed_verify -j 2
    ctest --test-dir $b -R '^compat_typed_verify$' --output-on-failure
    dotnet build tests/compat/priority/Priority.csproj --artifacts-path $work -c Release -p:Platform=AnyCPU -m:1 -p:NuGetAudit=false
    if ($LASTEXITCODE) { throw 'managed build failed' }
    $fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
    & "$b/tests/compat/typed_module/compat_typed_verify.exe" --priority "$work/bin/Priority/release/Priority.dll" "$fx/Microsoft.VisualBasic.Core.dll" "$fx/System.Runtime.dll" "$fx/System.Private.CoreLib.dll"
    if ($LASTEXITCODE) { throw 'priority verification failed' }

作者自检采用 Windows x64、MSVC C++17 /O2 /MD /W4 /WX 和 SDK 10.0.403。
首次手工链接误将 /MT 与 /MD 混用，出现 LNK2038，改用库的 /MD。
早期 CharCases.Ascii 在 IL_0000 拒绝 char 局部，AttributeCases.DynamicIdentity
在旧对象中无法绑定。接入 char 槽标记并重编属性绑定后，隔离重编验证器
与测试，使用其余主线对象通过 246 个入口。随后重建托管输入，重新编译
测试并直接链接主线 Release novaclr.lib，使用下列一批输入通过。

    Priority.dll SHA-256 73939a3935e4ca410b96f78ed877bc7d2aff711beee5f785e6bfd439b74bd745
    247 builtin entries, 30 mutated builtin kinds, 5 handle substitutions rejected
    CSharp14.dll SHA-256 d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429
    17 entries, 47 reachable methods, 12 rejected mutations

30 是变异涉及的内建种类数。另 5 项分别将 Tuple 构造及 Rest 的句柄类型
改成不同元数，将属性构造、属性读取和 Array.CreateInstance 的 RuntimeType
改成 Object。各次拒绝均检查方法 token、IL 和状态。原始 12 项计数不含
新增的局部、只读别名和帧地址断言。测试只生成并检查计划。实际执行和
微软输出对照由独立的 compat_priority 测试承担。

2026-12-18 后续作者自检，Windows x64 MSVC /MD /W4 /WX。使用上面的
--priority 命令，独立构建验证测试并链接工作区 Release 库。本批输入如下。

    Priority.dll SHA-256 e5fdb7e6f49b117d2c2df671860ab89e552f49da5f219418a6977d20c1bb8a58
    343 builtin entries, 34 mutated builtin kinds, 5 handle substitutions rejected

已赋值的 TypedReference 局部可取只读槽地址，直接调用 Equals(Object)
或 GetHashCode()。两种方法各测将声明类型替换为 Object，以及将 call
替换为 callvirt，均在对应调用处拒绝。常规验证用例又核对了未赋值取址、
把槽地址当成引用本身用于 refanyval、通过该地址 ldind.i4、将槽地址
作为局部类型、方法形参或返回类型时的拒绝。常规测试仍通过 17 个入口、
47 个可达方法和 12 个既有变异。

值槽、反射与委托扩展

独立验收仍从“优先组复验”的两份 DLL 开始。普通方法的局部引用使用
槽身份、类型、可写权限和帧寿命分别检查。Rune、Segment、ValueTuple、
Index、Range、Span<byte> 与 ReadOnlySpan<byte> 各有三项合成计划检查，
分别验证同型 initobj 成功、错误的初始化类型被拒绝、只取地址而未赋值
仍不能读取。UInt32 槽的取址只供精确的 out uint 使用。Boolean、Char、
Int16 和 UInt16 槽按 I32 读写，验证器拒绝直接取址。

反射字段数组不与委托数组互换。MakeTypedReference 产出的字段引用允许
通过 refanyval 写入，但提取的帧内地址不得返回。元组解构的 out 参数须
可写，DeconstructArray 的额外变体将数组元素地址改成只读，在 call 处
按状态 5 拒绝。开放实例委托限经验证的 Action 或 Func 闭合形状，并检查
首参数、非虚目标与调用签名。受约束 Rune 调用使用实际 MemberRef 和
TypeRef 重新绑定，验证器不把计划内的合成键当作真实元数据 token。

作者自检使用 Windows x64 MSVC /MD /Od /W4 /WX。首次联编暴露了字符串
验证分支误入字段拒绝路径、手工字段引用缺少写权限，以及 ThrowIf 的
Type 参数未获识别。修复后，旧绑定器仍拒绝 4 个 Boolean 或窄整数局部
与 RangeOffsets 的一个重载。对同一首批 Release 库增加最新 verify.cpp、
signatures.cpp、span_bind.cpp 的独立对象后，503 个入口检查通过。随后
重编 rune.cpp 和托管输入，增加 4 个编码测试。该批记录为

    Priority.dll SHA-256 a5d35fbe7efa8e6783504ad40343f819aa9b32755df840f7856d5bc4938f634c
    507 builtin entries, 55 mutated builtin kinds, 5 handle substitutions rejected
    CSharp14.dll SHA-256 d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429
    17 entries, 47 reachable methods, 12 rejected mutations

这些统计描述程序集的可验证入口与变异检查。实际调用、自研执行结果及
成员覆盖率分别以同一批次的 compat_priority 和覆盖率核验记录为准。

内存视图、数组和回调扩展

Memory、ReadOnlyMemory、Nullable<Int32> 和 DelegateEnumerator 使用
各自的槽地址。只允许已确认的构造方法和 initobj 建立初值。字符跨度
的索引产生 CharAddress，ldind.u2 和 stind.i2 消费这种地址，不能通过
ldind.i4 扩大访问宽度。只读字符地址允许读取，禁止修改。BinaryPrimitives
输出参数保留声明的数值类型和宽度，必须指向相应的可写位置。前文的
窄整数不取址描述仅适用于旧输入。当前 Char、Int16、UInt16 和 UInt32
允许上述限定用途。此轮尚未支持 Boolean 地址，后续范围见下节。

String[] 与 Object[] 不互换，也不进入普通 Object 槽。反射上下文、
动态元对象及本地枚举身份由原始类型 token 核对。对受约束的 Rune、
Nullable、Memory、Char、插值处理程序调用，使用原始 MemberRef 和
约束重新核对绑定。Tuple 和 ValueTuple 支持的本地逻辑元数扩至 21。
此轮将嵌套 Rest 地址视为只读，后续的字段写入规则见下节。

ArrayCallbackCases.ForEachAndConvert 内的 Match 与 Convert 均被投影成
I32(I32)。测试只交换两条 ldftn 的目标 token，分别使 Predicate<int>
收到 Int32 返回值、Converter<int,int> 收到 Boolean 返回值。两者均须在
委托构造点报状态 3，核对方法 token 和 IL。这两项独立于变异种类数。

本轮作者自检使用独立目录重建 Priority.csproj，MSVC x64 C++17
/O2 /MD /MP1 /W4 /WX 单独编译 verify.cpp、verify_test.cpp，再将这两个
对象与根工程的 Release novaclr.lib 链接。按上文的 --priority 及
CSharp14.dll 两个入口复跑。旧库曾在 DirectHandler、ObjectArrays、
EnumerableJoin 拒绝绑定，更新约束调用和字符串绑定后复跑通过。最终
隔离输入及计数为

    Priority.dll SHA-256 3595b6695026876fc44a68246f00745700923057bffdb8114ad0255b28f05b63
    728 builtin entries, 82 mutated builtin kinds, 5 handle substitutions rejected
    CSharp14.dll SHA-256 d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429
    17 entries, 47 reachable methods, 12 rejected mutations

上述结果只涵盖计划验证，未执行变异程序集。主线静态库和公开 ABI
的结果须另外以同批完整构建和执行日志核对。


候选 12 的验证回归

泛型静态字段与投影调用各自从 0xff000000 分配计划内索引。
旧版把两个表的同号键当成同一个 MemberRef，在 StaticCases.RecText
的 IL_0000 误报 invalid projected field（状态 3）。字段指令现在只在
表号 0x0a 时查询投影调用，其余仍核对真实字段。--statics 同时在
RecText 的静态字段键上保留或放入无关调用，要求字段验证结果不变。

ValueTuple 的普通返回值允许 1 至 21 个元素，普通形参仍受限。
可写局部的 Rest 地址只向后续已核对字段身份的 stfld 传递写权限，
不可当作独立变量执行 initobj。合流时两条路径都要保留写权限。
Boolean 局部地址使用 ByRef 和 0x02 标识，仅供精确的 out bool
绑定使用，不能用 ldind.i4 读取。int* 局部必须先取得帧内地址，
不能将整数或零初始化的槽用作地址，也不能经普通参数或返回值逃逸。

沿用上文命令，在 Windows x64、MSVC 2022、Release 静态库上对
候选 12 第五次构建的 priority_verify.exe 分别执行以下三条。各命令下的
哈希为输入 DLL 的 SHA-256。变异只交给验证器，未执行变异后的 IL。

    priority_verify.exe --priority Priority.dll
    c4d566be8265b40063ef5cbe8414d6b94f9e2b38ae41602cc37207da0ee38f00
    875 builtin entries, 91 mutated builtin kinds, 5 handle substitutions rejected

    priority_verify.exe --statics StaticExec.dll
    89fcde49f0d6ee83a62e33aac57ca3981a5fb775685947f937cf981df1b4252a
    19 closed static field entries checked

    priority_verify.exe CSharp14.dll
    d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429
    17 entries, 47 reachable methods, 12 rejected mutations

三者退出码均为 0。上一候选输入曾因 FirstChanceExceptionEventArgs
在 AssemblyEventCases.BeforeCatch 的参数位置被拒而中止。投影修正后，
新输入完成全部计划验证。上述种类数不代表 BCL 成员覆盖率。


候选 13 的类型验证

引用元素跨度的变量地址和元素地址分别校验。只有受检的
ReadOnlySpan<object> 与 ReadOnlySpan<string> 索引或固定引用调用
可以产生对应只读元素地址。ldind.ref 读取后分别得到 Object 或
String。变量地址不能替代元素地址，元素地址也不能作为普通形参、
返回值或局部。Range[] 只允许匹配 Range 的元素读取。拆分枚举器、
Span<Range> 和两种引用元素跨度的初始化均检查槽类型与赋值状态。

RuntimeType 可以存入局部，普通方法参数和返回值仍不允许。运行时
类型、固定文化和 CompositeFormat 各自只接受同型引用或 null，
不允许借普通 Object 槽转交。DynamicObject 的外部基类构造要核对
直接基类、构造方法和未初始化的 this。out object 限定为可写的
Object 槽。属性字段按原 MemberRef 校验，只允许 ldfld 读取。

--priority 对委托类型唯一一次 ldtoken 的计划移除已准备签名，
要求在原位置拒绝。对实际 Rest 字段构造最小函数，尝试用 initobj
重置子视图，要求在 IL_0007 拒绝。两类检查均不计入内建种类数。

第一轮的 DynamicCallCases.MetaValue 在 IL_003F 报状态 3。
ConstantExpression 与 Expression 身份不同，但存在赋值关系。
修正后两种比较顺序均可验证，与 BindingRestrictions 比较仍须拒绝。
拆分枚举器在 foreach 末尾的受约束 Dispose 调用按实际 TypeSpec
和 MemberRef 重新绑定，不允许替换为其他枚举器的清理操作。

Windows x64、MSVC 2022、Release，候选 13 第二次构建。
沿用上节的三个命令和相同的 StaticExec.dll、CSharp14.dll。新输入为

    Priority.dll SHA-256 3ed92014efdd985bea31901431bb710b34142cb4474e9837fcc87a32d8e19136
    960 builtin entries, 97 mutated builtin kinds, 5 handle substitutions rejected

三个命令退出码均为 0。静态字段仍为 19 个入口，语言集为 17 个入口、
47 个可达方法、12 项变异。逐项对比 --priority 处理的方法和本轮
cases.tsv，额外验证的是私有嵌套类型中的 NamedDelegateCases+Base::Compute。
其方法标志是 public static，满足计划验证器的筛选条件。公开宿主的
959 个入口和 4795 行执行记录没有单独调用这个辅助方法。


候选 14 的类型验证

动态绑定器的重写方法按实际基类、虚方法标记、方法名及参数核对。
只有匹配的重写签名允许动态元对象句柄作为普通参数和结果。绑定器
基类构造要求直接调用，并在消费尚未初始化的 this 时核对直接基类。
CallInfo 的 Equals 和 GetHashCode 还要核对 System.Object 的实际
MemberRef，不能用相同栈形状的其他声明替换。

组件事件、程序集和加载上下文按 TypeRef 区分。程序集数组的快照
允许读取长度和元素，写入时拒绝。枚举器、流上下文和默认 ArgIterator
按各自槽类型验证取址及初始化。参数迭代器检查包含默认状态、空句柄和
本地静态 Int32 变参帧。无可选项时检查 MethodDef 直调，带可选项时
检查 MemberRef 的父方法、固定参数、可选类型和 ldarg 编号边界。
.15 的优先组验证 1165 个方法，拒绝 109 类绑定变异及 5 项句柄替换。
CompareInfo 出参限于可写变量。
字符串固定引用只允许读取。Rune 支持装箱、isinst 和 unbox.any，
不提供指向装箱载荷的可写地址。Index 和 Range 装箱后仅供对应相等
比较使用，不能作为普通 Object 保存。

Windows x64、MSVC 2022、Release，候选 14 第三次构建。第二次构建
曾在 DynamicBindersCases.CreateInstance 的 IL_0002 报不支持方法
泛型替换；BoxedIndex 和 BoxedRange 也曾因受约束调用未重新绑定被拒。
更正输入和约束绑定后，按候选 12 的三个命令复跑，退出码均为 0。

    Priority.dll SHA-256 0a5baf82c2d95eeb2e0a610882e582ad4fdb510e673953288f2c4ea891ef1f8f
    1093 builtin entries, 101 mutated builtin kinds, 5 handle substitutions rejected
    19 closed static field entries checked
    17 entries, 47 reachable methods, 12 rejected mutations

静态字段与语言集的输入哈希仍同候选 12。逐项比较验证器及执行清单，
只有 NamedDelegateCases+Base::Compute 额外进入验证器。公开宿主实际
执行 1092 个入口、5460 行。第四次复跑的 Priority.dll 哈希与计数相同。

候选 15 与 16 的验证回归

静态 vararg 方法仅接受返回值和全部形参均为 Int32 的形状。没有可选
实参时允许直接调用 MethodDef；带可选实参的 MemberRef 须与声明的
固定形参数一致。arglist 只能在对应帧中取得参数包。可选实参没有
ldarg 槽位。变异测试分别篡改固定参数边界、可选参数类型和槽索引。
Windows x64、MSVC 2022、Release，候选 15 第五次构建的 --priority
输入和验证器输出如下。

    Priority.dll SHA-256 fbc82414a6b1abc6253b20ec80ba7245096f75d38a100e0eae905ed57226716b
    1165 builtin entries, 109 mutated builtin kinds, 5 handle substitutions rejected

候选 16 校验外部常量的声明类型、已登记令牌及真实字段绑定。删除
ldtoken 所需登记、删除观察者接口的调用目标表、把观察者虚调用改为
直接调用，均须在原指令处拒绝。CallSiteBinder.Bind 的特殊形参和返回
类型仅限匹配元数据的重写方法。CacheTarget 仅允许直接派生类通过当前
实例调用，改为 callvirt 的反例也必须被拒绝。

候选 16 第二次验证时，SpanEnumeratorCases.BoxedCell 报错于 IL_0008。
同一 StrongBox 字段令牌先取址再读取，篡改令牌影响首次取址。反例现
从第一次访问断言失败位置。第四次验证时，CallSitesCases.LocalRule
在 IL_0014 比较基类绑定器和派生实例被拒。补充有继承关系的绑定器
与本地实例比较后，沿用候选 12 的三条命令复验，第五次构建退出码均为 0。

    Priority.dll SHA-256 2b41db9dd4aeca8e4fcce3b78cff3fa629cc63512fc5cc363bd6577ec146f159
    1236 builtin entries, 115 mutated builtin kinds, 5 handle substitutions rejected
    19 closed static field entries checked
    17 entries, 47 reachable methods, 12 rejected mutations

静态字段和语言集输入哈希与候选 12 相同。逐项比对，验证器比执行
清单多出 NamedDelegateCases+Base::Compute。执行清单共 1235 个入口、
6175 行。变异计数只统计受检内置操作种类，不代表 BCL 成员覆盖率。

候选 17 的验证边界

Task 的类型标记 0、1、2、3 分别表示 Task、Task<int>、
Task<Task<int>>、Task<int[]>。三种具体类型允许赋给 Task 局部，
不允许彼此代换。Task<int>[] 只能写入 Task<int> 或 null。
等待器的标记 0、1、2 为前三种任务对应的等待器，3 为
ValueTaskAwaiter<int>，4 为 TaskAwaiter<int[]>。取址保留标记，
只有匹配的局部可用于 initobj 和实例调用。反例检查形状错误、
任务数组写错元素、读取未赋值等待器和将局部专用类型用作方法签名。
普通 Boolean 形参的栈表示为 Int32，按参数取址不在本轮支持范围内。

委托受保护实例方法先按原始 MemberRef 重绑，并限定 callvirt。
委托基类构造器允许受检的直接调用和 newobj。执行器按原始调用者
和实际委托检查访问权。抽象常量属性的 getter 要求虚调用。
TimeSpan 的静态字段按真实字段绑定复核，只允许 ldsfld。
本轮变异扩展到委托、任务、集合、转换、Uri、运行时帮助方法和
常量属性。以下三个结果沿用候选 12 的命令和构建环境。
验证器在 Windows x64 上用 MSVC 2022、/MD /O2 /W4 /WX /MP1
编译 verify.cpp 和 verify_test.cpp，链接候选 17 第三次构建的
Release novaclr.lib。三项退出码均为 0。

    Priority.dll SHA-256 1969ab71130388c682b7466b670634daf42beab2182236a6d5d5bdc82796a4b2
    1376 builtin entries, 128 mutated builtin kinds, 5 handle substitutions rejected
    19 closed static field entries checked
    17 entries, 47 reachable methods, 12 rejected mutations

静态字段和语言集仍使用候选 12 的输入。语言集第一次复跑时，
合成 stloc.1 的索引字段仍为 0，验证器在 IL_0001 拒绝该不一致指令。
显式设置 ldloc.1 和 stloc.1 的索引后通过。逐项对照执行清单，
只有 HelperPlatform::Dynamic、NamedDelegateCases+Base::Compute
额外进入验证器。本次实际执行 1374 个入口、6870 行。
第四次构建使用 CMake 目标 priority_verify.exe 复跑以上三项，
输入哈希、各项计数和退出码一致。HelperPlatform::Dynamic 返回
运行时动态代码功能标志，不纳入要求结果一致的参照清单。

候选 18 的验证边界

TraceListener 的受保护构造器只允许密封、非抽象的本地直接派生类
在实例构造器内以 call 调用，接收者必须是尚未初始化的 this。
TraceListenerCollection.Add 在真实成员绑定之外还要核对每个
可派发的 WriteLine 重写。反例删除目标表，或把基类调用改为
newobj，须在原指令处失败。

Task<int> 可用作延续回调形参，其他任务形状仍限于局部值。
TaskSpan 和内联数组仅供方法内部使用。内联数组槽不可直接复制，
只允许经受检地址初始化和访问。只读跨度的元素地址允许
ldind.ref；stind.ref 需要可写的内联元素地址，并且只接受
Task<int> 或 null。变异测试使用真实 Item 引用分别检查读和写。

TimeSpan、Decimal、Version 解析输出必须是对应类型的可写槽。
枚举常量的字段绑定保留底层整数宽度，在求值栈上按 Int32 校验。
字符串常量保持引用类型。IEnumerable<int> 的局部投影允许
Int32[]、List<int> 和受支持的只读集合，不允许字符串数组。

候选 18 第二次构建在 DateTime18Cases.Invalid 的 IL_003F 拒绝
DateTime.MaxValue 的 ldsflda。字段重新绑定后，静态日期常量的
地址只可用于不修改接收者的 DateTime 方法。复用同一字段令牌
的 initobj 反例必须在 IL_0005 被拒，避免经地址写入静态常量。

Windows x64、MSVC 2022，使用 /MD /O2 /W4 /WX /MP1 单独编译
验证器和变异测试并链接 Release novaclr.lib。按候选 12 的三条
命令复跑，静态字段和语言集输入不变。结果如下，退出码均为 0。

    Priority.dll SHA-256 5be1aaa339d3d4c31cd1303f21d9b6742f5da961184f30a29688ef4b80ad9345
    1469 builtin entries, 131 mutated builtin kinds, 5 handle substitutions rejected
    19 closed static field entries checked
    17 entries, 47 reachable methods, 12 rejected mutations

第四次构建使用 CMake 生成的 priority_verify.exe 复跑时，优先组
输入已更新，单独记录如下。静态字段和语言集计数不变，三条命令均
退出 0。逐项对比后确认 HelperPlatform::Dynamic 与
NamedDelegateCases+Base::Compute 仍是仅验证的两个入口。

    Priority.dll SHA-256 fc9f6aabd1064118207894862b38f89e79bae6d4e900d7cc585793ebf0dcb9d6
    1471 builtin entries, 131 mutated builtin kinds, 5 handle substitutions rejected
    NovaCLR priority methods=1469 rows=7345 exceptions=0

候选 19 的异步状态机验证

Task<int> 只可由元数据签名匹配的内部方法返回。公开入口仍要求
标量签名。TaskCompletionSource<int>、配置等待对象、等待器、
生成器和异步状态机不能作为普通方法签名中的可转移句柄。允许的
任务参数及返回形状由签名投影和验证器分别复核。

Start 与 AwaitUnsafeOnCompleted 按实际 MethodSpec 重绑。
验证器核对状态机 TypeDef、MoveNext 目标表、已编译函数和当前
接收者。Start 只接受与生成器字段同属一个局部槽的状态机地址；
挂起路径要求当前状态机的 this 和匹配的等待器地址。状态机字段
按 FieldDef 重新绑定，不允许直接复制状态机。清除等待器字段时，
地址仍指向包含它的状态机，不能据此初始化整个状态机。

在编译后的计划上分别篡改字段标记、删除恢复目标、改变调用指令，
并用两个同类型的不同状态机槽构造 Start。每个变异都在原操作处
断言拒绝。两次挂起使用同一目标表项，因此删除该项后只对首次
使用核对失败位置。另检查 ReadOnlySpan<byte> 元素写入和 64 位
整数装箱后的可写地址均被拒绝。

第三次构建的 ByteSpan19Cases.Aliasing 在 IL_002D 报不支持的
构造类型接收者。更新字节跨度索引绑定并重建后，Windows x64、
MSVC 2022、Release，第四次构建使用相同的优先组输入，按候选
12 的三条命令复验，退出码均为 0。

    Priority.dll SHA-256 9facb799a9f395e8a542226ba8ec3bf6410096bde35e44fdbe36b3f2bfd6288c
    1569 builtin entries, 136 mutated builtin kinds, 5 handle substitutions rejected
    19 closed static field entries checked
    17 entries, 47 reachable methods, 12 rejected mutations
    NovaCLR priority methods=1567 rows=7835 exceptions=0

静态字段及语言集输入哈希与候选 12 相同。逐项比对清单后，
HelperPlatform::Dynamic 和 NamedDelegateCases+Base::Compute
仍是两个额外验证入口。TaskResumeCases 覆盖两次挂起、无需挂起、
后续错误、首次取消与多等待者。证据限于调用内的受控完成与恢复，
不包含跨宿主调用挂起、任意状态机或线程池调度。

候选 20 的反射与地址验证

FieldInfo 的 IsLiteral、IsStatic、IsInitOnly、Attributes 和
GetValue(object) 根据引用的元数据重新绑定。变异测试分别替换
成员的声明类型、增删形参、将接收者换成普通 object 局部，并检查
调用点拒绝。ldtoken 的常量类型目录必须与计划中的类型标记一致。
即使同一令牌也用于装箱或拆箱，仍保留基础类型的精确投影。测试
删除目录标记，另将类型伪造为 Nullable<int>，隔离核对失败位置。

挂起时等待器的地址类型必须匹配当前状态机的实际字段，包括等待
Task<Task<int>> 和 Task<int[]> 的路径。变异测试将挂起调用的
第一个参数替换为另一种等待器地址。只读 TimeSpan 静态字段允许
读取实例成员，禁止 initobj、调用构造器和作为 out 参数写入。
OSPlatform 临时装箱不能存入普通对象槽。Uri 的输出地址仅用于
对应的 TryCreate 调用。byte 和 sbyte 局部在求值栈上使用 I4，
不允许从局部取得字节跨度元素的地址。

在 Windows x64、MSVC 2022 下，使用 /MD /O2 /W4 /WX /MP1
分别编译候选 20 的 verify.cpp 与 verify_test.cpp，链接第三次
增量构建的 Release novaclr.lib，按候选 12 的三条命令复验，
退出码均为 0。以下最后一行来自同一优先组输入的宿主对照。

    Priority.dll SHA-256 89424d512f33f00a175c8b43c282a221cc07853c8299865280b4c776481f94f9
    1783 builtin entries, 139 mutated builtin kinds, 5 handle substitutions rejected
    19 closed static field entries checked
    17 entries, 47 reachable methods, 12 rejected mutations
    NovaCLR priority methods=1781 rows=8905 exceptions=0

逐项比对后，验证器仍额外覆盖 HelperPlatform::Dynamic 与
NamedDelegateCases+Base::Compute。变异数量按内建操作种类
去重，不代表完整的 BCL 成员覆盖率。

候选 21 的类型标识与异步调用

处理 ldtoken 时用元数据目录复核常量所属类型的完整名称、枚举标记
和值类型标记。反例一次仅替换一项。MemberInfo.Name 是 Type 和
异常来源方法共用的虚成员。验证器只在该绑定的 callvirt 上接受
RuntimeType，普通对象和直接调用仍拒绝。首次单独检查 Type21Cases
时，NamedEnum 的分支复用 GetTypeFromHandle 引用，验证器先访问
IL_0015 而测试预期另一分支。将同一份程序集中的 ldtoken 和调用
单独取出验证后，11 个方法与 8 种变异操作通过。

Task 与 Task<int> 的生成器、等待器、数组及只读跨度保留不同类型。
Task[] 可以存入 Task<int>，读出值只能按 Task 消费。变异测试交换
生成器并核对错用等待器、元素、跨度、完成源和数组的失败位置。
另检查有序序列向普通序列的单向赋值、只读 Guid 地址写入、两类
日期时间的混用、浮点装箱写址和不同字节视图的混用。

第一次统一构建在链接 IntQueries::ordered 时失败。后续输入中
Task21Cases.CanceledSpan 的 IL_0011 曾因泛型实例化被拒绝。
修复后，使用同一优先组程序集，在 Windows x64、MSVC 2022 下
用 /MD /O2 /W4 /WX /MP1 编译 verify.cpp 和 verify_test.cpp，
链接候选 21 的 Release 静态库，执行候选 12 的三条命令，退出码
均为 0。宿主对照最后一行来自同批次输入的统一构建记录。

    Priority.dll SHA-256 1afd16ad947e50ff7e5c8be684ae880179aff92af01660313632c035a7970d4f
    1977 builtin entries, 145 mutated builtin kinds, 5 handle substitutions rejected
    19 closed static field entries checked
    17 entries, 47 reachable methods, 12 rejected mutations
    NovaCLR priority methods=1975 rows=9875 exceptions=0

诊断时另列出验证器入口，与同一份用例表比对，额外两项仍为
HelperPlatform::Dynamic 和 NamedDelegateCases+Base::Compute。
这些断言仅覆盖上述精确类型和调用组合，不表示任意 Task<T>、
泛型集合或外部类型均可运行。

候选 28 的内部编号边界

Kind 和 Builtin 使用 uint16_t。保留 RvaBytes 的编号 255，新增类型接在其后。
运行时投影编号只占低 16 位。装箱标签的高 16 位为 0xff00，低 16 位为类型编号。
TypeRef、TypeDef 和 TypeSpec 保留完整元数据令牌，不能按低位解释。
修改私有头后需重新构建静态库及所有使用私有头的宿主。

在兼容性构建目录执行 ctest -C Release -R "^compat_typed_verify$" --output-on-failure。
SpanInference 入口触发 isa_cases.inc 的 projected_kind_cases，检查 255、256、
257、65535、越界值、错误标签及低位相同的元数据令牌。合成编号只验证
编号传递与判别，不增加可装箱类型或兼容成员数量。

候选 32 的地址与任务验证

从兼容性构建目录运行 ctest -C Release -R "^compat_typed_verify$" --output-on-failure。
以 long、float、double 的静态和实例字段生成地址，随后按对应的 ldind 类型读取。
错宽读取或直接把受管地址作为数字返回都应在违规指令处报告状态 3。byte& 局部
可以声明，未写入有效地址便读取仍在 ldloc 处失败。方法形参和返回类型另行检查。
任务、等待器及其配置类型分别校验已实现的标记、标记间不合法赋值与首个越界标记。
跨调用时任务完成源的存活引用另见 ../priority/taskexec_rejection/README.txt。

结构体引用寿命与双精度数组

在兼容性构建目录执行 ctest -C Release -R "^compat_typed_verify$" --output-on-failure。
CSharp14 输入的当前汇总为 17 个入口、47 个可达方法、13 个计数变异。前述各轮的
12 项为当时的历史记录。辅助函数还有不计入这一汇总的独立断言。

value_cases 复用无参 UnboundNameof 的方法声明，给合成图增加结构体引用形参。
保留原声明时，应在 IL_0000 报状态 3 和 managed reference declaration mismatch。
随后单独验证两个形参的合成图。ldarg.1 可返回调用方传入的引用。替换为 ldloca.s
或 ldarga.s 后，局部变量和按值形参的地址都不能在 IL_000A 返回，状态必须为 3。

double[] 的 newarr、ldlen 和 ldelem.r8 可以通过验证。把标量 double 的投影
附上声明类型令牌，仍须在 IL_0001 的 newarr 拒绝并返回状态 5。另将 ldelem.r8
替换为同宽整数读取 ldelem.i8，须在 IL_0007 返回状态 3。
