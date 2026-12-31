# 从一次浅复制反推对象模型、调用 ABI 和 CoreLib 边界

2026-12-29 · 评审研究 · [上篇 · 指令、类型与根](runtime-core.md) · [真实输入与复核步骤](../evidence/corelib-boundaries.md) · [实施单](../tasks/055-single-kernel.md)

## 1. 先确定不可牺牲的行为

在 NovaCLR 自己的 VM 上执行 .NET 10 托管实现，允许解释与选择性 AOT，面向 Windows x64 和 Wasm32。按[单内核决策](../adr/0009-single-kernel.md)从零设计。裁决依据依次是可观察语义、对象与地址存活、可独立实现、跨目标可验证性，最后比较启动、体积和热路径成本。语义失败的方案没有资格凭性能胜出。

| 必须能回答的问题 | 推荐方案 | 详细约束 |
| --- | --- | --- |
| 拿到一个引用，能否唯一确定可读写范围、实际类型和全部引用位置 | 引用指向稳定类型指针，前一字存状态。布局按目标计算，私有元数据访问单独审核 | [ADR-0014](../adr/0014-object-model.md) · [对象模型](../design/019-object-model.md) |
| 同一调用从解释切到编译入口后，何时读参数、何时写结果、谁持有根 | 先固定闭合调用形状，再用调用者的独立返回区和有限个包装入口对接机器 ABI | [ADR-0015](../adr/0015-managed-abi.md) · [调用 ABI](../design/020-managed-abi.md) |
| 在无法运行任何托管代码时，怎样识别能调用的第一个框架方法 | 先构建纯描述和服务计划。建立根后激活最小实例。默认保留托管算法，逐边声明必需操作 | [ADR-0016](../adr/0016-corelib-bootstrap.md) · [引导与服务](../design/021-corelib-bootstrap.md) |

[ECMA-335](https://ecma-international.org/publications-and-standards/standards/ecma-335/) 的类型、方法调用与指令语义和[公开方法约定](https://learn.microsoft.com/en-us/dotnet/api/system.object.memberwiseclone?view=net-10.0)约束程序可观察的结果。具体微软实现 DLL 额外带来私有布局和运行时假设。前者要求行为相容，后者要求对实际使用的每一项假设给出实现、等价转换或拒绝的依据。

**取证边界**　以下 LeanCLR 源码固定到 [f8cd639](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/runtime.cpp#L455-L498)，CoreCLR 固定到 [.NET v10.0.14](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/appdomain.cpp#L987-L1090)。读取源文件只能确认存在某种实现，实际命中需要运行轨迹。微软文件的静态计数与 IL 见[双目标记录](../evidence/corelib-boundaries.md)。下文的方案与反例属于设计推导，尚无 NovaCLR 性能或兼容率结论。

## 2. 用一条调用排除三个看似简单的答案

下表沿用原研究的 Windows 实现包。[后续同补丁取证](../evidence/kernel-contracts.md)显示，Android arm64 候选的分配服务也经槽写回，NativeAOT iOS arm64 候选却按对象与数组分别调用直接返回引用的服务。即使目标同为 64 位，首次取得新引用的位置也会改变。[调用交接](../design/020-managed-abi.md)必须按真实签名验证。移动端两份文件只作静态对照。

选择 `Cell<Node>[]` 的浅复制。先存下源数组和其中一个 Node，在副本中替换另一个元素，再修改共享的 Node。外层元素槽应独立，内层对象仍共享。源对象可能已有身份哈希，克隆不能继承它的同步状态。哈希值本身允许碰撞，须用引用相等与实际字段写入判别。

| 沿微软 IL 的顺序 | 可观察要求 | 可以立即排除的做法 |
| --- | --- | --- |
| Array.Clone → Object.MemberwiseClone | 返回与源同一运行时类型的新对象，保留托管分支 | 见到 Intrinsic 就整体替代，导致执行来源失真 |
| 局部 0 先存 this，取局部地址交给分配服务 | 源与新对象必须同时可达。服务通过槽写入，返回类型为 void | 只按值传对象，或把对象引用和引用槽地址当作同一类根 |
| 查询原始数据长度和两个 byte& | 复制不包含类型和身份字。内部地址在服务和停顿后仍指向原所有者 | 从分配块长度猜测复制范围，按固定头长跳过任意对象 |
| 读取 ContainsGCPointers | 同宽的引用与数值数组要选不同分支 | 令私有 MethodTable 指针直接指向 NovaCLR 的类型结构 |
| 执行带屏障移动或无引用移动，提交结果 | 批次间可回收，未完成结果不得被上层当成有效返回 | 将整条链归并为一次无条件的字节搬运 |

再将元素换成 `Cell<int>`，并在 32 位模型上计算。两者同宽，根图和分支必须改变。这个反例把对象布局、受管调用和服务资格放在同一条路径上检验。

**本轮发现的一处反例。** [微软批量移动](../evidence/corelib-boundaries.md)按字节轮询。x64 上从长度区开始复制 1,024 个双引用元素时，第一次轮询发生在最后一个元素的两个引用之间。此前假设所有可暂停复制都以完整元素分批会拒绝这条合法路径。[帧协议](../design/018-frame-roots.md)据此要求每个引用槽在轮询点完整、可达且已执行必要屏障，允许复合元素只写入部分字段。

## 3. 对象模型决定哪些托管 IL 可以原样执行

**LeanCLR。** [RtObject、数组与字符串](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/rt_managed_types.h#L63-L82)从类型和同步字段开始，数组还带 bounds 和长度。主要起点由[本地字段偏移](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/rt_managed_types.h#L123-L140)计算。另有[字符串偏移适配](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/icalls/system_runtime_compilerservices_runtimehelpers.cpp#L40-L46)、[数组数据入口](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/intrinsics/system_runtime_interopservices_memorymarshal.cpp#L65-L81)及 [Nullable 装箱处理](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/object.cpp#L115-L171)。这种布局直观，运行时和适配层共同决定私有数据如何被看到。不能只搬运一个 C++ 头部就期望微软常量与之吻合。

**CoreCLR。** [对象基点与前置头](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/object.h#L85-L140)把类型指针放在引用指向处。[同步状态](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/syncblk.h#L87-L124)、[数组组件数](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/object.h#L532-L560)、[字符串长度和首字符](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/object.h#L868-L890)各自有位置约束。[数组分配](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/gchelpers.cpp#L624-L705)还需处理目标大小限制。由此能解释实际 DLL 中的首字符常量。微软的最小对象大小、同步位分配和方法表结构仍属其自身实现。

**选择。** 物理上对齐托管实现最频繁直接观察的部分，包括引用基点、原始数据、字符串和受支持数组的相对起点。独立设计类型表和 GC 描述。常用字段读取不经句柄二次间接。身份哈希和将来的锁按需使用附表。类型指针以外的私有读取进入受限语义审核。

| 同一标准 | 正向双字头并适配 | 复刻完整微软私有布局 | 推荐的引用基点和受限私有查询 |
| --- | --- | --- | --- |
| 不改原 DLL 的数据常量 | 字符串等需额外转换并防止遗漏 | 适配该版本时直接吻合 | 优先满足数据常量，其他访问逐项验证 |
| 跨目标和补丁 | 自有对象简单，适配依赖跟随 DLL | 大量内部约束同步变化，含 VM 私有指针 | 只验证可达读取的前置条件，遗漏时拒绝 |
| 常见路径成本 | 直接读类型，附加转换看路径 | 直接读取，描述和维护成本需计入 | 直接读类型。按需建附表，查询在准备期降为验证过的操作 |

单字头加全局身份附表也可满足上述基点条件，节省一字的上限受对齐影响。先统计小对象占比、块取整、附表命中及管理开销。只有总驻留和常见操作实测占优时再替换。压缩引用还会改变字段宽度、数组步长和 byref 交互，需要独立布局版本。

## 4. 调用 ABI 先描述值与所有权，再选择物理位置

**LeanCLR。** [RtStackObject](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/interp_defs.h#L10-L31)以 8 字节单元组织数据。[通用调用原型](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/metadata/rt_metadata.h#L512-L528)携带方法指针、信息、实参和返回视图。[部分调用路径](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/interpreter_handlers.inc#L4545-L4587)在调用前保存必要状态，把同一 frame_base 作为输入与输出。另有[可选 AOT 返回编码](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/codegen/aot_result.h#L18-L150)和[状态加调用者输出指针](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/codegen/aot_result.h#L182-L194)。前者说明热点可以单独改物理表示，后者将失败与有效输出区分开。共享输入输出范围需要明确的最后使用点。

**CoreCLR。** [托管 ABI 的 this 和泛型上下文](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/clr-abi.md#L60-L90)说明同一机器入口未必唯一标识闭合实例。[间接传值、返回缓冲和窄标量](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/clr-abi.md#L127-L158)说明一个机器地址可能代表副本，也可能代表调用者可见的别名。平台约定还要服从 [Windows x64](https://learn.microsoft.com/en-us/cpp/build/x64-calling-convention?view=msvc-170) 的类型分类。Wasm 的[间接调用](https://emscripten.org/docs/porting/guidelines/function_pointer_issues.html)尤其需要匹配函数指针类型。

**选择。** 对每种闭合签名只定义一套托管传递和退出规则。解释器直接使用帧位置。跨后端先走精确原型的通用交接，机器 ABI 交给目标编译器处理。特化只改变具体位置和搬运次数。公开 C 头只承诺版本化句柄和受支持的调用子集。

| 候选 | 代价在哪里 | 决定性检验 |
| --- | --- | --- |
| 每次调用分配通用参数对象并装箱 | 短调用分配、装拆箱与根膨胀，借用还需额外协议 | 纯标量递归与可写别名。首期排除 |
| 所有调用都走固定字节区 | 简化桥接，解释器内部也要反复搬运 | 保留为跨后端基准，同后端允许直接建立接收帧 |
| 为每个签名生成精确机器入口 | 可减少搬运，首次生成和代码体积随签名增加 | 先量化跨边界热度、调用耗时及体积，后续按收益选用 |
| 直接沿用某个 CLR 的机器寄存器约定 | 对应 JIT、GC 与异常机制必须一并满足，目标间差异大 | 本项目没有与其机器代码互调用途，排除 |

反例是把同一大结构体既作为值传入又作为 ref 传入。服务先经 ref 修改再抛出。按值观察必须仍是旧值，别名可见新值，接收区没有已提交结果。机器层即使三个位置都传地址，VM 仍需知道三种不同权限。

## 5. CoreLib 的启动和服务选择属于同一依赖问题

**LeanCLR。** [运行时初始化](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/runtime.cpp#L462-L498)先建立子系统和注册，再加载核心库、初始化基础类型与数组、验证托管布局，随后建立字符串、异常等服务。[CoreLib 适配](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/corlib.cpp#L192-L240)检查位宽和特定字段，[空字符串](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/rt_string.cpp#L53-L75)有显式初始化。对象复制同时能找到[内建入口](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/intrinsics/system_object.cpp#L56-L92)和[接收对象槽的 QCall 适配](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/pinvokes/coreclr_qcall.cpp#L4095-L4125)。两份实现并存只能说明有候选，具体入口须看解析和执行证据。

**CoreCLR。** [系统域启动](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/appdomain.cpp#L878-L904)先载入基础类型，再建立预分配异常及特殊对象，随后激活系统程序集。[基础类型顺序](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/appdomain.cpp#L987-L1090)包含为解除依赖环而提前加载 Int32 的处理。[CoreLibBinder](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/binder.cpp#L27-L81)承担特定身份的查找与缓存。运行时还分别处理[内部调用解析](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/ecall.cpp#L211-L270)、[QCall 交接约束](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/qcall.h#L35-L86)和[导入映射](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/qcallentrypoints.cpp#L403-L410)。这些都是[CoreLib 与引擎协作](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/coreclr/botr/corelib.md#L14-L57)的实现细节。

**选择。** 为每个启动依赖指定最早合法阶段。先有唯一声明，再有可读的精确布局。服务表和方法准备只消费描述。在首个安全根建立后，才能让需要堆的服务工作。名称和元数据特性都不足以授权内部服务。

当前[引导提案](../design/021-corelib-bootstrap.md)把依赖用途的证明和拒绝留在调用者的具体使用点。浅复制获得查询引用布局的许可，不会自动授权 GetType 构造托管类型对象。[能力探针](../design/022-runtime-capabilities.md)同样要核对实际读取路径。以[本批 Windows x64 的 IL](../evidence/kernel-contracts.md)为例，动态代码开关由类型初始化器读入静态字段，表达式树的无参 Compile 据此选择编译路径。若初始化前仍可改变开关，准备器不能仅凭默认配置排除另一条分支。

| 策略 | 能提前发现什么 | 首次使用风险 |
| --- | --- | --- |
| 启动时准备整个 CoreLib | 大范围暴露缺项 | 与入口无关的平台方法也会阻断标量用例。x64 单库已有四万余个方法定义 |
| 全部延迟到执行 | 加载成本低 | 首次分配、异常或回调时可能又请求未就绪的类型或服务，错误晚于业务写入 |
| 最小引导集加请求闭包 | 启动环、确定的依赖缺口与平台差异可提前诊断 | 需记录最早可用阶段、未决边、实际效果与失败路径。推荐 |

同一条 IL 中先保留真实包装器，再根据实际需要接入服务。例如 `GC.Collect()` 的公开入口与真正导入之间有参数转换。又如 `GetMethodTable` 自调用占位虽有 IL，却不能沿普通递归执行。若没有消费证明，声明为未支持比返回形似有效的指针更可控。

## 6. 如何证伪这套组合

1. **对象。** 用两目标的布局账本和错位宽文件检验所有直接读取。记录所需私有表字段的去重数、每次补丁受影响的方法和首个无法等价转换的位置。若大量可达读取必须保留真实表身份，重开受限只读投影的选型。
2. **调用。** 对固定输入比较同后端直接交接、通用包装、热点定型包装。分开统计快照、结构体复制、根图、包装器体积、调用深度和稳态耗时。任何别名、异常或回调差异都淘汰该优化。
3. **启动。** 对标量、Interior、Fill、Dispatch 和浅复制分别统计准备前后的类型、方法、服务、私有依赖及首调耗时。断开当前直调区的一项必需服务和一项无关服务。前者应在进入该区前失败，后者应允许独立入口。
4. **联合。** 在分配前后、回写、批次边界与返回交接强制收集。源对象、目标和共享子对象的存活关系、身份、可见写入及执行来源必须同时成立。详见 [O、A、B 验证矩阵](../development/kernel-validation.md)。

实施顺序从[单内核实施单](../tasks/055-single-kernel.md)读取。三份 ADR 各自评审。即使调整状态字或包装器表示，其他模块仍可依靠同一套布局事实、调用语义与服务声明工作。
