TASK-036  反射元数据与本模块标量入口

设计

1. Catalog 借用 parse_image 返回的不可变 Image，复用 PeView、Tables、
   MethodDef 与签名范围。构造时索引本模块 TypeDef、Field、MethodDef、
   PropertyMap、Property 和 MethodSemantics。查询的 token 仅在该模块内有效。
   不存进程全局注册表，查询结果只在原始映像和目录存活时有效。
2. 从反射目标沿本模块基类向上查询。按 BindingFlags 的实例、静态、可见性、
   仅声明、静态继承和名称比较规则筛选，区分虚槽覆盖、同名隐藏、属性
   访问器与重载冲突。区分唯一结果、缺失和歧义。成员集合按 token 核对，
   不承诺 CLR 的枚举次序。外部基类成员由独立参照显式排除。
3. 在 .NET 10 对真实 C# 14 DLL 执行反射查询，对照完整类型名、可见性、
   声明类型和成员 token。原生侧用同一 DLL 独立查询。对可由标量 ABI 精确
   绑定的静态方法，将选中的 MethodDef 交给公开入口并核对 Invoke 结果。
   不将微软运行时调用计入 NovaCLR 执行。不匹配或丢失记录均测试失败。
4. 此阶段不覆盖通用 Binder、参数转换、跨模块反射、特性实例化、任意
   对象调用、运行时句柄、完整包装异常和 MetadataLoadContext。
   资源读取由现有加载服务单独验证。不得据此标记 TASK-036 全部完成。

接口与限制

src/vm/reflection/catalog.h 仅供 VM 内部使用。类型名使用命名空间和嵌套
类型的 + 形式，保留泛型元数。types() 不返回 <Module>。成员签名保留原始
模块内二进制数据。members() 返回查询类型及本模块基类中的成员，属性以
可用 getter 和 setter 的最大可见性分类，继承时移除私有访问器。构造器不属于
MethodInfo。find() 和 find_type() 的 Match.token 为 0 表示无唯一结果，
使用 ambiguous 区分缺失与冲突。find_scalar() 仅选精确 ABI 标量签名。
scalar_method() 会再次核实名称、签名和 MethodDef 的对应关系。公开函数表
无新增入口，测试将已选方法的声明类型、名称及签名传给 novaclr_resolve。

BindingFlags 使用低 7 位，大小写折叠限 ASCII。测试覆盖普通同模块类继承、
重用和新建虚槽、同名字段、不同返回类型的属性、索引器及重载、嵌套可见性、
开放泛型定义。只沿 TypeDef 基类继续枚举，遇到 TypeRef 结束，继承查询
遇到 TypeSpec 拒绝。尚未验证显式 MethodImpl 覆盖、协变返回、跨模块同名
类型、非规范签名的等价比较及需转义的类型名。模块内元数据错误抛
metadata::ParseError。此服务不负责完整验证字段和属性类型图。

复验

在 Windows x64 的 MSVC 开发者 PowerShell，从仓库根运行。需要 CMake、
Ninja、Python 3.11+ 和 .NET SDK 10。输出使用仓库外新路径。

    $b = Join-Path $env:TEMP ("reflection-" + [guid]::NewGuid())
    python -B tests/compat/reflection/verify.py --reference-only --output "$b/reference"
    cmake -S . -B "$b/build" -G Ninja -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
    cmake --build "$b/build" --target reflection_test --parallel 1
    ctest --test-dir "$b/build" -R "^managed_reflection$" --output-on-failure -V
    python -B tests/compat/reflection/verify.py --native "$b/build/tests/compat/reflection/reflection_test.exe" --output "$b/run"

--reference-only 仅运行微软参照。verify.py --native 会重建同一套参照，
按行拆分 oracle.txt，只把 DLL 和不含预期结果的 queries.txt 给原生进程。
逐行对比 actual.txt 与 oracle.txt，首差行、退出码、DLL 摘要变化或行数变化
均判失败。--output 目录完整保留，默认只保留失败现场。调用参数个数错误
分别检查 TargetParameterCountException 和 ABI 状态 2。被调用方法抛错时
比较 TargetInvocationException.InnerException 的类型名与状态 6 的诊断，
同时检查失败未覆盖结果哨兵。未在 NovaCLR 中构造 .NET 反射异常对象。

2026-12-18 作者隔离自检

3b234c8 加工作区改动，Windows x64、MSVC 19.44.35229、.NET SDK 10.0.403、
微软 .NET 10.0.14。CMake Release 配置成功，ctest -N 可见 managed_reflection。
为复用已有内核，本次只构建下列两个对象，另用已有的同工具链 Release 库
链接，未在这里全量重编主线。$lib 指向该次已安装的 novaclr.lib，SHA256 为
f8932d41bfcefc4d05653b315a36e2ad9b769d9e2d318af56544d773ba535edc。

    $catalog = "CMakeFiles/novaclr.dir/src/vm/reflection/catalog.cpp.obj"
    $test = "tests/compat/reflection/CMakeFiles/reflection_test.dir/reflection_test.cpp.obj"
    cmake --build "$b/build" --parallel 2 --target $catalog $test
    link /nologo /out:"$b/retest.exe" "$b/build/$catalog" "$b/build/$test" "$lib"
    python -B tests/compat/reflection/verify.py --native "$b/retest.exe" --output "$b/recheck"

核对 9 个类型，1 组类型列表、28 次类型查找、3456 次成员枚举、12096 次
成员查找、18 次标量调用和 6 次参数个数拒绝，共 15605 行一致。行数包括
不同标志组合的空结果及重叠查询。另有 7 项独立拒绝检查，覆盖非法类型
或方法 token、无效标志、实例方法误作标量、继承环、访问器跨类和重复用途。
这一轮 Fixture.dll 的 SHA256 为
9665de4072cfa2086d071088c421bf5680d0d2387768a8a284b6ef5afba89b5d。
oracle.txt 与 actual.txt 的 SHA256 均为
c1bde1c44c8ec2180119c6650ca6692e16f4a70068e109823e0a86cc178f8800。
更换生成目录可能改变 DLL 摘要，必须在同一次复跑内使用同一份映像。

只读自定义特性

设计

CustomAttribute 的挂载关系与参数解码分离。Catalog 先提供当前模块的
CustomAttribute、目标及构造器三个 token，按需要解码单条记录。未支持的
参数类型不应使其他记录无法查询。保留重复挂载，不推断继承的特性，不执行
构造器或属性赋值。结果只表示元数据，与 GetCustomAttributes 实例化分开。

对照程序在 .NET 10 中同时读取真实 DLL 的元数据表与 CustomAttributeData。
前者提供目标 token、原模块的构造器引用及行号，后者提供类型、固定参数、
字段或属性的名称与值。原生进程只接收 DLL 和查询。按位核对数值，字符串
区分 null、空串和内嵌零，数组区分缺失和零长度。损坏特性仅交给原生侧。

Catalog::attribute_rows() 返回物理表行的 token、target 和 constructor。
target 按 HasCustomAttribute 解码，constructor 保留 MethodDef 或 MemberRef。
Catalog::attribute_data(token) 检查构造器、值前导和参数编码，成功才返回
自有的数据副本。固定参数保持声明顺序。命名参数保留字段与属性类别，
对照时按类别及名称排序。数值保留声明宽度的原始位模式。字符串使用
可空 UTF-8 表示，数组单独记录是否为空引用。

本模块支持沿同模块继承链派生自 System.Attribute 的非泛型实例构造器。
末端 System.Attribute 和两个外部特性必须来自配套的 System.Runtime
10.0.0.0 引用，校验程序集名称、版本、区域性、公钥标记和标志。内置签名为
System.Reflection.AssemblyMetadataAttribute(string,string) 和
System.ObsoleteAttribute 的无参、string 及 string,bool 版本。后者额外
识别 DiagnosticId 和 UrlFormat 两个字符串属性。此处不加载外部程序集。

本地特性的命名参数检查公开可写实例字段或非索引的公开实例 setter。
支持 bool、char、8 至 64 位有符号和无符号整数、float、double、string
以及这些类型的一维零基数组。枚举、object 装箱参数、System.Type 的支持
见下文扩展设计。泛型特性构造和完整自定义修饰符仍不在范围内。
合法的未支持类型按状态 5 拒绝，
损坏数据按状态 3 拒绝。每次查询限制 262144 个物理行的枚举、单条值
4 MiB、签名 4096 字节、命名参数 1024 项和累计 65536 个标量元素，
超限按状态 7 拒绝。编译器自动生成或未支持的特性仍可见其挂载关系。

复验沿用上面的环境和构建目录。先更新 CMake 配置，再运行以下命令。

    python -B tests/compat/reflection/verify.py --attributes --reference-only --output "$b/attributes-ref"
    cmake --build "$b/build" --target reflection_attributes_test reflection_test --parallel 1
    ctest --test-dir "$b/build" -j1 -R "^managed_reflection(_attributes)?$" --output-on-failure -V
    python -B tests/compat/reflection/verify.py --attributes --native "$b/build/tests/compat/reflection/reflection_attributes_test.exe" --output "$b/attributes-run"

参照进程对 Annotated.dll 枚举实际 CustomAttribute 表，再用
CustomAttributeData 读取指定的本地特性及两个内置特性。MarkAttribute
的构造器均会主动抛错。原生进程必须在不实例化的前提下完成读数。表行对照
包含编译器自动生成的记录，逐值对照只包括明确支持的记录。另有真实
未支持的参数记录触发明确拒绝。反例在内存副本中逐次改变指定字段，
要求命中对应的状态和首错文件偏移，并在原映像上继续读取其余记录。

2026-12-18 特性作者自检（扩展前）

基线 3b234c8 加工作区改动，Windows x64、MSVC 19.44、SDK 10.0.403、
微软 .NET 10.0.14。单独编译最新的两个反射实现和对应测试，再链接已有
Release 静态库。与完整主线 CTest 结果分列。$lib 为本次复用的已安装库，
SHA256 为 efda3ac6d7874b66cd53e4a93d970c1559291dd8175a8edb9f246f3b098c9e55。

    $repo = $PWD.Path
    $a = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("attributes-" + [guid]::NewGuid()))
    Push-Location $a
    cl /nologo /std:c++17 /W4 /WX /utf-8 /MD /EHsc /O2 /c "/I$repo/src" "/I$repo/docs/contracts" "$repo/src/vm/reflection/catalog.cpp" "$repo/src/vm/reflection/attributes.cpp" "$repo/tests/compat/reflection/attributes_test.cpp" "$repo/tests/compat/reflection/reflection_test.cpp"
    link /nologo /out:final-test.exe catalog.obj attributes.obj attributes_test.obj "$lib"
    link /nologo /out:members-test.exe catalog.obj attributes.obj reflection_test.obj "$lib"
    python -B "$repo/tests/compat/reflection/verify.py" --attributes --native ./final-test.exe --output final
    python -B "$repo/tests/compat/reflection/verify.py" --native ./members-test.exe --output members
    Pop-Location

对照 31 条挂载记录、15 条参数数据及 1 条 System.Type 参数拒绝，均一致。
15 个单字节变异覆盖前导、截断、无效长度及 UTF-8、布尔、命名参数数目、
尾随数据、错误类别和类型、未知名称、私有 setter、超大数组、非构造器
及错误公钥标记，均命中状态和首错偏移。原始 15605 行成员矩阵及 7 项
反例重新通过。特性夹具及该轮的两份对照摘要如下。

    Annotated.dll   478535f0e6aafa141cf6b6f80c82cf1316e676f0b7dc5b03b3502793e0b3561a
    oracle.txt      9b377c50a873f6a1c11c526580f4fd213d0d558a079aab16114ee4448db3a318
    actual.txt      9b377c50a873f6a1c11c526580f4fd213d0d558a079aab16114ee4448db3a318

扩展设计

构造器、字段和属性的签名使用模块内 TypeDefOrRef 编码。命名参数与装箱
载荷使用特性专用序列化标签。两套语法分别解码，按实际声明类型、枚举
身份和数组维度匹配。仅允许已核实 System.Runtime 身份的 System.Type
签名，从本模块 System.Enum 派生类型的 value__ 字段获取整数宽度。
类型常量按名称解析到当前模块或受限的框架类型，不搜索外部程序集。
object 逐项保留实际类型，装箱数组共享单条记录的值总数预算，嵌套另设
深度限制。通过会抛错的构造器、真实混合数组、空值与不同枚举宽度验证
只读行为，对照程序用 CustomAttributeData 报告实际参数类型与原始位值。

扩展后的接口与边界

AttributeArgument.element 按声明保留类型。Class 只表示 System.Type，
ValueType 只表示本地枚举。类型常量的 text 为去掉程序集限定的完整名称，
null 保持无值。type_token 为本地 TypeDef，数组时指向元素定义，框架
类型或 null 时为 0。支持本模块的普通类型、开放定义和嵌套类型，以及
System.Runtime 10.0.0.0 精确程序集限定的 Boolean、Char、8 种整数、
Single、Double、String、Object、Type、Void。支持单层 [] 类型名。
不加载被引用程序集，也不产生可调用的 System.Type 对象。

枚举在 enum_token 中保留 TypeDef，underlying 记录有符号或无符号整数
种类。位模式与底层宽度一致，不要求有对应名称的常数。命名参数比较
枚举身份，即使两个枚举都用 ushort 且常数相同也不允许混用。
Object 和 Object[] 的实际值存入 boxed，其他参数存入 values。空的
object 参数按 C# 14 编译器给出的 String 空引用处理。支持装箱的标量、
类型常量、枚举及一维数组。Object[] 中各项可异构，按项递归核对实际
类型。装箱最多嵌套 8 层，外层槽及其装箱内容共用 65536 项预算。

参照输出的 data 行是微软运行时实测值。unsupported 行的状态 5 来自
NovaCLR 的覆盖约定，用于检查闭合泛型类型常量和外部 DayOfWeek 枚举
被显式拒绝。微软运行时可以读取这两条记录。其余限制包括泛型特性、
跨程序集绑定、特性实例化、继承合成及公共反射 ABI。

2026-12-18 扩展后作者自检

基线 3b234c8 加工作区改动，Windows x64、MSVC 19.44、SDK 10.0.403、
微软 .NET 10.0.14。沿用上面直接编译与链接命令、同一已安装 Release
静态库，cl 串行，verify.py 内 dotnet build -m:1。两次 --output 分别
改为 proof、proof-members。结果位于 F:/nclr-build/rich-b29fe3e6/
相应子目录。未在此处重编其余内核。完整重建使用上面的 --parallel 1。

本轮逐项核对 53 条挂载、23 条数据和 2 条 NovaCLR 范围拒绝，全部通过。
覆盖全部 8 种整数底层枚举。本地反例共 29 项，其中 27 项单字节变异，
另有嵌套深度超限和累计数量超限。新增反例覆盖类型名、框架身份、序列化
标签、同宽不同枚举、存储字段与错误基类。原成员查询 15605 行及其 7 项
反例通过。首次新增反例只检查数组标签而误取枚举数组，修正为同时核实
元素标签后，使用保留在 enum/ 的原始 DLL 和请求复跑通过，再重新生成
两个夹具以完成本轮验证。参照和实际输出 SHA256 成对一致。

    Annotated.dll        c45806ad2d06848786fd06855cff8795ef5eb69b71f0254f3e196987e33baf4b
    proof 输出           24b856a4ecbcfcc081b23e46ecfc05e4a24cc3f264e276548bfb066a7b6a957c
    Fixture.dll          664d3977b99b684594e148300a6e5016e29270cf63df1bbd1b152e454b3291c4
    proof-members 输出   c1bde1c44c8ec2180119c6650ca6692e16f4a70068e109823e0a86cc178f8800

方法签名和闭合泛型设计

1. 通过 MethodDef 找到声明类型，按 GenericParam 的位置读取类型和方法的
   参数、名称、标志及约束 token。以 Param.Sequence 关联返回值及形参，
   缺失 Param 行时仍保留对应的签名槽。查询结果借用本模块名称。
2. 复用元数据层的签名树、泛型约束验证和 MethodSpec 闭合流程。显式构造
   必须同时提供声明类型和方法的完整实参。递归替换 !n、!!n 时保留数组
   维度、引用以及构造类型的结构，并限制替换后大小。只提供只读签名。
3. .NET 10 独立对照 GetGenericArguments、GetParameters、ReturnParameter、
   MakeGenericType、MakeGenericMethod 和 Module.ResolveMethod。核对公开与
   私有、静态与实例、声明类型和方法变量混合、复制参数、约束失败以及
   元数据错误。构造成功不代表能够反射执行该方法，实际可执行范围见下文。

泛型查询契约

Catalog::method_info(MethodDef) 返回定义的 MethodInfo。即使方法本身
不声明泛型参数，开放声明类型也使 contains_generic_parameters() 为真。
type_parameters 与 method_parameters 按位置保留名称、标志、GenericParam
token 以及 GenericParamConstraint 原始目标 token。约束引用仍在声明上下文
中解释，未展开成闭合反射对象。返回值单列，形参从 0 起按签名排列。没有
Param 行时 token 为 0。属性包含可见性和静态等标志。token 查询没有访问
检查，按名称筛选仍使用 Catalog::members 或 find 和 BindingFlags。

Catalog::make_method(MethodDef, declaring, arguments) 接收本模块已解码
的类型树。它在精确元数及约束验证后闭合两组变量。支持在闭合类型上查询
非泛型方法。Catalog::resolve_method_spec(MethodSpec, caller_types,
caller_methods) 接收调用方已验证的实参，委托 close_method_spec 绑定
目标，支持调用方的 !n 和 !!n 出现在目标类型、方法实参或嵌套类型中。
返回的 MethodInfo.token 为原始 MethodDef。签名树归结果所有，名称借用
原始 Image。替换后的参数和返回值、保留的实参共用 4096 节点上限，
深度上限 64，每组实参最多 64 个。其他限制沿用元数据层。

当前只支持本模块内完整闭合。可用的实参由元数据约束检查器决定，本轮
验证 Int32、Object、String、本地引用类型、值类型及嵌套本地泛型。方法
签名中的数组和按引用参数按树保留。未覆盖任意框架类型、部分闭合、签名
中任意外部类型的绑定、默认值读取、泛型推断及构造器调用。
约束及元数拒绝比较接受与拒绝两种结果，未在 NovaCLR 中创建托管异常。

复验沿用前面的 MSVC 环境和仓库外构建目录。更新配置后执行以下命令。

    python -B tests/compat/reflection/verify.py --generic --reference-only --output "$b/method-ref"
    cmake --build "$b/build" -j1 --target reflection_generic_test reflection_attributes_test reflection_test
    ctest --test-dir "$b/build" -j1 -R "^managed_reflection(_generic|_attributes)?$" -V --output-on-failure
    python -B tests/compat/reflection/verify.py --generic --native "$b/build/tests/compat/reflection/reflection_generic_test.exe" --output "$b/method-run"

GenericOracle 读取真实 GenericFixture.dll 并写出开放定义、逐组合显式
构造、MethodSpec 的无上下文及两套调用方上下文结果。签名递归表示
完整类型名、类型和方法变量位置、数组维度和按引用参数。约束数量取自
GetGenericParameterConstraints，约束 token 取自同一文件的元数据表。
缺失上下文时，参照须实际抛出内层为 BadImageFormatException 的
ArgumentException，原生侧须以状态 3 拒绝，不把该输入当作有效闭合。

2026-12-18 泛型方法作者自检

基线 3b234c8 加工作区改动，Windows x64、MSVC 19.44.35229、Ninja、
Python 3.14.6、SDK 10.0.403。独立构建目录 F:/nclr-build/rmethod-8dc1401d/build。
本轮复用前文 efda3ac6 开头的已安装 Release 库，在新的构建目录内先用
CMake 生成并单线程编译当前 3 个反射实现、泛型约束实现与 3 个测试对象。
把这些对象放在 $lib 前链接。本轮没有在此目录重新编译其余内核。
完整重建使用上一段命令。以下为本轮单独编译命令，$b/build 使用文首
Ninja 和 MSVC Release 配置，$lib 为已安装库的绝对路径。

    $repo = $PWD.Path
    Push-Location "$b/build"
    $impl = @('CMakeFiles/novaclr.dir/src/vm/reflection/catalog.cpp.obj',
              'CMakeFiles/novaclr.dir/src/vm/reflection/attributes.cpp.obj',
              'CMakeFiles/novaclr.dir/src/vm/reflection/generic.cpp.obj',
              'CMakeFiles/novaclr.dir/src/metadata/generic_constraints.cpp.obj')
    $test = @('tests/compat/reflection/CMakeFiles/reflection_generic_test.dir/generic_test.cpp.obj',
              'tests/compat/reflection/CMakeFiles/reflection_attributes_test.dir/attributes_test.cpp.obj',
              'tests/compat/reflection/CMakeFiles/reflection_test.dir/reflection_test.cpp.obj')
    $exe = @('tests/compat/reflection/reflection_generic_test.exe',
             'tests/compat/reflection/reflection_attributes_test.exe',
             'tests/compat/reflection/reflection_test.exe')
    cmake --build . -j1 --target @impl @test
    for ($i = 0; $i -lt 3; $i++) {
        link /nologo /out:"$($exe[$i])" @impl $test[$i] "$lib"
        if ($LASTEXITCODE) { throw "Link failure" }
    }
    python -B "$repo/tests/compat/reflection/verify.py" --generic --native $exe[0] --output proof
    ctest -j1 -R '^managed_reflection(_generic|_attributes)?$' -V --output-on-failure
    Pop-Location

对照运行时为微软 .NET 10.0.14。proof/ 共 642 行一致，含开放定义 10、
显式闭合成功 148、约束或元数拒绝 460。8 个 MethodSpec 各试 3 套调用方
上下文，成功 22 次，缺少上下文拒绝 2 次。最初参照用空集合表达式产生了
额外的外部 Array.Empty 调用，缺调用方上下文时 ResolveMethod 失败。
夹具改为显式构造数组，另用 Forward<T>.Route<U> 产生含两种变量的本地
MethodSpec。9 项原生反例覆盖无效 token、缺少声明类型实参、泛型方法
误作标量、重复或越界的 Param.Sequence、方法参数非法变型标志。最后
三项检查状态和首错文件偏移。独立运行的 SHA256 如下。

    GenericFixture.dll   c886cad6e11aae03332d1d8e0bbfce0d7fee072094ca98e97763bf7cba492b73
    proof/oracle.txt     d36751d050e1ff65e230c5218fcfd60ff7e38277d05fb2062386cd2f743e554d
    proof/actual.txt     d36751d050e1ff65e230c5218fcfd60ff7e38277d05fb2062386cd2f743e554d

另在同一构建目录执行上面的 CTest 命令，3 项全部通过。成员矩阵 15605
行及 7 项反例、特性 53 条挂载及 23 条数据与 2 条范围拒绝、泛型 642 行
及 9 项反例均重新核对。CTest 会单独构建参照，DLL 摘要可随输出目录变化。
本轮日志在该构建目录的 Testing/Temporary/LastTest.log。

静态泛型方法执行设计

1. 用本模块 MethodDef 和两组完整实参，或用 MethodSpec 及其调用方上下文，
   重新绑定到经过元数据约束验证的闭合签名。调用对象只由 Catalog 构造，
   不接受外部改写的 MethodInfo。准备一次即可重放不同的数值参数。
2. 首批只开放无静态初始化依赖、无异常处理段、无调用和字段访问的静态
   Int32 叶方法。复用带类型解释器的 Module、decode、verify 和 execute，
   保留原始 MethodDef 与 IL 偏移。验证先于任何执行，禁止用包装方法代替
   反射目标或按名称分发。每次运行有独立的指令预算。
3. 同一真实 DLL 在微软 .NET 10 使用 MakeGenericMethod 或 ResolveMethod
   取得 MethodInfo 并 Invoke。核对返回值、TargetInvocationException 的
   内层类型和错误参数个数。另测拒绝实例、未闭合、引用、带初始化或带
   调用的方法，预算用尽后同一调用对象仍须能独立重放。

执行契约与复验

Catalog::prepare_generic_i32(token, types, methods) 只接受本模块中的
MethodDef 或 MethodSpec。MethodDef 的两组实参分别属于声明类型和方法，
通过 make_method 闭合，可以无需现成的 MethodSpec。MethodSpec 的两组
实参来自已验证的调用方，按 resolve_method_spec 解析。方法或所属类型
至少有一组泛型实参。调用前应按所需 BindingFlags 选定 MethodDef，
直接按 token 绑定不提供额外的访问授权检查。

返回 GenericCall，method() 提供只读闭合签名，invoke(values, budget)
调用已验证方法体。原始不可变 Image 必须长于 GenericCall 和借用结果。
执行参数和返回值均为 Int32，所有目标泛型实参也必须是 Int32。只允许
算术、按位运算、局部变量、分支、比较、switch 等标量操作。对原始指令
解码并逐条筛选后再作栈类型与控制流验证。通过 typed::closed_locals
分别传入方法和声明类型实参。局部变量必须投影为无附加标记的 Int32 栈槽，
已验证 I4、!0 和 !!1。没有验证 U4，拒绝 Int64、字符窄化槽和引用槽。
不支持字段、托管引用、实例、静态构造器依赖、方法调用和异常处理段。
没有引入 C ABI 入口，未实现 Binder、对象数组参数、托管异常包装或 AOT。

元数据绑定错误沿用 ParseError，准备或执行错误沿用 ir::Error。参数个数
不对返回状态 2，非法 IL 为 3，范围外为 5，运算异常为 6，预算不足为 7。
只有成功才返回数值。执行错误保留 MethodDef token、IL 偏移和原因。
每次调用默认预算为一百万条指令，失败后可重用计划。

InvokeFixture.dll 由独立 C# 14 项目生成。Sites<T> 仅用于生成真实调用点，
测试程序不调用 Sites<T> 中的包装方法。两侧分别按定义和 MethodSpec
建立调用目标，包含私有方法、两种同名重载、泛型声明类型、泛型方法、
循环、分支、算术和检查溢出。Last<T,U> 与 Cell<T>.Pick<U> 的开放方法体
分别要求存在 !!1 与 !0 局部变量。参照端检查实际局部签名，若优化器消除
这两处局部则测试失败。原生侧使用不含预期值的输入，按 token 与
两组 Int32 实参数量复用已经验证的调用对象。每条异常另外校验原方法和
触发异常的原始指令。CMake 配置同上，运行以下命令可独立复验。

    python -B tests/compat/reflection/verify.py --invoke --reference-only --output "$b/invoke-ref"
    cmake --build "$b/build" -j1 --target reflection_invoke_test
    ctest --test-dir "$b/build" -j1 -R "^managed_reflection_invoke$" -V --output-on-failure
    python -B tests/compat/reflection/verify.py --invoke --native "$b/build/tests/compat/reflection/reflection_invoke_test.exe" --output "$b/invoke-proof"

2026-12-18 组件作者自检

Windows x64，Visual Studio 2022 17.14.44，MSVC C++17 Release /MD /W4 /WX，
.NET SDK 10.0.403，微软 .NET 10.0.14。局部重编 signatures.cpp、
invoke.cpp 和 invoke_test.cpp，链接同批工作树的 novaclr.lib，使用上列
verify.py --invoke --native 命令，分别指定两个空输出路径。两次新建目录
复跑均得到以下 SHA256。

    InvokeFixture.dll  cc69a1b03df6aee0d269a6abe1e1cfcffd1f79c452ca01a02dffd75d3aaf5bcc
    oracle.txt         ad21700cb8302aed24c718b6a41444a939eefc1c8ba54889a2e393a449f78b5d
    actual.txt         ad21700cb8302aed24c718b6a41444a939eefc1c8ba54889a2e393a449f78b5d

修复前，泛型局部量被 method.locals_i32 检查提前拒绝。同一 DLL 在
MethodDef 0x06000008 的 IL 0 返回状态 5。修复后执行 13 个定义和 7 个
MethodSpec，950 条定义查询及 1034 条实例查询均与独立参照一致。其中
1932 条返回值、32 条算术异常的内层类型、20 条参数个数错误。另有
15 项原生拒绝检查，包括 Int64 局部和错误 IL。两份输出按原顺序逐行
比对。此记录仅覆盖内部组件，不代表公开反射 ABI 或完整异常包装。

2026-12-26  类型化帧图回归

TASK-026 要求每个执行入口持有验证器在数据流收敛后生成的只读帧图。
在同一 InvokeFixture.dll 上，build4 与 build6 的旧 reflection_invoke_test
都在原生边界检查第一次执行 Calls.Scalars.Hidden<Int32> 时失败，尚未输出
任何查询结果。原始诊断为 3 method 100663298 IL 0 missing verified frame map。

Catalog::prepare_generic_i32 为闭合标量方法单独构建单方法计划。旧代码只调用
typed::verify，验证完成后丢失了生成的帧图。修复后，Function 保留所属类型与
方法两组实参，并以相同的两组实参解析局部变量。准备阶段保存 verify_frame
的返回值，按统一的 frame_map_limit 检查容量。执行器照常检查帧图、映像、
方法、闭合实参和布局。没有改变公开 ABI 或放宽反射入口的类型限制。

补充用例在临时 Catalog 销毁后继续使用同一映像的 Cell<Int32>.Pick<Int32>
调用计划。检查泛型局部变量、两个分支、错误参数个数、执行预算耗尽和恢复。
对 Hidden 的两个损坏副本，入口先 pop 须在 IL 0 报状态 3，入口改成 nop 后
缺少返回值须在 IL 1 报状态 3。两者在准备阶段拒绝，原计划仍能执行。
原生拒绝检查合计 18 项。微软参照的 1984 条查询保持不变。

作者在 Windows x64、MSVC 19.44 Release、.NET SDK 10.0.403 和 .NET 10.0.14
下局部重编 invoke.cpp 与 invoke_test.cpp。使用 build6 和更新验证器后的
buildref 两份静态库，分别配套各自快照的头文件，将两个新对象置于库之前
链接。对每份库，先复用原失败现场，再按上列 verify.py --invoke --native
命令新建微软参照。四次均得到 950 条定义查询与 1034 条 MethodSpec 查询
全部匹配，含 1932 个正常结果、32 个异常和 20 个参数个数拒绝。另以新版
测试对象直接链接未替换反射入口的 buildref，仍在相同位置报缺失帧图。
该对照只替换反射入口对象。此次未运行完整构建和整套 CTest。

复跑可按前面的 CMake 步骤构建。若使用同工具链的已有库，先在仓库外建立
空目录并进入该目录，$source 为含修复的仓库根，$headers 为库对应源码根，
$lib 为原静态库路径。使用 x64 开发者 PowerShell。

    cl.exe /nologo /DWIN32 /D_WINDOWS /EHsc /O2 /Ob2 /DNDEBUG /std:c++17 /MD /W4 /WX /utf-8 "/I$headers/src" "/I$headers/docs/contracts" /c "$source/src/vm/reflection/invoke.cpp" "$source/tests/compat/reflection/invoke_test.cpp"
    link.exe /nologo /out:reflection_invoke_test.exe invoke.obj invoke_test.obj "$lib"
    python -B "$source/tests/compat/reflection/verify.py" --invoke --native ./reflection_invoke_test.exe --output ./proof

本次复用现场的 DLL 和参照输出摘要与上方 2026-12-18 记录相同。库 SHA-256 如下。

    build6    9493e39cc5a42dd6b6778d07e790d9f4c34e7014423ad8c06c10a233464f27e6
    buildref  25e0f37d17f3a57bf3d6cf9eac091ef756335201c65a141c69e186df622d9c13
