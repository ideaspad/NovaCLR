TASK-024 / TASK-025 · 跨程序集泛型继承的静态调用

输入

ChainCaller 编译时只引用 Contract 和 Neighbor。Contract 在派生类型上声明调用
表面，运行时替换为同名同版本的 ChainTarget。C# 14 的 MemberRef 因此保留
派生类型作为查找起点。两条继承边都跨程序集。

    ChainTarget                ChainMiddle           ChainBase
    Fixed                   →  Mid<int,uint>       →  Root<int>
    Projected<uint,int>     →  Mid<int,uint>       →  Root<int>
    Erased<T>               →  Drop<T>              →  Stable
    Restricted<T>           →  Drop<T>              →  Stable

Neighbor 另有同名 Stable.Step 和相同行号，函数值不同。GenericEntry.Neighbor
主动调用它，确保它实际存在于装载闭包。ChainTarget.Direct.Control 则验证
普通的跨程序集直接调用。每个工程都从仓库内源文件生成，不改写程序集。

微软参照

Oracle 在独立 .NET 10 进程中执行。它从 IL 的 call 读取 MemberRef 或解开
MethodSpec，检查原始父类型。对成功绑定的方法再比较 Module.ResolveMethod
给出的声明、类型行号、方法令牌和 MVID。每条路径以 17、-3、0、Int32 最小、
最大值构成五次委托调用。Middle.txt 和 Strict.txt 各记录 14 条路径及 70 次
执行结果。二者须与同一输入树下的 DLL 配套使用。

· 普通链验证固定类型、形参重排和参数擦除。Near 同签名声明优先命中 Mid。
  Drop 上的 Step(Int64) 不得挡住 Stable.Step(Int32)。Composite 经本地
  Inner<int> 和 Inner<uint> 将同一个方法实参用于构造类型及方法，分别绑定
  Root<int>.Pair<int> 和 Root<int>.Pair<uint>。
· Restricted<int> 违反引用起点的 class 约束，抛出 TypeLoadException。
  Erased<int>.RequireClass<int> 违反实际方法的约束，抛出 VerificationException。
  两者都不得因 Stable 不再携带类型参数而获得执行许可。
· Strict 替换中间层，保留 ChainMiddle 的程序集身份，收紧 Mid 和 Drop 的约束。
  CLR 只允许两个直接调用，其余都抛出 TypeLoadException。即使实参恰好是本地
  引用类型，Erased<T> 的无约束声明也不能满足变更后的 Drop<T>。
· 缺少 ChainBase 时，Neighbor 不能代替它。CLR 首次调用抛出
  FileNotFoundException，显式补载后复用同一委托成功。

原生复验

内部加载先核对缺件时的状态 4，再以完整闭包在原上下文重试。公开 ABI 先解析
ErasedStep，缺件调用返回 5 且保留哨兵，补载后复用原方法句柄。两条路径都按
正常、严格约束、重新加载正常实现的顺序各执行三组。各组使用独立上下文。
对直接 MemberRef 的开放声明检查实际类型和方法位置。Composite 的内层引用
带有调用方方法形参，通过执行和微软的实例化解析验证。

内部路径要求实际声明类非泛型，允许普通方法和闭合为 Int32 的泛型方法。
公开 ABI 可以再执行固定和重排后的标量声明。两端都应拒绝把调用方的自定义
LocalArgument 当成标量类型实参，即便继承时它被擦除且微软可以执行。
每次拒绝均须保留输出。该测试不涉及实例分派或新增公开 ABI。

每条执行路径各核对 210 次调用。内部加载器在两次普通链上各成功 20 次、
拒绝 50 次，公开 ABI 在这两次各成功 50 次、拒绝 20 次。严格链两端都应
成功 10 次、拒绝 60 次。缺件时的首次失败及 CLR 原委托重试另行核对。

额外一层调用

nested/Entry 将九个公开静态入口放到另一个映像。两端都按 Neighbor、
ChainBase、ChainMiddle、ChainTarget、ChainCaller、Entry 的顺序装入。
NestedEntry 的外层 IL 有 11 个调用 GenericEntry 的位置，复用 8 个不同的 MemberRef。
其中 Combined 依次调用 ErasedMethod、ReorderedPair、FixedEcho。其余八个
入口各调用同名方法。独立 CLR 先检查每个调用位置的目标模块、声明类型和
方法顺序，再生成 nested/expected.txt。公开 ABI 对九个入口各执行五次，
共比较 45 个结果。

CLR 从 ChainCaller 的方法体提取第一个继承调用所在方法的 MethodDef 令牌、
IL 偏移和输入 17 的结果，写入 nested/sites.txt。Combined 的首个失败位置
应在 GenericEntry.ErasedMethod，Composite 应在 GenericEntry.Inner。
其余入口在 GenericEntry 的同名方法内。诊断应指向 ChainCaller.dll。
旧库对 FixedEcho 缺件报 Entry.dll 的 0x06000001 IL_0001，实际引用在
ChainCaller.dll 的 0x06000002 IL_0001。两者 IL 偏移相同。测试从当前
输入重新读取方法令牌和位置，防止仅比较偏移而漏掉错误的方法归属。

另建三个独立的 NovaCLR 上下文，每个都对这九个入口传入 17。

· 不装入 ChainBase，先装入的 Neighbor 不得替代它。
· 仅提供同源同名的旧版 ChainBase 0.0.0.1。nested/Version 复用 Base.cs，
  CLR 核对它与 ChainMiddle 引用的 1.0.0.0 只有版本不同。错版调用的拒绝
  和补载遵循 NovaCLR 的精确身份策略。
· 装入正确的 ChainBase，以 Strict 代替 Middle，触发中间基类约束错误。

27 次调用都须返回状态 5、保留输出哨兵并命中上述程序集、方法和 IL 位置。
缺件和错版两组随后各补载正确版本，复用原方法句柄核对 18 次成功结果。

复验步骤

按上级 README.txt 配置新的独立加载器目录，再执行

    cmake --build $out --target load_context_inherited_generics --parallel 1
    ctest --test-dir $out -j 1 -R "^load_context_inherited_generics" --no-tests=error -V --output-on-failure

包含公开 ABI 和额外一层调用时，按上级说明配置仓库根工程，再执行

    cmake --build $out --target load_context_inherited_generics load_context_inherited_generics_nested --parallel 1
    ctest --test-dir $out -j 1 -R "^load_context_inherited_generics" --no-tests=error -V --output-on-failure

CTest 会补齐 loading_inherited_generics_oracle。根工程另有
load_context_inherited_generics_abi 和 load_context_inherited_generics_nested。
后者先运行 loading_inherited_generics_nested_oracle，复用上一层提供的
程序集。上级五项独立用例可单独选取正则 ^load_context_inherited(_foreign)?(_abi)?$。
