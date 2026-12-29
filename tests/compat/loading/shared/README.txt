TASK-024 · 共享依赖的真实程序集对照

先用独立 .NET 10 进程生成预期行。每个参与者都是可卸载的
AssemblyLoadContext。只从指定 DLL 的字节流加载，在 Resolving 中返回另一个
上下文已经加载的 Assembly。原生进程只消费相同 DLL 和文本对照，不托管 CLR。

1. Facade 转发到 Relay，再转发到 Impl。两个提供者使用不同的 Impl，
   另一个上下文重新装入完全相同的 DLL。比较定义身份、MVID、TypeDef 行、
   嵌套类型相等性和真实 Apply 结果，防止按名称或按 MVID 合并不同加载。
2. LoopFacade 按不同请求版本导入另一个上下文的 LoopB。比较真实 Resolving
   请求、实际装入版本、定义和方法返回值。更严格的本地选版规则单独验证。
3. 借用方的 LoopA 与提供方的 LoopA 名称和版本相同，Bump 实现不同。
   本地直接调用和 LoopA.Run → 共享 LoopB.Run → 原 LoopA.Bump 分别取值。
   跨上下文边必须保留提供者的依赖闭包。卸载提供者后继续核对借用者执行
   和原始资源字节，最后卸载借用者。本组只观察显式通知和仍存活的引用。
4. 故意提供不匹配的程序集，检查拒绝、旧代状态和重新绑定。CLR 按需触发，
   NovaCLR 在加载事务中提前检查，分别观察错误类别和恢复后的结果。

观察边界

Shared.cs 在 Run 已执行后读取 ldarg.0、call 的 MemberRef，调用
Module.ResolveMethod 取得实际声明类型。另行调用 LoadFromAssemblyName 会
产生一次新的解析请求，不能用来断言原调用的处理器次数。错误对照只把
错误程序集名称引起的 FileLoadException 与本地状态 4 对应。CLR 另建借用
上下文完成成功对照，NovaCLR 在原对象上重试，并要求失败代不通知卸载。
版本差异只在 ResolverCompatible 中做差分。Exact 与 AllowHigherLoaded
首次收到错版本时均须拒绝，两个版本各验证两个策略。即使允许回调选版，
也不放宽区域性和公钥标记。借用方未登记实现所需平台程序集时拒绝整个转发链。
提供者卸载通知不代表 GC 已完成回收，测试也没有观察公开 ABI 或托管装载 API。

泛型方法与共享的转发依赖

用独立的 C# 14 项目编译调用方，直接引用 Middle 1.0 和 Leaf 1.0。另一个加载
上下文通过 Resolving 共享 Middle 1.10 或转发版本 0.9。0.9 的 MiddleGeneric
实际定义在 MiddleImpl 2.0。替换组只变更提供方的 Leaf，保留其程序集身份，
分别让 Echo 的参数表、Constrained 的约束不匹配。调用方仍持有正常的 Leaf。
在两组同名定义都存活时及提供方收到卸载通知后，分别核对原定义、共享类型
是否相等、请求次数和真实泛型调用结果。普通整数、最小值、最大值都经过
编译器发出的 MethodSpec，并转发方法实参。错误组不得落到调用方的同名方法。
验证溢出发生在 Leaf，验证错签名和错约束在编译联编图时拒绝且恢复后仍可执行。
异常类别取自独立 CLR 的实际执行。位置由同一进程从 MethodInfo 读取定义
Token 并核对编译器生成的 call 或 add.ovf 指令。这些位置用于断言 NovaCLR
的首错。没有采集 CLR 异常堆栈中的原始 IL 偏移。

独立复跑

从仓库根进入 x64 Developer PowerShell 后运行。输出与原始资料分离，改为
Debug 时另选一个新目录。两种原生配置均使用 Release 生成的 C# 14 输入。

    $out = Join-Path $env:TEMP ("nova-shared-" + [guid]::NewGuid().ToString("N"))
    $env:DOTNET_PROCESSOR_COUNT = "1"
    cmake -S tests/compat/loading -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
    cmake --build $out --target load_context_shared --parallel 1
    ctest --test-dir $out -j 1 -R "^load_context_shared(_generics)?$" --no-tests=error -V --output-on-failure

第一组比较 shared/oracle/expected.txt 中的 38 行。第二组比较
shared/generic/generic.txt 中的 9 条身份记录与 180 次调用。三种装入组合
各用卸载前后两个阶段、5 个输入及 6 个入口。每次装入只向处理器请求一次
Middle。成功返回 154 次，缺少方法和闭合约束失败各 10 次，溢出 6 次。
三类错误均保留原生输出哨兵。此组只执行闭合为 Int32 的静态泛型方法，
未验证任意类型实参或平台程序集的动态探测。

复用已有输入时，DLL 与预期文本须来自同一次生成。不同目录编译的 Impl 和
LoopA 即使程序集名称、版本和方法行为相同，MVID 也可能不同。交叉复验时
可以更换原生可执行文件，保留配套的 DLL 和预期文本。
