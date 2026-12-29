TASK-028 · 含引用字段的结构体

设计
    在 C# 14 的 net10.0 类库中定义本地、非泛型、顺序布局的结构体。
    Entry 同时保存 int、string、int[] 和本地类 Cell 的实例，Shelf 中含
    两个 Entry。结构体之间复制字段值，数组和对象的引用仍指向同一实例。
    用独立入口分别改变引用指向与被引用的内容，检查原件、局部副本、
    传值参数和装箱副本。另验证嵌套值的整体覆盖、清零及按 ref 传递结构体。

    微软 .NET 10 进程先运行同一份标准 DLL，写出每组的参数、结果或异常。
    NovaCLR 用 C11 的加载、解析、单次和批次入口读取实际结果，逐组比对。
    记下首错方法、IL 和异常全名。未成功的单次或批次输出必须保持原值。
    在求值栈保留嵌套引用字段的地址，使用 ldind.ref 和 stind.ref 读取及更新。
    ReadAlias 覆盖父值后读取原位置的字符串，WriteAlias 向替换后的父值写回
    对象引用并检查共享，ClearAlias 将数组引用清空并确认副本不变。
    ArrayCopy 将数组元素按值传入 CopyShelf，保存字段地址并重新赋值给形参，
    检查引用字段本身独立，而数组和对象内容共享。ArrayReplace 在替换整个
    数组元素之后通过旧地址写回。ArraySelect 在两个不同声明的同签名字段之间
    按条件取址，写回时仍应命中实际分支的位置。三个入口各增加 144 组差分。
    Cabinet.Row 保存整个 Shelf。DeepArrayCopy 在数组中按值复制 Cabinet，
    修改副本各层的独立字段，并交叉修改两份值所共享的数组与 Cell 实例。
    DeepBoxCopy 对同一对象拆箱两次，在第一次拆出的副本上替换 Owner、
    清空 First，并检查原箱中的共享对象与数组仍反映内容更新。两种路径
    均在修改前后调用 GC.Collect()，各增加 144 组正常差分。
    PassArrayElement 同时按值传入 Cabinet 数组元素、按 ref 传入该元素
    的 Row.Second。被调方法更新共享数组和对象，独立修改副本的字符串字段和
    标签，经 ref 整体覆盖原件中的 Entry，回收请求后再访问副本中的旧对象。
    CaptureArrayElement 先读取数组元素作为第一个实参，在求值第二个实参时
    覆盖同一元素并请求回收。Merge 再组合旧值与新值，更新共享对象后返回
    结构体，存入另一数组槽。两个入口各增加 144 组正常差分。
    Take 按值保留 Cabinet，清空 ref 原件并请求回收，随后返回快照。
    ReturnCopies 保留返回值和两个局部副本。回收请求后，分别替换左侧副本中
    的 Cell 和右侧副本中的数组，交叉修改仍共享的实例。再次请求回收后核对
    三份值的引用恒等、字段内容及已清空的原件。整数计算沿用默认 unchecked。
    ReturnOwner 仅将副本中的 Owner 置空，回收请求后按输入选择原返回值
    或副本。x 为零的 12 行必须报告读取 Cell.Amount 的 NullReferenceException，
    其余 132 行应读到原对象的值。两个入口共增加 288 行，含 12 个失败批次。
    NestedBoxLifetime 通过两个 Parcel 的 object 字段依次保存已装箱的
    Cabinet 和已装箱的内层 Parcel。外层两个字段共享同一箱子。Pack 返回后
    Sample 请求回收，核对弱引用指向的数组仍与 Cabinet.Row.Second.Items
    相同，再改写内容并核对两份 Entry。Visit 禁止内联，确保传参临时值随帧
    退出。再次请求回收后，弱引用必须失效。结果取低 31 位，负数表示存活
    对照失败，参照生成器直接拒绝。此用例不测对象搬迁或回收总量。
    NestedBoxCast 经引用字段地址写入装箱值，回收后读回并拆箱。x 为零时，
    12 行同布局 Other 误拆为 Entry 必须抛出 InvalidCastException。
    BranchBoxCast 用 ref object 局部变量跨分支持有同一字段的地址，写入两种
    不同的箱子。回收后拆箱，其中 12 行必须抛出 InvalidCastException。
    BranchBoxJoin 按输入重定向局部变量到另一结构体的不同字段。合流后请求
    回收，读取当前箱子，替换字段，再次请求回收，比较两处字段的身份与内容。
    验证器在每条路径上核对原始 object 字段签名、赋值状态、寿命与写权限。
    RelayBox 把两个结构体字段地址传给 ForwardBox，按输入选择其中一个，
    经局部引用转给 ExchangeBox。两次请求回收之间先改写共享数组，再换成新箱子，
    调用者核对两个字段的身份、当前内容和赋值前的副本。
    RelayBoxCast 把同一地址经 PassBox 转给 ReadBox，后者请求回收并拆箱。
    x 为零时错误类型，x 为负一时空引用，各有 12 行异常应定位在 ReadBox。
    DirectedBox 经 SetAndObserve 把 out object 和 in object 继续转给
    StoreBox 和 ObserveBox。当两处地址相同，只读别名也应看到新写入的内容。
    本组限同模块非泛型静态方法直接调用，字段须为结构体实例的原始 object
    签名。未覆盖普通对象槽、object[] 元素地址、跨模块传参及跨模块地址返回。

    ReturnedAlias 以 ref Parcel 传入两个候选字段，经条件选择和多层调用返回
    ref object。通过该地址立即读取或写入时，应影响所选字段，保留另一字段
    及按值复制的快照。ReturnedCast 从返回地址读取后拆箱，分别核对正常值、
    空引用和错误类型。ReturnedOwner 仅用返回的内部地址保活 Parcel[]，通过
    弱引用观察相邻字段中的数组。持有地址期间回收应保留数组，持有者退出后
    再次回收应释放数组。参照程序也检查这一结果。

复跑
    在仓库根目录使用 x64 Developer PowerShell、Ninja、CMake 和 .NET 10 SDK。
    $out = Join-Path $env:TEMP ("nova-ref-" + [guid]::NewGuid().ToString("N"))
    cmake -S . -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $out --target compat_ref_struct_exec -j 1
    ctest --test-dir $out -R '^compat_ref_struct_(exec|alias)$' -V
    Get-FileHash "$out/tests/compat/ref_struct_exec/inputs/cases.txt"

    CMake 将两个项目隔离到构建树中。Program.cs 对 RefStruct.dll 进行 IL
    逐条解码，核查字段类型、装箱、拆箱、initobj、ldobj、stobj 等。
    除原有指向 Entry 的 ldflda，别名入口分别断言对 Name、Owner、Items 的
    ldflda 及随后的间接读写操作。另允许 Cabinet.Row 取址。两个三级结构
    入口均须包含该取址与两次无参 GC.Collect 调用，并分别检查数组元素的
    读写指令和装拆箱指令。另核查两个传参入口的 ldelem、ldelema、调用和
    stelem 顺序，UpdateCabinet 与 Overwrite 的 stobj 目标类型和回收请求。
    Take 中检查 Cabinet 的 ldobj、initobj 与回收请求顺序。两个返回测试入口
    需先调用 Fill 和 Take，取址 Cabinet.Row 并分别请求回收两次和一次。
    BranchBoxCast 与 BranchBoxJoin 必须实际生成 object& 局部签名、条件分支、
    引用字段取址、间接读写和预期次数的回收调用。
    alias.cpp 从 BranchBoxJoin 的运行计划核对两个回收点的局部内部根。
    另用隔离计划验证未赋值读取、仅一侧分支赋值、空引用充当地址、向只读字段地址写入和
    错误字段类型均在指定 IL 拒绝，随后重新校验原方法。
    另核查 StoreBox 和 ObserveBox 回收点处的形参内部根、权限和寿命。
    out 形参未赋值读取、未赋值返回、写入只读形参、把只读地址传给 out、
    把 string 字段地址传给 in object 均须在指定位置拒绝，随后复验原方法。
    另核查四个 ref object 返回签名的内部根与写权限，以及三个返回到调用者的
    局部借用地址的生存期。按值参数的字段地址直接或转调后逃逸、只读对象地址、
    只读结构体字段地址、空引用、整数零、局部字段地址以及合流后可能指向
    局部字段的地址均须在返回处拒绝，
    并在每次拒绝后复验原方法。
    34 个入口共 4,896 行，其中 192 行为预期异常。
    每个公开入口跑 12 × 12 对参数，包括 int 两端、负值、零和正值。
    cases.txt 的方法头保存入口名、行数、异常来源方法名和十六进制 token。
    每行保存 x、y、返回值、十进制 IL 偏移与异常类名。正常行的末两项为 -1 和 -。
    异常类名来自实际运行，位置由对应方法中唯一的目标指令确定。

    ReadOwner 读取空对象的 Amount，目标为 ldfld。WrongBox 经 Unpack
    对 null 或相同布局的 Other 拆箱，目标为 unbox.any Entry。按 token、
    IL 偏移、异常类型及模块与方法名核对整条诊断。每个失败行再插入
    两个正常行之间，验证 row=1 且三项输出均不提交。每个入口另将所有
    正常行合成一个批次，逐项核对结果。

原始失败与参照
    2026-12-18，Windows x64，基线 3b234c8 加当时的工作区改动。
    MSVC 19.44.35229、.NET SDK 10.0.403、.NET 10.0.14。
    首次 IL 核查拒绝了 Code += 形式生成的整数取址，改为显式读写后复验。
    旧版 novaclr.lib SHA256
    CFB7B52E022006F3176AFD1DC7EB251925C79FAB0C03BA57AB5F76A2C8D40F37
    以该库链接 consumer.c，首例 Construct(1, 1) 的参照结果为 95。
    旧库实际返回状态 5，输出保留哨兵 1178079847。
    invoke: 0x06000008 IL_0002: unsupported call signature [RefStruct.dll!RefCases.Construct]
    参照 1,728 行中 1,656 行正常，48 行 InvalidCastException、
    24 行 NullReferenceException。cases.txt SHA256
    6E49AF4757DDE97277F433650D72EDF2B03078DAF3A9A5F7E5AB6DB38D440054

作者复验
    同日隔离构建的 Windows x64 Release，typed 解释路径。构建过程中
    execute.cpp 的 C4456 导致 /WX 中断，主线修复后重新构建。
    compat_ref_struct_exec 通过 1/1，1,728 行单次调用、12 个正常批次、
    72 个预期失败的三行批次均符合参照。新版 novaclr.lib SHA256
    51B3D9898AE0DF55C71097A1CEB4641BCF11C8D30C141CECAE1199BD4C1FEAC9

    独立 dotnet build 与 CMake 构建的 DLL 摘要各自为
    84526071C964D40A212C42AE35DF32C7F36CFEFC726A3C711C23BD9B69BB71D3
    07F6460066382A8DB167AA104D03FF14CFE594D2818A80B4D94050AC357C9CAA
    两份 cases.txt 摘要相同。交叉运行两份 DLL，旧库均在首行失败，
    新库均通过。摘要用于定位本次产物，其他路径重建时 DLL 摘要可能不同。
    另将临时参照副本中 ReadOwner 的 token 改为 0600FFFF，测试在该入口
    第 24 行（从 0 开始）拒绝，实际诊断为 0x06000012 IL_0019。

历史复验边界
    单模块、非泛型顺序布局、进程内调用。只检查可观察的值与引用关系。
    未覆盖引用的物理布局、GC 压力、跨调用持久化、静态结构体、显式
    重叠布局、引用字段的托管地址、AOT 或 Wasm32。
