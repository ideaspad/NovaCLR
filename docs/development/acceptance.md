# 验收用例目录

[测试规范](TESTING.md) · [追踪矩阵](../tasks/TRACEABILITY.md)

首批用例按 Given / When / Then 编写。每条包含正向与失败断言，下方为目标行为。实际覆盖以单次证据为准，不能将目标行为计为已通过。TEST-001 和 TEST-011 已有微软参考证据。TEST-012 已有独立参考实验。NovaCLR 的公开调用与内部实验分别见[原生验证记录](../tasks/verification.md)和[任务表](../tasks/TASKS.md)。

## TEST-001 参考语料与差分

[REQ-001](../product/PRD.md) · [DESIGN-001](../design/001-reference.md) · P0

- **Given**　在 .NET 10 SDK 下准备 Probe。
- **When**　按 Release 编译并执行。
- **Then**　六行依次为 0、4、10、10、0、7，主体为微软 .NET。
- **负例**　更改一个预期值，比较必须失败。移除 SDK 时不能记为 PASS。

## TEST-002 上下文和 C 宿主

[REQ-002](../product/PRD.md) · [DESIGN-002](../design/002-host.md) · P1

- **建库验证**　在干净目录用公开头和库链接纯 C 消费者，核对版本、创建、诊断和销毁符号。编译期声明检查不能代替真实链接。
- **Given**　已有上下文和普通输出哨兵。
- **When**　从错误线程调用并在所有者线程销毁后重试旧句柄。
- **Then**　前者返回 8，后者返回 2，结果未修改。
- **负例**　重复创建、ABI 错误、容量少一字节、内部执行态销毁、代次复用分别验证。
- **复验入口**　[实施单 H01–H08](../tasks/002-context.md)和[独立 C 程序](../examples/context_consumer.c)覆盖首批四符号。实际调用栈中的销毁与重入由 [invoke_test](../../tests/host/invoke_test.cpp) 覆盖。

## TEST-003 PE 与 CLI 解析

[REQ-003](../product/PRD.md) · [DESIGN-003](../design/003-loader.md) · P1

- **Given**　输入包含重载和未使用的类库方法。
- **When**　加载、释放输入并解析 Probe.Clamp 的完整签名。
- **Then**　成功取得正确句柄且无需执行 Main。
- **负例**　截断映像返回 3，错误签名返回 4，不出现新可用句柄。
- **身份验证**　重排两个重载，保持目标签名不变。核对模块内 Token 可变，正确重载不变，旧句柄不能在新上下文使用。

## TEST-004 标量校验与解释

[REQ-004](../product/PRD.md) · [DESIGN-004](../design/004-interpreter.md) · P1

- **Given**　标准 DLL 和更换 token 的同构方法已加载。
- **When**　传入边界、负值和固定种子的随机 i32。
- **Then**　C01 得到 0、4、10 且变体与参考一致，后续 C02 得到 10。
- **负例**　非法目标或合流返回 3，合法但不支持的指令返回 5，预算耗尽返回 7。
- **调用验证**　C01 无需构造调用依赖。C02 起比较原始和优化 IR 的调用目标、结果及预算耗尽位置，验证[同字节改绑](../research/dhe-experiments.md)不会命中旧符号。

## TEST-005 CoreLib 引导与对象布局

[REQ-005](../product/PRD.md) · [DESIGN-005](../design/005-corelib.md) · P2

- **Given**　候选 CoreLib 与已知布局描述。
- **When**　分别加载正确包及字段或位宽错误的包。
- **Then**　正确包激活后 C03 返回 0，错误包在写入前拒绝。
- **负例**　用引用程序集、错配架构和缺失内部调用验证无其他 BCL 回退。
- **布局验证**　同名类型更改引用字段位置，比较原始位宽、偏移和根图，必须在首次访问前拒绝旧布局。

## TEST-006 精确根与回收

[REQ-006](../product/PRD.md) · [DESIGN-006](../design/006-gc.md) · P2 / P5

- **Given**　仅剩帧根的对象、强句柄与不可达环。
- **When**　每次分配强制回收，随后释放最后一个强根。
- **Then**　存活对象内容正确，无根环释放，后续增量存活集与全量一致。
- **负例**　临时预算极小时记录回退。数组和内部引用的唯一根不可丢失。
- **P4 联合验证**　只有求值临时引用或 byref 保活对象时触发回收，静态初始化与异常跨桥各走一次，比较根集和弹帧后的深度。

## TEST-007 泛型、内部引用与异常

[REQ-007](../product/PRD.md) · [DESIGN-007](../design/007-semantics.md) · P3

- **Given**　相同输入的 Span、泛型和嵌套 finally 样例。
- **When**　分别传入两元素与空数组，并让内部调用抛错。
- **Then**　C04 返回 7，异常类型与参考相同，finally 计数为 1。
- **负例**　不同类型实参不得共用错误布局。托管内部引用跨回收仍可读。

## TEST-008 选择性 AOT 与混调

[REQ-008](../product/PRD.md) · [DESIGN-008](../design/008-aot.md) · P4

- **Given**　同一方法可分别经解释、编译与混合调用。
- **When**　写计数后触发受控异常。
- **Then**　三条路径一致，计数一次，实际后端与清单相符。
- **负例**　删除一个可选方法入口，解释回退不能计为 AOT 命中。

附加 [P4 约束](dhe-validation.md)。比较无内联计数构建与最终链接制品，核对调用边、桥签名、根图和返回协议。Wasm32 用单独的目标类库和最终模块。稳定入口被直接化则不能据此声明支持替换。当前[分目标证据](../tasks/008-aot.md)分别记录 Node 的目标类库与引用帧，以及两种浏览器的标量恢复。

## TEST-009 线程协作和执行权

[REQ-009](../product/PRD.md) · [DESIGN-009](../design/009-threads.md) · P5

- **Given**　工作线程保留唯一强根并进入宿主等待。
- **When**　所有者发起回收和关闭，再让工作线程重新进入。
- **Then**　对象仍有效，未排空不销毁，分离后可关闭。
- **负例**　未附着访问、让出后访问、重复分离和共享写入冲突都有确定结果。

## TEST-010 独立分发与证据

[REQ-010](../product/PRD.md) · [DESIGN-010](../design/010-sdk.md) · P6

- **Given**　同一目标的新旧 SDK 和最小 C 宿主。
- **When**　独立链接并用新包调用，再替换一项为旧版。
- **Then**　完整包通过，混装被拒，恢复旧完整包后可重放。
- **负例**　缺少库、依赖版本不符、运行时偷偷访问开发目录均阻止发布。当前[开发包复验](../tasks/010-sdk.md)另核对批量首错后整批输出保持不变、跨格式拒绝、私有符号与扩展包恢复。文件访问审计仅覆盖样例线程指定入口，不能据此批准产品发布。

## TEST-011 性能基准与回放

[REQ-011](../product/PRD.md) · [DESIGN-011](../design/011-benchmark.md) · [TASK-011](../tasks/TASKS.md) · [命令与阈值](benchmark-suite.md)

| 给定 | 执行 | 应观察到 |
| --- | --- | --- |
| .NET 10 SDK 和新输出路径 | smoke 后独立采集两组 reference | 各组分别有 5、35、35 个进程，所有预热与正式批次结果正确，输出路径不能复用 |
| 两组[历史证据](../evidence/benchmark-20261217/report.md) | 逐组 verify，再 compare | 重建 5 个结果及其相对 MAD、最短批长、分配和比值 |
| 仅放大预热耗时，再单独破坏预热返回值 | 分别回放 | 前者统计不变，后者拒绝 |
| 少进程、非法时钟、执行器冒名、机器或哈希错配、同一组重复比较 | 校验或比较 | 对应检查失败，不产生可用排名 |
| 正式耗时翻倍或分配增加 | 其余条件保持一致 | 对应项 REVIEW |
| 离散度超限或短批次 | 同时保留回退信号 | REMEASURE 优先，保留全部样本 |

自动化入口为 `python -B tests/test_benchmark.py`，使用内存副本构造异常。后续 BM-101 需独立 C 宿主逐项核对 C01 及调用数，不能用微软参考报告替代。

## TEST-012 方法版本与差分复用

[REQ-012](../product/PRD.md) · [DESIGN-012](../design/012-dhe.md) · [TASK-012](../tasks/TASKS.md)

| 输入与操作 | 必须观察到的行为 | 当前证据 |
| --- | --- | --- |
| 仅移动声明顺序，另构造 Token 和 IL 相同但 call 目标不同的两个 DLL | 前者可定位到同一逻辑目标，后者识别为改绑 | [微软参考样本](../research/dhe-experiments.md)与 [NovaCLR 标量实验](../tasks/012-dhe.md)均已观察 |
| WebAssembly 表切换、错误签名、恢复 | 间接路径随表变化，直接路径保持原行为。错误签名可写入该表但调用失败 | [Node 独立实验](../research/dhe-experiments.md)已观察，最终发布产物未测 |
| 逐个启动基线、候选、基线 | 输入 10 为 18、28、18。无内联计数构建上的 AOT/解释分别为 3/0、2/1、3/0，逐项核对全部输入 | [x64 标量通过](../tasks/012-dhe.md) |
| 旧调用者直接调用或曾内联已变方法，比较最终优化前后产物 | 禁止复用过期调用者，给出首次失效路径。缺候选路径则整组拒绝 | [x64 直接与内联](../tasks/012-dhe.md)已测，缺通用链接后证明 |
| 错基线、签名、返回协议、布局、共享实例不明、末项桥缺失 | 在任何业务执行之前拒绝，不得只激活前几项。不能回退到语义过期的 AOT | 标量拒绝路径已测，布局与共享泛型仍未覆盖 |
| 重复逻辑键、哈希相同但完整身份不同、依赖图中有环 | 拒绝歧义，核对完整身份，失效传播终止并能输出原因 | [完整键与环测试](../tasks/012-dhe.md)通过，环用构造图 |
| 已经执行过业务或尝试使用旧上下文句柄 | 拒绝本试验覆盖范围外的在线修改，恢复完整包后旧句柄仍然无效 | [内部会话](../tasks/012-dhe.md)已验证冻结和旧句柄拒绝 |

按[分项手册 V01–V11](dhe-validation.md)复测。V01、V03、V05 构成恢复序列，V02 检查当前模块重排，V04 另用输入 0 区分两个碰巧同为 28 的结果。失效集合和直接调用、多边、环形依赖的预期见[方法契约](../contracts/method-routing.md)。行为结论、性能结论和产品启用决定分别记录。

## TEST-013 公开 API 清点工具

[REQ-013](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-013](../tasks/TASKS.md)

固定 net10.0 引用包，按程序集、签名和可见性去重并单列转发。两次重建摘要一致，损坏依赖或摘要漂移被检出。

## TEST-014 C# 14 语言差分矩阵

[REQ-014](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-014](../tasks/TASKS.md)

正式语法及 SDK 特性分别设编译参照和公开宿主入口。正确值逐项一致，降级编译与错误基线失败，严格模式暴露缺口。

## TEST-015 i32 指令、合流与回边

[REQ-015](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-015](../tasks/TASKS.md)

实现 switch、受检算术和 8/16/32 位整数转换，解释及 AOT 共用语义。所有目标和默认路径与参照一致，溢出保留首错，跳入表体被拒。

## TEST-016 整数内建及引用绑定

[REQ-016](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-016](../tasks/TASKS.md)

按完整身份和签名接入 Math、Int32、BitOperations、BinaryPrimitives 的 28 个重载。精确结果、异常及批量原子提交一致，换公钥标记后禁止调用。

## TEST-017 跨模块类型转发解析器

[REQ-017](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-017](../tasks/TASKS.md)

索引显式提供的程序集并追踪 ExportedType 链。正确定位目标，缺件、歧义和环均不能返回错误类型。

## TEST-018 用户字符串堆读取器

[REQ-018](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-018](../tasks/TASKS.md)

按模块和 0x70 Token 校验长度、UTF-16 和尾标记。零字符与孤立代理保持，截断和超预算不返回值。

## TEST-019 GC 字符串值与序数操作

[REQ-019](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-019](../tasks/TASKS.md)

基于精确根管理不可变文本，提供索引、拼接、子串和查找。强制回收前后码元一致，越界异常及释放后根数匹配。

## TEST-020 实现程序集 IL 清点工具

[REQ-020](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-020](../tasks/TASKS.md)

遍历目标运行时，区分托管方法体、外部调用和无体方法，统计标量解码器缺口。操作数不作指令计数，损坏 switch 和截断指令明确失败。

## TEST-021 原子操作底层实现

[REQ-021](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-021](../tasks/TASKS.md)

实现对齐的 i32 与 i64 原子单元及内存可见性原语。回绕和比较交换返回值一致，多线程计数正确，无非原子别名。

## TEST-022 64 位整数值语义

[REQ-022](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-022](../tasks/TASKS.md)

实现 i64 与 u64 算术、比较、位移和转换。符号、截断、极值和除余异常逐例核对，失败不提交。

## TEST-023 Guid 值语义

[REQ-023](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-023](../tasks/TASKS.md)

实现 Guid 各种文本格式、字节序与比较。大小端往返和排序匹配，非法文本及长度失败状态一致。

## TEST-024 跨程序集加载与解析上下文

[REQ-024](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-024](../tasks/TASKS.md)

实现 AssemblyLoadContext、版本绑定、依赖闭包、资源模块及卸载。并行上下文同名类型隔离，环、错版本及卸载后句柄有独立测试。

[第一阶段复验](../evidence/bcl-phase1.md)要求原调用者在同一上下文加载受检依赖后执行目标 IL，移除绑定后仍通过。缺失、重复、错版本、参数不匹配、私有方法及需要显式类型初始化的目标均应在执行前拒绝。降低深度或指令预算时保留调用结果哨兵，补载后再次验证同一入口。此项仅覆盖公开静态标量叶方法。

[第二阶段复验](../evidence/bcl-phase2.md)还须验证在保留旧绑定时优先执行完整可验证的原版路径，撤销后两种调用者使用相同原版图。对跨程序集同号 MethodDef、嵌套初始化、身份歧义、未加载转发目标、同参数数量的错绑定分别构造断言。降低预算一条指令或一层调用必须失败，批量失败不得提交部分结果。先前静态写入在失败和补载后仍只发生一次。布局查询须根据 VM 目标处理。审计必须拒绝孤立的子返回、错误映像和被替换的调用点。

用[装载与帧复验](../evidence/loading-frames.md)分别验证两个内部上下文与公开单上下文。相同字节分别装入时类型私有，显式借用时沿提供方的依赖和静态状态。令两个线程在被调方法中同时停留，观察入口 Token、深度和结果。提供方卸载后，旧句柄、已发布借用和新借用分别验证。提前装入和后补的卫星资源均须检查权限。切换到公开 C11 宿主后验证原句柄补载、同名多版本、重复登记、重载换代、外部引用表和同名资源。测试不得通过探测宿主目录补件。

用流装载两份同名同版本的不同载荷。相同上下文中的重复字节复用原定义，冲突不能替换已发布的定义。核对当前位置、参数名、异常类别与失败后的再装载。分别令托管帧只保留程序集、数组快照或资源流，卸载并强制回收。持有期间应能再次找到原程序集，最后一个强引用离开后计数应回落。累计装载次数超过同时存活上限后，已回收的映像不得继续占用名额。

再通过 `ResourceReader`、`ResourceSet`、二进制与文本读取器及缓冲流持有同一资源。分别观测读取前、关闭底层读取器后、关闭包装器后及所属帧退出后的程序集数量。对每种对象单独核对 .NET 参照，关闭流和解除最后一处强引用可能发生在不同时间。

比较流映像的简单名、区域性、版本与公钥标记，覆盖低版本、同版本、高版本、缺省及超限分量。分别核对名称属性、实际选中的定义、解析事件及资源。让资源回调在运行中撤销订阅、发起收集、重入或抛出异常，核对请求方、事件次序、缓存、异常位置和强引用释放。

## TEST-025 完整签名与类型系统

[REQ-025](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-025](../tasks/TASKS.md)

绑定 TypeSpec、MethodSpec、数组、指针、函数指针、修饰符、嵌套与约束。重载及反射身份与参照一致，递归签名有界，非法实例化拒绝。

以两个真实调用者和框架实现、引用目录分别验证六张元数据表 `Field`、`MethodDef`、`MemberRef`、`StandAloneSig`、`TypeSpec`、`MethodSpec`。逐行检查模块、Token、偏移、签名长度、调用约定、修饰符及类型树。字段与局部进入各自语法。单独替换字段定义及引用的签名字节，要求错误精确定位，修饰符换序也必须可观察。使用独立反射比较重载、嵌套、转发、泛型约束和同名同 MVID 不同内容的映像。以相同 IL 反复闭合不同 `!n` 和 `!!n`，更换约束后拒绝错误实例并恢复合法邻居。记录解析、绑定、实际调用各自的样本数。

对跨映像继承的每条基类边，验证类型变量换序、重复使用、替换为常量和被下层舍弃的实参。让两个模块的同号 TypeRef 指向不同类型。替换中间程序集的约束，核对最终声明即使未使用该实参，原始闭合不合法也不能通过。分别测试缺少基类映像、只有索引、同名但不同代、补载后复用旧入口和已合法的相邻调用。

## TEST-026 带类型 IR 与调用帧

[REQ-026](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-026](../tasks/TASKS.md)

为求值栈、寄存器、局部和返回值引入多类型验证，支持 void、native int 和有址变量。合流保持类型和根图，不兼容边、悬空引用或未初始化局部不得执行。

逐指令比对根类别、位宽、可读性与借用范围。在方法入口交换同形异方法、同 Token 异映像的帧图，均须拒绝。构造只由求值栈、聚合字段或内部地址保活的对象，在普通调用、初始化和异常搜索中强制收集。对真实三程序集调用独立比较返回、异常来源、失败批次及输出哨兵。对标量解释与 AOT 再查零步拒绝错误图、深度和逐指令预算。复跑命令见[分层证据](../evidence/loading-frames.md)。

令三个程序集逐层转交 `ref int`、`out int` 和 `in int`。同时借用同一个位置，经不同别名观察先后写入。正常与异常路径都检查写入时机。验证 `out` 在所有正常分支均已赋值，只读来源不能写入或转交为可写，不得借用方法返回值带出地址。用正确状态、原始模块、方法、IL 位置及输出哨兵判断拒绝结果，随后用同一上下文重放相邻调用。

在 Windows x64 和 Wasm32 上分别以微软 x64 和 x86 运行结果为参照。对 `nint`、`nuint` 局部、参数和结构体字段，核对 `ldind.i`、`stind.i`、同一映像中的引用转交、别名及返回。交换本机和定宽整数声明，在调用位置分别拒绝同宽错型与异宽错型，恢复后再验原图。

## TEST-027 对象创建与字段布局

[REQ-027](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-027](../tasks/TASKS.md)

贯通 newobj、ldnull、实例字段、静态字段、线程静态和类型初始化。继承、显式布局及初始化失败可重复观测，空引用和只读写入受控。

## TEST-028 值类型与装箱

[REQ-028](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-028](../tasks/TASKS.md)

接入结构体拷贝、Nullable、枚举、装拆箱、isinst、castclass、元组与记录。可变副本相互独立，错误拆箱、空值和恒等规则匹配。

## TEST-029 虚调用与泛型调度

[REQ-029](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-029](../tasks/TASKS.md)

实现 callvirt、接口映射、默认实现、泛型虚方法、静态抽象和 constrained 调用。接口菱形、协变逆变及冲突分派逐例对照，非法约束不执行。

## TEST-030 通用异常处理

[REQ-030](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-030](../tasks/TASKS.md)

支持 throw、rethrow、筛选器、嵌套 try/finally/fault 和异常栈。跨方法和跨后端展开副作用顺序一致，非法保护区跳转被拒。

## TEST-031 数组、Span 与托管地址

[REQ-031](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-031](../tasks/TASKS.md)

支持多维数组、非零下界、ldelema、ref 返回、ref struct、栈分配及 Memory。检验协变写入、边界、切片和逃逸，GC 期间内部地址有效。

## TEST-032 字符串托管链路

[REQ-032](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-032](../tasks/TASKS.md)

接入 ldstr、驻留、String、Char、Rune、StringBuilder、插值与格式化。同模块重复字面量恒等，代理项、空值、无效格式和内存压力一致。

## TEST-033 委托、事件与动态调用

[REQ-033](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-033](../tasks/TASKS.md)

支持 ldftn、ldvirtftn、委托组合、闭包、事件、调用列表与动态绑定。闭包捕获和多播顺序一致，异常中断、解绑和错误签名可观测。

## TEST-034 浮点、十进制和通用数学

[REQ-034](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-034](../tasks/TASKS.md)

接入 Half、Single、Double、Decimal、Int128、BigInteger、Complex、泛型数学、向量与硬件探测。检查 NaN、负零、舍入、进位、溢出及无硬件加速路径。

## TEST-035 GC 生命周期与资源管理

[REQ-035](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-035](../tasks/TASKS.md)

覆盖弱引用、终结、固定、依赖句柄、复活、分代通知、SafeHandle 和 IDisposable。强制回收及重复释放不泄漏、不重复终结，钉住和终结顺序可验证。

## TEST-036 反射与元数据服务

[REQ-036](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-036](../tasks/TASKS.md)

实现 Type、MemberInfo、特性、反射调用、运行时句柄、资源读取和 MetadataLoad 行为。泛型与私有成员可见性正确，参数绑定失败和包装异常符合参照。

## TEST-037 完整线程与同步

[REQ-037](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-037](../tasks/TASKS.md)

将原子原语接入 byref，支持锁、等待句柄、线程池、计时器与上下文传递。竞争和取消有界，验证内存顺序、超时、退出和 GC 协作。

## TEST-038 Task 与异步状态机

[REQ-038](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-038](../tasks/TASKS.md)

支持 Task、ValueTask、async/await、异步迭代、取消、通道及调度器。同步完成、挂起、异常、取消及异步清理均由真实状态机触发。

## TEST-039 集合与缓冲

[REQ-039](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-039](../tasks/TASKS.md)

接入通用、不可变、冻结、并发集合，比较器、迭代器、池和序列。扩容、重复键、碰撞、枚举失效、并发和归还后访问逐项核对。

## TEST-040 LINQ、表达式树和动态代码

[REQ-040](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-040](../tasks/TASKS.md)

覆盖查询、延迟枚举、并行查询、表达式解释、动态方法与 Reflection.Emit。检查求值次数、闭包、释放及异常，按目标核对动态代码限制。

## TEST-041 编码、正则与全球化

[REQ-041](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-041](../tasks/TASKS.md)

支持编码转换、回退、排序、文化、区域、资源与正则执行。流式截断、代理项、文化切换、回溯超时与目标数据库版本一致。

## TEST-042 日期时间与标识符托管调用

[REQ-042](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-042](../tasks/TASKS.md)

接入 Guid、DateOnly、TimeOnly、DateTime、DateTimeOffset、TimeSpan、时区与日历。跨夏令时、闰日和格式往返核验，错误文本和越界值按参照失败。

## TEST-043 平台调用与非托管互操作

[REQ-043](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-043](../tasks/TASKS.md)

实现 P/Invoke、calli、回调、封送、NativeMemory、Unsafe、受支持平台 COM 与原生依赖选择。对自有夹具验证调用约定、错误码、固定与释放，未授权模块拒绝加载。

## TEST-044 文件、流与压缩

[REQ-044](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-044](../tasks/TASKS.md)

接入文件系统、路径、控制台、同步异步流、管道、内存映射、压缩及归档。只在隔离目录对照短读、共享冲突、取消、损坏归档与异常后释放。

## TEST-045 网络与 HTTP

[REQ-045](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-045](../tasks/TASKS.md)

接入 URI、DNS、套接字、HTTP、WebSocket、TLS 与平台网络能力。只用本地受控服务核对连接、证书拒绝、断流、取消及资源回收。

## TEST-046 安全与密码学平台服务

[REQ-046](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-046](../tasks/TASKS.md)

按平台提供标准密码 API、随机数、证书、身份与权限接口，使用既有受支持提供程序。以公开测试向量核对可用算法，检查无效输入、密钥释放与平台不支持行为。

## TEST-047 序列化和结构化数据

[REQ-047](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-047](../tasks/TASKS.md)

支持 JSON、XML、数据契约、数据集、数据库公共抽象和类型转换。与参照交叉读写，核对循环、无效数据、深度上限和失败后状态。

## TEST-048 诊断、进程和操作系统服务

[REQ-048](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-048](../tasks/TASKS.md)

覆盖环境、进程、跟踪、活动、指标、事件、调试接口、注册表和平台专属程序集。在受控子进程核对退出、权限、事件订阅与句柄释放，逐目标列限制。

## TEST-049 共享框架全清单差分

[REQ-049](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-049](../tasks/TASKS.md)

按完整成员键归并受保护成员、接口、转发、继承、内部调用、剩余程序集和未分类行为。每条清单都有可复跑证据，分母漂移、未分类、跳过或运行主体错配均阻断。

## TEST-050 C# 14 完整执行与历史语言回归

[REQ-050](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-050](../tasks/TASKS.md)

跑通全部语言矩阵，覆盖旧版语言保留行为、编译器生成类型和特性组合。严格模式零拒绝，正反例、优化与调试版、异常和可观察副作用一致。

## TEST-051 完整 IL 与内部调用闭合

[REQ-051](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-051](../tasks/TASKS.md)

补齐未覆盖指令、前缀、尾调用、块操作、运行时支持函数与动态依赖。合法路径按目标执行，未识别指令、未绑定内部调用和无证据捷径数为零。

依据 [TASK-054](../tasks/054-bcl-audit.md) 的路径证据逐项核对原生边界与替代。普通托管方法的保留优化需与关闭优化的原版执行比较返回值、异常、写入顺序及实测成本。

## TEST-052 宿主与后端一致性

[REQ-052](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-052](../tasks/TASKS.md)

通过版本化宿主入口传递多种值、对象、异常与回调，验证解释、AOT 及目标平台限制。安装后独立运行同一应用，Windows x64、Wasm32 按正式实现分别验收，无代跑或隐式回退。

## TEST-053 完整兼容发布验收

[REQ-053](../product/PRD.md) · [DESIGN-013](../design/013-compatibility.md) · [TASK-053](../tasks/TASKS.md)

同补丁版本清单和实现重新锁定，完成上游测试、实际应用、部署、符号、安全、许可、性能和回滚验收。所有声明平台未验项为零，核对差异、实际调用与批准记录，缺证不得宣布兼容或发布。

按 [DESIGN-014](../design/014-bcl-execution.md) 对发布候选逐目标复核执行来源。审计完成后仍存在的未知、缺失绑定或无依据原生替代必须清零，不能把旧包数据转记为新包通过。

## TEST-054 BCL 执行来源与共享依赖审计

[REQ-054](../product/PRD.md) · [BR-054](../domain/business-rules.md) · [DESIGN-014](../design/014-bcl-execution.md) · [TASK-054](../tasks/054-bcl-audit.md)

| 输入与操作 | 必须观察到的结果 |
| --- | --- |
| 跨程序集传入有符号、无符号、本机宽度与浮点边界值，执行原版 Abs、Clamp、CopySign | 逐个匹配完整签名与返回位，核对负零和 NaN。缺失目标映像明确失败，撤销旧绑定前后同一输入均走原版 |
| 以最小有符号值、反序上下界触发原版抛出辅助方法，跨程序集捕获、重抛并执行 finally | 核验原始方法及 IL、异常类型、消息和副作用。未捕获时返回 6，结果保持不变。异常展开不可当作成功返回 |
| 对[单图和入口数](../../tests/compat/bcl_audit/graph_limits.py)逐项探测上限，交换标量与带类型入口顺序。用[计划构建测试](../../tests/compat/bcl_audit/scalar_limits.cpp)改变本地 IL 大小 | 128 个闭合实例、单方法 4,096 字节、128 个入口、计划累计 1 MiB 分别可用。超过对应限额 1 个单位须报 7，指出首次超限处，重复绑定同一入口不得多收费 |
| 对[同一声明的两种来源](../../tests/compat/bcl_audit/mixed_roots.py)逐个比较原版优先与删除后的调用 | 十个浮点 Min/Max、两个 IsNaN、四个无符号位转换和一个 UInt32 宽乘入口须在普通与跨程序集调用时核对原始位、方法和服务。缺件时不写结果，不重新进入旧绑定。[第八批四个直接调用](../../tests/compat/bcl_audit/signed_cases.py)逐一核对有符号位转换、符号判断和缺件补载。保留 Int32BitsToSingle、Int64BitsToDouble 与 UInt32.BigMul |
| 通过三个非泛型集合向 null 目标数组执行 [CopyTo](../../tests/compat/bcl_audit/copy_to_cases.py) | 核对参数名 array、消息、HResult、未处理时的原始 IL 位置和同一上下文恢复。原生异常路径改正不计为原版方法体命中 |
| 对 [候选图](../../tests/compat/bcl_audit/test_potential.py)构造重叠、循环、开放实参和动态调用 | 同一声明沿多条路径只算一次，按闭合实参和映像区分。静态标记必须保留未测状态，实测首错须有独立的调用方证据 |
| 在默认 1 MiB 栈上执行[深度回归](../../tests/compat/bcl_audit/depth_cases.py)，包括外部方法、直接委托和集合回调 | 64 层正常返回或按原版辅助方法抛出并捕获。第 65 层受控拒绝，输出不变。随后同一上下文可继续执行，普通与审计宿主结果一致 |
| 通过[第三阶段专项](../../tests/compat/bcl_audit/phase3.py)连续调用，保存异常消息，触发回收、格式化、异常逃逸和恢复 | 同一加载映像内的资源引用按键保持身份，普通用户字面量与格式化结果各自独立。筛选器重入时须保留异常来源、父子关系及完整的重抛证据 |
| 对比原始 CoreLib 与声明为同步执行的资源方法，替换调用图中的映像或绑定 | 不支持的实现标志在执行前拒绝，结果不变，不得记服务命中。恢复原件后结果及轨迹一致。验证器拒绝改写后的调用图 |
| 对[第二阶段调用链](../evidence/bcl-phase2.md)保留和移除旧绑定各跑一次，核对原始调用及子返回 | 身份、签名、原始调用位置和返回顺序能够对账。缺失父返回、替换目标或混入其他映像一律拒绝。已撤销的绑定不可在缺件时重新出现 |
| 用同补丁的引用包及实现包重建全清单，加入多个访问器、转发、常量与同号跨模块 Token | 每个声明有归属和取证状态，原分母可对账。按映像和签名解析，无重复计数，常量内联不计方法体命中 |
| 对相同结果分别提供仅索引、原版 IL 解释、原版 IL 的 AOT、手写 C++ 和缺失轨迹 | 只有有执行证据的两种原版路径计入原版命中。解释回退不计 AOT 命中，缺证保留未知 |
| Windows x64 独立宿主真实执行至少一条原版方法体及一条原生路径 | 提供输入摘要、实际方法和调用点、后端、绑定或替代依据、结果与首错。模拟记录不得代替这两条实测 |
| 构造两个声明分别经重复边和循环依赖同一缺失绑定，再加入未解析动态分派 | 唯一缺失绑定为一，静态影响声明为二。只复现一条时实测受阻为一，动态候选保持未知 |
| 提供禁用硬件时的异常、无实测收益的手写替代和执行后产生写入的失败调用 | 分列异常与正常支持，缺依据的替代进入迁移清单，写入只发生一次且首错可追踪 |
| 混入引用包作为实现、错误补丁、错误目标、冲突摘要或中断报告生成，再用原输入恢复 | 错配或中断不发布新报告，不改上轮结果。恢复后去重清单可复现 |

审计交付需列出未跑、未知和迁移负责模块，分别关联原始记录。合成负例用于验证工具，完整平台与应用行为继续按 TEST-049～053 验收。
