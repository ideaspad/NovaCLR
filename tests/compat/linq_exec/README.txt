TASK-040 · int[] 上的无谓词 Enumerable 静态调用

设计与边界
  独立 C# 14 Release DLL 使用 System.Linq.Enumerable 的无谓词重载。
  由私有方法按输入构造 int[]，使用 newarr 和逐项 stelem.i4，避免依赖
  RuntimeHelpers.InitializeArray。外部只调用静态 i32(i32) 和 i32(i32,i32) 方法。
  微软进程读取目标 PE 元数据，核对程序集、声明、完整方法签名和泛型
  实例化，再输出各输入的实际值或异常。公开 C11 宿主加载同一份 DLL。
  核对空数组、单项、多项、重复项、null、求和溢出和托管异常捕获。
  新增整数索引、成员查询、显式默认值和最小最大值，检查负索引、过大索引、
  越界后的默认值和单项零值。不涵盖谓词、非数组来源、延迟枚举或并行查询。
  第三轮增加长计数、整数平均值、序列相等、复制成数组与无需枚举的计数。
  通过整数入口观察返回类型、部分小数精度、源数组独立性与 out 参数写回。

绑定与断言
  十三个调用位于 IL_0006，六个双参数调用位于 IL_0007，ToArray 在
  IL_0008，SequenceEqual 在 IL_000C，TryGetNonEnumeratedCount 在 IL_000E。
  程序集为 System.Linq，IEnumerable`1
  来自 System.Runtime。二者版本 10.0.0.0，Culture=neutral，
  PublicKeyToken=b03f5f7f11d50a3a，Flags=0。微软端解析每个签名中的
  TypeDefOrRef 编码核对目标身份，不依赖固定表行号。此次产物的编码为
  51。十八个泛型方法的 MethodSpec 实例为 0A0108。实际 MemberRef 如下。
  First、Last、Single 及单参数 OrDefault      1001011E00151251011E00
  Count                                       10010108151251011E00
  Any                                         10010102151251011E00
  Sum、Min、Max（非泛型）                     0001081512510108
  Contains                                    10010202151251011E001E00
  ElementAt、ElementAtOrDefault（整数索引）   1001021E00151251011E0008
  FirstOrDefault、LastOrDefault、
  SingleOrDefault（显式默认值）               1001021E00151251011E001E00
  LongCount                                   1001010A151251011E00
  Average（非泛型）                           00010D1512510108
  SequenceEqual                               10010202151251011E00151251011E00
  ToArray                                     1001011D1E00151251011E00
  TryGetNonEnumeratedCount                    10010202151251011E001008

  输入 -1 创建 null，0 为空数组，2 生成 [-11, 2, 17]，6 生成 [6, 6]。
  3、4 分别触发 Int32 上溢和下溢，5 生成 [Int32.MaxValue, 1, -1]，
  用于检查第二个元素已使中间和溢出。9 生成 [0]，10 生成
  [Int32.MinValue, 19, Int32.MaxValue]。11 生成
  [Int32.MaxValue, Int32.MaxValue, -1, 0]。其他输入形成单项数组。
  二参调用分别覆盖首末和重复元素命中，负索引、等于长度及 Int32 极值索引，
  还有空数组回退到显式默认值和单个零元素不回退。Caught 调用 Single、
  Sum 和 ElementAt。捕获空源、无效操作、溢出及索引越界时依次返回
  -101、-102、-103、-104。捕获后的数值与其他正常结果一样参与对照。

  LongCount 的 Int64 结果转换为 int，测试数组长度均在 Int32 范围内。
  Average 以 Int32 整数部分异或截断到 20 位的小数部分乘 131 的积，核对
  正负平均值、非整数值和超出 Int32 的累加和，不覆盖完整浮点位模式。
  SequenceEqual 覆盖两个非同一数组内容相同、空数组、长度不同和末项不同。
  微软端另检查空引用对应的异常参数名 first 或 second，两边都为空时为 first。
  ToArray 按序累计复制件的长度和各元素，再翻转复制件首元素的所有位，
  把原数组首项计入结果。TryGetNonEnumeratedCount 的 out int 初值是 -777，
  失败分支返回 -999，非空源必须成功并返回实际长度，含空数组的 0。

  每个入口 22 个标量输入。另分三批复验，第一批对全部 22 项按顺序运行，
  第二批跳过前三行以便观察空数组、多项、越界和溢出的独立首错，第三批仅运行
  最后三个单项数组以检查异常后恢复。异常要求状态 6、方法、对应调用位置、
  异常类型和未改写的结果区，批次还要核对从 0 开始的首错行号。

从仓库根运行，需 Python 3.11+、.NET 10 SDK 和 Windows x64 开发环境
  python -B tests/compat/linq_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_linq_exec --parallel 1
  ctest --test-dir <build> -j1 -R "^compat_linq_exec$" --output-on-failure -V
  python -B tests/compat/linq_exec/verify.py --native <exe>
微软参照、C11 编译和运行库联测分别记录。撤回涉及本目录和上级注册。

2026-12-18 首轮语料作者自检（历史 9 个 LINQ 重载）
  基线 3b234c8 及新增工作区代码。SDK 10.0.403、C# 14 Release、
  Microsoft .NET 10.0.14，LinqExec.dll 的 SHA-256 为
  6de6d64951ce06f97003a7fc0b6a4763d9feea8bad784f99075914e5362b78e6。
  10 个入口、120 行输入。95 行正常返回，9 次 ArgumentNullException、
  13 次 InvalidOperationException 和 3 次 OverflowException。

  Windows x64 MSVC 19.44.35229、Ninja Release、并行度 2，在隔离目录
  F:/nclr-build/calendar-1797561387281 构建 compat_linq_exec。CTest
  通过 1/1，novaclr.lib 的 SHA-256 为
  14e9be7b0a2c27a4e44214b3ac59fa9dafa49cc5cd6f723a46bc75be917f7fe9。
  另用 F:/nclr-build/clr-linq-sdk-14fbd35959fa44efa6c5eef08eef2da9/sdk
  安装树的 include 和 lib，按 /std:c11 /W4 /WX /O2 /DNDEBUG /MD
  单独编译并链接 consumer.c。安装库的 SHA-256 为
  60d86ea7f2828f3e5f5ab718f23a77640f23144bd9649dbb9b01eb6b5eb974f2。
  两个宿主均通过 120 个标量输入和 30 批对照，均报告
  NovaCLR C11 methods=10 rows=120 nulls=9 invalid=13 overflows=3 OK。

2026-12-18 第二轮作者自检（17 个 LINQ 重载）
  同一 SDK 与运行时的 C# 14 Release，LinqExec.dll SHA-256 为
  215396523d315bea015cfa0cb5b388631a943ea2fadf5ce8c73d19f259ce12de。
  18 个入口含一个捕获入口，360 次标量输入，288 行正常返回。
  未捕获的异常包括 17 次 ArgumentNullException、42 次 InvalidOperationException、
  3 次 OverflowException、10 次 ArgumentOutOfRangeException。
  首次编译在 src/vm/typed/execute.cpp(713) 触发 C4456，内层 value
  遮蔽第 684 行的同名变量，/WX 中止构建。执行器修正后保留严格警告，
  在 F:/nclr-build/calendar-1797561387281 用 MSVC x64 Ninja Release
  单作业重建，CTest -j1 通过 1/1。该次 novaclr.lib SHA-256 为
  6fd46a4dbfa7f5a80a08ecef46a4e3babe2f45ff20e8706eedbf1f5ff36c2cec。
  公开宿主通过 360 行及 54 批对照，输出
  NovaCLR C11 methods=18 rows=360 nulls=17 invalid=42 overflows=3 bounds=10 OK。

2026-12-18 第三轮语料作者自检（22 个 LINQ 重载）
  SDK 10.0.403、Microsoft .NET 10.0.14、C# 14 Release，LinqExec.dll
  的 SHA-256 为
  71c4033dfa9b022b9ffbd60e1f0fd04d225511f5f7d62aa05531f876254b8516。
  23 个入口含一个捕获入口。506 行中 398 行正常返回，另有 45 次
  ArgumentNullException、48 次 InvalidOperationException、4 次
  OverflowException 和 11 次 ArgumentOutOfRangeException。
  在新建临时目录 F:/nclr-build/linq-22-1797567288613 使用 Windows x64
  MSVC 19.44.35229、Ninja Release、单作业构建并执行 CTest -j1。
  该次 novaclr.lib SHA-256 为
  b3c71e31a321c3c21abfc90ebd6cd1dc23840400550a6104f5dfa012283c7d2b。
  compat_linq_exec 通过 1/1，506 次标量与另外 69 个批次的断言通过。
  NovaCLR C11 methods=23 rows=506 nulls=45 invalid=48 overflows=4 bounds=11 OK。
