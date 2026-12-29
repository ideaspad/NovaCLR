TASK-028 / TASK-031 · 一维结构体数组与 Int32 矩阵取址

设计
    标准 C# 14 net10.0 类库定义顺序布局的本地结构体 Payload 和嵌套
    结构体 Parcel。Payload 含 int、long、string、int[] 和本地对象引用。
    结构体数组只在托管调用图内传递和返回，公开 C11 入口使用两个 int
    参数并返回 int。先让独立的微软运行时生成参照，再加载同一份 DLL
    执行单次调用与批次调用。不得用 NovaCLR 生成期望值。

    核对逐元素复制、默认值、替换后旧地址的可见性、按值与按地址传递、
    装箱的独立副本以及数组和对象引用共享。用专门方法分别触发取值、
    赋值、取址、取长度的空引用和边界错误。若诊断的 token、方法、IL、
    异常或行号错误，或失败后提交了部分结果，测试失败。

从 Windows x64 Developer PowerShell 在仓库根目录复跑

    $d = Join-Path $env:TEMP ("nova-struct-array-" + [guid]::NewGuid())
    python -B tests/compat/struct_array_exec/verify.py --reference-only --output "$d"
    cmake -S . -B "$d/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
    cmake --build "$d/build" --target compat_struct_array_exec -j 1
    ctest --test-dir "$d/build" -R '^compat_struct_array_exec$' -V
    $native = "$d/build/tests/compat/struct_array_exec/compat_struct_array_exec.exe"
    & $native "$d/reference/bin/Release/net10.0/StructArray.dll" "$d/expected.txt"
    python -B tests/compat/struct_array_exec/verify.py --native "$native" --output "$d/replay"

    需要 Python 3.11+、.NET 10 SDK 和运行时、Ninja 与 CMake。每条命令
    应退出 0，CTest 应实际选中一项。--reference-only 只生成微软参照。
    --native 重新生成参照并执行原生程序。--output 指定尚不存在的目录。
    未指定时成功自动清理，失败保留临时输入并报告路径。

场景
    Zero 验证零初始化、清空某个元素及保留其他副本。Copy 替换副本内
    的引用字段。Shared 改变引用指向的对象和数组内容。Replace 按地址
    覆盖整个元素。Pass 传递数组，按值取出、返回并写入另一个数组。
    Rebind 取元素地址后再覆盖元素，验证后续写入仍落在当前槽内。
    Nested 和 NestedAlias 对两层结构体检查同样的复制和地址稳定性。
    Boxed 确认装箱副本中值字段独立，数组和对象引用仍然共享。

    Length 使用 -1 或 0 至 3 的长度。ReadAt、WriteAt、AddressAt 通过
    长度为 3 的数组或 null 验证 ldelem、stelem、ldelema，包括负索引、
    等于长度的索引和 int 两端。AddressAt 将地址交给不读取参数的
    Ignore，越界必须在取址时抛出。NullLength 单独覆盖 ldlen。

    参照程序按指令边界解码，确认两类结构体均实际生成 newarr、ldelem、
    stelem、ldelema，并核查字段类型、装箱、拆箱及整体写入等操作。
    expected.txt 每组头部记录公开方法名、行数、首错来源方法名和 token。
    每行记录输入 x、y、结果、十进制 IL 偏移与异常全名。成功行为 -1
    和短横线。异常类型来自执行，偏移来自该来源方法中唯一的目标指令。
    ReadAt 和 WriteAt 分别在私有的 GetAt 和 PutAt 中抛错。
    原生消费者对每个入口的全部成功行再做一次批量调用。每个异常行另与
    两个正常行构成三行批次，要求状态 6、row=1 且三项输出均未写入。

第一批原始失败与参照
    2026-12-18 作者自检。Windows x64，MSVC 19.44 Release /W4 /WX，
    基线 3b234c8 加当时工作区改动。SDK 10.0.403，.NET 10.0.14。
    14 个入口各 10 × 10 组参数，1,400 行中 1,141 行正常。异常包括
    189 个 IndexOutOfRangeException、40 个 NullReferenceException、
    30 个 OverflowException。
    本轮保留的 StructArray.dll SHA-256（目录改变可能影响 DLL 摘要）
    9863e63a51f50656aa0085b31bffdea3506cf994f12c01c4bc41a0f6a5c95670
    expected.txt SHA-256
    8baf3c2315f76e762d2d97c6db78ec10cb0ddc14d89531ad7d22ad14243bd6bd
    上轮支持普通类宽字段的 novaclr.lib SHA-256
    4172603184D559DD92A714680557E66C7D51E27D4185EE7E52B453144D299D2E
    该库运行 Zero(1, 1) 的预期为 4877，实际状态 5，输出保留 1178079847。
    invoke: 0x0600000A IL_0000: unsupported method, sections or locals [StructArray.dll!ArrayCases.Zero]

第一批作者复验
    隔离构建目录，MSVC x64 Release，串行构建，公开 C11 接入 typed 解释器。
    重放旧库失败的同一份 DLL 和参照，通过。CTest compat_struct_array_exec
    另编一份 DLL 并通过 1/1。两次 expected.txt 摘要相同。
    struct array methods=14 rows=1400 faults=259 batches=14 failed_batches=259
    新版 novaclr.lib SHA-256
    4cadf87fa08840928f635b4a843942c14a371ecb4004603edae141127523bdd9
    CTest 生成的 StructArray.dll SHA-256
    d6664352d861fc85457e61b20f3b3d8e289ff480d22ebe543c53b8ae4bcb5981
    另改临时参照副本中 AddressAt 的 token 为 0600FFFF。消费者在该组的
    第 1 行（从 0 开始）按预期拒绝，实际诊断为 0x06000018 IL_000E。

第二批设计
    继续使用相同参数和两层结构体。数组和结构体的值副本跨越方法边界，
    保留内层地址并通过另一个方法清除、恢复或替换外层元素。区分已有
    地址在原数组中的稳定性与对新数组查找无效索引时必须立即抛错。
    在安全 C# 中另一个变量指向新数组不会使原数组的合法托管地址失效。
    不通过公共 ABI 制造已释放地址或声称覆盖过期原生指针。

    RoundTrip 在 TakeAndClear 按值返回快照后，核对原内层地址立即观察到
    零值。Restore 恢复整项后，通过该地址改写值字段及 Owner 的内容，
    再通过快照修改 int[] 元素，分别检查独立值和共享引用。
    ExchangeAliases 将两个相同或不同的元素地址传给 Exchange 交换。
    Retarget 先换数组变量，再重新绑定 ref 局部变量，观察两次写入的
    目标。HeldAcrossAllocations 在持有内层地址期间调用 AllocateBetween
    连续分配 16 个空数组和 8 个长度为 1 的数组，再经原地址读写。
    NestedAddress 在 ChildAt 中取嵌套字段的地址，输入含 null、零长和
    两元素数组。如果索引无效，必须在 ldelema 而非后续字段取址时失败。
    参照还逐方法核对实际生成的 ldelem、initobj、stelem、ldobj、
    stobj 和 ldflda，以免优化掉所需操作。

第二批作者自检
    2026-12-18，基线 3b234c8 加当时工作区改动。同上工具链。复用已有
    MSVC x64 Release 静态库，直接编译 C11 消费程序，不重复全量编译。
    若已有相同配置的构建目录，可从仓库根的 x64 Developer PowerShell 运行

    $out = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("array-" + [guid]::NewGuid()))
    $lib = "$d/build/novaclr.lib"
    cl /nologo /std:c11 /O2 /MD /W4 /WX /utf-8 /Idocs/contracts tests/compat/struct_array_exec/consumer.c "/Fo$out/consumer.obj" "/Fe$out/consumer.exe" $lib
    python -B tests/compat/struct_array_exec/verify.py --native "$out/consumer.exe" --output "$out/inputs"

    本次实际使用 F:/nclr-build/next-1797567376774/all/novaclr.lib，SHA-256
    20d534bdd5e189719f55fce97935cc95cd08d20255194ce50eecce13840ce693
    先用第一批消费者重跑第一批留存的 1,400 行，随后单独新增 RoundTrip
    至 1,500 行，均通过。最终新增 5 组，确认新参照开头完整保留原 14 组。
    struct array methods=19 rows=1900 faults=347 batches=19 failed_batches=347
    共 1,553 行正常，异常含越界 267、空引用 50、负长度溢出 30。
    另将临时参照副本中 NestedAddress 对应的 ChildAt token 改为 0600FFFF，
    消费者第 1 行按预期拒绝，实际来源为 ChildAt 的 0x06000023 IL_0002。
    第二批 StructArray.dll SHA-256
    9ee6244f6857200b45a53127e1ade7436a7442b230be8749a9c91e2a8582bfe8
    第二批 expected.txt SHA-256
    6f0d92d2401b61d90124b4600b2d6f37e7416394b815841dd41e1c3833d52ef9

前两批范围
    不覆盖多维数组、协变、非零下界、泛型元素、静态保存数组、返回 ref、
    对引用字段取址、GC 压力、AOT 或 Wasm32。

第三批 · Int32 矩阵取址
    原 19 组输入保留。另用 MatrixAddress 将元素地址传给不读取它的
    IgnoreCell。微软参照按 IL 边界解析 call，要求命中 int[,] 的
    Address 并返回 int&。越界或空数组引用应在该指令立即失败。
    MatrixAliases 对 int[,,] 的同一槽和相邻行不同槽传入两个 ref，
    在两次写入之间调用 GC.Collect。MatrixLowerBounds 通过 Array
    创建下界为 -2 和 7 的 int[,]，检查已有地址能观察后续替换，
    经 ref 写回后用有类型的下标和 Array.GetValue 再读。
    沿用上方 verify.py 或 CTest 命令。第三批 C11 消费者要求
    struct array methods=22 rows=2200 faults=443 batches=22 failed_batches=443
    其中新增 300 行、96 行异常。仅验证 Int32 的二维和三维取址，
    未覆盖协变、通用元素类型、跨映像或全生命周期 GC。
    Address 属于数组类型的运行时内建成员，不计作 BCL 原版 IL。

第四批 · 显式下界构造与维度查询
    从本页开头的 verify.py 命令或 CTest 进入。C# 不能直接生成按维
    指定下界的 newobj。verify.py 在临时测试 DLL 中把唯一的四维
    Int32 数组 TypeSpec 改成二维，保持四个 Int32 参数和方法偏移。
    只有 Bounded 使用该四维声明。微软参照先验证它实际指向 int[,]
    的四参数构造器，再生成结果。不要直接运行未经转换的测试 DLL。
    该输入不改动微软实现程序集，构造器属于运行时内建能力。
    ExplicitOrigins 在两维使用不同下界并通过 Get、Set、Address
    读写，随后检查 Rank、Length、GetLength、GetLongLength 和上下界。
    OriginLengths 覆盖负数、零长度、下界为 Int32.MinValue 的空维度
    和上界回绕。OriginDimension 检查 GetLength 的非法维度、极值以及
    异常偏移。对负长度、上界溢出和维度越界分别要求 OverflowException、
    ArgumentOutOfRangeException 和 IndexOutOfRangeException。
    保留原 22 组，新增 300 行、150 行异常。消费者要求
    struct array methods=25 rows=2500 faults=593 batches=25 failed_batches=593
    第四批显式下界构造只验证了二维 Int32。未覆盖全部秩和元素类型。

第五批 · 三维显式下界
    仍按上方 verify.py 或 CTest 命令运行。另将仅供 BoundedCube
    使用的六维 Int32 数组 TypeSpec 改成三维，保留六个构造参数。
    参照检查实际解析到 int[,,] 的六参数构造器以及 Get、Set 和
    Address 的调用位置。直接编译的未转换 DLL 不用作运行输入。
    CubeOrigins 对 2×3×4 的首元素和相邻平面的两个元素写入不同值。
    两个元素的 ref 在同一子调用中跨越 GC.Collect，返回后分别用
    有类型下标和 GetValue 复读。核对三个维度的边界、维长与总长。
    CubeLengths 对第三个维度检查负数、零长度、极端下界下的上界
    回绕和总体积。CubeRead、CubeWrite 和 CubeAddress 各在对应的
    Get、Set 或 Address 检查异常偏移。最后一个方法还检查空引用、
    零长和仅取地址而不消费其内容的越界。
    保留前 25 组和全部参数，新增 500 行，其中 330 行预期异常。
    struct array methods=30 rows=3000 faults=923 batches=30 failed_batches=923
    已验证显式下界的二维和三维 Int32。未覆盖其他秩和元素类型。

第六批 · 跨静态方法传递 System.Array
    用同一 verify.py 生成输入。保留前 30 组及所有异常断言。
    MatrixFrames 和 CubeFrames 将有显式下界的二维或三维 Int32
    数组与首元素 ref 同时传给 Update。内层 Relay 调用 GC.Collect
    再返回同一数组，外层复用 ref 和返回的数组写两个单元格。调用方
    再次收集，交替通过初始引用和返回值读写，复核下界或上界。
    VectorFrames 检查 Int32 向量。RankFrames 排除错误的秩或向量，
    捕获 InvalidCastException 后按原秩复读。NullFrames 区分空引用
    和非空矩阵，核实解引用时才触发 NullReferenceException。
    struct array methods=35 rows=3500 faults=923 batches=35 failed_batches=923
    新增 500 行，内部捕获的异常按正常返回值比较。覆盖同映像静态
    方法内的数组和元素地址跨收集存活，未证明只有内部地址作为根，
    也未覆盖跨程序集、协变、其他元素类型或移动式回收。

第七批 · 负下界矩阵的跨帧克隆与清空
    沿用 verify.py 和前 35 组输入。CloneMatrix 在静态方法内经
    System.Array.Clone 生成二维副本，跨 Relay 收集和返回后分别
    写入两份数组，核对独立的内容和显式上下界。ClearMatrix 以
    首维下界 -2 为线性起点，跨行清空 2×3 矩阵。极端索引、负长度
    和边界由 .NET 10 生成期望，79 个失败核对 ClearCells 内
    Array.Clear(Array, int, int) 的 IL 位置、异常和批次原子性。
    ClearClonedCube 对三维副本跨平面清空，经旧元素地址和返回的
    数组重读，再对副本执行整段清空。源数组和副本均保留负下界。
    预期 methods=38 rows=3800 faults=1002 batches=38 failed_batches=1002。
    仅覆盖同一程序集中的有界 Int32。未验证任意 Object 转型、
    引用类型元素、移动式回收或原版 BCL IL 路径。

第八批 · 数组身份、空维与结构体数组浅拷贝
    同一 verify.py 保留前 38 组，新增 11 组。参照检查五个辅助
    方法对 System.Array.Clone() 的实际调用和紧随的 castclass，
    包含 Int32 二维、三维、Payload[]、Parcel[] 和 System.Array。
    MatrixIdentity 和 MatrixSyncRoot 检查同一数组跨调用的相等性、
    克隆身份互异和 SyncRoot。VectorCloneIdentity 保留 Int32[]
    与直接克隆结果、空数组以及跨 System.Array 返回的比较。
    EmptyCubeClone 使用 Int32.MinValue 下界、零长中间维和非空
    末维，跨收集和清空后复查形状。EmptyMatrixClear 首维长度
    为零。合法起点配零长度成功，其余 99 行按 ClearCells 的 IL
    位置、异常、失败批原子性和恢复检查。ErasedClone 将同一个
    返回 System.Array 的辅助方法用于矩阵与向量，验证下界、秩、
    错误类型测试和原数组清空后副本内容。
    ShallowPayloads 和 ShallowParcels 核对克隆独立的值字段、共享
    的对象和向量引用。对子数组元素引用的修改可从源数组读回。
    通过嵌套字段地址观察分段及全部清空，跨 GC.Collect 再读。
    EmptyStructIdentity 确认空数组副本有独立身份，错误的结构体
    元素类型在 isinst 测试失败且 castclass 抛 InvalidCastException。
    ClearPayloadRange 检查结构体数组的越界清空不产生部分写入。
    NullArrayOperations 比较空引用克隆和静态清空的异常区别。
    预期 methods=49 rows=4900 faults=1101 batches=49 failed_batches=1101。
    方法内捕获的异常按返回值比较。范围限单映像的 Int32 向量和
    矩阵、受检本地结构体向量，结构体向量保持精确的元素类型。
    未覆盖协变、任意 object 转型、跨程序集数组或移动式回收。

第九批 · 本地结构体矩阵
    沿用同一 verify.py 和前 49 组输入。新增加的合成构造器使用
    唯一的四维本地结构体 TypeSpec。夹具要求单字节 TypeDef 编码，
    只降低该签名的秩，再由独立的参考程序核实解析到 Payload[,]
    的四参数构造器。直接编译的 DLL 不作为执行输入。
    StructGridCopy 检查 2×3 的 Payload 按值 Get、Set、取址以及
    跨方法克隆后的独立值字段、共享引用、秩和元素类型。CopyGrid
    与 CopyBox 的实际 Clone 和 castclass 目标由参考程序检查。
    StructCubeClear 在 2×2×3 的 Parcel 数组上跨平面清空。通过
    嵌套字段地址检查原位清零，跨 GC.Collect 检查保留的引用字段。
    EmptyStructGrid 覆盖零长维度、克隆身份和维度查询。GridRead、
    GridWrite 和 GridAddress 按每个方法的实际 Get、Set、Address
    指令核对 284 个未捕获异常，包括空引用和越界。
    StructGridOrigins 和 StructGridLengths 额外触发 70 个构造失败，
    同时复核任意下界、Int32.MinValue 空维上界及复制后的形状。
    StructGridClearRange 从首维下界 -2 开始计算线性范围，捕获
    越界后仍须保留原元素和旧地址的读数。
    预期 methods=58 rows=5800 faults=1455 batches=58 failed_batches=1455。
    只验证同一映像的两种顺序布局结构体、二维和三维实测形状。
    未覆盖跨映像、多维泛型元素、任意 System.Array 形参传递、
    反射创建、装箱访问、协变、移动 GC 或原版类库路径。

第十批 · 复制与非泛型枚举
    继续使用 verify.py，保留前九批的输入和断言。参考程序核对
    MatrixCopyRange、GridCopyRange、CopyWrongRank 和 CopyWrongElement
    中唯一的三参数或五参数 Array.Copy 调用及其 IL 偏移。四组
    新增 218 个外抛异常，依次为 79、79、30、30。C 消费端同时
    核对单次调用和失败批次的诊断、输出不变及恢复。
    MatrixCopyFrames 以 System.Array 跨方法传递 Int32 矩阵，核对
    首维负下界、极小下界、2×3 到 3×2 的线性复制和长整数索引。
    GridCopyAliases 结合 Copy 与 ConstrainedCopy 递增、递减重叠区间，
    复核原有地址、独立值字段和共享引用。GridCopyPreserve 在方法内
    捕获范围错误，读取目标全部四个元素。EmptyGridCopy、NullGridCopy
    检查零长度、长整数越界、空引用和不同元素类型的诊断。
    MatrixEnumeration 保留 Int32 对照。GridEnumeration 复核枚举
    顺序、Reset 和 Current 的值快照，GridCursorOwner 仅通过枚举器
    保留结构体矩阵，跨 GC.Collect 访问嵌套引用。VectorBoxEnumeration
    检查向量上重复 Current 的独立装箱和共享引用。EmptyGridEnumeration
    覆盖空三维数组在开始前与结束后的 InvalidOperationException。
    预期 methods=72 rows=7200 faults=1673 batches=72 failed_batches=1673。
    范围限同一映像的 Int32 和已支持的本地结构体数组。未覆盖
    任意结构体经 System.Array 形参传递、协变、跨映像、移动回收
    或 Array.Copy 等方法的原版 BCL IL 执行。

第十一批 · 64 位整数矩阵
    继续使用 verify.py 和前十批的输入。对 Int64 与 UInt64 分别
    改写唯一的四维 TypeSpec，保留四个实参。参考程序要求解析到
    两种二维数组各自的下界构造器，并核对 WideClone 的实际转型。
    WideRead 和 WideWrite 通过真实 Get、Set 指令定位 88 + 88 个
    越界异常。WideRange 按五参数 Array.Copy 的 IL 偏移核对另
    79 个失败。每组同时检查单次结果、成功批次、失败批次和恢复。
    WideSetGet、WideCube、WideFactory 覆盖有偏下界、三维数组、
    System.Array 跨帧对象身份、64 位索引、装箱以及负下界工厂。
    WideTypes、WideReinterpret 用同一类型执行 typeof、转型和
    按位读写。即便两种 64 位整数矩阵可互转，也要保留真实的
    运行时类型和装箱类型。WideWiden 检查带符号及无符号整数
    写入后的高 32 位、不可转换对象的异常和失败写入后的原值。
    WideOverlap、WideClear、WideEmpty 分别检查双向重叠、克隆
    独立性、部分和整阵清空及零长度。WideCursor 复核 Reset、
    Current 快照与 GC.Collect 后的顺序。高低字均参与结果计算。
    预期 methods=85 rows=8500 faults=1928 batches=85 failed_batches=1928。
    未覆盖宽整数元素取址、不同位宽数组之间的复制、任意协变、
    跨映像或原版 BCL IL 路径。

第十二批 · 64 位整数元素的托管引用
    继续使用 verify.py。CMake 构建 compat_struct_array_exec 时同时
    生成 compat_struct_array_frames，CTest 用 --frames 将同一份
    修订后的夹具交给帧检查器。独立复跑时可用
    python -B verify.py --native <C11执行器> --frames <帧检查器>
    单独生成参考值仍使用 --reference-only。
    参考程序核对两种宽元素矩阵 Address 的返回类型、参数和指令
    位置，并检查 ReplaceWide 实际使用 ldind.i8 和 stind.i8。
    SignedAddress、UnsignedAddress 各有 88 次失败，其中后者含
    10 次空引用。EmptyWideAddress 在零长维度上触发 30 次越界。
    WideVector 另核对长整数向量的 ldelema 和 70 次越界。总计
    新增 266 次 IndexOutOfRangeException、10 次 NullReferenceException。
    WideBorrowLifetime 从临时矩阵返回引用，跨越两层转传、再次
    分配和 GC.Collect。其余用例覆盖同一元素的 in 和 ref 别名、
    out 改写三维矩阵、跨符号数组视图、重叠复制、清空、克隆、
    多来源合流及捕获异常后继续读写已有引用。
    WideRefTypes 的帧检查器核对 Address 和本地调用的声明、可写
    权限与生命周期。在两份验证器副本上分别将 ref long 和
    ref ulong 调用改连到另一个真实可达的方法，要求原调用位置
    报状态 3 及 managed reference storage mismatch，恢复后再验证。
    不执行改动后的程序，不改变已发布的帧图。
    预期 methods=97 rows=9700 faults=2204 batches=97 failed_batches=2204。
    当前只覆盖同一映像内的受检引用。宽槽池归本次执行所有，
    未验证跨程序集引用传递、移动回收或虚拟机原生指针导出。

第十三批 · 经 System.Array 传递本地结构体数组
    沿用第十二批的 verify.py、--native 和 --frames。编译并修订后的同一份
    DLL 交给 .NET 10 参照、C11 执行器和帧检查器。每个入口的 100 组输入
    均来自第一批的参数集，失败行使用真实来源方法和十进制 IL 偏移。

    SeedGrid 从内部方法返回下界为 -5 和 7 的二维 Payload 数组。通过
    System.Array 形参调用 CloneCells，在 GC.Collect 前后分别保留副本和
    原件。ErasedGridClone 验证值字段独立、对象和数组引用共享。
    ErasedGridTransfer 在不同形状及下界的两个矩阵之间复制连续区间，
    清空源数组后读回目标元素。ErasedGridRecast 从具体数组的 Clone
    转回 System.Array，结合双向引用相等、原有地址和复制后写入检查别名。
    ErasedGridEmpty 验证空维和极小下界。ErasedGridEnumeration 仅通过
    枚举器保留克隆后的矩阵，核对重复装箱和共享引用。ErasedVectorClone、
    StructVectorDimensions 验证结构体向量的复制、维度及长度。
    ErasedGridTypes 和 ErasedStorageIdentity 比较运行时类型、不同存储
    的对象身份、元素、秩和向量形状。数组类型判断依赖原实例，与下界无关。

    ErasedGridCast 应在 RestoreGrid 的 castclass 产生 60 次 InvalidCastException。
    ErasedGridNull 在 CloneCells 的 callvirt 产生 30 次 NullReferenceException。
    ErasedDimension 在 ReadDimension 的 GetLength 产生 83 次 IndexOutOfRangeException。
    ErasedBitDestination 将不同存储类型经 System.Array 传递给 CopyPacked。
    支持的 Int32 向量保留正常写入。另有 50 次 ArgumentException，
    错误类型或秩的目标不得按 Boolean 向量访问。预期
    methods=110 rows=11000 faults=2427 batches=110 failed_batches=2427。

    帧检查器验证 RestoreGrid 的实参、转换前后的对象根和完整矩阵类型。
    从同一计划的 isinst 取得 Payload[]、Payload[,,]、Parcel[,] 三个 TypeSpec。
    只替换验证器副本中的目标令牌时，原始 IL 与解码结果不一致，三次均须在
    castclass 处返回状态 3 及 invalid cast source token。
    另取四份映像副本，分别用五个 nop 去掉转换或把 castclass 的原始操作数
    换成上述三个目标。重新解析并编译后，四次均须在原 ret 处返回状态 3 及
    operand type mismatch。每次拒绝后重新验证正确方法的帧图与对象根，
    不执行改写的方法，不修改已发布的帧图。运行时异常和验证阶段拒绝分别计数。

    范围限同一映像内的非泛型本地结构体和已支持的数组存储。
    未验收任意协变、跨程序集传递、移动回收、AOT 或 Wasm32。
    这些用例检查数组的 VM 存储和现有入口行为，不计作原版 BCL IL 命中。

第十四批 · 结构体数组元素的引用字段跨帧读写
    沿用前一批的 verify.py、--native 和 --frames，保留前 110 组输入和断言。
    16 个新入口分别执行原有的 100 对输入，仍共用一个上下文。
    仅初始化各用例实际需要的字段，遵守 ABI 的持久化堆逻辑预算。
    参考程序核对真实形参的引用类型和 in、out 标记，以及 Address、
    ldflda、ldind.ref、stind.ref、ldobj 和 stobj 的来源。

    GridReassign 和 GridBorrowRoot 从带下界的 Payload[,] 借用元素，
    经静态方法按引用返回或继续传参。替换整个值后，先前取得的字段地址
    必须读到新值。GridFieldTypes 和 NestedGridFields 检查多层调用、
    Parcel[,,] 内嵌结构体、string、int[] 和本地类的回写。
    GridOwnerAlias、GridTextAlias 和 GridOutVector 覆盖同址和异址、
    只读输入、可写借用和转发输出。GridAliasClear 在跨帧 Clear 及 Copy
    后通过旧地址读写。GridFieldChoice 和 GridAcrossOwners 检查同类型
    引用字段在向量与矩阵、不同所有者之间的分支合流。
    GridFieldClasses 要求同布局的两个类保持独立身份。GridScalarWriteback
    复测 32 位和 64 位标量，GridValueDirections 检查整值 in、out 拷贝。
    GridSoleFieldRoot 只保留一个字段地址，在替换引用前后各回收一次。
    GridFieldCatch 捕获越界后继续经旧地址写入，检查同一元素的新值。

    GridNameAddress 的 Address 应出现 30 次 NullReferenceException 和
    64 次 IndexOutOfRangeException，另有 6 次正常返回。全组预期
    methods=126 rows=12600 faults=2521 batches=126 failed_batches=2521。
    帧检查器核对两处回收点的内部根和生存期，并在验证器副本中构造
    5 次错误类型传参、3 次引用字段方向错误和 3 次整值及其字段方向错误。
    每次必须以状态 3 拒绝，核对原 IL 偏移和原因，并复验原方法。
    仍保留前两批的 6 次拒绝及恢复。改写后的指令不执行。

    范围限同映像内已支持的本地结构体，引用字段仅支持精确的 object、
    string、int[] 及已支持的非泛型本地类，作为局部借用或直接静态方法参数。
    没有开放引用字段按引用返回、任意外部签名、移动回收或泛型值数组。
    这些测试不计作原版 BCL IL 命中。
