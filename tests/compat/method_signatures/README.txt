TASK-025 · 六表签名差分

设计

构建两个独立的 C# 14 程序集。Declarations 定义同名等参重载、嵌套泛型、
带修饰符的只读引用和变参方法。Calls 引用真实声明，生成不同模块中的
MemberRef、含可选参数的调用位置与 calli 的 StandAloneSig。只读取元数据，
不执行夹具中的间接调用或变参指令。

微软 .NET 10 的 System.Reflection.Metadata 遍历两个 DLL 的 FieldDef、
MethodDef、MemberRef、StandAloneSig、TypeSpec 和 MethodSpec。默认另读取
同一运行时 System.Private.CoreLib.dll 的全部 FieldDef 和 MethodDef。
FieldDef 在元数据表中也写作 Field，编号为 0x04。记录 MVID、完整 Token、
签名有效载荷的绝对文件位置和长度、泛型数量，以及有序的完整类型树。
沿用相邻 type_spec 对照程序的类型表示。原始调用约定和固定参数数量
均在树内，返回位置排在参数之前。

NovaCLR 从同一只读 DLL 独立枚举行并检查所有字段，保留每个模块各自的
Token 空间。重载互换、漏行、来源不符、局部和字段误认方法都应失败。
本项记录解码一致性，跨模块目标选择、反射调用和运行时执行另行验证。

字段分流与失败证据

旧五表检查把字段 MemberRef 统一写成减号。一次隔离复现中，原 Calls.dll
的 0x0A000019 在偏移 3054 的签名是 06 08。将 3055 的 08 改成 FF，
旧参照与旧原生报告仍与合法副本逐行相同。原先五表的总数只代表当时
那版输入及检查范围，不能作为字段类型树的对照结果。

现在参照分别调用 FieldDefinition.DecodeSignature 和
MemberReference.DecodeFieldSignature。NovaCLR 对字段 MemberRef 和局部
StandAloneSig 保留方法入口拒绝与首错检查，再进入字段或局部语法。
read_field 为字段树记录来源，decode_field_signature_tree 消费 FIELD
及唯一类型，不允许尾随字节。修饰符按原顺序嵌套，也检查类型令牌范围、
数组形状、函数指针调用约定和泛型形参编号。受检树深度不超过 64 层，
总节点与数组维数分别不超过 4096。超过预算返回 7。类型语法通过不能
证明按当前对象布局保存引用、寻址或修改该字段是合法的。

真实字段包括 volatile int、指针、带两个自定义修饰符的 unmanaged 函数
指针、ref T、T[]、U[,] 和嵌套字典。Calls 从封闭和开放两种父类型读取
同一个 U[,] 字段。即使父类型使用调用者的 !!0，字段类型仍应当是 !1
构成的矩阵，字段签名本身不得包含方法变量。独立反例在 invalid 目录
保留未知元素、字段中的方法变量、所属类型形参越界和错误字段头四份
副本与标准错误。根据当次参照的 Token 和签名位置检查原生返回状态 3
及首个错误字节，再重读原映像。反例只交给 NovaCLR 元数据读取器。

TypedReference 实例字段

旧版把字段起点和普通 TypeSpec 起点共用一条位置规则。在隔离的 ref struct
LegalScalar 中，把 Slot 签名从 06 08 改成同长的 06 16。微软 .NET 10.0.14
的 SRM 返回 p22，反射确认所属类型 IsByRefLike、字段非静态且 FieldType 为
System.TypedReference。原生解码器在 0x04000004 的偏移 2043 误报状态 3。
此偏移只对应最初的复现 DLL。

正式夹具用 .NET 10 的 PersistedAssemblyBuilder 直接生成 TypedFields.dll。
SlotOwner 为带 IsByRefLikeAttribute 的值类型。先用反射验证 Slot 和 Modified
的字段类型与修饰符，再导入另一份 TypedRefs.dll 的两个字段 MemberRef。
Slot 的签名为 06 16，Modified 在 16 前按顺序带有 modreq(IsVolatile)
和 modopt(IsConst)。两个 DLL 分别使用自己的 TypeRef 令牌。
两条复验路线都将 TypedFields.txt 和 TypedRefs.txt 与相应的 .actual 逐行
比较。这两份额外报告独立于 matched.tsv 的 C# 夹具与框架清单。

字段起点沿 modreq 和 modopt 传递。普通 TypeSpec 根、数组元素、ByRef 元素
和泛型实参中的同一标记仍应在首错处返回状态 3。保留 CoreLib 既有的
PTR TypedReference 与 ref T 字段语法。这里只验证签名读取，未证明普通类
或静态字段的布局合法，也未扩大标量 ABI、字段寻址或执行权限。

复验步骤

在仓库根按开发指南配置 x64 构建目录 $b，启用 NOVACLR_COMPAT_TESTS。
使用 .NET 10 SDK 与 Python 3.11 或以上版本。下列第一项检验范围与首错，
第二项把真实程序集的 NovaCLR 逐行输出和独立 .NET 对照比较。

    cmake --build $b --target method_signature_test method_signatures_test
    $tests = '^(method_signature_test|managed_method_signatures_test)$'
    ctest --test-dir $b -R $tests --no-tests=error --output-on-failure

验收完整实现包与引用包时，另用下列命令运行全目录复验。
使用新的输出目录，保留原始报告及 matched.tsv。
把 $ref 指向与本次命令实际 .NET 运行时补丁一致的 ref/net10.0。

    $ref = Join-Path $env:ProgramFiles 'dotnet/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
    $exe = Join-Path $b 'tests/compat/method_signatures/method_signatures_test.exe'
    $out = Join-Path $b ('signature-rows-' + [guid]::NewGuid().ToString('N'))
    python -B tests/compat/method_signatures/verify.py --native $exe --framework --refs $ref --out $out

两条路线都要检查控制台实际 SDK 和 Runtime 版本。测试仅构建自身夹具，
不加载外部待测 DLL 执行。任一行来源、偏移、签名、顺序或总量不符时
命令非零退出，临时目录中的 .txt 参照与 .actual 实测均保留。

全目录模式按 PEReader.HasMetadata 分类每个 DLL。无 CLI 元数据的文件
保留 .native 分类记录，不能算入已验证的托管程序集。实现包与引用包
分别记录名称、SHA-256、MVID、FieldDef、MethodDef、方法和字段 MemberRef、
调用和局部 StandAloneSig、TypeSpec、MethodSpec。字段与方法定义分别计数，
MemberRef 和 StandAloneSig 各自分成两个互斥计数。局部保留 pinned。
TypeSpec 校验类型树，MethodSpec 校验目标 Token 和有序实参。可选参数位置
和自定义修饰符顺序不能因栈上宽度相同而合并。明细首行为 MVID 及按表号
递增的六个行数，
剩余各行依次为完整 Token、签名位置、长度、方法泛型参数数量或
MethodSpec 目标、类型树。目录清单另列 field_def 与 field_ref。

FieldDef 和 MethodDef 的所属类型分别由 FieldList 与 MethodList 定位，
变量范围来自本模块 GenericParam。字段 MemberRef 的父 TypeSpec 按调用者
作用域读取，字段树中的 !n 则按该父类型的形参数量检查。表行没有唯一
调用者时，夹具按本模块声明过的最大类型和方法形参数量分开设限，框架
目录的两类变量各限于 65,536 个位置。绑定层仍需按实际调用点检查是否
存在对应实参及是否满足约束。

2026-12-26 六表复验

Windows x64，MSVC 19.44，.NET SDK 10.0.403，微软运行时及引用包 10.0.14。
按上述 --framework 与 --refs 命令运行 Release。对照清单逐项复查输入
摘要、MVID、表行数和类型树，341 份报告与微软参照逐字节相同。

组别            DLL 数       总行数      FieldDef   字段 MemberRef
两个编译夹具         2          124             9               11
框架实现           172      301,625        58,156           10,849
框架引用           167       69,903         7,879                5
合计               341      371,652        66,044           10,865

实现目录另有 13 个无 CLI 元数据的 DLL。其余各列依次为 MethodDef
191,958、方法 MemberRef 56,876、调用位置 91、局部 19,978、TypeSpec
12,830、MethodSpec 13,010。Debug 独立构建的默认组通过 124 行夹具和
52,101 行 CoreLib 定义，其中 CoreLib 有 9,725 个字段和 42,376 个方法。
两次运行都通过四个独立的损坏副本检查。另在清单外对调一个函数指针
字段中的两枚 modopt 令牌，保持长度与 MVID。微软参照与 NovaCLR
均只有该字段一行发生同样变化。旧版的 305,579 行五表结果与本次重叠，
各自保留，不相加。上述数字均不计作方法体执行数。

2026-12-27 TypedReference 作者自检

Windows x64，MSVC 19.44 Release，.NET SDK 10.0.403，微软运行时 10.0.14。
隔离 CMake 目录复用根工程的 novaclr_configure_target，重编 type_spec.cpp、
method_signature_test 和 method_signatures_test，链接原有其余对象。对同批
输入，旧解码器在新生成的 FieldDef 0x04000001 和字段 MemberRef 0x0A000001
分别于偏移 1262、1035 返回状态 3。修复后，两项普通字段和两项修饰字段
均与 SRM 逐行一致，原始 LegalScalar.Slot 也读为 field(p22)。

默认组另通过原有 C# 夹具 124 行、CoreLib 定义 52,101 行和四项损坏字段
首错检查。本次未重跑完整实现包和引用包，不改变上节六表的历史统计。
