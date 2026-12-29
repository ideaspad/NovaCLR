TASK-025 受检执行计划的签名投影

当前复跑

在仓库根的 x64 Developer PowerShell 中使用 .NET 10 SDK、Python 3.11 或以上、
MSVC、CMake 和 Ninja。使用同一次构建的完整静态库和测试程序。
CTest 负责生成 CSharp14.dll、Shapes.dll 和反射对照。shapes_test.cpp 还会
通过公开的 novaclr.h 调用 ByteSlots.Narrow，核对窄整数存取结果。
本文 2026-12-18 的分文件编译记录只适用于当时的夹具。对当前源码使用旧清单，
编译会缺 novaclr.h，单独补头文件搜索目录后仍缺宿主和类型绑定符号。

    $b = Join-Path $env:TEMP ("typed-signatures-" + [guid]::NewGuid())
    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    cmake --build $b --parallel 2 --target compat_typed_signatures compat_typed_shapes compat_typed_routes
    if ($LASTEXITCODE) { throw 'Typed test build failed' }
    ctest --test-dir $b -R '^compat_typed_(signatures|shapes|routes)$' --no-tests=error --output-on-failure -V
    if ($LASTEXITCODE) { throw 'Typed tests failed' }

矩阵和枚举方法参数的判定
    Shapes 的反射程序分别核对四个静态方法的精确形参。Rectangular 的
    Point[,] 必须保留 Point 的 TypeDef 和秩 2，Enumeration 的 State
    必须保留本地枚举的 TypeDef。直接以类型操作数解析 State 仍须拒绝。
    RealMatrix 的 double[,] 和 EnumMatrix 的 State[,] 参数要求状态 5。
    在独立映像副本上，把 Point[,] 的最后一个签名下界改为非零，要求
    状态 5。将枚举形参改标为 CLASS 要求状态 3。两次均核对首错位置
    是该形参的起始字节，并重新读取原始映像以核对参数身份。
    另保留 double[] 和 Open<int> 两个原始负例，共六个方法签名拒绝。

三个测试和两个依赖夹具均应通过。若失败，保留构建目录中的夹具和 CTest 日志，
记录首个拒绝位置。完整方法签名的逐行解码与跨程序集重载选择分别在
tests/compat/method_signatures 和 tests/compat/method_identity 独立核验。

2026-12-26  TASK-024、025  RuntimeSlots 的数组与可枚举接口

check_runtime_assignments 按 RuntimeSlots.Slots 的局部变量序号检查全部
15 × 15 个有向赋值关系，行是目标，列是来源，另有 15 个 null 检查。
.NET 10.0.14 允许 17 项，拒绝 208 项。除对角线外，只有下列两项成立。

    来源 8  Assembly[]             → 目标 10  IEnumerable<Assembly>
    来源 9  AssemblyLoadContext[]  → 目标 11  IEnumerable<AssemblyLoadContext>

反向及元素类型不同的组合仍须拒绝。9 个引用槽接受 null，6 个值槽拒绝。
保留原始方法名 BadArray，按反射结果核对其静态 void 方法签名及唯一的
Assembly[] 参数与槽 8 完全一致。在独立映像副本中保留 SZARRAY，改用
Handle 参数的 CLASS HandledEventArgs，要求签名投影返回状态 5。
该组核对 15 个局部、6 个签名、7 个原有拒绝及 1 个数组变体拒绝。

在页首命令生成的原始 DLL 上，用独立的微软 .NET 控制台程序复核矩阵。
下列命令使用尚未创建的临时目录，不执行 NovaCLR，也不改写 Shapes.txt。

    $oracle = Join-Path $env:TEMP ("slot-oracle-" + [guid]::NewGuid())
    $dll = Join-Path $b "tests/compat/typed_module/fixture/Release/Shapes.dll"
    dotnet new console -f net10.0 -n SlotOracle -o $oracle --no-restore
    if ($LASTEXITCODE) { throw "Oracle creation failed" }
    @'
using System.Reflection;
var owner = Assembly.LoadFrom(Path.GetFullPath(args[0])).GetType("RuntimeSlots")!;
var locals = owner.GetMethod("Slots")!.GetMethodBody()!.LocalVariables;
var types = locals.OrderBy(x => x.LocalIndex).Select(x => x.LocalType).ToArray();
var rows = types.Select(t => string.Concat(types.Select(s => t.IsAssignableFrom(s) ? '1' : '0')));
var nulls = string.Concat(types.Select(t => !t.IsValueType || Nullable.GetUnderlyingType(t) != null ? '1' : '0'));
File.WriteAllLines(args[1], rows.Append(nulls));
var m = owner.GetMethod("BadArray")!;
if (!m.IsStatic || m.ReturnType != typeof(void) || m.GetParameters().Single().ParameterType != types[8]
    || types[8] != typeof(Assembly[])) throw new InvalidOperationException();
'@ | Set-Content "$oracle/Program.cs" -Encoding utf8
    dotnet build "$oracle/SlotOracle.csproj" -c Release -p:NuGetAudit=false -p:Platform=AnyCPU
    if ($LASTEXITCODE) { throw "Oracle build failed" }
    dotnet exec --fx-version 10.0.14 "$oracle/bin/Release/net10.0/SlotOracle.dll" $dll "$oracle/matrix.txt"
    if ($LASTEXITCODE) { throw "Oracle failed" }
    Get-Content "$oracle/matrix.txt"
    Get-FileHash $dll, "$oracle/matrix.txt"

Windows x64 复核的 SHA-256，矩阵末行是 null 列表，文本采用 UTF-8 无 BOM 和 CRLF。

    Shapes.dll  43cd5487c35929da7e507f3ebe8ed266d49cddc1c30f0402ad99415bc1fa313f
    matrix.txt  0647e1e0bce6b6440b4eb65fe0f9756fae3964364616ed61cce0e36056693f74

2026-12-18  扩展局部量与类型操作数

通过 tests/compat/typed_signatures/shapes/Program.cs 的 ExtendedSlots 生成
真实 TypeRef、TypeSpec、MethodDef 和独立局部签名。按以下命令在已经启用
NOVACLR_COMPAT_TESTS 的 MSVC x64 Release 目录中复跑。

    cmake --build "$b" --target compat_typed_shapes compat_typed_routes -j 1
    ctest --test-dir "$b" -R "^compat_typed_(shapes|routes)$" --output-on-failure -V

签名投影只识别正确程序集、命名空间和类型。Tuple、ValueTuple 保留元数，
第八项继续接收同族闭合的 Int32 元组，总数至多 21。ArraySegment 和原有 Span
接收 Int32 元素。Byte 数组、两个字节 Span 和 ReadOnlySpan<char> 局部
保持各自身份。System.Text.Rune 的地址和数值有独立槽。AppDomain 与
AppDomainSetup 用各自的 TypeRef 区分。FieldInfo、FieldInfo[]、
Index 和 Range 仅用于局部和相应类型操作数。整数 ValueTuple 可作为
方法返回值，不接受普通方法参数。StringBuilder
可传参和返回，不能作为字段存放。Action 和 Func 只接受绑定器支持的
精确参数形状，内联编码需匹配本模块 TypeSpec。Boolean、Int16、
UInt16 与 UInt32 局部使用 I32 槽，分别保留 0x02、0x06、0x07、
0x09 标记。Boolean 和两个 16 位局部量禁止取址。未开放通用窄参数和字段。

Windows x64 作者自检，SDK 10.0.403，VS 2022 17.14.44。单独重编
signatures.cpp、module.cpp 和 shapes_test.cpp，以 /W4 /WX 链接同一
工作树的 novaclr.lib。fixture.py --shapes 生成的 Shapes.dll SHA-256 为
9e4220aee1deac5a35ec3deed488add6d206c309dca2616b8d521dd9025124c9。
检查 22 个局部量、4 个方法签名、4 个 ldtoken 类型操作数。拒绝 5 个
字段、6 个不支持的形状、5 份公钥标记变异和 4 份 CLASS/VALUETYPE
变异。以上是签名检查，未把投影成功计为可执行方法。

既有 routes.py 调用方另外重跑同一 DLL，5 个泛型路由、35 次标量和
5 次批量调用均通过。手工复跑首次在托管 DLL 同目录生成了同名原生
shapes.exe，dotnet exec 报 BadImageFormatException。将不改字节的
DLL 复制到单独输入目录后通过。默认 CTest 夹具与原生程序已分目录。

局部量回归复验使用 b10 的 trial101 输入。Priority.dll SHA-256 为
734df895947523ec08786c7b1f46b75e24f192983196fb04637d19aa54f54b87。
原始 priority_plain 调用 BinaryCases.Int16RoundTrip、UInt16RoundTrip
及 RuneCases.TryCharacters、TryText 在 IL 0 返回状态 5。PEReader
读到的局部签名依次为 07031D05061D05、07031D05071D05、
07041183650211836502、070311836511836502。保留相同的 DLL 与
cases.tsv 对照数据，重编 consumer.c、signatures.cpp、verify.cpp、
execute.cpp 和 rune.cpp 链接 b10 静态库，再按 BinaryCases、
RuneCases 筛选两组全部 29 个入口。公开宿主执行结果为 145 行通过，
包括上述四个入口的 20 行。此处为受限组件联测，未执行完整 SDK 验收。

先用 .NET 10 SDK 在仓库外编译 tests/compat/csharp14/suite/CSharp14.csproj，
以 System.Reflection.Metadata 读取独立的原始签名，核对字段、方法、局部量和实例化。
MethodDef 和局部量 StandAloneSig 在 parse_image 时通过语法检查，MemberRef、Field、
TypeSpec、MethodSpec 由签名投影入口先做相应元数据校验。执行计划只接收有界的
槽类型。I4、I4 数组、I4 托管地址、两个 Span<I4> 各自保持不同身份，System.Runtime
通过程序集全名匹配。普通对象和委托用本模块的完整 Token 区分。

早期框架绑定只允许单个 I4 方法实参。同模块闭合允许分别绑定声明类型的 !n 和
方法的 !!n，见后面的泛型检查。native int 在委托构造第二个参数保留函数身份，
普通签名按指针宽度映射。可用的非泛型值类型与普通自动布局类实例字段
保留 native int、native uint 元素标记。静态字段仍拒绝这两种原生整数。
普通字段不接收托管地址、Span 或函数指针，
ldtoken 的数据走 FieldRVA。
格式错误报 3，合法但未支持的类型报 5，资源超限报 7。这里只核对签名映射，
方法体的执行、可写性和可达调用点由完整计划另行验证。

独立复跑（仓库根 PowerShell，.NET 10 SDK 和 MSVC x64 开发环境）
签名依赖常量目录、观察者和内存管理器。请使用同批 Release 的静态库，
$b 为含 novaclr.lib 的构建目录，避免手工列举时漏掉依赖。

    $work = Join-Path $env:TEMP ("novaclr-signatures-" + [guid]::NewGuid())
    dotnet build tests/compat/csharp14/suite/CSharp14.csproj -c Release --artifacts-path "$work" -m:1 -p:NuGetAudit=false -p:Platform=AnyCPU
    if ($LASTEXITCODE) { throw 'CSharp14' }
    cl.exe /nologo /std:c++17 /utf-8 /EHsc /W4 /WX /O2 /DNDEBUG /MD /Gy /MP1 /Isrc /Idocs/contracts tests/compat/typed_signatures/check.cpp "/Fo$work/check.obj" "$b/novaclr.lib" "/Fe$work/check.exe" /link /OPT:REF
    if ($LASTEXITCODE) { throw 'compile' }
    & "$work/check.exe" "$work/bin/CSharp14/release/CSharp14.dll"
    if ($LASTEXITCODE) { throw 'signature check' }

作者自检基于 3b234c8 工作区，Windows x64，.NET SDK 10.0.403，VS 2022 17.14.44。
检查使用 C# 14 源码声明的类型和 System.Reflection.Metadata 观察到的原始编码，
包括 Invoke 参数 10 08、1F 59 10 08 两种形态，委托构造 20 02 01 1C 18，
ReadOnlySpan<!!0> 15 11 45 01 1E 00。无需固定方法或类型的行号来分派执行。
正例输出为 entries=17 methods=57 local_lists=8 fields=12 typespec=4 methodspec=2。
另检查 3 个 get_Item 与 Action 构造。BeginInvoke 与 EndInvoke 的四个引用参数、
异步回调、状态和结果各自验证类型。返回类型标签改为 FF 均须拒绝。此处只核对签名，
不执行异步工作。拒绝 FieldRVA 普通访问、空行号、非法字段和方法实参，
区分损坏字节及合法的非 I4 实参。首个 I4 实例字段改为 FF 须报 3，
改为 18 或 19 时核对声明者、实例身份、指针宽度和原始标记，随后单独添加
static 标志须报 5。单个参数或局部量列表上限为 4096 个槽。尚未独立压测资源上限。

联调时独立链接曾报 LNK2019，先缺 exception_assignable，再缺 Regions::decode。
因模块改为共用异常层次，补齐 handlers、exceptions 和 heap 源文件后全量重编通过。

TASK-025、026、028、029 结构体与数值槽

通过一个独立的 C# 14 工程生成测试输入。微软 .NET 10 反射输出每个选定方法的
返回值、参数、局部量和字段的类型及本地元数据标记，原生测试读取同一 DLL 并比较。
结构体及其托管地址分别保留值类型的 TypeDef 标记，不能隐式装箱或跨结构体赋值。
实例方法参数仍不包括 this，结构体实例调用的接收者由调用校验器按托管地址处理。
默认接口方法保留原接口身份。长整数与无符号长整数共用 I64 栈槽，浮点槽独立
区分 F32 和 F64。WideAddress 与 SingleAddress 分别核对 long 和 float
托管地址的槽标记。数组边界保持不变。合法但未支持的签名
预期返回 5，CLASS 和 VALUETYPE 错标返回 3。本测试只验证签名和类型身份。

在仓库根的 VS 2022 x64 Developer PowerShell 7 运行。使用 .NET 10 SDK、Python 3、
CMake 和 Ninja。Shapes.csproj 在 Release 禁用 C# 优化以保留声明的局部变量。
CTest 自动构建夹具并用微软 .NET 运行反射参照。NovaCLR 的执行主体是本地 C++ 测试，
只解析 DLL 和变异副本。结构体字段中的引用、特殊布局及递归由可达计划的布局校验
另行检查。这里不证明结构体复制、字段读写、数值运算或默认接口分派。

$ErrorActionPreference = 'Stop'
$b = Join-Path $env:TEMP ('typed-shapes-' + [guid]::NewGuid().ToString('N'))
Write-Output $b
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
cmake --build $b -j 2 --target compat_typed_module compat_typed_verify compat_typed_decode compat_typed_signatures compat_typed_interfaces compat_typed_shapes
if ($LASTEXITCODE) { throw 'Typed test build failed' }
ctest --test-dir $b -R '^compat_typed_(module|verify|decode|signatures|interfaces|shapes)$' --output-on-failure -V
if ($LASTEXITCODE) { throw 'Typed tests failed' }

2026-12-18 作者自检

基于 3b234c8a3286 工作区，Windows x64，MSVC 19.44.35229，.NET SDK 10.0.403。
初次 CMake 生成缺少并行开发中
的 collections_runtime.cpp，补齐后编译遇到 execute.cpp 的值存储成员及构造参数
尚未同步。先在独立目录执行以下子集，避免其他模块的编译状态影响签名检查。
9 个方法和 3 个字段与 .NET 反射一致。Widen 方法覆盖从 System.Runtime 下的
AmbiguousImplementationException 到 System.Exception 的赋值和局部量。
15 项拒绝包含元数据错误、未支持的形状、伪造命名空间和公钥标记。
Shapes.dll SHA-256 为 201666c929780e7cd5ffba1cb4ce69edd3fb1d4ae50418f76e511a7dd7706d46。

$ErrorActionPreference='Stop'
$work=Join-Path $env:TEMP ('novaclr-shapes-' + [guid]::NewGuid().ToString('N'))
Write-Output $work
python -B tests/compat/typed_module/fixture.py "$work/Shapes.dll" --shapes
if ($LASTEXITCODE) { throw 'Fixture failure' }
$root = (Get-Location).Path
Push-Location $work
try {
    $sources = 'vm/typed/module', 'vm/typed/handlers', 'vm/semantics/exceptions', 'gc/heap', 'bcl/net10/class_layout', 'base/sha256', 'metadata/image', 'metadata/pe', 'metadata/tables', 'metadata/signature','metadata/type_spec','metadata/generic_constraints','vm/typed/signatures' | ForEach-Object { Join-Path $root "src/$_.cpp" }
    cl.exe /nologo /MP2 /std:c++17 /W4 /WX /O2 /EHsc /utf-8 /I "$root/src" "$root/tests/compat/typed_signatures/shapes_test.cpp" @sources
    if ($LASTEXITCODE) { throw 'Native build failed' }
    & .\shapes_test.exe Shapes.dll Shapes.txt
    if ($LASTEXITCODE) { throw 'Module checks failed' }
} finally { Pop-Location }

TASK-025、028、051  calli 的 StandAloneSig 与结构体宽字段

由 Shapes 工程保留独立的 C# 14 delegate* 调用点。调用签名取自 0x11 表，要求静态
托管、默认调用约定、参数均为 I4 且返回 I4 或 void，编码须完全匹配。非此形状时
按 FNPTR 负载语法复核完整输入，区分损坏与未支持。越界、截断、非法类型与错误
调用约定报 3，结构正确的实例、可变参数、非托管、ByRef 和其他数值签名报 5。
局部量签名不能替代调用签名。可执行形状的参数上限仍为 4096，其他形状的临时
签名副本限制为 256 KiB，沿用 TypeSpec 的树复杂度限制，超限报 7。这里不执行
指针调用，不开放函数指针局部量或非托管跳转。

本地非泛型结构体的 I8、U8、R4、R8 实例字段和嵌套结构体按原始签名投影。
现有静态宽字段保持有效。在抽象且密封的静态类上清除字段 static 标记，应返回 5。
开放泛型结构体的宽实例字段也应返回 5。实际宽字段存储与生命周期另由值池验证。

2026-12-18 作者自检

基于 3b234c8a3286 工作区，Windows x64，MSVC 19.44.35229，.NET SDK 10.0.403。
重复以上独立编译命令，新的 Shapes.dll SHA-256 为
cafa44a0b8eb52a3eee50a966d9abdbde778e09918797adc823f0112de16e9e8。
用 System.Reflection.Metadata 对照调用签名。00040808080808、000001、00010108
三种静态托管形状通过，00010A0A、0001081008、01010808 返回 5。另检查 14 份
变异副本、错误表号、越界及所有局部签名。四种宽实例字段、嵌套、开放泛型和普通类
拒绝均符合预期。首次联编时并行开发的 wide_struct/consumer.c 尚未就位。
该文件补齐后在相同的隔离 Ninja Release 目录复跑，两个夹具和两个原生测试
共 4/4 通过，Shapes.dll 与独立构建摘要一致。复验时在上面已配置的 $b 目录执行。

cmake --build $b -j 2 --target compat_typed_signatures compat_typed_shapes
ctest --test-dir $b -R '^compat_typed_(signatures|shapes)$' --output-on-failure -V

TASK-025、029、033  闭合静态泛型方法与委托数组局部量

generic.h 的 close_method 接受一个 MethodSpec 和调用方已经校验的本模块实参。
由元数据层执行实参替换与约束校验。随后按目标声明中的 !!n 索引投影返回值、
每个参数和局部量。closed_type 对方法体中的 TypeSpec 采用相同的实参顺序。
MethodDef 令牌本身无法区分同一方法的多种实例，因此结果中保留实参向量。
本阶段范围为非泛型声明类型上的静态托管泛型方法，支持 Int32、String、Object 及
本地非泛型类和结构体。方法实参上限沿用元数据层的 64 个。框架的单 Int32
特化沿用独立的 MemberRef 绑定路径。

使用两个不同类型按原序及倒序转交，区分 !!0 与 !!1。微软 .NET 10 在输出
反射结果前运行 GenericCases.Check。原生测试单独比较 MethodSpec、TypeSpec、
调用形状、约束不满足、错误作用域和局部量。委托数组局部量只接受精确的
System.Delegate[]。拒绝其他委托数组、参数、返回和字段形状。组件测试没有
执行托管方法体，也没有证明单个调用图可同时承载多种实例。

以下为早期单进程复跑记录，当前源码使用本文开头的 CMake 目标。

$ErrorActionPreference='Stop'
$work=Join-Path $env:TEMP ('novaclr-generics-' + [guid]::NewGuid().ToString('N'))
Write-Output $work
$root=(Get-Location).Path
New-Item -ItemType Directory -Path $work | Out-Null
Copy-Item tests/compat/typed_signatures/shapes/Program.cs,tests/compat/typed_signatures/shapes/Shapes.csproj -Destination $work
Push-Location $work
try {
    dotnet build Shapes.csproj -c Release -m:1 -v:q --disable-build-servers -p:Platform=AnyCPU -p:NuGetAudit=false
    if ($LASTEXITCODE) { throw 'Fixture build failed' }
    $dll = Join-Path $work 'bin/Release/net10.0/Shapes.dll'
    Get-FileHash $dll | Format-List
    dotnet $dll | Set-Content -Encoding ascii Shapes.txt
    if ($LASTEXITCODE) { throw 'Reference failed' }
    $sources = 'vm/typed/module','vm/typed/handlers','vm/semantics/exceptions','gc/heap','bcl/net10/class_layout','base/sha256','metadata/image','metadata/pe','metadata/tables','metadata/signature','metadata/type_spec','metadata/generic_constraints','vm/typed/signatures' | ForEach-Object { Join-Path $root "src/$_.cpp" }
    cl.exe /nologo /MP1 /std:c++17 /W4 /WX /O2 /EHsc /utf-8 /I "$root/src" "$root/tests/compat/typed_signatures/shapes_test.cpp" @sources
    if ($LASTEXITCODE) { throw 'Native build failed' }
    & .\shapes_test.exe $dll Shapes.txt
    if ($LASTEXITCODE) { throw 'Signature checks failed' }
} finally { Pop-Location }

同一终端继续检查 CSharp14.dll 的单实参特化，复用上述隔离目录的原生对象文件。

$old=Join-Path $work 'csharp14'
New-Item -ItemType Directory -Path $old | Out-Null
Copy-Item tests/compat/csharp14/suite/*.cs,tests/compat/csharp14/suite/CSharp14.csproj -Destination $old
Push-Location $old
try {
    dotnet build CSharp14.csproj -c Release -m:1 -v:q --disable-build-servers -p:Platform=AnyCPU -p:NuGetAudit=false
    if ($LASTEXITCODE) { throw 'Fixture build failed' }
    $dll = Join-Path $old 'bin/Release/net10.0/CSharp14.dll'
    Get-FileHash $dll | Format-List
    $objects = Get-ChildItem -Path $work -Filter *.obj | Where-Object { $_.Name -ne 'shapes_test.obj' } | ForEach-Object { $_.FullName }
    cl.exe /nologo /MP1 /std:c++17 /W4 /WX /O2 /EHsc /utf-8 /I "$root/src" "$root/tests/compat/typed_signatures/check.cpp" @objects
    if ($LASTEXITCODE) { throw 'Native build failed' }
    & .\check.exe $dll
    if ($LASTEXITCODE) { throw 'Existing signature regression' }
} finally { Pop-Location }

2026-12-18 作者自检

基于 3b234c8a3286 工作区，MSVC 19.44.35229 x64，.NET SDK 10.0.403。
单进程构建的 Shapes.dll 摘要为
a9a29f70bddd3211e6ceb5eabad85823df49a0c71217f7eee88f0bd731571d41。
微软运行时的 GenericCases.Check 成功。原生检查识别三个直接 Second 实例和一个
倒序转交的实例，核对 Forward、Constrained 与 Address，拒绝实例方法 Echo。
两种泛型位置、缺少调用方实参、错误实参形状、实参超限和结构体约束变异均符合预期。
精确委托数组与普通整数数组能在同一局部签名区分，另五项委托数组形状被拒绝。
历史 CSharp14.dll 摘要保持
d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429，
原生签名集输出 entries=17 methods=57 local_lists=8 fields=12 typespec=4 methodspec=2。
这是签名投影与元数据自检，未在此单模块测试中执行 LINQ、委托调用或完整计划。

TASK-027  普通类的宽实例字段

本阶段在既有静态字段和结构体字段之外，允许本地非泛型自动布局普通类的 I8、
U8、R4、R8 实例字段。沿用 Class.instance_supported 对整个继承链的检查，
允许在非密封抽象基类上声明字段。抽象且密封的类、开放泛型类、顺序布局类、
显式布局类均不能按此路径取得宽实例字段。先前结构体的布局检查保持不变。
签名层只提供槽种类、所有者、静态和只读标记。字段存储、读写和宽字段
取址由执行计划、校验器及存储组件另测。

在先前的隔离复跑命令中重建 Shapes.dll。用微软 .NET 的 DeclaredOnly 反射输出
每个 FieldDef 的所有者、数值种类和 IsInitOnly。WideBase.Hidden 为 ulong，
WideObject.Hidden 为 double，两项必须按不同令牌独立核对。宽字段的声明与
可实例化资格分开判断。原有静态类篡改副本仍拒绝。

2026-12-18 作者自检

基于 3b234c8a3286 工作区，Windows x64，MSVC 19.44.35229 /MP1 /W4 /WX，
.NET SDK 10.0.403。先在未扩展的签名代码上运行新夹具，报
5 at 7544 unsupported field storage。更新签名层后在新隔离目录重建，同一份
Shapes.dll 的 SHA-256 仍为
a43ea27b12c9eddc2bce71b4843aa6494d4aade3bbc91f33d87429c0a4378f28。
原生检查退出 0，10 个方法与 7 个字段和微软反射结果一致，额外的布局拒绝、
同名字段、结构体、泛型、委托数组与 calli 签名断言通过。未在此组件测试中
执行普通类字段存储或取址操作。

TASK-025、029、031、051  泛型声明类型、结构体数组与函数指针局部量

本轮扩大既有闭合范围。close_method 和 closed_type 的第三参数为方法实参 !!n，
第四参数为类型实参 !n。两组均可单独为空或含最多 64 项。闭合结果分别保留
arguments 和 declaring_arguments。闭合静态方法可以由本地构造类型上的
MemberRef 指定，也可以经 MethodSpec 再提供方法实参。静态字段的实例化和
类型初始化不在此读取器范围内。元数据层承担同模块身份、匹配与约束校验。

局部量与同模块方法的参数和返回值可为本地非泛型结构体的一维零基数组。
StructArray 的 token 等于元素 TypeDef，不能与整数数组、其他结构体数组或
普通对象混用。字段仍拒绝结构体数组。只在局部量接受精确的托管静态函数指针
int(int)，即 1B 00 01 08 08。函数指针的其他形状、参数和字段仍拒绝。
ldftn、分支汇合、calli 目标和真实数组访问需另行验证。TypeDef 解析对已核实
异常基类的本地子类沿用 handlers.cpp 的 exception_base，保留本地 TypeDef。

2026-12-18 作者自检

按上面的单进程命令重建，Windows x64，MSVC 19.44.35229 /MP1 /W4 /WX，
.NET SDK 10.0.403。Shapes.dll SHA-256 为
4833be5b064b83e7d7a04ab8716cc143045db8c8038894652891b87576ba3194。
微软参照进程运行 GenericCases.Check 成功。原生组件验证两个 Identity 实例、
Items(Point[])、Select、Forward 与转交目标。以不同实参替换 !0 和 !!0，
并分别缺省每个作用域，确认不能交叉取值。结构体数组、精确函数指针局部量、
4 个支持和 3 个未支持的调用签名、14 份变体、10 个方法与 7 个字段均通过。
同目录复用原生对象，重建的 CSharp14.dll 摘要仍为
d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429。
原签名检查退出 0，核对 17 个入口、57 个方法、8 份局部量列表、12 个字段、
4 个 TypeSpec 和 2 个 MethodSpec。

TASK-025、029  双类型参数、双方法参数与嵌套调用

Routes<A,B>.Rotate<X,Y> 转调 Routes<B,X>.Project<Y,A>，后者以自身的 !!1、
!0 实例化目标类型后调用非泛型 Take。原生组件检查这两处实际 MemberRef 及
MethodSpec 的签名、局部和实参顺序，并单独删去类型上下文或方法上下文的第二项，
越界时应报 3。另检查 Storage<A,B> 初始化器，不同实参顺序应投影出不同的 !0、
!1 局部量。close_initializer 的声明实参来自已完成约束校验的调用或字段绑定，
不能用普通静态方法替代，也不能引入 !!n。这里仅验证初始化器的签名和局部量。

compat_typed_routes 是独立的公开 C ABI 对照，使用与 compat_typed_shapes
相同的 Shapes.dll。先在微软 .NET 10 进程执行 --routes 产生七行十进制参照。
每行首列为输入，随后是 Word、Text、Record、Combined、Reversed 的返回值。
原生消费者通过 novaclr_load 加载同一份字节，按 i32(i32) 查找五个入口，再经
novaclr_invoke_i32 和 novaclr_invoke_i32_batch 逐项核对。前三项分别返回整型、
字符串长度、结构体字段值。后两项对同一调用图中的多种闭合实例交换求值次序。
此差分不执行 Storage 的泛型静态字段访问。

在仓库根 VS 2022 x64 Developer PowerShell 7 下复跑。

$ErrorActionPreference = 'Stop'
$b = Join-Path $env:TEMP ('typed-routes-' + [guid]::NewGuid().ToString('N'))
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
cmake --build $b -j 1 --target compat_typed_routes compat_typed_shapes
if ($LASTEXITCODE) { throw 'Build failed' }
ctest --test-dir $b -R '^compat_typed_(routes|shapes)$' --output-on-failure -V
if ($LASTEXITCODE) { throw 'Closed generic checks failed' }

2026-12-18 作者自检

Windows x64，MSVC 19.44.35229，.NET SDK 10.0.403。单独 /MP1 重建签名组件，
两个声明类型实参和两个方法实参的交叉转交、两种初始化器局部顺序及拒绝用例通过。
另外复制已有 Release 静态库做公开调用对照，使用微软 .NET 10.0.14 执行相同
Shapes.dll，35 次单次调用、5 次七行批量调用全部一致。该静态库早于新增
close_initializer 的实现。制品 SHA-256 如下。

Shapes.dll  6bc530bc8c284c597160e20488bbe3743ef6dbc5736472154aa2355ae915dc4a
novaclr.lib 20d534bdd5e189719f55fce97935cc95cd08d20255194ce50eecce13840ce693

随后在独立的 Ninja Release 目录通过 -j 1 重建工作区静态库与两个原生目标。
typed_shapes_fixture、compat_typed_shapes、compat_typed_routes 共 3/3 通过。
重建的 Shapes.dll 摘要与上面一致，35 个单次结果与 5 组批次结果均与 .NET 一致。
泛型类型初始化器在此仅验证签名和局部闭合，静态字段读写及初始化时机另行验证。

重建 novaclr.lib SHA-256 8aec629ad108d2bf54e1f46ea263308d6b2287e8c4f1426ad0ab555c39ad6bde

TASK-025 原生整数、异常、受限局部及数组实参

2026-12-18 作者自检，Windows x64，MSVC 19.44.35229，.NET SDK 10.0.403。
从仓库根按上面的 compat_typed_shapes 命令复验。独立 /MP1 编译模块、签名、
异常与元数据依赖后，15 个方法和 7 个字段与 .NET 10 反射一致。受检范围如下。

1. IntPtr 和 UIntPtr 的 TypeRef 先核对 System.Runtime 程序集身份。原生整数
   的参数、返回值及局部映射到当前平台位宽，x64 对应 I64。x86 分支未运行。
   委托构造签名中的 native int 函数形参保持原约定。伪造公钥标记、原生整数
   字段、原生整数数组、托管地址与裸指针均拒绝。
2. RuntimeWrappedException、AmbiguousImplementationException、ObjectDisposedException
   和 MissingMethodException 按统一异常目录校验，检查向基类赋值、拒绝反向
   赋值和跨命名空间伪造。异常构造、抛出和捕获由执行层单独验证。
3. Attribute 局部按支持列表的 TypeRef 区分，Tuple 局部按一至七个 Int32 元素
   的元数区分。检查 null、同类型赋值、不同类型与 Object 之间的隔离。拒绝
   通过字段、方法参数或返回值传递这两类局部，拒绝混合元素。此历史轮次
   拒绝的八元组在后续轮次已支持。
4. 为引用类型约束的静态方法传入 int[] 和本地非泛型 Point[]，跨声明类型实参
   与方法实参双向转交，核对结果、局部和内层调用。单层数组保留元素身份。
   字符串数组、交错数组、伪造结构体元素和委托数组实参均拒绝。

TASK-025 局部签名与直接闭合

2026-12-18 后续作者自检，Windows x64，MSVC 19.44 /MD /MP1 /W4 /WX，
.NET SDK 10.0.403，微软运行时 10.0.14。用上面 compat_typed_shapes 的
命令复验。此批使用新构建的 Shapes.dll，独立编译 signatures.cpp 和
shapes_test.cpp 后链接主线 Release 库。15 个方法和 7 个字段的反射比较、
已有闭合检查及下面的新增断言通过。

1. char 局部携带 0x03 的签名标记，求值栈使用 I32，存储时截至低 16 位。
   TypedReference 仅允许在局部签名中以 TYPEDBYREF 编码出现。方法签名
   上的 char 和 TypedReference 仍受限。实例调用通过独立的 BCL 绑定。
2. 扩展此前一至七元的 Tuple 局部，加入前七项为 Int32、Rest 为
   System.Tuple<Int32> 的精确八元闭合。拒绝 Tuple<String> 尾项及
   当时尚未支持的 Tuple<Int32, Int32> 尾项。当前范围见下文。
3. 已验证的 MethodDef 可用 closed_locals 分别传入方法、声明类型的实参，
   无需构造 MethodSpec。逐槽对比 close_method，检查 !0 与 !!0 交叉使用，
   缺少所需实参、伪造 TypedRef 或 TypedRefAddress 以及实参数量超限均拒绝。

另用 tests/compat/priority/TypedRefs.cs 和相同输入的 .NET 10.0.14 参照，
经主线 priority_plain.exe 比对 14 个方法各 5 组输入。局部复制和重新绑定、
对数组元素取址、ToObject 装箱快照、运行时类型身份、Equals 及 SetTypedReference
抛出的 NotSupportedException 均已核对。GetHashCode 只比较相同类型在值
变化前后、不同地址之间的哈希关系。未比较不同进程的具体整数。可用
ctest --test-dir $b -R '^compat_priority$' --output-on-failure -V 复验，
先构建 compat_priority 及 priority_plain。此路径仅支持已赋值且目标为
Int32 的 TypedReference，不支持默认空引用或 MakeTypedReference 字段链。

TASK-025、026、028、031、032、033  扩展类型投影

按本文首节的两个 CMake 目标复验，使用当前 Shapes 工程。针对声明字段、
参数、返回、局部和类型操作数分别校验。原有节记录各批次的输入及状态，
当前范围以下列检查为准。

1. char[]、object[]、string[] 分别保留数组身份，接受 null，拒绝互换及
   隐式合并到 Object。Span<char> 和 ReadOnlySpan<char> 以 Char 元素
   识别，不能替换为 UInt16。Memory、ReadOnlyMemory 与 Nullable 的
   新增闭合范围限 Int32。五个类型操作数改写为 UInt32 后都拒绝。
   这些方法签名的可投影性不表示任意调用或数组协变已开放。
2. Int32 元组最多三层，Tuple 共 1 至 21 项，ValueTuple 共 0 至 21 项。
   9 项和 21 项局部通过，混合元素和 22 项拒绝。两个同类型原生整数的
   ValueTuple 局部单独识别 0x18 和 0x19，拒绝混合符号。
3. 本地 Int32 枚举及其数组局部保留 TypeDef，不可把枚举数组当作
   Int32[] 或 Object 使用。MethodDef 的 Boolean 返回值投影到 I32，
   不因此放宽普通 Boolean 参数。IFormatProvider 暂只允许 null 局部。
4. 独立检查加载上下文、上下文反射作用域、动态元对象、表达式、调用描述、
   异常事件、委托枚举器、两个插值处理器及宽整数、Half 的受限局部。
   嵌套 TypeRef 必须匹配外部类型和对应程序集，不能只核对内部名称。

2026-12-18 作者自检。Windows x64，SDK 10.0.403，MSVC 19.44 /MP1 /W4 /WX。
独立重编 signatures.cpp、module.cpp、shapes_test.cpp。Shapes.dll SHA-256
42abc65aa541da3186321ca1399a9bb6a5b4704725785f9d0d41b1e05225b195。
新增 BufferSlots 35 个局部量、8 个方法签名、5 个类型操作数、17 项拒绝
全部通过。此前 22 个扩展局部、4 个方法、4 个类型操作数、20 项拒绝及
15 个方法与 7 个字段的独立反射比较仍通过。上述只验证签名和类型身份。

用相同输入另行直链 b11 版 novaclr.lib，签名测试结果一致。重新构建的
CSharp14.dll 由 check.cpp 核对 17 个入口、57 个方法、8 份局部量、12 个
字段、4 个 TypeSpec、2 个 MethodSpec。routes_test.cpp 经 routes.py 复跑
5 个泛型路由，35 次标量和 5 次批量调用均符合微软运行时参照。

本轮早期 Priority.dll 的 705 份非空局部量中，3 个插值入口的
IFormatProvider 与 4 个字符串入口的 StringSplitOptions、CompareOptions
未能投影。仅允许空格式提供器并核对两个选项枚举的程序集身份后，
同份输入的 705 份投影全部通过。后续 trial113 使用的 Priority.dll SHA-256
3ee7ac79c5c2e66384a688d7aa9164cae2a579809c0e32fdf852304f7464f716，
非空局部量 709 份投影全部通过。另用 b11/tests/compat/priority/priority_plain.exe
普通宿主复跑同组 DLL 与 cases.tsv，723 个入口各 5 行，共 3615 行均通过。此为完整优先组
输入的回归结果，不将每个入口重复记作签名模块新增覆盖。

TASK-025、031、032、033  受检框架槽与事件签名

在含 NOVACLR_COMPAT_TESTS 的构建目录，以本文首节命令复跑。
ProjectionSlots 用真实 DLL 核对保留声明的局部变量、普通方法签名和委托字段。
类型声明和执行主体单独校验。下列结果是 Windows x64 组件作者自检，
不代表已实现所有运行库成员或完整 SDK 复验。

1. Memory<char> 和 ReadOnlyMemory<char> 可作为受限方法参数和返回值。
   字符串比较器和这两种内存视图均不开放字段。迭代器和插值处理器要求
   原始程序集身份。嵌套 TryWriteInterpolatedStringHandler 还要求其
   ResolutionScope 为 System.Memory 中的 System.MemoryExtensions。
2. LongArray 只接受 Int64 元素，ReadOnlyArray 只接受 Int32 元素。
   系统 Array、本地 Int32[]、Int64[] 和只读集合不进行隐式互换。
   int* 局部映射为既有栈块地址。byte* 局部和普通方法指针签名不因这一
   改动开放。局部签名能被解析并不允许逃逸栈块或越界访问。
3. ITuple 允许空引用、闭合 Tuple 和经装箱的 ITuple 身份。未装箱的
   ValueTuple 不可直接赋值。新增二项、八项方法返回值正例，普通
   ValueTuple 方法参数及混合元素返回值继续拒绝。
4. 三种事件委托保留原 TypeRef。只允许事件所需的加载上下文和事件参数，
   Assembly 可从处理方法返回。程序集句柄和事件参数不开放字段。
   字典、反射方法、取消令牌和特殊枚举器仅检查局部与相应类型标记。

2026-12-18 隔离复跑。MSVC 19.44 /MP1 /MD /W4 /WX、SDK 10.0.403。
重编 signatures.cpp、module.cpp 和 shapes_test.cpp 后链接 b11 静态库。
Shapes.dll SHA-256 为
bae5ec612ac159a6f1695b236630c0a7cd85255940c2f494d8e80cb6995655c0。
17 个局部、8 个方法、3 个委托字段、12 个拒绝检查通过。已有两批
22 和 35 个扩展局部及 15 方法、7 字段的反射比较未回退。另以既有
b11 泛型路由程序复跑同一 DLL，35 次标量和 5 次批量调用通过。
用 check.cpp 复核 CSharp14.dll，17 个入口、57 个方法、8 份非空局部、
12 个字段、4 个 TypeSpec 及 2 个 MethodSpec 通过。未重编整个运行库。

SDK 11 原 Combinations.dll 复现三处状态 5。通过 b11 的 typed::compile
定位到 ReturnedCopy、TupleAndRange 的被调 MethodDef 0x06000002 与
ReturnedRest 的被调 MethodDef 0x0600000E，均在 IL 0 报
unsupported transient return type。签名层已保留二项及八项元组的正确
形状，拒绝原因位于验证器的返回值限制。修复验证器后须使用
tests/compat/priority/combinations/verify_mixed.py 对同一配置再跑。

TASK-025、031、032、033  受限格式化、分割与动态基类

复验沿用首节的 compat_typed_shapes 与 compat_typed_routes。输入为
FormatSlots、FormatDynamic 和 FormatDerived。测试从真实局部签名与
TypeRef 读取程序集身份，不依赖原生对象地址。核对的投影边界如下。

1. System.Type 仅作运行时类型局部，System.Globalization.CultureInfo
   仅作受限文化对象局部。允许空值。CompositeFormat 和
   ReadOnlySpan<object>、ReadOnlySpan<string> 可作为普通参数和
   返回值，禁止在这三种类型间替换，禁止通过字段存放。
2. Range[]、Span<Range> 和 SpanSplitEnumerator<char> 用于局部及
   类型操作数。分割枚举器必须由 System.Memory 10 的 MemoryExtensions
   嵌套声明。拒绝 byte 元素、Span<string> 和 ReadOnlySpan<Type>。
3. 受支持的自动布局本地类可以 System.Dynamic.DynamicObject 为
   直接基类。基类身份限 System.Linq.Expressions 程序集中的原始
   TypeRef。检查直接和二级继承的单向赋值。改动程序集公钥标记时，
   外部基类及两个本地派生类型都必须拒绝。
4. 首次机会异常事件参数保留 ExceptionEvent 的 MethodDef 受限入口，
   独立断言其参数签名，防止重现旧版局部量外拒绝。

2026-12-18 隔离作者自检。Windows x64，MSVC 19.44 /MP1 /W4 /WX，
SDK 10.0.403。初次编译因同时改动的 plan.h 重复声明 StringExtra 而
失败。主线修复后重编 signatures.cpp、module.cpp、shapes_test.cpp，
链接 b12 的 novaclr.lib。Shapes.dll SHA-256 为
bcb6638f983e5c707bc19ea3da4c2359bdadb036d0c9c8d506d2e3fd1f7c4c88。
新测 11 个局部、4 个方法、9 个拒绝均通过。原有 22、35 和 17 个
局部量三组测试、方法、字段、调用点和拒绝检查保持通过。
另在独立构建的 Priority.dll 上检查 891 份非空局部投影，全部通过。
该样本 SHA-256 为
1f325def660e7e560a6522bb28a4ec387debc216ccd91ce7e89526dd4024fe45。
此处记录签名验证，执行结果应查看同批宿主的独立报告。

TASK-025、031、032、033  框架局部与动态绑定方法签名

按首节两个目标复验。RuntimeSlots 和 MetaBase 的新增检查如下。

1. NormalizationForm 按 System.Runtime 中 System.Text 的枚举归入 I32
   局部。CompareInfo 仅允许受限局部。FormattableString 支持普通方法
   形参与返回值。StringBuilder.ChunkEnumerator 和 ArraySegment<int>
   的 Enumerator 必须指向指定的外部 TypeRef。ArgIterator 和
   RuntimeArgumentHandle 保留值类型身份。
2. Assembly[] 和 AssemblyLoadContext[]，以及相应的 IEnumerable<T>
   局部保留元素 TypeRef。四种类型允许 null，当批要求四者互斥。
   当前有向赋值规则见页首 RuntimeSlots 的数组与可枚举接口。
   ResolveEventArgs 不能作为上述序列的元素。
3. SerializationInfo 和 StreamingContext 来自 System.Runtime；
   FormatterConverter 的声明程序集按 .NET 10 引用程序集校验为
   System.Runtime.Serialization.Formatters 8.1.0.0。接口
   IFormatterConverter 不因此获得普通方法形参支持。
4. DynamicMetaObject 及其数组可用于本地 MethodDef，身份仍须匹配
   System.Linq.Expressions。支持动态绑定器基类的抽象本地类仍不可实例化。
   HandledEventArgs 保留组件事件参数身份，禁止在这里作为返回值。
   这些检查未验证实际的事件触发、序列化或动态表达式执行。

2026-12-18 Windows x64 隔离作者自检。SDK 10.0.403，MSVC 19.44，
/MP1 /MD /W4 /WX，独立重编 signatures.cpp、module.cpp 和两个测试，
链接 b13 静态库。Shapes.dll SHA-256 为
4b9103ad60d87b8b0afbf9874f5c95eb1bdbd03e847189ede7efe2cff7f9fcd7。
新增 15 个局部、4 个方法、9 项拒绝与已有签名检查均通过。
routes.py 通过 35 次标量和 5 次批量调用。另以当批早期 Priority.dll
复核 1006 份非空局部签名，全部投影成功。该输入 SHA-256 为
9f337f76840a0c79297854f358a3154d2e7ddef3d2a474323423f63956ae6875。
构建此输入时 DomainMore.cs 使用已弃用方法，产生一条 SYSLIB0056 警告。

同一批对象文件重新链接 b14 静态库，签名与路由检查仍通过。另以原签名
探针检查 trial142 的 Priority.dll，1029 份非空局部签名全部通过。
该输入 SHA-256 为
c24ffdfd7906d0e6e3f586e01f8c7d3ec3d5331f1a8c1317eef90b7ed5bee1d2。
普通方法签名中的 Char 返回值仍受限，局部签名检查不涵盖该情形。

TASK-025、031、032、033  可变参数和框架槽

复验命令见首节。VariableSlots 用 C# 的 __arglist 生成本地 MethodDef
和调用点 MemberRef。只接受调用约定 0x05、返回值及所有参数编码为
ELEMENT_TYPE_I4 的静态方法。声明只含固定参数。调用点必须引用本地
MethodDef，名称和固定参数前缀须与声明一致。有可选参数时，0x41
恰好出现一次且紧邻首个可选参数。无可选参数时不接受分隔符。
签名解析不开放间接 calli、实例方法、泛型或其他可变参数类型。

1. 三个正例覆盖零固定参数、固定加可选参数、零可选参数。检查错误、
   缺少及重复的分隔符，尾随数据、伪装为 Int32 的 Boolean 和 UInt32，
   以及超过 4096 个槽的参数计数。原有 calli 负例仍拒绝可变参数。
2. StrongBox<int> 和 IStrongBox 用于受检槽及普通方法参数和返回值，禁止字段
   和向 Object 拓宽。只读、可写 Span<int> 的内部枚举器分别辨认。
   MemoryHandle、GCHandle 保持值类型身份。SearchValues<char>、
   SearchValues<string> 和布尔数组、布尔列表分别保留引用类型身份。
   受检本地类可直接继承 System.Runtime.Loader 的 AssemblyLoadContext。

2026-12-18 作者隔离自检，Windows x64，SDK 10.0.403，MSVC 19.44，
/MP1 /MD /W4 /WX。重编签名、模块、测试后链接 b14 的静态库。
Shapes.dll SHA-256 为
e4dc4de488dcf0367d761ad9b4b422b3a280240e76baecb87a2736b299847810。
新增 10 个局部、5 个方法、3 个可变参数调用点、15 项拒绝检查均通过。
已有签名检查及 35 次标量、5 次批量泛型路由调用通过。早期 Priority.dll
的 1162 份非空局部签名全部投影成功，构建时有一条 SYSLIB0056 警告。
该 DLL 的 SHA-256 为
77a26bb5dd0e0b084c644f930681752c8497dfe20170979c94682ca549e5b0cf。

StrongBox<int> 和 IStrongBox 的方法返回值测试追加后，Shapes.dll
SHA-256 更新为
2ea1d6b63f8edd9e35a9febcde227b9987e56dc463a295029ddb013b029aecc8。
重编上述模块并链接 b15 静态库，签名及路由检查均通过。复跑 trial153
的 Priority.dll，1169 份非空局部全部投影成功。此项未覆盖普通方法
参数及调用执行。trial153 中 DerivedLoader 构造函数所用 Boolean 参数
仍不受支持，后续改用 Int32 参数的源码需要新构建的 DLL 复验。

另从源码根目录使用实际 vararg_frames 测试，新建独立输出目录。

    $p = "$b/tests/compat/priority"
    python -B tests/compat/priority/vararg_frames/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output "$out"

b14 用附加选项 --expect-unsupported 复现两宿主的 5 次状态 5 和
5 次成功对照。b151、b152 构建跟踪宿主时分别缺少 AssemblyContexts
和 DynamicObjects 成员定义。重编后的 b153 对同一份 Varargs.dll
不加该选项，普通和跟踪两宿主各 5 次实际调用与 5 次对照均通过。
两个版本的 Varargs.dll SHA-256 均为
5898732238255443309e92c1158df50cbf19626a165f43bd00fc455df64c25cf。

TASK-024、025、031、032、033  框架声明类型与受限重写

以首节两个目标复验 FrameworkSlots、SlotsManager、SlotsSiteBinder 和
SlotsCustom。另按上文的独立命令复跑 CSharp14.dll 的基础检查。

1. 常量声明类型使用原始 TypeRef。程序集身份、嵌套关系和实际类型由
   literal_catalog 校验。有 Int32 底层类型的受支持枚举可用于 I32 局部，
   拒绝无关的普通枚举形参。本组未读取常量值，也不计作字段读取命中。
2. 密封的 MemoryManager<int> 派生类可单向赋给对应管理器和两个接口。
   Pin 和 Dispose 的重写签名按原始编码校验，保留 Dispose 的 Boolean
   标记 0x02。相同参数类型的其他方法不由此放行。Decimal 可用于局部、
   方法参数与返回值，禁止字段。Nullable<bool>、TimeSpan 仅核对局部。
3. 观察者、可观察对象和订阅接口按受支持的身份投影。动态调用站点
   仅向静态字段开放缓存。CallSiteBinder 派生类的 Bind 需要 public
   虚拟重写身份及精确的参数、返回值。静态同签名反例应拒绝。
4. 允许 ICustomFormatter.Format 的 IFormatProvider 形参。其余普通方法
   不开放该形参。加载器的非托管解析回调须匹配 (Assembly, string)
   返回 nint。普通 MethodDef 形参可按值传入 Assembly。保留原名
   WrongDelegateArgument，核验 System.Reflection.Assembly 的准确 TypeRef。
   WrongDelegateByRef 仍拒绝，不能将映像句柄作为原生地址。
   这组共有 19 个局部、9 个方法签名、3 个委托字段及 11 个拒绝。
   实际装载及回收见 ../context_retention/README.txt。SafeSerializationEventArgs
   仅测试方法形参，不执行已弃用的格式化序列化。

2026-12-18 Windows x64 隔离作者自检，MSVC 19.44 /MP1 /MD /W4 /WX，
.NET SDK 10.0.403。初次投影放行了 WrongDelegateArgument，收窄为
精确的回调签名后旧反例恢复通过。新样本的旧版序列化事件参数只在
声明行局部屏蔽 SYSLIB0050。以新编译的签名和模块对象链接 b16 静态库，
Shapes.dll SHA-256 为
8ffde191ce31fa5c26ae3c1ce3a8aedb3c055b370dea5d8f4656baaf4500405e。
新增 11 个局部、9 个方法签名、2 个字段、3 个常量声明类型和 9 项拒绝
通过。原有签名检查和 35 次标量、5 次批量泛型路由均通过。独立
CSharp14.dll 检查为 17 个入口、57 个方法、8 份非空局部、12 个字段、
4 个 TypeSpec 和 2 个 MethodSpec。另在 trial163 的 Priority.dll 上验证
1239 份非空局部签名全部通过，其 SHA-256 为
9cd11233290d0b4d3b7e35dc675fbd72445d8658f14ce96109f5b7c0b431a5d3。
这组检查不验证 CacheTarget 的实际调用或动态回调的执行。

TASK-025、026、031、032、033  普通布尔形参与已完成任务的签名

按首节两个目标及当前测试源码复跑。此处的签名测试只核对类型和位置。
是否发生调度、等待、取消、异常传播或状态机挂起，由任务执行测试另验。

1. 普通 MethodDef 的 Boolean 形参保留 I32 和原始 0x02 标记，
   静态方法 Flag 的原始签名是 000302020802，实例方法 Instance 是
   20010802。按值返回和求值栈继续使用 I32。保留静态方法 TaskSlots.BadRef
   的旧名称，ref bool 参数要求 ByRef 和 0x02 标记。微软反射同时
   核对该方法、普通实例方法 BadInstanceRef 和返回 ref bool 的静态
   方法 BadRefResult 的参数及返回类型。后两种签名要求状态 5。
   该类的静态 Boolean 字段及可变参数入口传入的 Boolean 仍须拒绝。
   当前本组要求 25 个局部、7 个方法签名和 16 项拒绝。
2. 局部 Task、Task<int>、Task<Task<int>>、Task<int[]> 用 TaskValue
   标记 0 至 3。Task<int>[] 另用 TaskArray，避免同 Task<int[]>
   混用。对应等待器用 TaskAwaiter 标记 0、1、2、4，标记 3 保留给
   ValueTaskAwaiter<int>。ValueTask<int> 为独立值类型。拒绝 uint
   替换、超层嵌套、Task<uint>[]、普通 Task 方法参数或返回值。
   此处不开放内联数组、任意泛型实参及异步状态机。
3. 局部支持 List<int>、其嵌套枚举器、IList<string>、ICollection<string>、
   Version、OperatingSystem、Uri、CancellationTokenSource、表达式及参数集合。
   字符串集合、Uri、CancellationTokenSource、TimeSpan 可作普通方法参数和
   返回值，继续拒绝 TimeSpan、Uri 和 CancellationTokenSource 字段。
   CustomConstantAttribute 可作为本地基类。DateTimeConstantAttribute
   到该基类的赋值为单向。

2026-12-18 Windows x64 隔离作者自检，MSVC 19.44 /MP1 /MD /W4 /WX，
.NET SDK 10.0.403。先链接旧批次的内存管理器对象时，Pin 的 MemoryHandle
类型编号与新声明不一致，签名检查按状态 5 失败。重编当前批次的
memory_manager.cpp、observer.cpp、signatures.cpp 和 module.cpp 后复验。
Shapes.dll SHA-256 为
895a30bac12631424d4b99fefe0eee97b2ef09ad11f42fb143ddeec86ab0402e。
新增 25 个局部、6 个方法签名和 15 项拒绝以及原有形状测试通过。
直接重链 b171 当时生成的中间库时，StrongBox 签名比对未通过，
路由测试因缺少 UriValues 等符号而未能链接。该中间库不计为完整验证。

重链 b172 静态库自身，完整形状测试通过。该库 SHA-256 为
0efc9bbcdda300d4e2924ffb9ffd4332a89292de860d0528ebbb3a2517fb7350。
b172 的 URI 符号仍缺失，另编当前 uri_value.cpp 后直链该库，
routes.py 的 35 次标量和 5 次批量泛型调用均与微软运行时一致。
单独检查列表和属性辅助样例，9 和 6 份被测方法的非空局部均通过，
含反射驱动的两个 Program.<Main>$ 仍拒绝，未作为被测入口。

b173 构建后直接使用 b17 中的静态库重链，不再额外链接 URI 对象。
完整签名及 35 次标量和 5 次批量路由均通过。检查开始时静态库 SHA-256 为
94948ae6210c84f9331f8328dc97471c8587541a74fc056c4918e65630b57a70。
trial173 的 Priority.dll 有 1374 份非空局部签名，全部投影成功。
该 DLL 的 SHA-256 为
1969ab71130388c682b7466b670634daf42beab2182236a6d5d5bdc82796a4b2。

2026-12-18  监听器、日期与任务延续

ListenerSlots 的签名检查覆盖 17 个局部量、2 个方法和 13 个拒绝条件。
TraceListener 只允许直接继承指定框架基类的密封、非抽象本地类。
TraceListenerCollection 仅允许局部。测试把 System.Diagnostics.TraceSource
的 AssemblyRef 主版本从 10 改成 11，分别验证派生类和集合不再通过。
另拒绝开放类、间接派生类、集合参数及集合和日期字段。

DateTime 的值类型签名可以作普通参数和返回值，DateTimeKind、DayOfWeek、
TaskContinuationOptions 枚举局部投影为 I32。Task<int> 作为回调形参，
Func<Task<int>,int> 保留闭合 TypeSpec。ReadOnlySpan<Task<int>> 与
InlineArray3<Task<int>> 分开处理，后者保留框架 TypeRef。测试分别以
Task<uint> 替换上述委托、跨度、内联数组中的 Task<int>，均应拒绝。
同时拒绝 Task<uint>、Task<int[]>、Task<Task<int>> 普通参数。
IEnumerable<int> 接收 int[]、List<int> 和 ReadOnlyCollection<int>，
不接收本地枚举数组或字符串集合。表达式测试核对集合、数组和五种节点。

按本页开头的两个目标复验。作者自检使用 Windows x64、VS 2022 17.14.44、
SDK 10.0.403，/MP1 /W4 /WX，Shapes.dll 的 SHA-256 为
3999c64732c3ef4d5ececb29a28c494d9c043d5278dcc58cdfc9576a89d1b402。
上述签名断言只检查类型投影、赋值与拒绝结果，异步调度和回调执行另验。

首次 b181 构建缺少 bind_task_inline 符号且未接入框架内联数组签名。
b182 重建后仅链接该批的 novaclr.lib，签名检查和 routes.py 全部通过，
路由检查包含 35 次标量和 5 次批量调用。静态库的 SHA-256 为
bc3fe3760784113dd5390d441f2f31b8ec56cfa747516874e12a9d772d83fb99。
另逐个调用 Module::locals，trial182 的 Priority.dll 中 1463 个含局部量的
方法都通过签名投影。该批 priority_verify 仍返回 1，整体验收须另行复跑。
该 DLL 的 SHA-256 为
5be1aaa339d3d4c31cd1303f21d9b6742f5da961184f30a29688ef4b80ad9345。

2026-12-18  TASK-038  异步方法与完成源

AsyncSlots.Echo 验证 Task<int> 作为内部普通方法的参数和返回值，继续拒绝
Task<uint>、Task<int[]>、Task<Task<int>> 参数以及 Task<uint> 返回值。
此处没有增加 C ABI 返回类型。TaskCompletionSource<int> 接收 null。
AsyncTaskMethodBuilder<int>、ConfiguredTaskAwaitable<int> 以及它的嵌套
ConfiguredTaskAwaiter 均为独立值类型。四种闭合类型只开放局部与类型操作数，
不能通过普通字段或参数存放。状态机的专用字段由异步绑定器另行验证。
真实 Release 状态机可使用自动布局。仅在 async_machine_type 验证通过后
赋予 AsyncMachine 和完整的本地 TypeDef 令牌，普通结构体布局规则保持不变。

另测 UriBuilder、OSPlatform 局部和三个 URI 枚举。Int64、UInt64 作为类型
操作数保留不同身份，普通数值槽仍使用 I64。按本页开头命令复验。
Windows x64 作者自检，SDK 10.0.403、VS 2022 17.14.44，/MP1 /W4 /WX。
单独编译 signatures.cpp、module.cpp、async_bind.cpp、async_machine.cpp，
连同 b18 基线静态库直链签名测试，新增 9 个局部、1 个内部方法签名、
2 个类型操作数和 12 个拒绝断言，所有签名检查通过。Shapes.dll 的 SHA-256 为
5a6845e38c94e93d5e5cc9951d7e406188178b4b3dad22a07f3c47b02f169556。

另用 Release 构建 tests/compat/priority/async_cases，逐项核对 Module::locals
与 Module::signature。Wait 的局部为 AsyncMachine 及 TypeDef 0x0200000A，
Suspend 含完成源和 TaskAwaiter<int>，MoveNext 的 5 个局部依次是两个 I32、
已配置等待器、已配置可等待对象和异常。三者均投影成功。AsyncCases.dll
的 SHA-256 为
88c715f6ddb67ce5ace96aaa3587ae7974687efe58d857af192c320cfebd6793。
此处只核验签名，任务挂起、恢复和异常传播结果以执行测试为准。

2026-12-18  TASK-050  编译器特性名与常量反射

LiteralReflectionSlots 验证 System.Type、FieldInfo、FieldAttributes、
CompilerFeatureRequiredAttribute 共 4 个局部量。最后一种类型的构造和属性
访问保留引用身份，常量目录还能按同一个 TypeRef 查找它的两个字符串。
大小写错误和属性名都不会命中。测试清空 TypeRef 的命名空间后，再检查
目录查询、类型操作数和局部量投影都不接受同名类型。另有 4 个普通字段及
签名反例。现有 FieldAttributes 局部投影为 I32，不需要开放普通方法参数。
按本页首部的签名和路由命令复验。Windows x64，SDK 10.0.403，VS 2022
17.14.44，/MP1 /W4 /WX。作者直链 b19 基线库，签名与 35 次标量、5 次批量
路由检查均通过。Shapes.dll 的 SHA-256 为
9ecbd92150a9c73f40ee02f0eec9596ee5f7680decbdb7929c2e440416a22c00。
同一轮额外检查 TASK-038 状态机使用的两个 TypeSpec。TaskAwaiter<int[]>
与 TaskAwaiter<Task<int>> 分别保留标记 4、2。仅把内部 Int32 编码换成
UInt32 后，两条签名都应拒绝，避免 initobj 使用错误的等待器类型。

执行测试在 tests/compat/priority/CompilerNames20.cs 中，随 Priority.csproj
构建。RefStructs 和 RequiredMembers 分别由 typeof 及字段名调用 GetField，
再执行 GetValue(null)，用返回字符串的长度和字符计算结果。静态成员引用会
被编译器内联，不能作为读取字段的证据。另查字段标志、动态选名、重复读取
的引用身份、与 GetRawConstantValue 的内容对照、属性构造和未命中结果。
用本页首部的同一构建目录复跑两个宿主，输出目录须尚不存在。

    $p = "$b/tests/compat/priority"
    python -B tests/compat/priority/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --verifier "$p/priority_verify.exe" --output "$b/compiler-names"

2026-12-18  TASK-025  有符号和无符号字节局部量

trial202 的 Decimal20Cases.IntegralSbyte 曾因 07 02 04 04 返回状态 5。
ByteLocals20.cs 独立保留该方法和 07 02 05 05 对应的 IntegralByte。
SByte、Byte 局部在 I32 槽上保留 04、05，存储低 8 位，读取时分别符号
扩展和零扩展。拒绝两个局部取址、普通方法参数和字段。签名测试在私有
程序集副本中把 ByteSlots.Narrow 的 conv.i1、conv.u1 改为 nop，核对
9 个输入，避免显式转换掩盖写入错误。原 trial202 的两行 cases.tsv
连同原 DLL 在 b204 两宿主各通过 10 行，签名和路由也通过。

    Novaclr.lib   63608907d3363b6919a82cb50d11c1b2e1488d3a52418eaac27bb9ac96b18618
    Shapes.dll    7f34595070d0794e2ba0af25abeacb792de9d0e84e22406668abfaf4bcc1671f
    原 trial202   a7e13edc659558ff77459490fdd7c9ab837adc6efa76247028c7afe81c99c5cc

2026-12-18  TASK-036  字面量声明类型的反射属性

Type21.cs 用 typeof 取得类型句柄，再读取 Name、FullName、Namespace、
IsEnum、IsValueType。嵌套枚举 FullName 用加号连接，Namespace 只取外层
命名空间。GetValue(null) 取得的枚举与 GetRawConstantValue() 取得的底层
整数应有不同的运行时类型。Type.GetTypeFromHandle 仍须先验证程序集、
命名空间和嵌套关系。普通标量身份与目录中的 TypeRef 按签名区分。
只为已支持的运行时身份提供这些属性，未投影类型仍返回不支持。

类型属性依据 type_identity.h 与常量目录计算。更新目录时还须核对
Reference Assembly 中非枚举声明类型的基类。当前 10.0.14 目录中
System.Buffers.StandardFormat、System.Reflection.Metadata.SequencePoint、
System.Reflection.Metadata.SignatureHeader 及
System.Runtime.InteropServices.ComTypes.TYPEATTR 都是值类型。
常量自身为整数并不能决定声明类型是枚举或结构体。

Framework21Slots 检查 16 个局部量、8 个方法签名和 4 个拒绝用例。
非泛型 Task 可作普通方法参数和返回值，但 ref Task 仍拒绝。
Task<Task>、TaskAwaiter<Task> 的标记分别为 4、5。TaskCompletionSource、
Task[]、ReadOnlySpan<Task> 和 AsyncTaskMethodBuilder 都用标记 1 与
对应的 Int32 版本区分。InlineArray3<Task> 保留底层 TypeRef 并设置最高位。
排序结果可用作整数序列，反向赋值拒绝。编码基类来自 System.Runtime，
具体编码类来自 System.Text.Encoding.Extensions。相同数值类型组成的
二元组保留元素签名标记，混合符号、无符号及错误泛型实参仍应拒绝。
按页首签名和路由命令复验。Type21.cs 使用上节的 priority/verify.py 命令。

Windows x64 作者自检，VS 2022 17.14.44、SDK 10.0.403。b211 静态库
通过签名和 35 次标量、5 次批量路由检查。独立 Type21.cs 首轮在
NamedEnum 的 IL_001C 和另外 10 个方法报告 operand type mismatch。
C# 为 Type.Name 发出 MemberInfo.get_Name，与 MethodBase 共用一条引用。
验证器按接收者检查后，执行器再分别读取类型名称和方法名称。
单独重编 verify.cpp、execute.cpp 与 b211 库补链普通和跟踪宿主，后者的
execute.cpp 启用 NOVACLR_PRIORITY_TRACE。两个宿主各运行 Type21.cs 的
11 个方法、55 个输入，结果均与 .NET 10.0.14 相同。完整优先集单独验收。

    b211 库       b1a019c3375092c5d46f553c058c85b5301ce0a1b83d7de62dbd9f78ef3ed4e2
    Shapes.dll    f520c4505e81c16ac057d5f69100b85975d886ffd1bb38998cfe9c8be39cfbee
    单独 Type21   f5908ddd83b97ef3394a630f6d6032e5a4cb8174597bc26f4018e061509bad16

候选 32 的签名增量

从兼容性构建目录运行 ctest -C Release -R "^compat_typed_shapes$" --output-on-failure。
上文的旧版拒绝数量仅适用于记录它们的构建。保留 Shapes.dll 中原有的方法名以便比较。
BadPointer 的 byte* 栈局部现在与 int* 使用相同的受限栈地址类型。该组核对
18 个局部、8 个方法、3 个委托字段和 11 个拒绝。BadInterface 的
IFormatterConverter 形参使用专门的接口标记，与具体 FormatterConverter 分开，
对应组为 15 个局部、5 个签名和 8 个拒绝。BadSource 的静态方法现在允许单个
TaskCompletionSource<int> 形参，分别核对 void 返回值、无接收者和参数身份。
该组的输出含两条合法方法签名和 13 个拒绝，字段和不匹配的任务结果继续拒绝。
检查并不赋予任意指针、外部对象或任务跨调用传递能力。
