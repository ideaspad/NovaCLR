TASK-025、TASK-027  单模块类型关系

读取由 parse_image 完成结构验证的映像。先按 TypeDef 的 FieldList 和 MethodList
建立全部字段、方法的所属类型，并记录唯一的静态 .cctor。接着解析 TypeDefOrRef
基类标记，使用迭代路径检查本地继承环和深度。方法、字段和类型分别最多 262144 行，
本地继承最多 64 层。结构错误报 3，资源上限报 7。遇到无关的其他 TypeRef 或
TypeSpec 基类保留原始标记，不能假定其继承 System.Object 并允许实例化。

实例资格仅覆盖根为精确 System.Runtime 的 System.Object 的本地自动布局类。
排除抽象叶节点、接口、泛型、导入类型、ClassLayout 和特殊布局。
委托单独按 System.MulticastDelegate 的声明程序集、命名空间及名称识别。
类型初始化与委托签名执行由计划绑定及执行器负责。赋值测试覆盖本地基类、
空引用、委托和未装箱的整数。已解码类型只能在本模块使用。
本项未证明任意布局、泛型约束、虚表、线程静态或反射兼容性。

真实输入取自 tests/compat/csharp14/suite 的 C# 14 Release 构建，测试前用
System.Reflection.Metadata 单独读取类型、继承、字段数和方法名。再修改副本中的
TypeDef 行，分别检查正常继承、继承环、派生自密封类和布局受限，不执行修改后的 IL。

当前复验请使用下文“CTest 联编”命令。单独验证模块时，
只构建 compat_typed_module 并用 -R '^compat_typed_module$' 运行，
CTest 会先生成 typed_csharp14_fixture。下方旧清单缺少当前模块索引和
程序集身份解析等依赖，只保留用于说明早期夹具的构建方式。

2026-12-18 手工构建记录

从仓库根在 VS 2022 x64 Developer PowerShell 7 执行。需要 .NET 10 SDK。
$ErrorActionPreference='Stop'
$root=(Get-Location).Path
$work=Join-Path $env:TEMP ('novaclr-typed-module-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
Copy-Item tests/compat/csharp14/suite/*.cs,tests/compat/csharp14/suite/CSharp14.csproj -Destination $work
Push-Location $work
try {
    dotnet --version
    dotnet build CSharp14.csproj -c Release -p:NuGetAudit=false -p:Platform=AnyCPU
    if ($LASTEXITCODE) { throw 'CSharp14 build failed' }
    $dll=Join-Path $work 'bin/Release/net10.0/CSharp14.dll'
    Get-FileHash $dll
    $stream = [IO.File]::OpenRead($dll)
    $pe = [System.Reflection.PortableExecutable.PEReader]::new($stream)
    try {
        $md = [System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
        foreach($h in $md.TypeDefinitions) {
            $t = $md.GetTypeDefinition($h)
            $base = $t.BaseType
            $parent=if($base.IsNil){'-'}elseif($base.Kind -eq 'TypeReference'){$md.GetString($md.GetTypeReference([System.Reflection.Metadata.TypeReferenceHandle]$base).Name)}else{$base.Kind}
            $methods = foreach ($m in $t.GetMethods()) { $md.GetString($md.GetMethodDefinition($m).Name) }
            "$($md.GetString($t.Name)) extends $parent $($t.Attributes) fields=$($t.GetFields().Count) [$methods]"
        }
    } finally { $pe.Dispose(); $stream.Dispose() }
} finally { Pop-Location }
$root = (Get-Location).Path
Push-Location $work
try {
    $sources = 'vm/typed/module', 'vm/typed/handlers', 'vm/semantics/exceptions', 'gc/heap', 'bcl/net10/class_layout', 'base/sha256', 'metadata/image', 'metadata/pe', 'metadata/tables', 'metadata/signature' | ForEach-Object { Join-Path $root "src/$_.cpp" }
    cl.exe /nologo /std:c++17 /W4 /WX /O2 /EHsc /utf-8 /I "$root/src" "$root/tests/compat/typed_module/module_test.cpp" @sources
    if ($LASTEXITCODE) { throw 'Native build failed' }
    & .\module_test.exe bin/Release/net10.0/CSharp14.dll
    if ($LASTEXITCODE) { throw 'Module checks failed' }
} finally { Pop-Location }

2026-12-18 作者自检

.NET SDK 10.0.403，MSVC x64 /W4 /WX /O2，隔离目录生成 CSharp14.dll 的
SHA-256 为 d1e4e0de50bb1378cca5d313e8c0a04128570762bd20a64c670aebfc42629429。
PEReader 列出 19 个类型，Counter 有两个字段，嵌套 Update 继承
MulticastDelegate，<>c 声明 .cctor 与 .ctor。早期手工构建遗漏 gc/heap.cpp
导致链接失败，已按上面命令补齐依赖。原生测试打印 TASK-025/027 typed module checks OK
并退出 0。单独改变 System.Runtime 的公钥标记后，原类失去实例化资格，原委托不再
识别为系统委托。主体为 NovaCLR 模块索引单元测试，未在此测试中执行任何托管方法。

CTest 联编

启用 NOVACLR_COMPAT_TESTS 后，CTest 的 typed_csharp14_fixture 复制 TASK-014 的
tests/compat/csharp14/suite 到构建树中的新目录，使用 .NET 10 SDK 和项目原有
C# 14 设置执行 Release 构建。只在完成时替换 fixture/<配置>/CSharp14.dll，
同时打印输入摘要。四个原生可执行文件都直接读取这份 DLL。用 -R 单独选其中
任何一项也会重建夹具。若夹具失败，CTest 不会把旧 DLL 交给依赖它的测试。
该步骤只构建语料。C# 13 拒绝检查和微软 .NET 行为参照请单独按
tests/compat/csharp14/README.txt 运行。

在 VS 2022 x64 Developer PowerShell 7 中，从仓库根运行以下命令。
$ErrorActionPreference = 'Stop'
$b = Join-Path $env:TEMP ('typed-checks-' + [guid]::NewGuid().ToString('N'))
Write-Output $b
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
cmake --build $b -j 3 --target compat_typed_module compat_typed_verify compat_typed_decode compat_typed_signatures
if ($LASTEXITCODE) { throw 'Typed test build failed' }
ctest --test-dir $b -R '^compat_typed_(module|verify|decode|signatures)$' --no-tests=error --output-on-failure -V
if ($LASTEXITCODE) { throw 'Typed tests failed' }

2026-12-18 联编自检

MSVC 19.44.35229 x64、Ninja Release、Python 3.14.6、.NET SDK 10.0.403。
夹具与四项测试共 5/5 通过，DLL 摘要与本页首次自检一致。
verify 从 17 个入口访问 47 个方法，拒绝 12 个变异。
decode 在 59 个方法中找到 55 个带 IL 的方法并全部解码。
signatures 核对 57 个方法、8 个局部签名列表、12 个字段、4 项 TypeSpec、
2 项 MethodSpec。复用同一构建目录运行下列单项命令，重新生成夹具和
模块测试共 2/2 通过。上述结果限于解析和校验。

ctest --test-dir $b -R '^compat_typed_module$' --output-on-failure

TASK-025、TASK-029  同模块接口和抽象基类

用独立 C# 14 语料构造菱形接口、抽象实现、具体子类、无关类型与开放泛型接口。
先由 .NET 10 的 Type.IsAssignableFrom 对所有非泛型测试类型逐对产生期望值，
再由原生测试对同一 DLL 的完整 TypeDef、签名及字段作对照。附加副本只修改
InterfaceImpl 关系，制造自环和以普通类取代接口的错误。修改后的映像仅交给原生读取器。

同一模块内的非泛型接口可以作为方法参数、返回值、字段和类型操作数。
接口和抽象类都不能直接实例化。应继承基类已实现的接口，沿父接口传播，
菱形多条路径只能形成一次赋值关系。错误图在模块构建时拒绝。外部程序集、
构造泛型接口、逆变和协变不在这组行为对照中。动态方法选择另由 typed_dispatch 验证。

上限为 262144 条 InterfaceImpl、64 层本地继承（包括父接口）和 1048576 次
继承接口 Token 复制。重复路径占用复制预算，但最终只保留排序后的唯一接口。
超过预算返回 7，自环、重复声明和以普通类替代本地接口返回 3。开放泛型
接口类型返回 5。不同于完整运行时类型系统，未解析的外部接口不会自动绑定。

在仓库根的 x64 VS 2022 Developer PowerShell 7 下复验。以下命令同时检查
已有 CSharp14.dll 的类型、签名、IL 和计划校验器。接口测试单跑时只需构建
compat_typed_interfaces，CTest 的 -R '^compat_typed_interfaces$' 会自动准备夹具。

$ErrorActionPreference = 'Stop'
$b = Join-Path $env:TEMP ('typed-interfaces-' + [guid]::NewGuid().ToString('N'))
Write-Output $b
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
cmake --build $b -j 2 --target compat_typed_module compat_typed_verify compat_typed_decode compat_typed_signatures compat_typed_interfaces
if ($LASTEXITCODE) { throw 'Typed test build failed' }
ctest --test-dir $b -R '^compat_typed_(module|verify|decode|signatures|interfaces)$' --output-on-failure -V
if ($LASTEXITCODE) { throw 'Typed tests failed' }

2026-12-18 作者自检

Windows x64，MSVC 19.44.35229，Ninja Release，Python 3.14.6，.NET SDK 10.0.403。
首次用未扩展的模块与签名实现运行 interfaces_test，文件偏移 1252 返回 5，
原因是 unsupported TypeDef layout or hierarchy。扩展后独立原生复跑通过。
联编过程中先后遇到泛型约束链接项缺失和 value_layout 的常量条件警告，
对应源码与构建目标更新后重新构建，两个夹具及五项 CTest 共 7/7 通过。
Interfaces.dll SHA-256 为 e2ac7dd1b3bae43c5af1554995b09099263a08cfbfce866d26c2340d5bc75217。
九种类型共 81 个有序对均与微软 .NET 一致，两个损坏副本返回 3 并命中修改的
InterfaceImpl 偏移。已有 CSharp14.dll 摘要未变，17 个入口和 47 个可达方法
的校验仍通过。测试只在微软参照进程内运行 Interfaces.dll 的 Main。
