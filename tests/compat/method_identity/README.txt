TASK-025 跨程序集方法选择与反射身份

设计和判定

使用 C# 14 编译两个具有同名嵌套类型的独立程序集、一个提供重载的程序集、
一个调用方和几组替换依赖。所有依赖均为独立编译的真实程序集，调用方只
编译一次。单独的 .NET 10 进程用 Module.ResolveMethod 取得调用点的目标。
NovaCLR 用只读元数据解析相同调用点。逐行比较调用方 MethodDef、IL 偏移、
原始 Token 和目标程序集、MVID、TypeDef、MethodDef。对于普通直连的构造
类型或泛型方法，再比较类型和方法实参顺序，核对约束失败。

正常组须区分参数宽度、符号、数组形状、值和引用、函数指针、同名不同
程序集以及同一定义的多个闭合实例。重排组修改声明顺序，目标 Token 应随
之变化，调用位置不变。转发组通过独立外观程序集把方法移到新模块。替换
签名组保留合法映像和同名方法，已消失的重载不得改绑到另外一个重载。仍
匹配的方法可继续绑定。仅收紧方法约束时，开放声明仍可匹配，闭合失败。
所有情况都检查真实调用指令位置。该组针对元数据绑定，未执行调用方方法
体，不证明 C ABI 能接收这些参数或执行目标。

映像与上下文的独立反例

Oracle.cs 使用 MetadataBuilder 新建两份同名、同版本、同长度且同 MVID 的
Api.dll。两个位置的重载顺序相反。各自的 .NET 10 加载上下文和 NovaCLR 直接
绑定必须分别选中 0x06000001 和 0x06000002。登记第一份后，后续查询允许
相同字节的独立副本，拒绝第二份作为已登记目标或来源。错误后重新读取第一份
必须保持原来的定义。普通 add 只保留内容摘要和已解码的索引，不借用宿主输入。
PeView 在不可变映像生命周期内只建立一次摘要，已解析映像可提供同一所有者
的内容摘要。加载代次另由上下文隔离，两个上下文的类型不凭内容摘要判等。

给定显式目录时默认要求解析签名中引用的类型。仅为对比签名，调用方可以
显式允许未登记的外部符号按完整 AssemblyRef 与类型路径比较。已登记同名
程序集的歧义、错误版本或转发失败不能由此放宽。声明类型始终要求解析。
同 MVID 夹具还包含 System.Private.CoreLib 的完整公钥引用和 System.Runtime 的
公钥标记引用。检查前者转换为与真实 CoreLib 相同的标记身份，后者保持原值。

第三个程序集的只读视图

需要读取实际类型声明或泛型约束时，使用当前目录的模块序号调用 open。
普通 add 未持有元数据视图，查询它或越界序号返回 4。显式登记有两种。

* add_view(pe, tables) 在调用时复制临时输入，基于自己的映像重建只读视图。
  单个目录内所有快照原始字节总计不超过 64 MiB，可在构造时传入更低上限。
  错配视图返回 3。超出预算返回 7，不占用序号或消耗预算。复制目录共享
  不可变快照且继承已用额度。测试覆盖达到限额、失败后重试及源输入销毁。
* add_view(module, image) 由注册表传入持有 pe 和 tables 的共享模块，映像在
  模块有效期内必须保持不变。该形式不复制整组 DLL，不额外计入快照预算。
  空或不持有所有者的别名返回 3。open 的引用在目录追加时稳定，按值复制的
  视图可保留模块所有者，不可跨注册表代次执行。测试在释放源模块、目录及
  最后一份复制视图后核对方法身份和所有者回收。

同一目标模块内的继承查找

最初在隔离副本中将 Service.Apply(int) 移到基类，派生类保留 Apply(uint)。
同一 Caller.dll 的 Instance 在 IL_0002 调用。微软 .NET 10.0.14 的
Module.ResolveMethod 找到基类声明，NovaCLR 只查原类型，返回 4。正式组在
reordered 和 forwarded 两组保留此情形，另在祖父类声明相同签名。应选择
最近匹配的 MiddleService，不能把两个层级视为歧义。changed 仍保留原来的
静态与实例不匹配。缺少重载时，外部平台基类不参与本模块查找，状态仍为 4。
在显式加载上下文中可以复用同一不可变映像的 MethodSignatureReader。
与 MethodTypeResolver 一起传入时只复用签名索引。共享、隔离和重新共享
依赖时必须分别查得成功、4、成功，不能在签名索引中保留上次解析结论。

MethodBinding.referenced_type 表示引用起点在目标模块的 TypeDef。
declaring_type 和 method_token 表示实际声明。仅当两种类型不同，才用
declaring_arguments 保存从原类型到声明类型的有序实参表达式。命名类型
属于目标模块，!n 指原类型变量，!!n 仍指方法变量。继承组验证
Owner<T> 经 Adapter<T, string> 到 OwnerRoot<string, T, T[]>，对 Echo 和
两个 Mix 重载逐一核对。双视图入口 resolve_method_identity 只在选定的
目标 PE 内继承查找。目标自身仍可经外观程序集转发确定。

主表之外，Oracle 和原生程序分别检查 InheritedSites 的四个真实调用位置。

* Create 在替代类型上找不到构造器。即使基类有同签名构造器也必须拒绝。
* Guard 的开放方法归 MiddleService。闭合 int 时 .NET 抛
  VerificationException，NovaCLR 返回 5。不能继续选用祖父类的宽松约束。
* Fixed 丢弃派生类的 string 实参，声明类型为 ConstantBase<int>。
* VectorCall 将 !0 代入数组元素，声明类型为 VectorBase<int[]>。

另由 MetadataBuilder 生成 hierarchy/Api.dll。微软参照在 65 个类组成
的继承链上仍能定位 Layer1.Apply。NovaCLR 每次最多检查 64 个类，超限在
第 64 个类的 Extends 处返回 7。单独副本跳过一个中间类后成功，另两份
副本分别制造继承环和同层重复声明，要求返回 3 和 4 并核对文件偏移。
最后重新绑定成功副本。沿路径累计最多投影 4096 个节点和 4096 个数组
维度，投影树限 64 层。损坏副本只用于原生检查，不交给微软运行时执行。

已登记模块之间的继承查找

显式入口 resolve_method_hierarchy 允许沿类的基类边跨 PE 查找普通调用
约定的方法，包括泛型类和泛型方法。目录形式要求调用方与起始类型的
映像逐字节匹配登记记录，额外声明模块还须由 add_view 登记。加载上下文
通过 MethodHierarchyResolver 按当前模块解释 AssemblyRef，在同一代已绑定
依赖中读取签名。两种入口均
不隐式加载。未加载的平台叶节点可以终止查找，缺失依赖不能当作已匹配。
沿途每个模块及 TypeDef 行号保存在 hierarchy，包含起点和实际声明类型。
referenced_module 与 referenced_type 标识起点，declaring_module、
declaring_type、method_token 和 target_mvid 标识实际声明。所有模块序号
仅在本次目录或加载代次中有意义。调用方仍须另行核对可见性、约束、静态
初始化和方法体。此处只验证声明定位，不验证虚槽分派或执行结果。

在 normal 组额外读取 neighbors/Api.dll 与 neighbors/Outside.dll。
微软参照和 NovaCLR 分别检查原 Caller.dll 中的真实调用位置。

* Instance 请求 Apply(int)。两个 PE 中 Wire.Service 均为 TypeDef 第 2 行，
  各自的 Apply 均为 MethodDef 第 1 行。Api 中的 Apply(uint) 签名不同，
  实际声明应为 Outside 中的 Apply(int)。
* 两个 Wire.Api+Methods 均为 TypeDef 第 4 行。Select 的同号参数 TypeRef
  指向不同程序集。LeftItem 应选 Outside 的方法第 3 行，RightItem 应选
  Api 的方法第 2 行。即使基类有同签名构造器，Create 也必须查找失败。

原生检查另将相同的 Left.dll 字节作为两个独立加载代次，保持签名索引
不变。父类依赖从共享改为隔离再恢复时，LeftItem 依次成功、返回 4、
成功，隔离期间 Instance 仍可定位。缺少读取器或解析回调返回 3。缺件、
仅有索引、重复登记、起点同 MVID 但内容改变和缺少泛型重载均返回 4。
继承环、以接口或密封类为基类的损坏副本返回 3，另核对错误偏移。
恢复原视图后再次定位成功。这些额外断言均独立于 140 行
主表计数，任一失败会使复验失败。

三份 PE 之间的泛型继承查找

显式接口另保留每层的实参。base_arguments[i] 是 hierarchy[i] 到
hierarchy[i+1] 的原始 TypeSpec 实参，类型令牌和 !n 都属于第 i 层。
非泛型边对应一个空向量。declaring_arguments 将实际声明的类型实参
投影到原引用类型的 !n，方法变量 !!n 仍在独立作用域。declaring_origins
按所有投影树的先序遍历，从 0 开始对每个节点计数，为带有类型令牌
的节点记录序号、令牌和所属模块。调用方可用原始边逐层检查约束，
包括最终声明不再使用的实参。

Projection.cs 按依赖顺序编译为 projections 下的 Outside.dll、Relay.dll
和 Api.dll。原 Caller.dll 仍按 normal/Api.dll 编译。微软参照检查十个
真实调用位置的最终模块、方法行号和整个闭合实参列表，另有一个缺少
重载的调用位置。NovaCLR 对同一批位置核对开放声明、继承路径、
原始实参、投影和每个命名节点来源。
本组的 L 和 R 都为 Coincident.Frame+Item，分别定义在 Left 和 Right。
Relay 对 L 的 TypeRef 与 Api 对 R 的 TypeRef 行号相同。

* Owner<T> 经 Adapter<T, R> 到 Root<L, R, T, T[]>。ClosedInt、ClosedText
  都落在 Outside 的第 1 个方法，TypeFirst 和 MethodFirst 依次落在第 2、
  3 个方法。三层的 TypeDef 行号均为 2。
* Api+Methods 经 Choices<R, Holder<R>> 到
  Choice<L, R, L[], R[], Holder<R>>。LeftItem、RightItem、GenericArray、
  LeftArray、RightArray、RightHolder 依次落在 Outside 的第 5 至 10 个方法。
  LeftHolder 在微软参照中抛 MissingMethodException，NovaCLR 返回 4。
  投影中带有命名令牌的节点序号为 0、1、3、5、7、8，来源依次为
  Relay、Api、Relay、Api、Api、Api。最后两个节点分别是 Api 中的 Holder
  类型定义和指向 Right 中 Item 的类型引用。

中间模块缺件或只有索引时返回 4。仅隔离 Relay 对 Left 的依赖后，
LeftItem 与 LeftArray 均返回 4，RightArray 仍能找到。恢复共享后
LeftArray 再次匹配。另在独立损坏副本中将 Adapter 的 !1 改为 !2，
即使最终声明有四个参数也必须在 Relay 的实参偏移返回 3。以上断言
同样独立于 140 行主表，未将闭合反射结果当作方法体执行证据。

复验

在启用 NOVACLR_COMPAT_TESTS 的 x64 开发环境中，从仓库根执行以下命令。
$b 指向已配置的 Ninja Release 目录，$out 是尚未创建的独立取证目录。

    cmake --build $b --target method_identity_test --parallel 1
    ctest --test-dir $b -R "^managed_method_identity$" --no-tests=error --output-on-failure
    python -B tests/compat/method_identity/verify.py --native "$b/tests/compat/method_identity/method_identity_test.exe" --out "$out"

四组各产生 35 个位置，共 140 项。10 项应报告缺少重载，另有 1 项约束
失败。独立目录保留 *.clr 与 *.nova 对照、构建输入及两份同 MVID 的映像。
出现首个差异会返回非零退出码并保留目录。

原生与 Wasm32 共用一份参照

在上述环境中安装 Node，准备 .NET packs 下 10.0.14 的 Emscripten 3.1.56
Sdk、Cache 和 Python 三个 win-x64 工具目录。$packs 指向包含三个包的目录，
可用保留原目录结构的私有副本。Node 通过 NODERAWFS 访问本机文件，
只在可信的本地源码和输入上运行。当前命令不会下载工具或目标平台的类库。

    $packs = Join-Path $env:ProgramFiles 'dotnet/packs'
    $both = Join-Path $env:TEMP ('method-identity-' + [guid]::NewGuid().ToString('N'))
    python -B tests/compat/method_identity/verify.py --native "$b/tests/compat/method_identity/method_identity_test.exe" --packs "$packs" --out "$both"
    if ($LASTEXITCODE) { throw 'Method identity comparison failed' }

--packs 复用 tests/compat/typed_sdk/wasm.py 的 Toolchain，在新目录中编译
元数据组件和同一份 method_identity_test.cpp。可省略 --native 只核验 Node。
并传两个参数时，脚本只构建一次托管夹具并生成一次反射结果。例如 normal.clr
是微软参照，normal.nova 是原生结果，normal.wasm.nova 是 Node 结果。
Windows 与 Node 的换行符可能不同。每个后端都要逐行匹配四组输入，
任一失败均返回非零。保留目录还包含 JS 和 Wasm 模块。

Wasm32 读取宿主的 System.Runtime.dll 与 System.Private.CoreLib.dll 元数据，
只用于转发和公钥标记核对。此项不执行这些类库中的方法，也不验证浏览器、
Wasm32 目标类库或完整跨程序集调用帧。

2026-12-26 Windows x64 隔离复验使用 .NET SDK 10.0.403、微软 .NET 10.0.14、
MSVC 19.44 Release、Emscripten 3.1.56 和 Node v26.13.0。同模块继承阶段有
11 个被测 DLL。跨 PE 继承阶段新增 neighbors/Api.dll 与 neighbors/Outside.dll，
共 13 个被测 DLL，另计参照程序 Oracle.dll。两个阶段的联合复验中，
原生与 Node 各匹配 140 个位置，跨 PE 的额外断言独立通过。

跨 PE 阶段另一次原生复验的 13 个被测 DLL 摘要相同，Oracle.dll 的摘要不同。
将后一次的全部 14 个 DLL 交给同一 Wasm 模块后，四组输出仍与两份微软参照、
原生 Debug 和 Release 的结果逐行一致。

三份 PE 的泛型继承阶段新增 projections 下的三个 DLL，共 16 个被测 DLL，
另计 Oracle.dll。相同环境下，MSVC Debug、Release 和 Wasm32 各匹配四组
共 140 个位置。normal 组额外核对上述 10 个命中和 1 个缺失重载，独立计数。
两次隔离构建的 16 个被测 DLL 摘要一致，Oracle.dll 摘要不同。用另一轮的
全部 17 个 DLL 重跑同一 Wasm 模块，四组结果仍与两轮微软和原生输出一致。

加入泛型继承夹具后，Node 最初在四组都报告 function signature mismatch。
启用 -sSTACK_OVERFLOW_CHECK=2 后可在 record 中定位到 64 KiB 栈溢出。
测试用 Module 现将多份元数据表布局分配在堆上。脚本保留栈检查和默认
栈大小。隔离对照中将栈缩到 48 KiB，四组也通过。此结果只适用于该夹具。

独立反例在副本中把 Projection.cs 的 Choices<R, Holder<R>> 改为
Choices<R, Holder<L>>，重新构建后仅替换 projections/Api.dll。运行原版
测试程序的 normal 组，原生 Release 和 Node 仍各输出与参照一致的 35 行，
但都因 incorrect projected name origin 退出 1。还原 DLL 后均退出 0。
核验须检查进程退出码，以覆盖主表之外的断言。
