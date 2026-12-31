# 从宿主的一次调用推导 NovaCLR 架构

后续[三项核心机制研究](runtime-core.md)使用更新的 LeanCLR 提交，继续比较指令表示、类型身份及执行帧。下文固定在整机选型时的对应版本。

2026-12-29 · [实物证据与复核步骤](../evidence/kernel-inputs.md) · [目标架构](../architecture/ARCHITECTURE.md) · [选型提案](../adr/0010-method-preparation.md)

**评审建议**　保留独立装载标准 DLL 的能力。把能在执行前解决的问题放在准备阶段，把依赖实际对象、线程和调用顺序的问题留在执行阶段。二者通过带类型的受检方法和显式运行时契约衔接。解释器采用紧凑的槽位指令，AOT 在离线阶段按需要做更重的优化。先验证一条方法从输入到结果的完整责任链，再决定性能优化和发布制品格式。

## 一、把问题还原成五个可观察结果

假设没有任何已有源码。一个原生游戏宿主加载插件，在进入场景前解析规则，随后每帧重复调用，最后关闭场景。它需要知道能否执行、首帧会发生什么、一次调用做了什么、对象为什么仍存活，以及何时可以释放所有资源。由此推导以下约束。

| 宿主能观察的事实 | 如果做错会发生什么 | 最小机制 |
| --- | --- | --- |
| 相同字节在不同加载作用域可绑定不同依赖 | 不同插件读写同一静态字段 | 映像、定义、闭合实例、执行入口分别命名，状态归上下文 |
| 调用前可发现确定性缺件，调用中仍可能遇到新接收者或新的泛型实例 | 把预检通过误解为帧内不会再做方法准备 | 普通调用验证有限确定直调区，报告守卫。只有完整验证、备齐并持有有限全闭包才承诺执行时不新增准备 |
| 写入、异常过滤器、finally 和回调次数可观察 | 结果对了，物品却扣了两次 | 后端只在入口选，VM 维护逻辑调用栈和两阶段异常处理 |
| 只有数组内部引用存活也必须读到正确对象 | 回收过早或所有数组永久存活 | 布局图、帧活跃图、派生地址所有者三者同时存在 |
| 宿主控制加载、执行预算和关闭 | 一次长循环、阻塞或回调让退出失效 | 按[宿主生命周期](../design/024-host-lifecycle.md)停止接收新工作，允许已租用的操作完成必要交接，外部注销确认和在途排空后才释放资源 |

[独立宿主](../product/features/m1.md)、[NovaEngine 接入故事](../integrations/novaengine.md)和[产品范围](../product/PRD.md)提供场景。独立 C11 宿主是首个验收者。游戏帧预算、真实设备和首包大小尚没有在本内核上实测，不据此宣称实时保证。

**哪些选择可以改**　目标是 .NET 10 BCL、C# 14、原生嵌入、自主执行、允许解释和选择性 AOT。C++17、CMake、版本化 C ABI 与受检寄存器 IR 是已采纳的工程基线。可以评估替代技术，改动已采纳项要记录理由。具体对象头、序列化 IR、永久缓存、一个进程允许几套上下文或是否提前编译全库，都不是由上述场景必然推出的。旧实现的成本不进入本次比较。

### 假设从空目录开工，还会保留哪些工程选择

先把产品约束与可替换实现分开。能把标准 DLL 交给独立 SDK、按 CLI 语义得到一次结果、允许陌生闭合类型进入，这些是用户可以验证的承诺。实现语言、指令宽度和文件格式由成本决定。按同一组承诺重新判断三处工程选择。

| 问题 | 判断依据和选择 |
| --- | --- |
| 是否先设计新的业务字节码包 | 已知输入就是标准 DLL。强制转包会给所有用户增加一次构建和一套版本匹配。首版直接读取 DLL。内部编码从首次交付起就允许变化 |
| 宿主能否直接操作 VM 的 C++ 对象 | 所有权、关闭时机和宿主编译器不应由内部对象布局决定。选择固定宽度的 C 函数表和代次句柄。一次调用要承担检查与转换成本，先测再增加批处理 |
| 主体是否必须用 C++ | 语言可以替换。C++17 的实际理由是让宿主工具链、静态库、离线生成代码和跨目标构建共用一条原生链接链路。代价是需自证位宽、生命周期与别名正确。采用 Rust 仍需明确跨语言 ABI、托管根和可恢复帧，手写 C 则需显式管理更多资源释放。若所有权验证或工具链成为主要风险，优先以只读 PE/CLI 解析器作为可独立替换的试验单元 |

## 二、有哪些架构可选

先按硬约束排除，再比较可测代价。没有任何一项以未经测量的吞吐或代码量取胜。

| 候选 | 任意受支持标准 DLL 进入独立宿主 | 冷启动与重复调用 | 泛型、反射及跨目标约束 | 结论 |
| --- | --- | --- | --- | --- |
| 嵌入微软 VM 或其他 CLR | 可借外部执行 | 由外部运行时决定 | 对照有价值，但失去自主执行 | 排除为产品内核 |
| 仅离线闭世界 AOT | 未知 DLL 须重新发布或增加解释能力 | 可前移大量工作，增加构建、符号及制品管理 | 必须预先确定组合与运行时所需元数据 | 保留作部署优化，不作为唯一入口 |
| 原始 CIL 栈解释器 | 可支持 | 无需完整转码，重复路径上可能反复解码和解析 | 另做 AOT 时仍需恢复类型、控制流、异常与根事实 | 作为成本下界的概念参照，避免自建第二套语义 |
| 在线原生 JIT 为中心 | 原生平台可行 | 可能换取热路径吞吐，增加编译延迟和机器码管理 | Web 与受限发布目标还需另一种执行能力 | 先不承担这一后端 |
| 所有方法预先转成同一富 IR 并常驻 | 可支持 | 启动和常驻随整个输入扩大 | 未触达的框架依赖也容易变成准备负担 | 仅对小而封闭的入口集合考虑提前准备 |
| **按入口准备，受检语义共享，物理编码分离** | 可由同一前端直接接收 DLL | 付出准备、缓存和失效管理，宿主可决定何时做 | 未决边显式保留，AOT 只承接已证明的子集 | 推荐。先证明语义和代价，再扩充缓存与优化 |

微软 [Native AOT 的部署限制](https://learn.microsoft.com/en-us/dotnet/core/deploying/native-aot/)说明纯发布时编译在动态装载与值类型泛型上的取舍。它不能证明所有 AOT 都受同一限制。[ReadyToRun 格式](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/readytorun-format.md#L170-L215)则展示了导入槽和预先或延迟修正。NovaCLR 可借用“先存符号、后绑定”的思想，首期没有理由实现其文件格式或依赖在线 JIT。

## 三、相同输入让候选方案暴露什么

### 1. 闭包的范围比是否缓存更重要

微软实现包静态清点得到 131,802 个方法体。全部展开的假设成本和局限见[取证第 2 节](../evidence/kernel-inputs.md)。若把整个程序集视为同一个必须完全就绪的单元，一个从未触达的接口或平台服务就可能阻断纯标量函数。相反，若直到每个 call 才解析所有直接依赖，前一条写入已经无法撤回。

推荐按入口区分**验证范围与代码驻留范围**。先标记所有合法可达分支，包括异常和类型初始化，再处理绑定明确的调用。只能依据已锁定的类型与目标事实消去不可能路径。不能从参照输入或历史调用分布推导不可达。定义、绑定和真正执行各出一份可关联记录。

按[当前准备提案](../design/015-single-kernel.md)，普通调用先验证有限确定直调区，区内代码按需生成。实际接收者决定的目标、经参数流分析识别的泛型递归扩张可设守卫，跨边时按实际实例验证下一直调区。即使程序仅递归两次，静态预展也可能没有终点。不能据此判为非法程序，也不能因预算不足而将固定依赖改作守卫。

[建议性预热与严格准备](../adr/0010-method-preparation.md)是两种待评估的扩展。预热按项报告，产物可被驱逐。严格准备须证明目标集合有限，覆盖所有候选并持有整个闭包的入口与绑定，执行期间不再新增验证、发射或绑定。类型初始化、对象分配、GC、用户代码耗时和系统调用仍可能发生。首版宿主接口不承诺提供这两项扩展。

### 2. 从 Array.Fill 反推 VM 的最小原语

在[本批 IL](../evidence/kernel-inputs.md) 中，Fill 链的前三种方法与 Interior 链的回收调用提供了四种不同的实现形态。

- 带 Intrinsic 标记但保留完整托管算法的 SpanHelpers.Fill。
- 有 IL 但直接调用自身的 `GetArrayDataReference<T>` 和 `IsReferenceOrContainsReferences<T>`。
- 本批 IL 会抛出平台异常、由执行环境提供真实语义的 `Unsafe.Add<T>`。
- 带有托管包装但最终进入 QCall 的 GC.Collect。

因此，入口分类必须从受信框架的身份、签名、实现契约和目标布局得到。先识别需要 VM 语义的调用，再展开托管依赖，否则自调用占位体会被当成合法递归。按标签全部原生化又会丢失真实算法。最小原语应该是取得数据起点、查询布局、受管地址运算、带屏障的通用存储和回收请求。每个原语可以被不同的用户方法和框架方法复用。

### 3. 一个反例决定调用栈归属

设上层有过滤器，下层在 try 中写入 1 后抛错，finally 将值改成 2。过滤器只在读到 1 时匹配。若下层先清理再把错误返回给上层，就会选错处理器。若下层是 AOT、上层是解释器，问题完全相同。微软 [异常分派实现](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/exceptionhandling.cpp#L550-L599)区分查找和展开，[过滤器规则](https://learn.microsoft.com/en-us/dotnet/standard/exceptions/using-user-filtered-exception-handlers)还要求正确对待过滤器自身抛出的托管异常。

[补充实测](../evidence/kernel-inputs.md)让过滤器返回真、过滤器抛错、下层清理改抛新异常。三次返回值均为 2，进入的处理器各不相同。只对比程序输出会让三种错误实现也有可能通过。

结论是必须在处理器选择完成前保留待展开帧的清理、局部和根。可以用原生栈的专属展开设施、可恢复的显式帧，或两者混合。推荐先由 VM 维护可暂停的逻辑帧。含 EH 或回调的编译方法需要可恢复位置。暂时无法提供的 AOT 方法应在进入前选解释路径，不能在异常时从头执行。验证跨帧反例优先于实现完整 AOT 编译器。

### 4. 同宽不能替代身份，地址不能替代所有者

Statics 中 int 与 uint 位宽相同，静态字段必须独立。Interior 的 Node& 指向数组里的槽，即便 Node 存活，丢掉数组仍会破坏读写。对这些场景，统一对象头或统一寄存器宽度都不够。需要分别描述逻辑身份、目标布局、引用槽、借用来源和活跃时间。[.NET 的 CLI 增补](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/specs/Ecma-335-Augments.md#L864-L925)补充按引用字段与泛型约束。[LLVM 的派生地址说明](https://llvm.org/docs/Statepoints.html)展示了从地址数值反推基对象的局限。这里借用的是所有者约束，不要求使用 LLVM 或移动回收。

## 四、从上游挑机制

| 可定位的上游设计 | 采用的机制 | 明确舍弃或推迟的部分 |
| --- | --- | --- |
| LeanCLR Minimal [转换器](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/interp/transformer.cpp#L2050-L2075)与[方法准备](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/interp/interpreter.cpp#L26-L57) | 将参数、局部、基本块、异常和解释产物放到方法准备流程 | 不把解释产物指针当作跨构建方法身份 |
| LeanCLR Minimal [调用参数根](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/interp/machine_state.h#L14-L58)、[服务注册](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/bcl/coreclr-net10/registrations.cpp#L14-L68)与[AOT 注册](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/metadata/aot_module.cpp#L18-L47) | 边界显式发布根、按服务类别注册、整批验证后发布 | 不照搬静态表的所有权和目标 ABI |
| LeanCLR Full [执行权](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/vm/execution.h#L191-L242)与[根登记](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/vm/gc.cpp#L32-L48) | 线程附着、访问堆和阻塞分开 | 不提前引入复杂并行调度，不把 Full 的观察外推到 Minimal |
| CoreCLR [类型装载阶段](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/type-loader.md#L128-L155)、[方法描述](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/method-descriptor.md#L76-L91)、[共享泛型](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/shared-generics.md#L15-L36) | 声明可先于完整布局，方法入口可迟于身份存在，代码共享仍需精确实例环境 | 首期按实例生成，暂不做全套泛型共享和跨构建字典 |
| .NET 10 [CoreCLR 解释编译器](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/interpreter/compiler.cpp#L1178-L1215)与 [Mono 转换器](https://github.com/dotnet/runtime/blob/v10.0.14/src/mono/mono/mini/interp/transform.c#L1-L30) | 从 CIL 得到可信中间信息，再分配位置并编码 | 不假设两者拥有共同字节码，不引入第二个 BCL |
| [JavaScriptCore 字节码与元数据表](https://webkit.org/blog/9329/a-new-bytecode-format-for-javascriptcore/) | 热指令流保持只读，解析缓存和统计旁置 | 只借鉴数据布局，动态语言的对象模型不适用 |
| [Emscripten 函数签名约束](https://emscripten.org/docs/porting/guidelines/function_pointer_issues.html)及 [WebAssembly 内存增长](https://developer.mozilla.org/en-US/docs/WebAssembly/Reference/JavaScript_interface/Memory/grow) | 桥两端精确匹配，JS 访问层按内存状态更新视图 | 不靠强转调用，不能将 Windows x64 的帧、对象或机器地址直接复用 |

## 五、什么会改变建议

| 选择 | 当前建议和代价 | 需要怎样的反证 |
| --- | --- | --- |
| 受检寄存器 IR | 共享指令语义和数据流，前端付转换代价 | 若小方法的准备时间或常驻编码超过宿主预算，先测直接从同一验证结果生成更薄的槽位码。修改既有 IR 决策须另评审 |
| 不可变代码与可变旁表 | 便于独立失效和定位，多一次索引访问 | 若有实际硬件计数与分派测量证明旁表为瓶颈，比较按热点合并局部数据，保持身份和失效不变量 |
| 先单实例化 | 容易保证布局与根图精确，闭合组合多时增加内存 | 按库统计唯一实例、重复体字节和字典读取。只有共享节约覆盖间接访问和验证成本才引入 |
| 非移动精确 GC | 简化内部引用和外部调用，可能增加碎片与长暂停 | 比较相同活对象图、分配尺寸、回收后可用块与最大暂停。先解决存活集，再分别评估增量和移动 |
| 延后持久化准备包 | 避免先承担反序列化、失效和发布协议 | 若反复进入场景时准备成为主要成本，先试有界内存复用，再测同一语义生成的只读预处理包 |
| C++17 与生成 C++ | 可沿用同一目标工具链和显式根协议，需封装所有权、数值与异常边界 | 若原型不能表达可恢复帧、编译体积或工具链耗时超过目标，再比较直接发射、LLVM 或不同实现语言。更换语言不能代替上述语义证明 |

具体对照按[验证计划](../development/kernel-validation.md)实施。这是设计审查，尚未取得新内核的性能曲线。只比较同一实现中的策略、官方参照和预先写明的断言。没有任何双内核验收步骤。
