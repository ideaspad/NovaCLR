TASK-024 显式装载程序集与资源查找

验证范围

C# 14 的 App.dll 既通过 MemberRef 直接调用 Catalog.dll，也通过
Assembly.Load 和默认 AssemblyLoadContext 的 LoadFromAssemblyName 动态查找。
App 和 Catalog 都嵌入 Labels.resources，Title 的值不同。动态装载后用同一
程序集创建 ResourceManager，比较标题的 UTF-16 长度、缺失键、重新查找和重复绑定的
身份。两个版本相同的 Catalog 分别提供不同 IL 和资源，另有较低版本样本。

各映像还将不同的 UTF-8 文本嵌入同名 Neutral.bin。EntryStream 和 PeerStream
通过 Assembly.GetManifestResourceStream(string) 从入口和已加载映像读取
原始字节。检查起始位置、独立游标、长度、只读、定位、末尾和关闭行为。
StreamNames 核对精确名称。缺失和大小写不符均返回 null，空串与 null
分别抛出 ArgumentException 和 ArgumentNullException。

PeerManifest 按清单原始行序比较 GetManifestResourceNames()。原版含额外的
Catalog.bin，低版本含 Unused.resources，替换版只保留两项。写入第一次
返回的数组后再次查询，核对外部映像给出独立快照且入口的名称数组未变。

EntryReferences 和 References 还分别查询入口和实际加载映像的
GetReferencedAssemblies。前者在缺件时仍应保留静态声明的 Catalog 身份。
后者比较每项的简单名、完整身份、清单项数和 GetName() 取得的实际版本，
在取出两个数组后重新检查入口的声明。原版和低版本 Catalog 的 ConsoleColor
签名只用于产生一条 System.Console 引用，不调用控制台。替换版没有这条引用。
DynamicOnly 的 App 与原版 Catalog 都引用两个程序集，只有 System.Runtime
是共同项，另一个分别是 System.Runtime.Loader 和 System.Console。

独立微软 .NET 10 进程只从指定映像加载。公开 ABI v1 测试只链接 NovaCLR，
读取相同的 DLL，在释放输入后调用。先记录缺件行为，再在同一上下文补载
并用原方法句柄重新执行。版本、歧义、旧代、批次回滚按各自契约分开验证。
没有自动探测宿主路径，没有向宿主导出对象句柄。

复验

在仓库根目录运行以下命令。参照进程需要 .NET 10 SDK 和 x64 的 10.0.14。
目标 loaded_resources_host 和 priority_plain 由开启 NOVACLR_COMPAT_TESTS 的
根 CMake 工程提供。各命令都可附加 --output 并传入尚不存在的目录，
保留 DLL 和原始日志。
独立运行 C 宿主只输出现场观测值，跨运行时比较和最终判定由 verify.py 完成。

python -B tests/compat/loaded_resources/verify.py --reference-only
python -B tests/compat/loaded_resources/verify.py --native <loaded_resources_host.exe>
python -B tests/compat/loaded_resources/lifetime.py --reference-only
python -B tests/compat/loaded_resources/lifetime.py --native <priority_plain.exe>

判定

1. 参照宿主不引用 App 或 Catalog。每种可由默认加载上下文重现的映像组合都在
   新进程中从内存流独立装载。参照失败立即终止。DynamicOnly 开关从 App 移除
   静态引用，参照进程通过元数据复核该区别。原版和替换版的版本均为 2.0.0.0。
2. 缺失和只有 1.9.9.9 时，直接调用缺 2.0.0.0 对应成员，微软运行时抛出
   FileNotFoundException。NovaCLR 在验证期返回 5。动态请求抛出的
   FileNotFoundException 在托管代码中捕获。仅给简单名且有唯一低版本时，
   .NET 10.0.14 允许加载，完整版本名仍失败。Entry 始终读取 App 的资源。
3. 宿主可在同一 NovaCLR 上下文显式加载同名多个映像。此处单独验证本地规则。
   完全相同的请求身份有两个候选时，Direct 返回 5，动态请求抛出未捕获的
   FileLoadException，ABI 返回 6。不同版本并存时，显式全名或唯一静态引用
   可选定目标。没有静态引用的简单名出现歧义时同样返回 6。
4. 每次快照的五个输入均检查单次和批量结果。故障批次必须保留全部输出，
   诊断须包含第 0 行。重建上下文后，以旧上下文、程序集和方法句柄访问均应
   返回 2，新上下文内同标识替换版的实现和资源必须生效。
5. 参照进程另在标准错误记录映像 MVID、请求身份和每一行 AssemblyRef。
   对照清单独立检查这些记录，不依赖行顺序。低版本实际身份为 1.9.9.9，
   入口的静态请求始终为 2.0.0.0。缺件、替换、版本变化和查询顺序均不得
   改写入口的声明。
6. ManifestControls.cs 使用 SDK 元数据读取器定位低版本的 Unused.resources
   行和 CLI 资源目录，生成五个损坏副本。前三个分别包含非法可见性、偏移越界
   和与 Labels.resources 重叠的区间，后两个将目录 RVA 或大小置零。
   微软参照只装载有效映像。损坏副本只作为 NovaCLR 的本地负例。宿主显式
   加载后分别读取 Labels 和 Neutral.bin，未使用的行也必须通过清单检查。
   每个负例应在首次读取资源时返回 3，诊断区分原因，单次与批量输出均保持
   原值。入口的资源仍可读取。同一上下文再装入有效 2.0.0.0，
   用原 Simple 和 PeerStream 方法句柄复验，结果应与微软参照的 2.0.0.0 相同。

资源流与卸载

verify.py 检查公开 ABI 的映像登记和整个上下文的销毁。另用 lifetime.py
对照单个可回收程序集的生命周期。ResourceLifetime.dll 嵌入 Catalog.dll，
通过入口资源流调用 LoadFromStream。调用 Unload 后离开持有上下文和程序集
的辅助帧。外层仅保留 ResourceReader、三种来源的 ResourceSet、BufferedStream、
同步缓冲流、BinaryReader 或 StreamReader 中的一种并强制回收。

在读取器可达期间，当前域中匹配 Catalog 完整名称的程序集数量应比基线多一。
此时仍须能读取对应的数据。读取器关闭并离开辅助帧，再次回收后数量应恢复
基线。Header 还保留一个 NameValueCollection，验证它不会因本地槽号与已释放
的 BinaryReader 相同而延长程序集的寿命。各方法按顺序将这三项分别记为
1、2、4，再和五个输入做异或。微软参照须先得到完整结果，原生宿主只接收
调用方映像和输出对照表。测试只覆盖中性嵌入资源，不涉及目录探测和外链文件。

资源缺件回调

ResourceResolve.cs 在同一个寿命套件里检查 AppDomain.ResourceResolve。
直接命中不通知，缺件通知携带请求名称、实际请求程序集和当前域。
处理器按订阅顺序执行，首个非空结果只允许再查一次。自返缺件保持 null。
从默认上下文返回 Catalog 可以读取，返回可回收程序集触发
NotSupportedException。取消订阅后再次查询不得复用先前回调的结果。

ResolveRequester 在处理器内强制回收，检查已请求卸载的来源程序集仍可读取。
ResolveSnapshot 在首个回调中撤销全部订阅并回收，确认本次已捕获的第二个
实例处理器仍执行。ResolveManager 检查 ResourceManager 的缓存命中和释放，
在回调中再创建资源管理器，原有调用在重入后仍应找到正确的资源集。

ResolveSet 用 InvariantCulture 查询 GetResourceSet。尚无缓存时先探测一次。
不创建资源集或首次未命中时，常规查找再独立探测一次。处理器仅在第二次和
第四次通知时返回 Catalog，依次检查禁止创建、允许创建、缓存复用和清除后
两次未命中的异常。这里的两轮探测属于资源管理器。每轮解析仍只接受一个结果。

ResolveNested 在内层处理器抛出 InvalidOperationException。原始抛出及两次
越过运行时回调边界都会触发 FirstChanceException。记录的状态应依次为
3、3、7，外层 finally 完成后才进入调用方筛选器，异常类型和消息均保留。
TargetSite.Name 仍为 Nested。StackTrace 应包含处理器的 Object 和
ResolveEventArgs 参数及调用方的 Int32 参数，不要求与微软进程的内部帧一致。
每个回调用例的三个成功标志合计为 7。寿命和回调共 18 个方法、90 行输入。
