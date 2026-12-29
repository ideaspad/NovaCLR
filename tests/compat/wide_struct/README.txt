TASK-027 / TASK-028 · 普通类和结构体的宽数值字段

设计
    从同一份 C# 14 源码生成标准 net10.0 类库，先用独立的 .NET 10
    进程记录结果，再由 C11 通过公开 API 加载该 DLL。入口只接收两个
    int 参数并返回 int，结构体全部留在托管方法内。
    顺序布局覆盖 I32、I64、U64、F32、F64，Pack=1 使宽整数从偏移 4
    开始。显式重叠字段直接观察两半位模式、非对齐访问和相邻字段。
    检查按值传递、ref 修改、嵌套字段、装箱与拆箱副本、清零及错误传播。
    新增自动布局的普通类 WideParent 和派生类 WideObject。通过基类和
    派生类两种静态类型读取同一实例的同名字段，分别核查 64 位整数、
    浮点位模式及不同对象的独立性。宽字段地址只在托管调用链传递。

样本与判定
    入口 WideCases 的每个公开方法使用相同的 18 × 18 输入。样本含整数极值、
    浮点精度边界 16777217 和多种交替位模式。微软参考程序读取实际的
    Sample、SampleView、Odd 布局，并按完整指令边界检查方法。long、ulong、
    float、double 和嵌套 Sample 各自必须有读写指令，另核对 newobj、initobj、
    ldflda、box、unbox.any 和 sizeof。sizeof 是 C# 源码使用 unsafe 的唯一原因。

    Sample 中两侧的 int 字段保护相邻数据。SampleView 将整数直接覆盖在
    相同的字节位置，以验证浮点位模式、宽整数高低位及嵌套值字段的偏移。
    Odd 的显式布局让 8 字节的 Data 和 Real 都从偏移 1 开始。NaNPayload
    仅做读写和拷贝，要求载荷不变。ZeroSign 同时检查符号位和倒数的符号。
    这些用例要求小端目标，不测试算术中 NaN 的传播规则。

    ObjectField 现在走公开入口差分。ObjectZero 检查对象零初始化。
    ObjectInherited 通过 WideParent 改写基类槽，派生类用 new 隐藏同名字段。
    ObjectInstances 通过别名修改第一个实例，分别读取两个实例。
    两类中所有已声明的实例字段都须出现匹配的 ldfld 和 stfld，按字段身份
    逐一检查。ObjectPayload 通过 SampleView 装入单、双精度负零或带载荷
    的安静 NaN，经类字段往返后分别比较 32 位和 64 位整数。任一不等即将
    返回值按位取反，避免只比较 32 位校验和漏掉差异。ObjectChecked 读取 double 执行
    受检转换，ObjectReadNull、ObjectWriteNull 分别对空对象执行读和写。

    cases.txt 每个分组首行为方法名、行数和类型标记。0 代表 WideCases，
    1 代表 WideAddressCases。随后每行是两个输入、返回值、
    异常 IL 偏移和异常全名。成功行偏移为 -1。异常类型来自独立的 .NET 10
    执行，偏移根据对应方法内的受检转换、除法或空接收者字段指令确定。
    原生消费者逐条复验每组成功行再重放为一批。遇到异常且已有成功样本
    时，还组装第二行失败的三行批次并检查行号、状态、异常全名、方法、
    IL 位置和全部输出哨兵。
    WideAddressCases 的四个方法使用同样的 18 × 18 输入。
    Address 取结构体 long 地址。ObjectAddress、WeightAddress、TotalAddress
    分别取普通类 long、float、double 地址。参照程序定位各自唯一的
    ldflda。单次与批量返回值都要与 .NET 10 逐行一致。

从 Windows x64 Developer PowerShell 在仓库根复验

$d = Join-Path $env:TEMP ("wide-struct-" + [guid]::NewGuid())
cmake -S . -B $d -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
cmake --build $d --target compat_wide_struct -j 1
ctest --test-dir $d -R '^compat_wide_struct$' -V
Get-FileHash "$d/tests/compat/wide_struct/inputs/cases.txt"

    各命令须退出 0。测试失败时保留构建目录的 DLL、输入和最早的诊断。
    启用宽数值结构体字段前，用已有的上轮 x64 静态库验证，首错位置是
    WideCases.Packed 第 0 行，0x06000007 IL_0002 返回 5 unsupported IL opcode。

2026-12-18 作者自检，第一版结构体语料
    基线 3b234c8 和本轮工作树改动。Windows x64，SDK 10.0.403，
    Microsoft.NETCore.App 10.0.14，MSVC 19.44 Release /W4 /WX。
    首次配置时测试目标尚未注册。根 CMake 接入后重新配置，在隔离目录以
    并行度 2 编译运行库及公开 C11 消费程序。compat_wide_struct 通过。
    wide struct methods=13 rows=4212 faults=42 batches=13 failed_batches=40 rejected=2
    42 行异常含 24 次 System.OverflowException 和 18 次 System.DivideByZeroException。
    跨平台、AOT、带引用字段以及普通类的宽字段存储不在本次通过范围。
    本轮 CMake 生成的 WideStruct.dll SHA-256（构建目录会影响摘要）
    03450de737e65e771e2ccba45cf015115cafaac3b30f47344f9f4c99a5abb6eb
    Windows 参照 cases.txt SHA-256
    bcde7b61976047286f64c0fdd4772e9902754b994b0e2d4e1c4f8efb1285ee3e

2026-12-18 作者自检，扩展普通类语料
    同一基线与工具链，隔离目录并行度 1。首轮用支持结构体的上一版
    novaclr.lib 检查普通类，库 SHA-256
    51B3D9898AE0DF55C71097A1CEB4641BCF11C8D30C141CECAE1199BD4C1FEAC9
    旧库在 ObjectField 第 0 行返回状态 5。输入均为 int.MinValue，
    预期 0，实际输出保留哨兵 1178079847。
    invoke: 0x06000014 IL_000B: unsupported field storage [WideStruct.dll!WideCases.ObjectField]
    只跑负例时旧库对 ObjectAddress 的首次失败位于 IL_000B 写字段处，
    早于 IL_0010 的取址指令，消费者按预期报告偏移不符。
    新参照的 102 行异常包含 48 次 System.OverflowException、18 次
    System.DivideByZeroException 和 36 次 System.NullReferenceException。
    Windows 参照 cases.txt SHA-256
    F1BD40D4BB46E9B19C60AFE4267B9A0032C9BD10C86568F59B46EC7BC4F52994
    同一 DLL 在扩展后的 typed 解释路径通过 compat_wide_struct。
    wide fields methods=21 rows=6804 faults=102 batches=21 failed_batches=98 rejected=4
    4 行异常前尚无可用的正常行，因此仅作单次调用。98 个失败批次的第二行
    均正确标注，结果未部分提交。另有 4 种取址拒绝，均测试单次和批次。
    CMake 生成的 WideStruct.dll SHA-256
    2F18FA159A24E156574DF1E7C922A816A3D5D9AA5D4813AC937EB4AF92DCB879
    新版 novaclr.lib SHA-256
    4172603184D559DD92A714680557E66C7D51E27D4185EE7E52B453144D299D2E
    仅验证非泛型自动布局普通类，未覆盖显式布局类、跨调用持久化、
    线程静态、AOT 或 Wasm32。
