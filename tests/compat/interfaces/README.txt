TASK-029 同一模块接口与抽象类派发

设计
  只为可达 callvirt 生成表。读取 InterfaceImpl 声明、MethodImpl 的声明与实现 token、
  类继承链、完整方法签名和虚槽标志。先校验所属类型和槽，再按基类至派生类的次序传播。
  当前类显式实现优先于同名公开方法。重新声明接口时重选实现，未重新声明时沿已选虚槽
  应用重写。newslot 不改变继承来的接口绑定。抽象类可以提供或重抽象虚槽，但不会成为
  实际接收者。普通抽象槽缺实现、重复绑定、越过 final 或签名不符均在执行前失败。

  参照使用 .NET 10 GetInterfaceMap 独立枚举每个声明与具体接收者的目标 MethodDef。
  在相同 DLL 上经公开 ABI 调用非泛型静态 i32(i32) 入口，并对照 .NET 10 实测返回值。
  对普通实例接口成员先查类实现，再按每个具体对象的完整接口列表选择默认方法。
  派生接口通过 MethodImpl 覆盖祖先声明。只保留没有被更具体接口覆盖的候选，
  重抽象候选不能执行，也不能回退到已被它覆盖的祖先实现。冲突和缺实现分别核对。
  派发表对每个接收者存储目标 MethodDef 或待触发的异常。两种异常都由真正调用的
  接收者触发，同一 DLL 上其他类型仍可正常执行。显式重抽象方法允许 final 与 abstract
  同时出现，普通类虚槽仍须拒绝这一组合。
  损坏的元数据只交给 NovaCLR。静态抽象调用、泛型虚方法和跨模块绑定不在范围内。

封闭结构体的 constrained. 调用
  另建 Counters.dll，由 System.Reflection.Metadata 直接编码三个非泛型结构体和一个
  本地接口。五个入口都取局部变量地址，写入初值 17，按 constrained. TypeDef 和
  callvirt 调用 Step 或 Twice，再从原局部变量读取字段，计算三倍方法返回值加字段。
  隐式实现和显式 MethodImpl 都返回旧值，分别按参数加、减原字段。若误传副本或错误
  装箱，非零输入会留下旧字段值。第三种结构体未覆盖 Step，须装箱后运行默认体。
  Callback、CallbackExplicit 进入接口的默认方法 Twice，在同一个盒子上先后调用
  Step(x) 和 Step(0)，返回两次结果之和。第二次调用须读到第一次在盒子上写入的值。
  调用方原局部变量仍须保持 17。共享原地址、每次重新装箱都会改变观测结果。
  参照从加载后的方法体回读局部类型、IL_0014 的 constrained. TypeDef 和 IL_001A 的
  callvirt MethodDef。消费者只包含 novaclr.h，使用 i32(i32) 入口读取同一份 DLL。
  7 个输入各覆盖五种路径，包含 i32 上下界和零。生成器先运行
  CoreCLR 并验证返回值符合原地更新的算术关系，原生对照只使用 CoreCLR 的实测值。

  独立的 Conflicts.dll 生成三种封闭结构体，分别从两个互不继承的接口获得同一槽实现、
  由最具体的接口重抽象该槽、或只从一个接口继承有效实现。每个入口输入零时绕开
  constrained. 调用，非零时测试原始异常、同帧捕获和正常派发。仅在实际进入故障
  指令时报告异常，计划编译、未执行的分支和后续正常调用均不得被故障污染。

泛型方法内的受约束派发
  用 C# 14 独立编译静态泛型方法，校验 constrained. !!0 的 TypeSpec 和实际调用槽。
  用同一方法的多个封闭实参对照继承、显式双槽、重抽象后恢复和菱形冲突消解。
  另一个接口上的静态显式实现不能阻断本地实例派发。只测试实例调用。
  Comparable 同时显式实现本地 IRoot.Read 和外部 IEquatable<Comparable>.Equals。
  Coexisting 直接派发 Read，BoxedCallback 经默认 Forward 装箱后再次派发 Read。
  对泛型接口的 MemberRef 要求其封闭 TypeSpec 与本接收者的 InterfaceImpl 完全相同，
  并按接口实参替换声明签名中的类型变量，核对实现的签名、归属和标志。只据此排除
  无关槽位，不会定位或执行外部 Equals。普通 MemberRef 与无法确认归属的槽仍拒绝。
  通过替换两个标记接口引入歧义和重抽象，核对泛型被调方法的异常、调用方的捕获、
  跳过调用和后续有效调用。破坏约束的副本只交给 NovaCLR，必须在执行前拒绝。

复验
  从仓库根运行，使用 Python 3.11+、.NET SDK 10、CMake、Ninja、x64 MSVC Developer PowerShell。
  python -B tests/compat/interfaces/verify.py --reference-only
  python -B tests/compat/interfaces/verify.py --constrained --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_typed_dispatch novaclr_interfaces_test novaclr_constrained_test --parallel 1
  ctest --test-dir <build> -j 1 -R "^(typed_interfaces|compat_typed_dispatch|typed_constrained)$" --output-on-failure -V

  --reference-only 在独立临时目录构建 .NET 10 参照并写入 rows.txt。--native <exe>
  另由原生测试读取同一 DLL 和表格，失败时返回 1 并保留临时目录。M 行记录声明 token、
  接收者数量及每对接收者和目标 token。I 行记录静态入口名、输入和参照输出。
  正例覆盖两个同名接口、类的同名公开方法、重写、隐藏、重新声明、显式重新实现、
  菱形接口、重载、抽象基类、重抽象、基类方法、类型检查和空引用捕获。
  三份独立副本分别改为重复 MethodImpl、错属类和错误签名，均须在执行前返回 3。
  默认接口用例还覆盖最具体方法、菱形中显式解歧、派生类加入新接口、类实现优先、
  隐藏同名槽、默认方法体从 this 再派发、重新提供被重抽象的方法和补全抽象声明。

冲突对照
  C# 编译器在源代码层会拦截冲突。参照通过 System.Reflection.Metadata 读取类 Chosen
  和结构体 DerivedValue 的 InterfaceImpl 表，将 IMarker 分别重定向至 IAlternate 和 IAgain。保持方法体、
  目标声明、其余接口和签名不变。两份变体都由 .NET 10 和 NovaCLR 读取同一份字节。
  F 行记录入口、输入、异常全名、捕获结果、正常接收者结果和槽与结构体 token。应在 Read 的
  IL_0002 触发 System.Runtime.AmbiguousImplementationException 或
  System.EntryPointNotFoundException。未捕获须返回状态 6 并保留结果哨兵。
  类和装箱结构体都须触发相同异常。再在同一程序集捕获类调用的异常并调用正常接收者。
  boxed_targets 与 constrained_target 使用相同的异常标记，歧义为 0，缺实现为 0xffffffff。
  是否带前缀须检查约束类型。异常标记不能当作 MethodDef 加入待编译队列。
  X 行用未实现接口的结构体校验 constrained_target 返回 3。
  C 行是结构体的显式与隐式目标，B 行是原始与派生默认实现。四行都对照 GetInterfaceMap
  核对 constrained_target 和 boxed_targets 的 MethodDef。typed_constrained 的 counters.txt 每行保存
  方法名、输入与 CoreCLR 返回值。conflicts.txt 追加一列，正常返回时为 ok，否则为异常全名。
  参照回读每个入口 IL_0012 和 IL_0018 处的前缀、调用指令与操作数。未捕获的异常须由
  ABI 返回 6、保留结果哨兵，并在诊断中包含异常全名、入口名和前缀位置 IL_0012。
  verify.py 的 --constrained 依次运行 Counters.dll、Conflicts.dll、GenericSlots.dll
  和两份泛型变体。generic.txt 第一列取 0 或 1，分别指原文件和 Branches.dll，余列
  与 conflicts.txt 相同。GenericSlots 的 Read、Shadow 和 Forward 均由参照核对
  前缀 IL_0003、泛型参数替换及声明 MethodDef。3 个实例分别测试根槽、隐藏槽、默认回调。
  Branches.dll 将 Split 的 IMarker 改为 ISide，将 Removed 的 IMarker 改为 IEraser。
  两种故障在 Read 内触发。Catch 的异常须跨越 Relay<T> 返回调用方，后续同一
  泛型方法以 Diamond 为实参时能正常调用。未捕获的诊断须指向 Read 的 IL_0003。
  InvalidConstraint.dll 将 Read 的泛型约束从 IRoot 收紧到 IShadow。Independent 使用
  不符合新约束的 Separate，须返回状态 5 并保留哨兵。TwoSlots 仍满足该约束。
  UnknownOwner.dll 将 Equals 的 MemberRef 父级改成当前 IRoot 的 TypeDef，须拒绝为 5。
  WrongSlot.dll 将该 MemberRef 的签名替换为 Read 的签名，须拒绝为 3。两份变体只交给
  NovaCLR，Coexisting(42) 均须保留结果哨兵，后续同一映像的 TwoSlots(42) 仍返回 -1。

参照
  2026-12-18 使用 SDK 10.0.403、微软 .NET 10.0.14、C# 14 Release。
  参照含 7 个接口槽、33 对类目标及 33 个入口各 5 个输入，包括两个 i32 端点。
  Interfaces.dll SHA-256 为 311ccc42023be00157d0ca4f20eddfabceb29ad7cfa7a2baf4090706a5904811。
  IAlternate.dll SHA-256 为 bfe17cb2cd5063138e97f120f107a5a3bc6e8d1aa629fb40d0621c542bac1de1。
  IAgain.dll SHA-256 为 a11a6b43411d6f155abfa2cba22bb32d7bf98a6f0920cc8a80b45278862e296d。
  Counters.dll SHA-256 为 338b2e5168b4c4c5e861c256d6cfab3bcf546ff6afdd07b1b0d8b27f948255c2。
  Conflicts.dll SHA-256 为 6948ad6e4c22641db788415efddbd023cd084ab6c31e36d4b0f545c5627dedbc。
  GenericSlots.dll SHA-256 为 cec38939e1f839a7b6ed9d5d10dea9fcc496a33551819f9a8561d7f12da5e214。
  Branches.dll SHA-256 为 6c84bfb9397a105e723a91bc554296ef4e8fe57059ca25e90932bf57c0f21c05。
  InvalidConstraint.dll SHA-256 为 7d2fac54672b38f85c171ef91c08ca9455d1a83dc6a08fa5d21f67db8b97d723。

作者自检
  2026-12-18 MSVC 19.44 x64 Release /W4 /WX，在独立 Ninja 构建目录并行 2。
  初次构建遇到执行器字符串接口尚未同步、值布局常量条件警告，期间一次自动重配
  报 novaclr 重复目标。相关修改就位后显式开启 BUILD_TESTING 并重新配置。
  首版 Interfaces.dll SHA-256 为 a40fa90d38f142e82f4e84eeffc7e2ab66cd1349dd4d6cba53a391641de82a2c。
  首版 typed_interfaces 通过，NovaCLR 受限类型解释器的 13 对映射和 80 次 ABI 调用均与
  参照一致，3 个损坏输入也全部拒绝。此处仅记录本轮作者执行，未做独立接手验收。

  2026-12-18 默认接口方法扩展后复验，同版本工具链、隔离 Release 构建、并行 2。
  初次配置缺少并行补充的 shapes_test.cpp，执行器尚未同步静态初始化字段，故第一次
  仅在构建目录单独核对映射。独立链接需排除调用 ABI 的部分，保留 7 个槽、33 对映射、
  3 个结构体选择和 3 个损坏输入，均通过。源文件同步后重新构建并运行完整测试。
  typed_interfaces 通过，NovaCLR 对照 33 对映射、145 次正常入口调用、2 个结构体直接
  目标和 1 个需装箱的拒绝。另有 2 个冲突输入，每个都核对异常、捕获和后续正常调用。
  3 个损坏输入全部拒绝。该次验证仍使用装箱支持接入前的 DLL。

  2026-12-18 装箱接入前补充封闭结构体 ABI 实调，使用同版本工具链重建库和消费者。隔离构建
  typed_interfaces、typed_constrained 均通过。纯 C11 入口 14 次原地更新与微软实测
  结果一致，7 次需装箱调用均返回 5 并保持哨兵，每次拒绝后的显式实现仍正常。
  输入 42 时，隐式和显式实现分别返回 110、26，CoreCLR 的默认实现返回 302。

  2026-12-18 仅接入装箱时重建并运行 typed_interfaces 与 typed_constrained，两项通过。
  类与装箱结构体共 165 次正常调用和 4 次冲突派发，核对原地实现和默认体目标各 2 个。
  原有 3 个损坏输入以及不实现接口的接收者均拒绝。两个存在冲突的结构体也单独检查
  constrained_target 返回 5。纯 C11 入口共 14 次直接实现调用和 21 次装箱调用，结果
  全部与 CoreCLR 一致。输入 42 时默认体返回 302，两种回调分别返回 245 和 -7。

  2026-12-18 受约束冲突派发，基线 3b234c8 加工作区修改，隔离 MSVC x64 Release，串行构建。
  计划、验证和执行同步后重建两个消费者并直接运行，
  7 个接口槽、33 对映射、165 次正常调用、4 次冲突派发及原有 35 次结构体调用均通过。
  新增 Conflicts.dll 由同一 C11 消费者在原上下文执行。输入 0 的 5 个入口均返回 37。
  输入 42 和 -3 分别核对两种未捕获异常、两种同帧捕获及随后的正常接收者。输入 42 时
  两个捕获入口分别返回 143 和 245，正常入口返回 61。共 11 次返回和 4 次未捕获异常。
  ctest --test-dir <build> -j 1 -R "^(typed_interfaces|typed_constrained)$" --output-on-failure -V
  重新生成参照并串行复跑，2/2 通过，五份 DLL 的摘要见上。此轮只运行这两个模块测试。
  当时未覆盖泛型参数替换、结构体引用字段、静态抽象调用和跨模块 MethodImpl。

  2026-12-18 泛型方法内的受约束调用，基线 3b234c8 加工作区修改，隔离 MSVC x64 Release。
  初次链接遇到并行修改中的 exception_base 尚未就位，等待实现同步后重建。原生首次实调
  Independent(-2147483648) 返回状态 5，微软 .NET 10.0.14 返回 -2147483638。Separate 同时
  显式实现实例接口 IRoot 和静态抽象接口 IStatic。此前为实例槽建立映射时也会检查
  后者是否为实例槽。现按本地声明 MethodDef 选出当前槽的 MethodImpl，再检查实现。
  跨模块 MemberRef 仍拒绝，当前槽的重复、错属类和签名错误仍检查。
  cmake --build <build> --target novaclr_constrained_test novaclr_interfaces_test --parallel 1
  ctest --test-dir <build> -j 1 -R "^(typed_interfaces|typed_constrained)$" --output-on-failure -V
  两项通过，原有接口映射、正常调用、冲突和拒绝用例全部通过。泛型新增 8 个入口，
  两份 DLL 各取 int.MinValue、0、42、int.MaxValue。58 次正常返回和 6 次未捕获异常
  均与微软参照一致。输入 42 时，Catch 在原文件返回 225，冲突版本返回 325。
  另对 InvalidConstraint.dll 核对状态 5、诊断 generic type constraint failed、未改写
  结果和随后成功的 TwoSlots(42)。本轮仅作者模块自检，未覆盖泛型虚方法、结构体引用
  字段、静态抽象调用和跨模块 MethodImpl。
