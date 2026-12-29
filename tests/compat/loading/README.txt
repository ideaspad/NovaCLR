TASK-024 加载上下文

跨库闭合 MethodSpec 查询

从根工程按 DEVELOPMENT.md 的兼容配置构建后，使用

    ctest --test-dir $out -R "^loading_methodspec$" --no-tests=error -V --output-on-failure

要求 Windows x64、SDK 10.0.403 与 Microsoft.NETCore.App 10.0.14。输入取自
methodspec/Oracle.cs，使用两种方法次序编译同名调用方，分别由 .NET 在真实
调用后报告反射结果。NovaCLR 对照调用位置的 MethodSpec、转发后的 TypeDef、
MethodDef、定义模块 MVID、开放签名和实参，另测缺件、同号 Token、外来句柄、
未提供调用者实参、旧代拒绝与重载。保留构建目录中 methodspec-* 下的结果。

describe_member 除下文第九阶段的 MemberRef 外，还接收来源模块中引用外部
公开静态方法、无需调用者泛型上下文的闭合 MethodSpec。返回的 signature 仍是
开放定义签名，instantiation 另带实际声明的 TypeHandle、声明和方法实参树。
树中节点的 Token 只对原始模块有效。按声明树再方法树的前序遍历，每遇到
非零 type_token 依次从 named_types 取其解析后的 TypeHandle。跨代检查使用
same_type，不能仅比较 MVID 与 Token。这里只提供绑定，不能推断 NovaCLR
已执行 Array.Empty<T> 的方法体，invoke_i32 的投影也没有放宽。

第九阶段设计

在显式依赖回调中返回 Resolution{ResolutionDecision::Share, {}, handle}，指向
同一所有者线程上另一个已加载上下文的程序集。其余接口仍拒绝外来句柄。
新上下文按原有策略核验该直接依赖的版本、名称、区域性、公钥与标志。
该程序集已有的依赖、转发及静态初始化状态沿提供方的闭包解析。借入的传递
依赖不占用接收方的简单名，也不接受接收方的替代。平台叶节点需已被接收方
显式允许。仍在完整检查成功后一次发布。回调中给出的卫星程序集只接收字节，
已借入的资源随其定义读取，禁止借用方附加或替换提供方的卫星包。

对本地定义和显式借入的定义，逐一检查 ExportedType 声明的外层类型及嵌套
类型。若外层类型存在但某个声明的嵌套类型缺失，加载阶段返回 4。尚未解析的
显式外部平台身份不提供类型目录。见 nested/README.txt 的独立查找与回滚对照。
describe_member 接受来源模块的完整 MemberRef 令牌，返回定义类型位置、
MethodDef、属性及开放签名字节的副本。调用双方的具名类型沿各自的实际
AssemblyRef 边解析。封闭 TypeSpec 父项可定位本地或外部 TypeDef。查找允许
无 IL 的声明，不接受 MethodSpec。查询本身不会初始化类型或执行方法。约束、
可见性和方法体等调用条件由执行路径另行验证。

定义按实际加载实例与 TypeDef 行区分。用 same_type 比较分别由两个上下文
验证过的句柄。重新装载相同字节也产生不同身份。每代持有可达模块的所有权，
闭包中的相互引用只保存索引。卸载通知后原上下文的句柄立即失效。其他上下文
已发布的依赖边保留原定义至最后一个使用者卸载。错误线程或重入返回 8，过期句柄或
矛盾的回调载荷返回 2，依赖缺失或身份不符返回 4。用独立的可回收 .NET 10
上下文核对类型身份、转发和调用，另测拒绝路径、闭包回滚及卸载顺序。

共享来源的装载代必须持续有效到借用方发布。候选闭包逐次记录 Share 的来源代
及请求的 AssemblyRef 位置。后续解析回调可能卸载或销毁先前的提供方，因此
发布前按借用顺序复核全部来源。任何一代已经失效，返回 2 并指向首个失效
请求，即使提供方已用相同字节重载。失败代不触发卸载通知，借用方可在原对象
重试。见 ../member_scopes/README.txt。发布后不再依赖提供方的句柄。

每次显式借用时按实际模块实例去重，在候选代扣除当时已加载的普通模块与卫星
包数、输入字节、引用行数、资源项数及保存的引用和转发名称字节。与本地输入
共用 1024 个模块、64 MiB 输入、65536 行引用、65536 项资源及 64 MiB 绑定
名称限制。已装载卫星的 AssemblyRef 也须满足借用方的完整平台身份清单。
定义方以后追加的卫星由定义方计费，借用者读取时仍核验本代平台授权。
resource、get_resource 区域回退和 resolve_satellite 已加载命中都要求同样的
授权，缺少身份返回 4。借出方仍活动时可以用其依赖句柄再次提供某个模块。
借入的定义含已登记的初始化器时，借入方也须启用 ExplicitI32。

外部 MethodSpec 使用来源模块的绑定边选定目标，允许经显式共享或转发命中
另一模块，版本选择遵循当前代的 VersionPolicy。随后分别验证完整声明和闭合
约束。此处的 invoke_i32 限定方法泛型实参为 1 到 8 个 Int32，声明类型必须是
顶层、公开且非泛型。方法参数、返回和局部变量都必须符合受检标量投影。
其他类型的签名读取与调用帧应另按 TASK-025、TASK-026 复验。

LoadEvents::on_enter 的参数为观察者指针、当前 MethodDef Token 和从 1 开始
的实际帧深度。回调须遵守 noexcept，令牌只在所属模块内有效。执行期间该
上下文及共享同一闭包中任一模块的重入执行均返回 8。借用方正在执行时允许
独立的提供方卸载。此处验证受检 Int32 联编帧和共享初始化状态的寿命，未验证
通用托管对象回收、其他线程取得执行权或托管 AssemblyLoadContext 事件桥。

第八阶段设计

用独立可回收的 .NET 10 上下文在第一次解析缺件时依次放弃和返回真实映像，
观察相同版本、较高版本、较低版本、名称不匹配、简单名大小写差异，以及
转发程序集和实际调用方先后请求同一依赖时的缓存行为。比较处理器调用次序、
所请求的完整身份、命中定义的 MVID 和真实执行结果。保留严格默认模式和
第七阶段的仅预载兼容模式。新策略仅放宽已核对的本地绑定行为，禁止隐式
平台探测、用回调替换已有映像、绕过区域性或公钥校验。

LoadContext(events, VersionPolicy::ResolverCompatible) 对首次缺失的同名本地
依赖接受处理器选定的版本，既可高于请求，也可低于请求。记录原请求的完整
身份到实际模块的映射，保留真实版本、MVID 和方法体。后续相同身份的引用可
直接复用，包括从类型转发到方法调用。不同版本请求重新对照实际定义，已装入
版本不足时重新触发处理器。不能用返回的新 DLL 替换已占用的简单名。版本
映射不跨代，既有句柄与卸载规则不变。

新模式下简单名按 ASCII 字母不区分大小写，处理器收到原始拼写。类型名、成员名、
签名及非 ASCII 字节未放宽。显式平台身份、区域性、公钥或标记以及标志仍由原有
精确匹配检查。此模式提供受控的本地映射，未实现运行时探测、托管事件订阅、
跨上下文返回已有程序集、替换已加载的同名模块或完整全球化比较。

第七阶段设计

保留默认的严格身份匹配。新增显式选择的版本绑定策略，用独立的 .NET 10
AssemblyLoadContext 先装入 LoopB，再装入引用它的 LoopA，在首次调用时记录
实际绑定的程序集完整名称、MVID、结果及 Resolving 顺序。以 AssemblyRef 和
Assembly 表四个无符号版本分量分别对照，覆盖数值大小与字符串排序相反的情况。
只有通过对照的已绑定本地依赖才允许版本差异。保留名称、区域性、公钥、
标志、外部平台与卫星包检查，禁止用回调替换上下文中的同名模块。

LoadContext(events, VersionPolicy::AllowHigherLoaded) 对本次闭包内已登记的模块
启用该行为。显式输入先全部登记，因此输入列表顺序不影响已登记状态。通过回调
首次提供的映像必须严格匹配，后续依赖可复用它。装载时以四段数值比较版本，
仅替换引用身份中用于查找的版本，再由 AssemblyCatalog 核验其余字段。保留
原始映像、AssemblyRef、实际模块身份及 MVID。MemberRef 和类型转发共用已绑定
的模块，按目录中的实际类型检查。额外保存的升级身份和转发名称合计限制为
64 MiB。版本不足时按登记顺序通知 resolving，全部放弃或试图替换旧版本均
拒绝该次装载。VersionPolicy::Exact 是默认行为，已有同名模块时直接检查精确
身份，不为版本冲突触发回调。未实现默认上下文探测、路径加载或动态替换版本。

微软规则与事件顺序
https://learn.microsoft.com/dotnet/core/dependency-loading/understanding-assemblyloadcontext
https://learn.microsoft.com/dotnet/core/dependency-loading/loading-managed

第六阶段设计

在独立意大利语卫星包加入标准 ResourceWriter 写入的 Decimal、TimeSpan、
DateTime 和 Stream。Decimal 按 decimal.GetBits 顺序保留三个整数和标志，
不转成浮点。TimeSpan 用有符号 ticks，DateTime 返回 ticks 和 UTC 标志。
只接收 Unspecified 与 Utc，本地日期依赖时区，明确拒绝。Stream 返回独立
字节副本并与普通字节数组区分。独立 .NET 10 ResourceManager 取值输出位模式、
日期种类和全部流字节，核对解析回调引入的资源集并验证损坏值。

第五阶段设计

LoadEvents 在构造上下文时固定。先登记调用方显式提供的模块，从根以广度优先和
AssemblyRef RID 顺序遍历依赖。仅对可达的缺失简单名依次通知 resolving 处理器。请求携带
请求方完整定义身份、目标引用身份和 RID。Decline 尝试下一个处理器，Reject 立即
终止，Supply 只接受 DLL 字节，使用与显式输入相同的解析、预算和身份复核。
新模块加入同一个待检查队列，最后统一验证可达性及类型转发。任一步失败均不
发布本代句柄。禁止回调覆盖已绑定的版本、外部平台声明或从路径隐式查找。

显式 unload 每个成功加载代依次通知一次 unloading，处理器失败仍释放本代。
创建线程以外及回调期间访问同一上下文返回 8。没有成功装载的上下文、重复卸载
和析构均不触发通知。使用独立的 .NET 10 可回收 AssemblyLoadContext 记录多个
Resolving 订阅者的顺序、首次成功后的短路、全部放弃的失败与 Unloading 次数。
CLR 可延迟到首次调用才解析，内部上下文在加载阶段完成闭包。比较事件顺序与
调用结果，分别断言严格版本、拒绝重入、回滚等 NovaCLR 策略。
处理器的请求引用仅在回调内有效。内部接口持有处理器对象，调用方需保证引用
捕获的对象在调用期间仍然有效。处理器异常映射为 6，分配失败为 7。显式拒绝、
所有处理器均放弃或提供的完整身份不符为 4，提供空字节序列为 3。
本代已发布后，显式 unload 会通知全部观察者，即使某一观察者抛出异常，
仍使旧句柄失效。回调自身对外部对象的写入不会随候选闭包回滚。

resolve_satellite(assembly, culture) 复用同一控制链，按区域显式请求卫星程序集。
以 RID 0 及期望定义身份区分卫星请求，检查所属程序集、版本、文化与资源限制
后才将其加入本代。比较 Assembly.GetSatelliteAssembly 的解析过程、重复访问、
资源结果与缺失路径。已成功装载的区域不再通知，失败不扣减本代预算。
预装和回调补载共用一个按 Culture 查找的目录。resolve_satellite 和 get_resource
匹配卫星清单的区域标签时忽略 ASCII 字母大小写。仅大小写不同的两个包报 4。
回调仅可提供所请求的主程序集的卫星包，即使同一上下文中还装有另一个合法主程序集。
区域的比较规则不改变版本策略。卫星包的公钥、标志与所属程序集始终严格核验。
默认 Exact 要求简单名和版本完全匹配。AllowHigherLoaded 还允许已提供的同名包版本
高于主程序集，但首次回调仍要求精确匹配。ResolverCompatible 按 ASCII 忽略简单名
大小写，预装时依然要求版本不低于主程序集，只有显式回调才允许选较低版本。
请求仍使用主程序集原始名称和版本。缓存按实际定义与区域隔离，卸载重装后重新请求。
resource 和 get_resource 均只查询已提供的资源，不会调用宿主处理器。

第四阶段设计

resource() 仍精确读取 ManifestResource 字节。独立的 get_resource() 按
ResourceManager 的资源基名和区分大小写的 UTF-16 键查找标准 ResourceWriter v2 文件。
每一级先精确匹配完整清单文件名。未命中时只在该模块内再查一次，忽略 ASCII
字母的大小写，其他字节逐一比较。唯一候选可以使用，多个候选报 4 且停止回退。
这条规则不改变程序集身份、原始资源名或 UTF-16 键的比较，也不覆盖完整的 Unicode
区域性比较。没有精确命中时的查找最多扫描已受数量限制的当前模块资源条目。
先查具体区域的卫星包，再查父区域的卫星包，最后查主程序集。卫星包或键缺失、
空对象均继续查父级，空字符串和空数组是已命中的值。中性资源集不存在时报告 4，
中性集存在但没有所求键时返回空 optional。遇到损坏的资源表不回退。
对照真实 .NET 10 ResourceWriter 写入的文件和 ResourceManager.GetObject 返回值。
不反序列化自定义对象，不调用宿主路径或外部 VM 完成运行库查找。

接口为 get_resource(assembly, base_name, key, culture)。例如 base_name 为 Messages、
culture 为 fr-CA 时，依次查找 fr-CA 包的 Messages.fr-CA.resources、fr 包的
Messages.fr.resources、主程序集的 Messages.resources。culture 省略时从中性集开始。
语言代码接受两至三个 ASCII 字母，可以加四字母文字代码和二字母或三位数字区域。
区域后可接至多四个 BCP 47 变体，每个限五至八个 ASCII 字母数字，或数字开头的
四个 ASCII 字母数字。按输入顺序转为大写，忽略大小写后重复的变体返回状态 5。
缺失卫星包、键或遇到空对象时，从右向左逐段移除变体。以 sl-SI-rozaj-biske-1994
为例，先查 sl-SI-ROZAJ-BISKE-1994，再查 sl-SI-ROZAJ-BISKE、sl-SI-ROZAJ、
sl-SI、sl 和中性集。无区域的变体仍不支持，不校验子标签注册表。

语言代码、区域或最后一个变体后可以有一个 Unicode 区域设置扩展。只带语言代码和
扩展时，先查完整包，再查主程序集。例如 sr-u-nu-latn 不经过 sr 包。日历 ca 和数字系统
nu 两个关键字单独出现或任意顺序组合，每个最多一次。日历值限一或两个类型子标签，
数字系统值限一个，每段三至八位 ASCII 字母数字。扩展部分规范成小写并保留输入顺序。
例如 fr-CA-u-ca-gregory-nu-latn 与 fr-CA-u-nu-latn-ca-gregory 对应不同的卫星包。
先查含完整扩展的卫星包，回退时同时移除扩展和它前面的一个子标签。例如
fr-CA-u-nu-latn 直接回退到 fr，sl-SI-ROZAJ-BISKE-1994-u-ca-gregory 回退到
sl-SI-ROZAJ-BISKE。zh-CN-u-nu-hanidec 直接回退到 zh。sr-Cyrl-RS-u-ca-gregory-nu-latn
先查完整包，再查 sr-Cyrl、sr 和中性集，跳过单独的日历包与 sr-Cyrl-RS。
文字代码后无区域时的扩展、排序规则和其他关键字仍不支持。装载器不解释日历和数字系统的值。
原始字节查询仍精确匹配，不应用这一回退规则。
还原大小写后按分段回退，zh-CN 和 zh-SG 先查 zh-Hans，zh-HK、zh-TW 和 zh-MO
先查 zh-Hant。尚未接入全量 CultureInfo 数据、NeutralResourcesLanguageAttribute、
区域别名和自定义回退策略。键名按 UTF-16 码元精确比较，不忽略大小写。

resource_reader.h 按需验证 v2 表头、名称哈希及顺序、偏移、重复名称和条目边界，
只解码实际选中的值。未命中的数据负载不单独反序列化。返回独立值，字符串是
UTF-8，另支持 bool、char16_t、有符号及无符号 8/16/32/64 位整数、float、
double、字节数组及第六阶段补充的值类型。不支持用户类型、扩展读取器或 v1。
该查询每次重读索引，不缓存结果。单个资源集最多 65536 个键，
超限报 7。损坏表或选中的负载报 3，偏移指向所属 DLL 内对应资源字节。
不支持的文件版本、读取器、用户类型表或选中的类型报 5。

第三阶段设计与边界

根可达性按显式 AssemblyRef 边迭代遍历，允许已访问模块再次出现。类型转发
另按 ExportedType 的名字逐项验证，互相转发同一类型必须拒绝，不依赖递归深度。
以微软 .NET 10 独立运行两个真实 DLL，A.Run → B.Run → A.Bump，比较返回值。
资源只读取调用方提供的 CLI ManifestResource 原始字节。检查整个资源目录、
每项长度前缀、重复名称和区间。显式提供的资源卫星包要求属于当前上下文中的
中性主程序集，按所选策略检查名称和四段版本，核验公钥及标志。原始字节按清单写入的区域性查找。
用 Assembly.GetSatelliteAssembly 和 GetManifestResourceStream 对比正常样本。
不隐式探测文件系统，不把未声明的父区域或中性资源当作命中。

load(images, platform, satellites) 的第三个参数可省略。传入资源专用 DLL
字节，文件名不参与匹配。资源包只允许模块本身的 TypeDef，不能定义字段、
方法或导出类型，AssemblyRef 仅允许显式平台身份。资源归属按
主程序集简单名 + .resources 及清单中的 Culture 定位，同一区域只能提供一次。
resource(assembly, name, culture) 返回独立副本。省略 culture 读取指定模块。
按区分大小写的名字读取嵌入内容，内部目录接受 Public 和 Private 资源，
不实现托管访问控制。返回字节可在上下文卸载后继续持有。
原始字节接口中的区域性仍是精确字符串键，不采用 get_resource 的父区域查找。

闭包和所有权

至第八阶段，每个 LoadContext 只接收调用方或其回调提供的一组 DLL 字节和允许的外部平台
AssemblyRef 完整身份。首个 DLL 是根，其余必须在根依赖闭包内。按 TASK-003
解析、复制和持有映像，按 TASK-017 的身份与类型目录绑定全部 AssemblyRef。
同一绑定表只允许一个完全同名的普通程序集。默认精确匹配，版本兼容需显式启用第七阶段策略。
外部平台项只证明调用方声明了依赖，必须精确匹配且不能与本地模块同名。
平台项不生成模块句柄，不能当作已加载的实现。

先在私有候选中验证全部输入与依赖。缺项、歧义、版本不符、类型转发环和不可达输入均
以 4 拒绝。顶层类型直接转发至显式外部身份时不要求提供定义。转发至本地模块
时要求整条链能在目录内落到定义。成功后一次发布，卸载时清空目录与
映像。模块及类型句柄只弱引用本次装载状态，跨上下文、已卸载或重载后的旧
句柄以 2 拒绝。独立上下文可并发使用，单个上下文由同一个所有者串行调用。
内部 C++ 接口按值返回结果，ParseError 记录失败。未注册 ABI、托管
AssemblyLoadContext API、托管解析回调或与活动托管帧和 GC 协作的卸载。

验收复用 TASK-017 中两个转发级别和嵌套类型的真实 .NET 10 DLL，
再独立编译另一份同身份、不同 MVID 与类型表的 C# 14 实现。同进程隔离加载，
核对各自的最终实现、MVID 与行号。复验错版本、外部依赖不符、环、缺件、重复
输入、旧句柄、失败后重新装载和独立并行上下文。

从仓库根使用 x64 Developer PowerShell、Ninja、.NET 10 SDK 执行

    $out = Join-Path $env:TEMP ("nova-loading-" + [guid]::NewGuid().ToString("N"))
    $env:DOTNET_PROCESSOR_COUNT = "1"
    cmake -S tests/compat/loading -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
    cmake --build $out --parallel 1
    ctest --test-dir $out -j 1 -V --output-on-failure

Debug 换新目录重跑。assembly_oracle 按 tests/compat/assemblies/Program.cs
生成 Facade、Relay、Impl 和错误程序集，loading_alternative 编译另一份
Impl.dll，loading_resources 编译运行 Resources.cs，在 resources/fixtures 生成
循环引用、嵌入资源、卫星程序集、损坏控制样本及独立参考值 expected.txt、keys.txt
和 events.txt、typed.txt、versions.txt、supplies.txt。events.txt 按处理器调用顺序记录程序集完整
显示名称和运行结果。typed.txt 记录意大利语卫星包中十个对象的类型与值。
versions.txt 包含已加载版本、请求版本、实际模块的完整名称、MVID 和调用结果，
或两个处理器的请求和最终异常名。负例以内部状态 4 对应 CLR 的 FileNotFoundException，
没有构造托管异常对象。supplies.txt 核对第一次提供映像、同名缓存及不同调用方的
再次请求，记录首次和后续处理器的实际请求身份、调用结果与异常分类。名称不符
对应微软运行时的 FileLoadException，全部处理器放弃对应 FileNotFoundException。
两者在内部均作为绑定失败状态 4 处理。
keys.txt 按区域、UTF-16LE 键十六进制、值类型与有效载荷列出，浮点数按原始位比较。
当前对照包括 58 种区域输入各 23 个键，以 .NET 10 的 ResourceManager.GetObject
为准。含扩展的 25 种输入覆盖扩展包精确命中、缺包、缺键和空对象回退。
sr-Cyrl、sr-Cyrl-RS、单日历包中的 Parent 依次为 101、102、103，用于区分回退路径。
另用内部解析回调核对关键字顺序不符时返回 4、未发布错误卫星包和重试后的精确命中。
重复关键字或缺值等不支持的输入返回 5，且不触发回调。
另由 Resources.cs 在两个同时存活的可回收 AssemblyLoadContext 中用流装入同名主程序集
与同名卫星包。packs.txt 记录 90 行 ResourceManager.GetString 结果，列为上下文、
基名、区域标签、键、结果。- 表示未命中，ambiguous 表示清单名存在大小写不同的
两个候选，微软组抛 MissingManifestResourceException，本地组要求状态 4。
load_context_test 在两个 LoadContext 交替核对父级选择、文件名唯一命中、精确名优先、
键大小写和歧义拒绝。另测原始名称严格匹配、跨上下文句柄拒绝、卸载一侧后另一侧仍可读。
async-satellites.txt 记录 35 行微软对照。两个 AssemblyLoadContext 在异步读取字节后，
分别预装卫星包和通过 Resolving 补载。清单用 sR-cYrL，查询使用 sr-Cyrl 和区域变体。
核对一次解析通知、两次原始流长度、32 项父级回退和键值结果。NovaCLR 侧仅由宿主
在工作线程读字节，所属线程串行装载和解析，没有引入托管异步调度或后台发布。
另测大小写重复、回调误供同上下文另一程序集的包、版本错误及失败后重新装载。
satellite-bindings.txt 比较 24 行加载边界结果。微软侧在主程序集写入并反射核对
NeutralResourcesLanguage("fr", Satellite)。在 12 个独立上下文中，对不变区域调用
ResourceManager.GetString，每次 ReleaseAllResources 后重复，比较两次结果和
Resolving 累计次数。覆盖普通与混合大小写、低中高三个版本、预装和回调补载。
NovaCLR 仅显式重放微软侧选出的 fr 请求，不解读该属性，也不执行 ResourceManager。
预装低版本时微软侧允许先装载，查询时报告缺失。NovaCLR 在提交前拒绝不匹配的包，
去掉该包后重试，显式解析连续两次均缺失。两侧的拒绝阶段仍不同。
load_context_test 读取上述输入。输入和日志保留在 $out。
根工程把 src/vm/loading/load_context.cpp 加入 novaclr，在
NOVACLR_COMPAT_TESTS 下先加入 tests/compat/assemblies 再加入 tests/compat/loading。
根工程可用以下命令复跑共享、生命周期、并发隔离、转发、继承及对应输入。

    $cases = "^(load_context_|loading_|assembly_|compat_linked$)"
    ctest --test-dir $out -R $cases --no-tests=error -j 1 --output-on-failure

独立加载构建只包含内部组件。根工程另有 load_context_abi_isolation 验证公开
ABI 的双进程和上下文换代，load_context_member_scopes 核对成员声明作用域和
发布前的共享来源失效，load_context_registry_resources 核对显式装载映像的资源。
Windows x64 下另有 loading_exitcode_binding 解析固定的 .NET 10.0.14 BCL
调用点。loading_registered_identity 核对宿主登记的程序集身份，另用
loading_registered_streams 核对先登记后流装载的复用、冲突与恢复。
流装载与卸载后保活见 ../stream_contexts/README.txt 和
../loaded_resources/README.txt。后者另有 load_context_resource_lifetime
对照资源读取器、缓冲流、二进制和文本包装器的释放行为。

加载器沿已登记的继承链查找声明。先按 inherited/README.txt 对照同映像与
跨映像的普通继承，再按 inherited/generics/README.txt 核对固定、替换、
重排和舍弃实参。独立加载器可以验证内部调用和按策略拒绝。根工程还会验证
公开 C11 宿主以及多一层普通程序集转发的路径。
复验时使用 ctest -N 核对所选测试与生成器，再检查每个实际执行记录。

输入上限为 1024 个本地模块、1024 个外部身份、64 MiB DLL 字节、65536 个
依赖引用和 65536 个资源条目，均包含卫星包，超过时返回 7。
活动上下文重复装载返回 8。仅登记完整身份的平台依赖可以满足引用。
对这类依赖调用 dependency 返回 5。第九阶段加入的显式共享会保留实际映像，
借用方可通过本代句柄定位其中的类型。

2026-12-18 首阶段作者 Release 自检输入（扩充 Alternative.cs 之前）

Windows x64，MSVC 19.44.35229，SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
System.Reflection.Metadata 独立检查了两个 Impl 1.2.3.4 的行号与标识。
以下是当次构建摘要，替代实现编译目录可能改变 MVID 与文件哈希。

oracle/fixtures/Impl.dll       Outer RID 2  Inner RID 3
MVID 0fb298b3-f1d9-c33b-1fb3-f36042a991e0
SHA256 7BE9ED1E03F83DEA952C37A791A097142DD4C1D694DEA8BC179168EC15108278
alternative/out/Impl.dll       Outer RID 3  Inner RID 4
MVID 777300e7-46cc-4810-a922-88ae6deaec4c
SHA256 37C5D7D92C7F42A11DD684A1B0DB1AE9D72E6D92C3D18383009BA40652BA8BB7

第二阶段设计与当时的边界

在创建线程上从 TypeHandle、名称与 ABI 签名选择入口。MemberRef 经已有内建
绑定或当前目录解析，跨 DLL 候选要求签名字节完全相同。入口和所有可达方法
都要求顶层 public 类型、public static、无泛型、返回和参数仅 i32。对模块和
声明类型的 .cctor 保守拒绝，避免绕过未执行的初始化，包括本地 MethodDef 中转。
先构造并检查整张可达 IR，再调用同一个解释器共享预算与深度。失败保持结果
哨兵，InvocationError 用 MVID、Token 和 IL 偏移区分不同 DLL 中相同的 Token。
跨线程访问返回 8，不发布托管执行 API。独立跨 DLL 用例见 tests/compat/linked。

第五阶段的内部联编仍从普通静态 i32 方法进入。调用图可通过外部 MethodSpec 绑定
具有 1 到 8 个 Int32 方法泛型实参的静态方法，验证局部量后交给现有解释器。
当时仅接受精确的程序集身份。初始化策略、调用点缓存、错误和独立差分见
tests/compat/linked/README.txt 的第五阶段。现行共享与选版规则见上面的第九阶段。

按上面相同命令重新生成输入。load_context_test 增加同 DLL 的调用链，测试
Apply(5) 返回 16，Indirect(5) 因中转声明类型需要初始化而拒绝 5，检查所属
MVID、失败哨兵、跨线程访问和卸载后调用。辅助类的加入会改变前述行号和 MVID。
每次调用都重新编译可达 IR。预算默认 1000000 步，调用深度上限为 64。
第二阶段当时不支持嵌套声明类型的跨模块调用、非公开辅助方法或存在模块级 .cctor 的模块。

2026-12-18 第二阶段同环境作者复跑，独立构建的 Debug 和 Release 均 3/3 通过。
首轮 MSVC /WX 报告线程标识初始化的 C4244，显式使用 uint8_t 后重编通过。
Release 的 alternative/out/Impl.dll 为 Outer RID 3、Inner RID 5，
MVID 44887ea5-ef8f-41b8-9f22-3fb7da7118a1，
SHA256 833C658972B82D2CBA613063CB08CEC2949AEEE8340C49E718726903FBD069C1。
该阶段的 3/3 仅验证转发定位后的本模块调用。三模块方法链的差分结果
需另看 linked 测试。

2026-12-18 第三阶段作者自检（加入第四阶段资源集之前）

同工具链独立目录 Debug 和 Release 均 4/4 通过。LoopA.Run 输入
-3、0、17、2147483647，.NET 10.0.14 与 NovaCLR 同为 -4、2、36、0。
LoopA、LoopB、fr 和 de 四组 Text 的原始字节一致，含零字节和中文。
四组 Empty 均返回零长度。名称大小写不符、未提供的 fr-CA、重复名称、
卫星包归属与版本错误、重复区域、断开的引用链及类型转发环返回 4。
越界偏移、损坏的长度和重叠区间返回 3，外链资源与含代码的卫星包返回 5。
旧句柄及跨上下文查找返回 2，错误线程返回 8。拒绝路径是 NovaCLR
内部契约测试，未将损坏样本传给微软运行时。Release 输入 SHA-256 如下。

LoopA.dll F3DF84509F208F75B934AA7E1FC5090E9F8906AAADD059773E7CB69F9540711B
LoopB.dll 2A147F5C935C7E8D81D98A87DBEDD0306DEEB6E6A4D21F97539A61E3C8B89872
fr/LoopA.resources.dll 77B5F8A7F5140285A2645D1BC2602523522029753920363817CFD8F27316CB0C
de/LoopA.resources.dll B6D4600BC2478F32D7BA6B39E2536173ABB8EA6182E79BA2588F907198A331BA

2026-12-18 第四阶段作者自检

Windows x64、MSVC 19.44、SDK 10.0.403、.NET 10.0.14。延用上面独立构建目录，
DOTNET_PROCESSOR_COUNT=2，编译并行度 2。Debug、Release 各 4/4 通过。
13 种区域输入 × 23 个键的 299 个结果逐项一致，保留上轮 4 个循环调用结果
和 4 组原始字节核对。fr-CA 的空字符串保留，Nullable 经过空对象回退到
中性集的 from-main。zh-CN 与 zh-TW 的 Title 分别取 zh-Hans、zh-Hant。
哈希同为 5862122 的 B- 和 CL 分别返回 100 和 200。负例覆盖损坏的表头、
哈希、偏移、奇数字节键、截断数据、数量超限、损坏父级、缺集、未知类型、
非法区域性、卸载后访问及错误后再查。负例按内部状态码断言。

两种配置下以下 SHA-256 一致。ResourceTypeCode 和 ResourceReader 的编码定义
按 dotnet/runtime v10.0.14 的 src/libraries/System.Private.CoreLib/src/System/Resources
目录核对。预期值由独立进程的 ResourceManager.GetObject 产生。

LoopA.dll CC4A7B7ABA5295E6B3A6A5B9C5A9EF10E63C2B0A43957141DDAABFD333B91A1E
fr/LoopA.resources.dll FE1F08A3EE8BAFCF17A183DCE4E948E8A060A154DF7BE2A315BDC985EDB5AF00
de/LoopA.resources.dll B790C0F62A350F7E5E83B3F6F779EBD32E41B6C0ACAF47EC198F4B19763C9E73
fr-CA/LoopA.resources.dll 5AF84B849F0675A13074498DED292F11AFA771F4BF2ED3F4C3281B9A06E41C55
zh-Hans/LoopA.resources.dll 92DED69C5C1AED34C33DD8FEE2906A82E4871D7AC1476E083A0889E4017A6E6E
zh-Hant/LoopA.resources.dll 9CDE41AEC435D8440DA1DC71CC852F23D95431F97893451A432DC1888AD1F46F
messages.bin 70C8BA9C6197D841CEA688BC0F255DB8DE7716462EFA8E84AFA5CA5BECFDFA03
keys.txt 35FA24AB006366B2A8F8F97E006E1D11EDFB7EF56173AAF11AC64F8B81D79114

2026-12-18 第五、六阶段作者自检

Windows x64，MSVC 19.44.35229，CMake 4.5.1，Ninja 1.13.2，SDK 10.0.403，
Microsoft.NETCore.App 10.0.14。独立目录 Debug 和 Release 各 4/4 通过。
旧独立目录第一次增量运行返回 0xc0000409，日志显示只重编运行库，未重编
受 LoadContext 布局变化影响的测试。ninja -t deps 报告测试对象没有任何头依赖。
换干净目录全量成功，独立 MSVC/Ninja 配置同步加上相关模块的显式头依赖。
在生成后执行以下命令应能看到 load_context.h 和 resource_reader.h。

    ninja -C $out -t query CMakeFiles/load_context_test.dir/load_context_test.cpp.obj

从内存流加载真实 DLL 的四组对照输出共 22 行，逐行一致。LoopB 由第二个
处理器提供后，两次 Run 返回 6 和 8。全部放弃则报告缺件。预载 LoopB 时无
解析事件。法语卫星包重复请求只解析一次，西班牙语包缺失。三个成功上下文
各调用两次 Unload，只通知一次。微软运行时对缺件在首次调用时失败，
仍有 CLR 上下文可卸载，未将该次卸载计入对照。NovaCLR 在闭包建立时拒绝
该代并单独断言不通知。无效回调结果、错误版本、公钥或文化、回调抛错、
不可达输入、转发环、卸载观察者抛错及同一上下文重入按内部策略断言。

意大利语卫星包的 10 个结果与 ResourceManager 一致，包括 Decimal 的带符号
零、28 位缩放、最大值，TimeSpan 两端，最小日期、最大 UTC 日期及单 tick
精度，空与非空流。另测非法缩放或保留位、超范围日期、本地日期、流长度
及未知类型码。上轮 299 项查找和 8 项循环调用与资源对照保留。
两种配置输出以下 SHA-256。

events.txt EB29F33F5CFA819F643E9D302D60F886D5AC8D1645B35D2433719B4547A0B92F
typed.txt 3D968316FC1139DDD7DC3D405079D9D5A031F577630E9BB29A12BAE30A89B8BC
it/LoopA.resources.dll 422F7AC4461E376F948EFD6F49B8529E1297CFC41B7C2B513C7E94821AE8783B
WrongPeerVersion.dll EBC04596EC4D7BC57FB75F45C742C7D66C0DF2963C22FDA737F3CF8EE4C68DAE

2026-12-18 第七阶段作者自检

Windows x64，MSVC 19.44.35229，.NET 10.0.14。独立 Release 和 Debug 各 4/4 通过。
微软从流预载实际程序集，十组共 28 行。四段分别提高、版本相等及类型转发
六组命中预载实现，没有解析事件，Run(9) 返回 20。四组版本不足均依次触发
first、second 后报 FileNotFoundException。NovaCLR 逐行核对身份、MVID、
事件、执行结果及错误分类。包括已装入 1.10.0.0 响应 1.2.9.9 及逆向拒绝，
经 LoopFacade 转发的 1.0.0.2 请求落在 LoopB 1.0.0.10。错误后可重新装载。
默认严格模式在全部九组版本不符输入中拒绝。另测不等公钥标记、区域性、
外部身份、首次供给高版本及回调企图替换低版本。后者按内部约束独立断言。
未对签名程序集、缺省版本段、跨上下文返回现有程序集或默认探测路径做差分。
Release 输入 SHA-256 如下。

versions.txt 53D0DB1A50185902C05051E32DA2B0EB65D796B26224C6069DE68BC1EFC49406
forward/LoopFacade.dll DAA6EF8437B6A850D4548B2E5FB9DEF315D1594D60B89768A5445E423E92C55C
forward/LoopB.dll F4FA9F1A4F6417F1CC29E0565745563B14C0BEA376AD8453E55364248A994EAD
low-minor/LoopA.dll F10036838603645E24F983530BA2C9C142B37CC606A30953A4B0A87990FDA10F

2026-12-18 第八阶段作者自检

Windows x64，MSVC 19.44.35229，.NET 10.0.14，独立 Release 和 Debug 各 4/4 通过。
MSVC、CTest 和托管生成器均限制并行度 1。十五个场景共 62 行，复验相同版本、
四个版本分量分别更高或更低的首次供给、错误简单名、简单名大小写不同的
首次供给与预载命中，以及三个共享依赖的场景。

首次请求 LoopB 2.0.0.0，第二个处理器返回 1.9.9.9，真实 .NET 及 NovaCLR
两次 Run 均返回 20 和 22。由 LoopFacade 先请求相同完整身份时，LoopA 复用
该选择，不再通知处理器。另一个场景先由转发请求 1.0.0.2 取得 1.0.0.10，
再由 LoopA 请求 2.0.0.0，通知三个处理器后失败。对照比较事件及最终结果，
内部上下文会在加载阶段验证所有可达引用，失败时不发布任何模块，因此不承诺
过程中的执行时机与 CLR 一致。内部负例另测首次提供的区域性、公钥标记不符，
卸载后清除映射、旧句柄失效和重新请求。保留上轮 28 行已装入版本对照。

Release 输入 SHA-256 如下。

supplies.txt E0DBA6ED16866B528722EE6302B2F853E2C1E27BA6BB48A60CAF741EA3209C7D
high/LoopFacade.dll 01B10D14B9FB643CE81B3239D72D7B9807BA3C1B0A84722105FF59AFD7D62E3D
low-major/LoopB.dll 920C585788400A69D65C2272460539EE3DF6B105B2859C4FC665DBE8D49405FE
MixedCasePeer.dll 176208D8D782A82565909BAD6C9DF741D6B9109D28CD1ED871995FDF4EA237A3

2026-12-26 第九阶段作者自检与分项复跑

Windows x64，MSVC 19.44.35229，SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
按上面的独立构建命令分别建目录，Release 和 Debug 的 CTest 各 17/17 通过。
每套含 11 项输入生成和微软运行时对照、6 项原生测试。详细输出见构建目录中的
Testing/Temporary/LastTest.log。该历史计数不含当时三项根工程专用测试及后续新增组。
本节记录各次构建的代码快照。独立加载复跑的对象早于同日 AssemblyCatalog
视图所有权和目录布局变更。复核后续版本时须重编使用 assembly_refs.h 的
运行库和测试对象，避免混用旧布局。

shared 比较 38 行程序集共享结果和 189 行泛型对照。后者包括 9 条身份记录、
154 次成功返回、10 次错签名、10 次约束不满足、6 次溢出。随后为 26 条失败
补充首错位置断言。参照程序在 .NET 上执行得到异常类型，用反射读取方法体，确认
预期偏移为 call 或 add.ovf。NovaCLR 核对实际首错的 MVID、MethodDef 令牌
和 IL 偏移。Release 全套在补充断言前构建，Debug 全套已包含新增断言。
补充断言后分项复跑 shared 和 lifetime，Release 和 Debug 各 11/11 通过。
分项计数包含依赖输入，与全套用例有重叠。复跑命令为

    ctest --test-dir $out -R "^load_context_(shared(_generics)?|lifetime_test)$" --no-tests=error -j 1 -V --output-on-failure

lifetime 使用需额外引用 System.Console 的法语卫星。修复前借用方仅登记
System.Runtime 也能读到该卫星。修复后预装时整代借用返回 4，后装时直接
读取、父区域回退和已加载命中均返回 4。登记两项平台身份后正常读取。
parallel 在两个所有者线程上检查 36 次换代、16 次缺件、52 次成员查找、
260 次直接调用和 260 次跨程序集调用，其中 18 对叶方法帧同时存活。

nested 的缺件组保留 Example.Outer 和 Example.Unrelated+Inner。微软运行时
从 Impl、Relay、Facade 均能找到外层类型，均找不到 Example.Outer+Inner。
完整组从三处均能找到同一嵌套定义。旧加载器在缺件组先发布，查询才返回 4。
本轮本地装入和显式共享均在发布前报 4，随后在同一上下文重试成功，提供方
卸载后借用方仍能描述原定义。独立 Release 首次运行输入 SHA-256 如下。

oracle/fixtures/Impl.dll 7BE9ED1E03F83DEA952C37A791A097142DD4C1D694DEA8BC179168EC15108278
nested/incomplete/out/Impl.dll 20571D29165CB5F4B8D92055A50AC5802921C44C678581D29F1F3F04F5106C6B
lifetime/satellite/fr/LoopA.resources.dll BF3874922469F19DD6247F4DD5CD0196F0213A458C9548E026984B7FC211395E

两次独立构建均以 Release 编译托管输入。原生 Debug 目录中的完整 Impl 和
法语卫星摘要与上面一致，缺件 Impl 的摘要为
CE3E19B29CDFA3646CF2669D65CB271FB6C1618C00EF834E90AF3F9415B635B9。
两份缺件 DLL 内记录的 Impl.pdb 绝对路径不同。比较依据是程序集身份、实际类型归属和
两组各三次查找的结果，文件摘要仅用于定位当次样本。

2026-12-26 共享来源在发布前失效的修正

Windows x64、MSVC 19.44 Release 增量自检。按 ../member_scopes/README.txt
先在旧库重现候选代错误发布，再单独重编加载器和相关测试对象，链接同版库。
四种来源失效和重试检查通过。另直接执行上述六项原生测试，覆盖主加载组、
共享与共享泛型、生命周期、并行和嵌套转发。该轮没有重跑完整 CTest 或 Debug。

复用旧输入时，shared 泛型组第 30 行的旧参照只有 overflow，原生侧还报告
MethodDef 100663317 和 IL 偏移 2。修正前后的库均出现该差异。保留原输入，
用当前 shared/GenericOracle.cs 和 .NET 10.0.14 在相同 DLL 的副本上重采，
189 行中仅 26 项异常新增位置列。两份原生程序逐行匹配新参照。使用旧资料时
应保留原失败并重跑 loading_shared_generic_oracle，不可去掉位置检查。
