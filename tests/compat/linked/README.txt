TASK-024 · 跨程序集静态 i32 调用差分

TASK-054 原版 BCL 迁移第三阶段
  本组的内部 LoadContext 只声明 System.Runtime 平台身份。没有显式加载
  System.Private.CoreLib 或门面程序集时，不能调用已撤销原生绑定的
  Int32.Abs。仍用三个程序集的真实调用检查这一边界。两个闭包各由微软
  进程生成 13 组 Abs 与 Log2 的输入和行为，核对叶层的原始调用与令牌。
  Abs 在此内部路径预期返回 5，保留输出哨兵，定位到 LeafBoundary.Abs
  的 IL_0001。Log2 仍走已登记的平台调用，负值预期在同层 Log2 的
  IL_0001 返回 6，后续正值可恢复。两个方法均核对 MVID，防止错用另一
  闭包的令牌。原版 Abs 执行与跨程序集托管异常由 BCL 审计宿主另验。

  原 221 加 2 行仍覆盖三层内建调用、同号方法、替代映像与错误恢复。
  Builtin 现调用 int.PopCount(checked(-x))，替代映像再加 10。对
  Int32.MinValue 的溢出发生在叶层 sub.ovf，即 IL_0002。下方旧记录
  的输入摘要、Builtin 行为和结果仅对应当时的夹具。

第六阶段设计
  允许在现有联编图内交替使用外部 MethodSpec → MemberRef 与同模块
  MethodSpec → MethodDef。直接 MethodDef 在调用方自己的元数据中闭合，
  保留 MVID、程序集身份和原始令牌。外部 MemberRef 仍严格查 AssemblyRef。
  两条路径复用约束、可见性、局部量、图缓存与预算。保留 1 到 8 个 Int32
  方法泛型实参，允许 0 到 8 个值参数。新的零值参数返回仍须为 Int32。
  比较本地与跨模块交替调用、显式约束、递归、零参数、非公开方法和
  非 Int32 特化的行为。失败断言检查调用位置与结果哨兵。未扩展公开 ABI、
  声明类型的泛型实参、虚方法或其他后端。

第五阶段设计与当时的边界
  保留普通方法入口，在调用图中扩展至 1 到 8 个全为 Int32 的方法泛型实参，
  以及 1 到 8 个闭合为 Int32 的参数。由元数据层统一校验替换后每个签名槽位
  和局部变量，IR 只为经过该检查的特化方法使用原有的 Int32 寄存器。每个调用
  缓存项区分调用者的泛型参数数量，避免 !!1 在一元泛型方法中被误认为合法。
  复用图校验、原有步数及深度、初始化触发策略和解释器。用两个独立程序集
  分别消费和继续传递多个泛型实参，比较交换实参、分支与循环局部量、边界
  元数以及同名重载和约束错配。保留非泛型宿主入口、非联编路径及 ABI。

  入口为 LoadContext::invoke_i32，目标仍限公开非泛型顶层类型中带 IL 的
  public static 方法，要求零 MethodImpl 标志和精确程序集身份。只支持外部
  MethodSpec 经 MemberRef 绑定，签名上的 I4 或 !!n 必须闭合为 Int32。
  已初始化的局部量允许 I4、U4 和闭合为 Int32 的 !!n。元数据校验回调核对
  声明、约束、方法上下文、局部签名与个数，IR 保留原始 IL 和 MethodDef。
  现有联编资源限制继续生效。泛型声明类型、本地 MethodSpec、泛型目标的
  版本重定向和程序集间类型转发、AOT 与编译包仍不在此路径内。

第四阶段设计与当时的边界
  仅在含泛型解析器的 compile_linked 接受外部 MethodSpec。先根据调用方表定位
  AssemblyRef 和类型，查已绑定模块，再按实际目标完整身份、开放签名与约束
  解析。只投影非泛型公开顶层类型的 public static 泛型方法，单个泛型实参
  必须为 Int32，参数和返回值必须闭合为 Int32。允许已验证的被调方在下一层
  传递 !!0。保留调用方的 MethodSpec 和目标真实 MethodDef，不改写原始签名，
  不将开放定义标记为公开入口。所有方法仍共用解释器、步数、深度和初始化规则。
  比较两层调用的值、溢出、错签名及约束错配。另测拒绝非 Int32 闭合、直接开放
  调用、无效令牌、预算、深度、失败后恢复和同进程不同映像隔离。

  执行入口仍为 LoadContext::invoke_i32，按普通静态方法签名进入 Root 包装方法。
  闭合仅限调用图内通过外部 MemberRef 引用的 MethodSpec。目标须为有 IL 的
  一元或二元方法，MethodImpl 标志为零，各槽位只能为 I4 或闭合为 I4 的 !!0。
  暂不接受泛型声明类型、泛型局部变量、非 Int32 实参、本地 MethodSpec、
  泛型目标版本重定向或跨模块类型转发。没有新增 C ABI、AOT 或编译包入口。
  同一 MethodSpec 行在普通调用方和已闭合调用方下分别缓存。每次联编至多
  解析 256 个未缓存的泛型调用，按每次源和目标映像字节数之和累计，限 128 MiB。
  超限返回 7。此限额用于限制重复验证成本，与解释执行步数相互独立。

第三阶段设计
  继续在 InitializationPolicy::ExplicitI32 中扩展。C# [ModuleInitializer]
  产生的 <Module>..cctor 在首次真正进入该 DLL 的方法时先于类型初始化运行。
  其本模块 public static void() 辅助方法和跨 DLL 标量调用进入同一校验图，
  共用解释器的步数和深度。模块失败与类型失败分开缓存。对 BeforeFieldInit
  只在实际执行 ldsfld 时初始化，失败后仍可调用不读字段的方法。同一创建线程
  再入正在初始化的类型时复用当前字段存储，验证零值及已写入值的可见性。
  保留默认策略、非联编标量入口、编译包、泛型调用和公开 ABI 原有边界。
  以独立微软进程对照真实 C# DLL，区分托管结果和内部资源控制策略。

  触发规则以已验证方法进入为界。先检查映像自己的模块初始化状态，再检查
  声明类型。每种初始化器各有独立的成功、失败及正在运行状态。模块初始化
  辅助方法只限当前模块的公开非泛型静态 void()，由 <Module>..cctor 用
  MethodDef 直接调用。辅助方法仍可直接调用其他 DLL 的标量方法。没有开放
  一般的 void 调用、可变字段、跨模块直接 FieldRef、线程静态或多线程锁。
  递归仅限同一所有者线程的初始化调用链，外部回调重入策略不变。
  BeforeFieldInit 类型在读取自身静态字段的原始 IL 位置触发初始化。
  如果该初始化器失败，不读取该字段的方法路径仍然可以执行。

  首轮微软差分出现未捕获的 <Module> TypeInitializationException，进程退出
  3762504530。ModuleCaller.Choose 直接引用 ModuleTarget 时，首次传入零仍
  可能在 JIT 编译调用方期间激活目标模块。最终夹具将引用放入带 NoInlining
  的 Forward 方法，避免用编译器优化策略决定未执行分支的对照结果。此处只
  核对进入模块时的行为，不承诺与 JIT 的提前触发时机或全部合法时机一致。

第二阶段设计与当时的边界
  内部 LoadContext 使用显式 InitializationPolicy::ExplicitI32 开启类型初始化，
  默认保留原拒绝策略。以实际模块和 TypeDef 为范围隔离未开始、运行中、已成功、
  已失败的状态。compile_linked 发现可达的 .cctor，与普通静态方法一起验证。
  首次真正进入方法时在原解释器中执行该类型的初始化器，隐式帧也占用深度，
  每条原始 IL 计入同一预算。只接受显式 .cctor、声明类型自己的 static readonly
  int 字段和现有标量指令及方法调用。模块初始化、BeforeFieldInit、递归初始化、
  其他类型字段和普通方法写入仍拒绝。初始化器内的托管算术失败缓存首因及
  初始化器身份。预算或深度停止作为宿主中止，可从冷状态重试。
  使用三个独立 DLL 的相同 MethodDef 和 FieldDef 行号做交叉调用，比较实际
  Microsoft .NET 10 的首次与再次执行、条件分支、不相关类型恢复和失败类型。
  另测限额、跨上下文隔离、卸载及旧句柄。内部状态不表示已构造托管异常对象。

  显式构造方式为
  LoadContext context({}, VersionPolicy::Exact, InitializationPolicy::ExplicitI32)。
  进入前先校验完整可达图。只接受顶层公开的非泛型声明类型，含显式
  private static void .cctor()，其全部字段限无附加属性的私有或公开
  static readonly int，单类型最多 65536 个。ldsfld 和 stsfld 仅处理当前声明
  类型的 FieldDef，只有初始化器能写。跨程序集经已绑定的 public static i32
  方法访问，不能直接访问外部字段。模块级 .cctor 从第三阶段起按上文处理。
  失败诊断 InvocationError.token、mvid 及 il_offset 为最初出错的指令，
  initializer_token 和 initializer_mvid 指示该次最外层失败初始化器，
  cached 表示该条异常链中存在已缓存原因。初始化完成前的预算中断会清除
  该未完成类型的字段，已经完成的依赖不回滚。没有可执行的托管异常处理区、
  对象引用字段或跨线程初始化锁。单个上下文仍由创建线程独占。

设计与边界
  生成 C# 14、net10.0 的 Root.dll、Middle.dll 和 Leaf.dll。Root 通过
  AssemblyRef / MemberRef 调 Middle，再由 Middle 调 Leaf。三份 Evaluate
  均为 0x06000001，逻辑各异。Combine 在一条方法体内跨程序集调用两次。
  Builtin 经中间层调用 Leaf 的 int.PopCount。微软进程输出方法行为，原生
  进程用内部 LoadContext 重新加载相同输入。平台仅声明 System.Runtime。
  不改变 C ABI，不使用托管 VM 代替 NovaCLR 执行。未覆盖资源模块、加载
  事件、GC 协作卸载或并发卸载。前置见 ../loading/README.txt。

独立判据
  微软进程读取每条调用的目标、原始 IL 和 AssemblyRef 行号。核对固定
  形状后由每条 IL 计一次的规则推导预算与最大深度。微软 CLR 没有
  NovaCLR 的预算限制，不能把限制边界写成微软实测值。
  先比较正常值、溢出类型及恢复。再核对失败还能回溯到正确 MVID、
  MethodDef 和偏移，结果哨兵不得变化。构造同名同版本的 Leaf 变体，
  替换 Evaluate 的签名并改写 Builtin 的行为。用微软进程另跑该闭包，
  NovaCLR 则在第二上下文加载，验证错签名不能绑定、另一入口仍可用、
  原上下文结果不变、跨上下文和卸载重载后的旧资格均被拒绝。

复验
  从仓库根运行，需 .NET 10 SDK、Python 3.11+、Ninja 和 C++17 开发环境。
  python -B tests/compat/linked/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_linked
  ctest --test-dir <build> -R "^compat_linked$" --output-on-failure -V
  也可执行 python -B tests/compat/linked/verify.py --native <exe>。
  独立构建可在仓库根使用 x64 Developer PowerShell。Debug 换新目录运行。
    $out = Join-Path $env:TEMP ("nova-linked-" + [guid]::NewGuid().ToString("N"))
    $env:DOTNET_PROCESSOR_COUNT = "1"
    cmake -S tests/compat/linked -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
    cmake --build $out --parallel 1
    ctest --test-dir $out -j 1 -V --output-on-failure
  构建输出使用独立目录。首错保留命令、摘要、模块和断言，退出非零。
  复验通过后交给加载器与解释器维护者。撤回只涉及该目录与上级测试注册。

2026-12-18 作者自检
  Windows x64 MSVC 19.44.35229，Ninja Release，SDK 10.0.403，
  Microsoft .NET 10.0.14。基线 3b234c8 加未提交实现，单独检出基线不能复验。
  独立运行 --reference-only 后按上方命令构建与执行，compat_linked 1/1 通过。
  原始闭包 221 行，含 101 次溢出。替换 Leaf 后，微软捕获 MissingMethodException，
  NovaCLR 定位到 Middle.Evaluate 的 IL_0001 并返回 4。Builtin(-4) 分别返回
  4 和 14。逐一对照错误模块 MVID、方法 Token、IL 偏移及结果哨兵。
  Evaluate(4) 预算 0 至 13 分别停在下一条指令，14 步完成并返回 16。
  深度上限 1、2 在两处 call 分别拒绝，3 可通过。Combine(4,5) 预算 15
  在第二次进入 Leaf 时拒绝，23 在 Root 的 ret 前拒绝，24 返回 41。
  跨线程调用与卸载被拒绝。卸载重载后旧类型句柄失效，新入口正常。

  DLL SHA-256
  Root        34bb9e6e5890b293979f53acec29ba7f4b59abcd3188222daa6f185d96f097a4
  Middle      331e0cdb5bb81c54940d3674bce55ae746964a5c6a2df896014fb1533ad7e149
  Leaf        5a2543a80cd842bc969578f8beac38b06635f213d08d0158db49eed76801557c
  替代 Leaf   dbcabcbbb9b985c986e004b7ba5e3b5f9c03030df80e3fde484816b0332250da

2026-12-18 第二阶段作者自检
  Windows x64、MSVC 19.44.35229、SDK 10.0.403、Microsoft .NET 10.0.14。
  独立 MSVC Release 和 Debug，编译、测试并行度均为 1，各通过 compat_linked 1/1。
  额外启动独立的微软进程运行 initialization，核对三个同号初始化器的原始 IL。
  三份 .cctor 为 0x06000004，Read 为 0x06000005，Value 为 0x04000001。
  Leaf 从零开始加 17，Middle 调 Leaf.Read(5)，Root 调 Middle.Read(7)。
  对照未进入失败分支、Root 初次及重读、Middle 和 Leaf 结果依次为
  42、29、128、32、18。中层失败时，叶层 Read 的 IL_0006 抛出 OverflowException。
  前三次外层类型为 MiddleFailure，第四次为 RootFailure。二者初始化器编号
  均为 0x06000006，按 MVID 区分。微软异常链底层对象与首次原因的引用比较
  依次为 False、True、True、True，内部以首次失败位置及缓存标志对照。
  失败后独立调用恢复为 42、30。保留原始普通调用 221 行及替代实现 2 行。

  内部限额单独检查。首次 RootInit.Read 的深度上限 5 失败，6 成功。预算 8
  在 LeafInit 写字段后、IL_000D 的 ret 前停止。重试结果未重复累加。后续读取
  每次深度 1、预算 4 可完成，缓存失败可用预算 0 重现。另核对默认关闭、
  可变静态字段、递归初始化、隔离上下文和重载。损坏的字段归属、普通方法
  非法写入和非空 void ret 仅对原生验证器使用，原始 DLL 不变。

  扩充夹具后的 Release DLL SHA-256
  Root        451746fd9c921fb636510371da0068d689f778984b87bb2e6ab01639dccc6471
  Middle      5c5c798ca1afd18282f9ee763c8e156197244ca26d6834c489276d06a006d769
  Leaf        32bfb9b6c2814be16b487dbf3b1257bb962900df044b5cbcf3262429ad99d07b
  替代 Leaf   b06e34e59635f4179f196e484faf5ccb67fdb6d954ce493916db66b94ebb3f55

2026-12-18 第三阶段作者自检
  Windows x64、MSVC 19.44.35229、SDK 10.0.403、Microsoft .NET 10.0.14。
  独立 Release 和 Debug，编译与 CTest 并行度 1，均通过 compat_linked 1/1。
  新增三组共 16 行。直接递归及两个类型互相初始化得到 67、13、13。
  BeforeFieldInit 返回 13、23、26。延迟失败在字段访问时报告，失败前后不读字段
  的分支均返回 11。模块初始化成功时两种声明类型返回 10、4、14，失败变体
  的三次调用均指向 <Module>，底层 OverflowException 重用依次 False、True、True。
  未进入目标模块的路径及已经完成的叶层类型仍可用，返回 42、18。
  独立限额检查确认模块先于类型触发，深度 6 拒绝、7 成功，卸载清除失败状态。
  非联编标量编译仍拒绝静态读，篡改的非 void 模块辅助调用在执行前拒绝。

  第三阶段 Release DLL SHA-256
  Leaf         90efffb354fff6c8a867010ae7194634313da00ff74c6138abdacdc7f9eb28c7
  ModuleCaller 25d475ee0648def0b45dca648f545f6ff9d6396340a600ae74d3b26543cfd4d1
  ModuleTarget 64610222e1a0f9755832f6fa6b6b9c7b70dfe662bd55dd08e7cc8990ab69ebc9
  失败变体     4001bd552e8362f900508a44103dd3069a2ed0063d9fe2e5443ce8016624fd14

2026-12-18 第四阶段作者自检
  Windows x64、MSVC 19.44.35229、SDK 10.0.403、Microsoft .NET 10.0.14。
  使用上方独立构建步骤，Release 和 Debug 的 compat_linked 各 1/1 通过。
  每次用不同微软进程运行两个闭包，随后在一个原生进程中保持两个加载上下文
  同时存活。每个闭包 13 组输入，对照 Echo、Constrained、Pick、Sum 和 Repeated
  共 65 行。Root 传入 int，中层继续传递 !!0，Leaf 计算结果。每组闭包各有
  两次 checked 加法溢出，在 LeafGeneric.Sum 的 IL_0002 返回 6。
  替代 Leaf 的同名重载参数不符，13 次 MissingMethodException 对应状态 4。
  替代 Leaf 把 struct 约束改为 class，13 次 VerificationException 对应状态 5。
  两种失败均在中层方法的 IL_0001 定位，原始上下文重新调用仍成功。
  每个闭包另有一行静态初始化对照。打开 ExplicitI32 后，GenericState 的
  .cctor 跨模块调用 Pick<int>，Read<int> 再调用 Sum<T>，先后得到 42 和 0。
  默认初始化策略拒绝该类型，未打开初始化策略的方法仍可执行。

  内部限额测试用 Echo(42) 验证深度 2 或预算 7 返回 7，深度 3 且预算 8
  得到 42。直接解析开放方法、非联编模式、string 泛型实参及三元调用均拒绝。
  只对原生副本改写调用令牌，分别验证空 RID、直接调用开放 MethodDef 的失败。
  原生失败均检查结果哨兵。微软异常仅用于对照类别，尚未构造托管异常对象。

  第四阶段 Release DLL SHA-256
  Root        76e5ac3e6390d914f1bfb22397daf5c3bf51f412b747ee1f29124a87c8bc5595
  Middle      8a0eb7efa9ac95c9dc4da47edf6cb54912e10254ffcbfde279263053eaa2e4bf
  Leaf        01baa23440ea3d31cf0de0ec640d8d67732d0080fdea7d11f310bed1f34060dc
  替代 Leaf   1a4973e4e953794f268856a0f52b3e560bfbb7daf52b4a667d62cec831620284

2026-12-18 第五阶段作者自检
  Windows x64、MSVC 19.44.35229、SDK 10.0.403、Microsoft .NET 10.0.14。
  先运行 --reference-only，再按上方独立构建命令以并行度 1 分别构建
  Release 和 Debug，compat_linked 各通过 1/1。原有普通调用、初始化及
  第四阶段对照保留。两个闭包各新增 13 组输入、6 种调用，共 78 加 78 行。

  Rotate 的中间层倒序传递两个方法泛型实参，Leaf 在循环中交换变量。
  微软反射独立确认其局部签名包含 !!1 且启用 InitLocals。Last 验证倒序
  传递八个泛型实参和八个值。第四阶段拒绝的三元 Three 现已进入正例。
  替代 Leaf 把 Pair 的第二个约束从 struct 换为 class，13 次抛出
  VerificationException，对应 NovaCLR 状态 5。First 的第二个参数由 !!1
  改为 !!0，虽然两者闭合后同为 Int32，仍因开放签名不同而无法绑定。
  加上 PairCached 内 ForwardTwo 依赖的 Echo 缺失，共 26 次
  MissingMethodException，对应状态 4。检查中间层 MVID、Token 和 IL 偏移。

  内部边界拒绝非 Int32 的第二个实参、九个泛型实参或九个值参数。另在原生
  副本中把 !!1 局部量改成 int[]，于中间层 Rotate 的 IL_0004 拒绝并返回 5。
  将二元泛型方法中已使用的 Echo<!!1> 令牌复用于一元泛型方法，必须在后者
  IL_0001 返回 3。两种情况均未改变输出哨兵。

  第五阶段 Release DLL SHA-256
  Root        6f6b504ad25075b6ae396f6829c313788c0f0943b4bb07e0bc21d81c282a4b5d
  Middle      480e0cd4dd61f21576c27f1b0281ed765f66b7cab8ac8bc913dc4e46441f2f85
  Leaf        89b0cb713d9eba613fb431c21de2f5affbf07c56bb302872edc5c7a8799de0d7
  替代 Leaf   1ebbdc604a9765717360e107a82f4b279cc38bd03cb7684272837aee0c0c9624

2026-12-18 第六阶段作者自检
  Windows x64、MSVC 19.44.35229、SDK 10.0.403、Microsoft .NET 10.0.14。
  先以新增测试复现原执行器在 MiddleGeneric.LocalSwap 的 IL_0002
  返回 5，首行 .NET 返回 -2147483648。按上方独立 Release 命令以
  并行度 1 构建，compat_linked 通过 1/1。未复验 Debug 或其他目标。

  保留原 65 加 65 行及两个闭包各 78 行。各新增 13 组输入、3 种调用，
  合入 multiple.txt 后每个闭包 117 行。LocalSwap 经两次跨 DLL 调用
  和一次同模块 MethodDef 闭合，验证约束和参数重排。SeedSum 在栈中已有值
  时调用无值参数的泛型方法。Recurse 在 Root 递归后再经 Middle 调 Leaf。
  InvalidLocal 和 InvalidType 是内部投影范围的负例，在中间层 IL_0001
  返回 5，分别拒绝 internal 辅助方法和 string 特化。两者是有效 C#，
  不能把该拒绝视为等价于微软运行时。

  追加递归深度检查后增量复跑通过 1/1。Recurse(7, 0) 在深度 2 时
  拒绝 Root 的 Countdown 递归调用，深度 10 时在 Middle 的 Pick
  IL_0002 拒绝进入 Leaf。两者均为状态 7，保留哨兵和首错模块身份。
  同一上下文调至深度 11 后返回 0，与微软末行相符。

  第六阶段 Release DLL SHA-256
  Root        be7d22bf8abeb546964fcebdb61c96c849f447ea50711614fda5b2026124927b
  Middle      8aa1cab1fc038a6a84824bda990000f70c646c34b99185c22d8cea5abcb9dea6
  Leaf        89b0cb713d9eba613fb431c21de2f5affbf07c56bb302872edc5c7a8799de0d7
  替代 Leaf   1ebbdc604a9765717360e107a82f4b279cc38bd03cb7684272837aee0c0c9624

2026-12-26 TASK-054 夹具作者自检与隔离删减
  Windows x64、MSVC 19.44.35229、SDK 10.0.403、Microsoft .NET 10.0.14。
  原夹具配第二阶段二进制通过。更新夹具后 --reference-only 通过。
  在同一隔离副本按上方独立构建命令复验，保留第二阶段映射时，首个
  Abs(Int32.MinValue) 在 0x0600001A 的 IL_0001 返回 6，触发预期的
  状态 5 断言失败。在该副本的 src/ir/intrinsic.h 中只移除 Int32.Abs
  映射后，Release 与 Debug 的 compat_linked 各通过 1/1。此实验只验证
  撤销该映射后的内部平台边界。全库联编及原版 IL 执行以专项复验为准。

  仍有 221 加 2 行，原始闭包含 101 次溢出。Builtin(-4) 分别为 1 和 11。
  两套闭包共增加 26 行 Log2，其中 10 行参数越界，16 行正常。另 26 行
  Abs 在绑定时拒绝，各闭包再以零步预算复核一次，输出哨兵均保持原值。
  同一隔离目录的删减前后 C# 输入摘要一致。换源目录后应重新采集摘要。

  隔离副本 Release DLL SHA-256
  Root        1f8fbc9d4745ade4609a83cfb71a42115a193fa39a06209cf7248978130737fa
  Middle      957139267204be7292029e7fcd8465adf80c5fc220df53662f75e1668be07ea0
  Leaf        2318204fac402c2604b671c33563375fe34bfda4daf8bcb51babf67242e9af24
  替代 Leaf   95a4a37eacdf9a6947c240f4db4590951bef235f63409423597b7296826be0e8
