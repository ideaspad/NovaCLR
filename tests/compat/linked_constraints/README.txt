TASK-025 跨程序集泛型实参与约束

先读 tests/compat/constraints/README.txt 的第五轮，再检查本目录的调用点。
本组只检查元数据绑定。在调用方定义的类、值类型和嵌套实参进入目标约束时，
相同的 TypeDef 行号与全名不能混淆两个模块。两个 C# 项目通过 extern alias
同时声明同名接口和泛型基类，实际编译调用独立类库。使用 .NET 10 反射读取
调用方原始 call Token，代入声明类型和方法两组实参，在目标上复核构造类型
及方法的约束。逐项保留两侧 MVID、目标定义 Token 及实参的有序树。失败例
通过反射施加不满足约束的实参，不修改 DLL。每次拒绝后需复验已知合法绑定。

close_linked_method_spec 返回的 origin 属于调用方。目标的程序集身份、MVID、
declaring_type 和 method_token 属于目标模块。任一命名实参来自调用方本地定义，
或框架类型在目标库中没有对应的 TypeRef 时，arguments_from_source 为 true。
两组实参均保留调用方的 Token，包括指向目标类型的 TypeRef。其他实例沿用
目标作用域。validate_linked_i32 对含调用方命名
实参的闭合返回 5 并保留输出哨兵。使用同一调用方分别搭配原目标和替换了
部分约束的同名程序集。每组用直接映像和带程序集目录的绑定各核验一次。

接口继承与嵌套实参

Projection<T>.Lift<U> 在同一个 MethodSpec 上交叉代入 6 个 T、10 个 U。
目标要求 U 实现目标库的 ICallback<Base<T>>。调用方接口 IRelay<T> 经
ILayer<T> 继承该接口，Outer<T>.Inner<U> 只将第二个形参传给 IRelay。
分别替换外层 ICallback 或内层 Base 为调用方的同名类型，均应拒绝。
60 组中 8 组匹配。每次拒绝都用该调用点最近一次成功的实参重新绑定，
并复核两棵实参树与来源。另有两个固定调用点。替换目标库将 Layer
要求的 Base<int> 改为 Base<string>，Layer 应拒绝，Lift 仍匹配。

跨库比较器与集合接口

Collections 的七处调用分别要求目标 Native 的 IComparer、IEqualityComparer、
ISet、IReadOnlySet、ICollection，以及目标 Base<int> 的 IReadOnlyCollection
和 IEnumerable。每处传入 24 个候选。候选包括目标库中的泛型基类与接口，
以及通过它们继承框架接口的调用方类型。两侧各有同名同编号的 Native 和
Base<T>。只有目标库的 Base<int> 能经逆变满足比较器对目标 Native 的要求。
两种集合接口自身不变，只有可枚举及只读集合视图能对引用元素做协变。
168 组中应匹配 21 组，另外 147 组需在类型可赋值性检查处拒绝。

仅在直接映像或未绑定相应框架作用域的离线目录中，精确匹配 .NET 10
标准程序集身份后复用这些接口的规则。上下文绑定仍要求显式依赖。
verify.py 从参照进程取得本次 CoreLib 与同目录 System.Runtime.dll，
在每个调用点取一组已匹配输入。只登记框架索引时必须返回 4 且保留
错误偏移，再提供 CoreLib 可读视图后必须匹配同一目标和实参树。
七次拒绝和七次复验复用已有输入，不增加差分样本总数。

字典与键值对的嵌套转换

Maps 的九个调用点各使用 18 个候选。外层接口 ISource<out T> 定义在目标库。
实参从调用方接口继承或直接使用目标库的接口，内层分别是 IDictionary<K,V>、
IReadOnlyDictionary<K,V> 或序列。这里需要判断内层接口可否转换，不能依赖
编译器将字典的父接口直接列为外层类型的实现。

两种字典的键和值均不变。可写字典提供 ICollection<KeyValuePair<K,V>>，
只读字典提供 IReadOnlyCollection<KeyValuePair<K,V>>。两者都提供键值对序列
和非泛型枚举视图。即使序列接口协变，其键值对元素也是值类型，两个实参必须
按顺序和所属模块分别相同。反例包括同名 Native、互换键和值、以基类替换
值类型参数、把可写视图当只读视图，以及调用方另一个命名空间的 IDictionary。
九个位置应分别匹配 2、2、2、2、5、17、1、1、2 项，共 34 项，拒绝 128 项。
另复用九个匹配输入检查仅登记框架索引时的拒绝和添加可读视图后的恢复。

外部嵌套类型与泛型实例

nested.txt 使用本次参照运行时的 System.Runtime.dll 和 CoreLib 可读视图。
Nested<T>.Bind<U> 的外部调用是 Require<T>.Bind<U>，其中 U 受 T 约束。
九个实参包括 Environment 下的两个枚举、泛型及非泛型 ConfiguredTaskAwaitable
下同名的 ConfiguredTaskAwaiter，以及目标库 Envelope<T>.Payload<U> 的
两种闭合。分别将调用方和目标库的同名 Native 放入内层泛型。参照用各模块
自己的 ResolveType 定位 TypeRef，再用 ResolveMethod 和 MakeGenericMethod
检验闭合。两层变量交叉代入 81 组，9 组匹配，72 组拒绝。每次拒绝后，
对同一 MethodSpec 重放最近匹配的实参。

另有四个固定调用点，直接将这些嵌套类型写入 TypeSpec 和 MethodSpec。
五个位置共 85 组，13 组匹配，其中 6 组保留调用方作用域。仅登记框架索引
时五个位置都须返回状态 4 和非零偏移，添加 CoreLib 视图后须恢复。
嵌套 TypeRef 通过外层 TypeRef 才能找到 AssemblyRef。目标库特意只引用
泛型外层的 ConfiguredTaskAwaiter，另一同名类型须保留在调用方。
组内比较目标声明、两个模块的 MVID、两组实参树和每个命名节点的 Token。

跨上下文与转发

先把 ScopeClient 编译到声明版 Bridge 与 Target。运行参照时只向提供方的
可回收上下文装入转发版 Bridge 和 Target。调用方上下文总是共享 Bridge，
其 Target 依次使用提供方的定义、从相同字节独立加载的定义、再共享原定义。
两份 Target 的程序集名、MVID、TypeDef 序号与类型全名都一致。转发目标
Policy 和 Gate<T> 的泛型约束要求同一绑定的 Target。外部类、继承自外部类
的调用方类型、构造泛型、泛型声明类型、双实参环境和纯整数各有一个调用点。
反射独立核验原始调用点和闭合声明。原生对照把实际选定的依赖边传给
MethodTypeResolver，同时验证 AssemblyCatalog 能通过转发定位正确方法。
单独缺转发程序集、缺实际定义、给旧目录传入更改约束的同名同版本程序集、
在同一目录登记两份完全相同的定义时应拒绝。
这些对照只验证元数据层，实际装载、公开 ABI 和方法体执行分别由其他组验证。

复验

配置开启 NOVACLR_COMPAT_TESTS 的构建目录后，从仓库根执行以下命令。

    cmake --build $b --target linked_constraints_test
    ctest --test-dir $b -R '^managed_linked_constraints$' --no-tests=error --output-on-failure

保留 DLL、.NET 的三组反射输出和转发逐行对照时，另选不存在的输出目录。
以下路径适用于 Ninja 单配置生成器，其他生成器按实际目录提供可执行文件路径。

    python -B tests/compat/linked_constraints/verify.py --native "$b/tests/compat/linked_constraints/linked_constraints_test.exe" --out "$b/constraint-evidence"

原约束 2,348 例包括 203 个匹配和 2,145 个拒绝。匹配中有 163 个保留调用方
实参作用域。替换组 14 例包括 9 个匹配和 5 个拒绝。每个拒绝后重放一次
合法绑定。直接映像和目录分别核对这两组相同输入。转发组的 18 个调用点
按轮次应分别匹配 6、1、6 个，分离时仅 Primitive 匹配。另有 24 个目录拒绝
只核验 NovaCLR 的绑定策略。输出中列出 SDK、运行时和原始输入摘要。
原生检查程序按调用方法的实际 IL 校验原始 Token，并按方法与两组有序实参去重。
脚本只在独立副本中替换一行，分别检查重复输入、未知方法和错误调用 Token，
要求即使总数和成功数不变也能拒绝。这三项用于检验测试程序，不计作运行时用例。
验证不符时脚本返回非零，并输出保留目录。先检查原始调用点和期望类型身份，
不要用待测程序的输出修正反射结果。
