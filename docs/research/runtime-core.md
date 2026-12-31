# 从三种程序行为选择解释器、类型系统与 GC

续篇沿[浅复制和收集服务](runtime-boundaries.md)检查执行帧怎样交接对象、值和内部服务。

2026-12-29 · [整机选型](kernel-options.md) · [实测输入与复核口径](../evidence/kernel-inputs.md) · [目标架构](../architecture/ARCHITECTURE.md) · [验收矩阵](../development/kernel-validation.md)

**结论**　以闭合方法为验证和编码单元。用按作用域驻留的类型实例确定每个值的含义，用受检指令确定值何时产生、存放和失效，用安全点图说明控制权交出时哪些位置仍能到达对象。三者各自有唯一的事实来源，解释和离线 AOT 均在交付物生成后核对这些事实。详情见[解释器](../design/016-slot-interpreter.md)、[类型](../design/017-type-system.md)、[帧与根](../design/018-frame-roots.md)。

## 1. 先从一个反例推导边界

宿主传入一个新结构体作为数组元素。程序取出元素中某个字段的引用，将它交给另一方法。该方法触发回收，然后从该地址读取刚刚写入的对象。类似路径已经出现在 [Interior](../examples/kernel/KernelCases.cs)。假设准确知道运行时的指针宽度，仍有三个问题无法由宽度回答。

1. 该字段装的是整数、对象引用，还是可修改的地址。定义来自哪个模块，泛型替换后答案是否改变。只有装载和类型系统能决定。
2. 调用前某条指令读到的值是否还在原位置。复制结构体后再改字段，原副本应看到哪个值。只有验证与位置分配能回答。
3. 即使对象自身仍然活着，存放引用的数组可能消失。发生异常时，过滤器或 finally 还可能读取原来不走正常返回路径的局部。只有掌握暂停位置、所有者和清理状态的执行器能给 GC 完整答案。

由此得到设计的顺序。先让布局、值语义和借用可表达，随后确定执行编码，最后优化缓存和调度。只要新增的合法闭合类型仍迫使解释循环或 GC 识别具体类名，边界就需要重审。

## 2. 源码取证范围

此次固定 LeanCLR [CoreCLR Minimal f8cd639](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/README.md#L9-L24) 与 [Full 56ca067](https://github.com/focus-creative-games/leanclr/blob/56ca06788ac0e5f45e7c648798e33de9e8a9e7b9/README.md#L9-L24)。这两个分支使用自研 VM 和 .NET 10 类库。前次[四分支研究](leanclr.md)及[整机调研](kernel-options.md)保留原修订。上游分支说明与旧架构页有差异时，核对具体配置和源码。Full 的[构建限制](https://github.com/focus-creative-games/leanclr/blob/56ca06788ac0e5f45e7c648798e33de9e8a9e7b9/src/runtime/CMakeLists.txt#L30-L58)单独看待。微软源码固定为 dotnet/runtime v10.0.14。下文提到的 CoreCLR 解释器指该版本的可选解释器实现，不主张微软默认使用它执行全部托管代码。

本次做了静态源码审查和实现包清点。已实测的微软参照另列于[证据页](../evidence/kernel-inputs.md)。没有本地运行 LeanCLR，没有把另一运行时的吞吐、指令宽度或测试数量推成 NovaCLR 的性能。

### 解释执行

| 观察 | 机制 | 我们的取舍 |
| --- | --- | --- |
| LeanCLR [入帧](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/machine_state.cpp#L325-L374)、[转换](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/transformer.cpp#L2201-L2222)、[编码](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/transformer_encode.cpp#L124-L180) | 入帧缺解释产物才初始化。设置参数、局部、基本块和异常区，形成类型化指令，位置稳定后修补跳转。调试及 AOT 异常恢复会影响可用优化 | 采用按需编码、修补分支和小型热循环。保留独立、可丢弃的受检 IR，最小位置与安全点信息随代码存活 |
| LeanCLR [分派](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/interpreter.cpp#L547-L581)与 [LeanAOT 发射器](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/leanaot/LeanAOT.ToCpp/MethodWriterBase.cs#L3320-L3451) | 解释端 16 位操作码、四字节对齐，支持不同分派方式。离线生成器另读 IL 指令和操作数 | 先用可移植 switch。两端从同一前端生成的语义起步，避免分别解释前缀、溢出和别名 |
| CoreCLR [编译步骤](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/interpreter/compiler.cpp#L1266-L1320)、[操作描述](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/interpreter/intops.def#L231-L254)、[代码发射](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/interpreter/compiler.cpp#L882-L914) | 生成 IR 后分配偏移、修正初始化范围、再发射。操作定义描述目标、来源和操作数，代码区以 32 位字组织 | 借鉴语义和物理位置分开、统一指令描述。指令宽度通过本批输入验证。这里不要求引入 JIT 接口 |

**选择**　在原始 CIL 栈循环、常驻富 IR、紧凑槽位码之间，优先槽位码。栈循环初期转换可能较少，但重复调用不能省掉验证、根和异常信息。常驻富 IR 调试方便，工作队列、边和临时值会留在热路径。静态清点中 985,852 条读写参数与局部的指令给消除搬运留下机会。88,622 个小于等于 32 字节的方法体也提醒我们控制每方法固定成本。即便每方法只多 32 字节，若给全部方法分配也要约 4.02 MiB。这是条件估算。优先延迟分配，编码宽度用实测裁决。

### 元数据与类型

| 观察 | 机制 | 我们的取舍 |
| --- | --- | --- |
| LeanCLR [分项建类](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/class.cpp#L422-L455)、[字段与布局](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/class.cpp#L837-L940)、[运行时描述](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/metadata/rt_metadata.h#L565-L590) | 按父类、接口、字段、方法、虚表等建立信息。方法描述能直接抵达调用指针与解释产物 | 借鉴紧凑索引和按职责建立描述。将可驱逐代码、静态状态与类型身份分开管理 |
| LeanCLR [闭合类](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/generic_class.cpp#L36-L66)、[闭合方法](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/generic_method.cpp#L22-L108)、[接口分派](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/method.cpp#L83-L144) | 缓存泛型实例和方法，按闭合接口找到实现与虚槽 | 首期按精确实例驻留，缓存归上下文。声明槽与最终目标分开记录，不能仅看接口名或方法名 |
| CoreCLR [类型加载](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/type-loader.md#L101-L168)、[加载等级](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/classloadlevel.h#L17-L65)、[方法描述](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/method-descriptor.md#L15-L50) | 类型句柄可描述多种类型。父类型确认、依赖加载与最终就绪逐步推进。方法描述无需缓存所有低频元数据 | 采用分阶段可读性和按需成员索引。首版封闭输入，省去复杂并发装载与跨作用域共享 |
| CoreCLR [泛型字典](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/shared-generics.md#L7-L45)和[接口调度](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/virtual-stub-dispatch.md#L106-L153) | 共享代码仍需取得真实类型环境。调用位置可根据接收者缓存结果 | 先准确绑定，再单态缓存。证明重复代码代价足够大后，只测试共享合格的引用实例 |

**选择**　若为每个 TypeDef 全量构造完整运行时类，会预付未访问成员与布局的成本。若只在解释器中维护 Token 到地址的表，则跨模块同号、嵌套泛型、静态字段和接口变体会混淆。保留只读元数据视图，按类型构造键驻留精确身份，按真正需要的阶段请求布局或分派。2,063 个有泛型参数的类型定义和 4,767 个有泛型参数的方法定义只是定义规模，无法推出共享泛型一定节省内存。

[类型服务](../design/017-type-system.md)还要区分三种递归。Int32 的实例字段按 I4 原语确定存储，名义身份另行核验。真正通过实例字段内联自身的值类型没有有限布局，必须拒绝。泛型方法以更深的类型实参再次调用自身，则由[方法准备器](../design/015-single-kernel.md)分析增长和守卫，不能沿用布局环的拒绝规则。

### 帧、根与异常

| 观察 | 机制 | 我们的取舍 |
| --- | --- | --- |
| LeanCLR Minimal [参数与帧扫描](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/machine_state.cpp#L72-L179)、[局部范围](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/transformer_emit.cpp#L1405-L1439) | 参数可按类型访问。解释帧排除已知数值局部，部分槽位仍按候选引用扫描 | 借鉴显式根作用域。首版用类型精确的根位置，避免把数值当对象。精确描述引用种类和最小化存活期是两个不同要求 |
| LeanCLR [AOT 异常契约](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/docs/coreclr-net10-aot-contract.md#L28-L56)与[现场生成](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/leanaot/LeanAOT.ToCpp/MethodWriterBase.Exceptions.cs#L30-L57) | 支持的形态在异常处保存参数、局部与抛出位置交给解释器，复杂形态在编译选择时处理 | 采用准确续点和副作用不重放。首版不做执行中切换后端。由 VM 保留逻辑帧，同一后端按对应续点继续 |
| CoreCLR 解释器 [GC 信息](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/interpreter/compiler.cpp#L1053-L1115)、[结构体槽](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/interpreter/stackmap.cpp#L39-L78)与[安全点](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/interpexec.cpp#L952-L957) | 区分对象、内部指针、结构体内的引用。全局槽与按活跃区间报告的槽并存。解释循环可轮询 | 保留显式位置和类别。借用另带所有者。先实现非移动全量标记清扫，不复制微软的原生栈编码或收集器 |
| CoreCLR [异常分派](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/exceptionhandling.cpp#L607-L657)、[暂停与恢复](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/gcenv.ee.cpp#L38-L74)和 LeanCLR Full [执行范围与等待](https://github.com/focus-creative-games/leanclr/blob/56ca06788ac0e5f45e7c648798e33de9e8a9e7b9/src/runtime/vm/execution.h#L203-L273) | 搜索与展开分开。暂停、阻塞、恢复都需要可枚举的线程状态 | 保留搜索中的下层帧，在阻塞前发布根。早期单所有者，先验证协作暂停，再评估并行 |

**选择**　纯保守扫描较容易部署，无法给等宽整数与唯一内部引用提供强判据。直接复用原生栈展开需要逐平台证明异常搜索、续点和根的同步。首选显式分段帧、少量可暂停位置、类型化根图和非移动堆。成本集中在跨边界存活值、根图字节数以及安全点响应延迟。若只盯着每秒执行的指令数，会漏掉这些成本。

## 3. 三项决定互相限制

```mermaid
flowchart LR
  T["精确类型与目标布局"] --> V["受检值、地址来源、异常边"]
  V --> A["槽位分配及调用参数"]
  A --> I["解释码或 AOT"]
  A --> M["物理根图与续点"]
  T --> M
  I --> F["正在执行的逻辑帧"]
  M --> F
  F --> G["按暂停位置枚举根"]
  T --> G
```

一个布局变更必须使依赖它的字段访问、数组步长、调用传参、值复制和根映射一起失效。一个编码变化只重建受影响的物理位置表和目标制品。一次代码驱逐不清空泛型静态区。一个局部在正常路径已死，但能被过滤器读取，仍需可恢复位置。任何优化都必须能回答这些问题。

[后续实物取证](../evidence/kernel-contracts.md)给出一个更强的反例。Span 清零助手可通过原生整数视图写入含引用的元素。视图只能说明指令如何访存，无法告诉 GC 哪些字是引用。[托管访问提案](../design/023-managed-memory.md)要求保留原存储的所有者与布局，逐次核对范围和权限。即使写入的都是零，也要区分数值字和完整引用槽。

## 4. 建议的决策顺序

先评审同一份 [Interior、Dispatch 与 Clamp 的 IL](../evidence/kernel-inputs.md)，检查三项设计能否各自解释一部分事实并在边界处吻合。按 [R0 至 R8](../tasks/055-single-kernel.md) 实施时，最先交付薄的标量解释路径。类型实例与帧协议随后用小程序验证。延后泛型代码共享、融合指令、增量 GC、原生栈图和可选严格准备凭证。下一步的优先级由[反例及成本实验](../development/kernel-validation.md)决定。

## 5. 作者复核与未测范围

本轮在 NovaCLR 检出修订 0368fc2 的工作区内更新文档。按[清点口径](../evidence/kernel-inputs.md)核对方法总数、IL 字节、五组指令计数与异常区域。逐条对照原始 Clamp 的两个分支目标和[候选编码](../design/016-slot-interpreter.md)的相对位置。上游取证按固定版本查看文件与相关行。文档复验入口是 x64 开发环境中的 `python -B scripts/check_docs.py --all --toolchain msvc`，覆盖范围见[测试规范](../development/TESTING.md)。

这些属于作者自检。原研究对应的 14 项联合验证（I1 至 I4、T1 至 T5、G1 至 G5）为未来实施断言，尚未运行。真实编码宽度分布、类型常驻成本、根图完整性、最大暂停和混调成本均待验证。独立接手验收另计。
