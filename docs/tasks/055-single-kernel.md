# TASK-055 单内核重构实施单

**R5 补充实施顺序**　先按[通用能力分工](077-r5-closure.md)完成 TASK-077 至 079 与 TASK-071 的同一默认候选复验，再重验 R6、R7、R8。后续开发快照仅作回归输入。

[状态](TASKS.md) · [REQ-055](../product/PRD.md) · [ADR-0009](../adr/0009-single-kernel.md) · [BR-055](../domain/business-rules.md) · [DESIGN-015](../design/015-single-kernel.md) · [TEST-055](../development/acceptance.md)

责任角色为运行时维护者。本文拆分实施顺序，不代替任务表更新状态。文档交付与内核研发分开。先读[选型研究](../research/kernel-options.md)、[静态取证](../evidence/kernel-inputs.md)、[架构](../architecture/ARCHITECTURE.md)与[验收矩阵](../development/kernel-validation.md)。

## 目标与边界

从空的运行时目标开始，交付一套独立可嵌入的 .NET 10 / C# 14 运行时。R0 的第一步是纸面推演。首个实现单元只交付构建图、最小 C ABI 生命周期和外部 C11 消费者，暂不冻结完整接口。R1 才开始执行业务 IL。允许重设所有内部接口和公开符号。验收仅使用新内核，禁止拿已有库或调用结果补齐未完成项。

## 前置与现场

先读[根指南](../../AGENTS.md)、[开发环境](../development/DEVELOPMENT.md)、[编码规则](../development/coding-style.md)及将触及目录的 AGENTS.md。检查未提交修改。Windows x64、PowerShell 7、Python 3.11、.NET SDK 10.0.403、微软引用和运行包 10.0.14。原生实现另需 x64 MSVC、CMake 和 Ninja。

在仓库根运行。若 dotnet 位于独立 SDK 目录，使用脚本的 -Dotnet 参数指定该目录中的 dotnet.exe。

```powershell
python -B scripts/check_docs.py
$out = Join-Path $env:TEMP ('nova-ref-' + [guid]::NewGuid())
./docs/examples/kernel/reference.ps1 -OutDir $out
Get-Content -LiteralPath (Join-Path $out 'observed.csv')
```

第一条输出 Docs OK。脚本使用全新目录，编译两个独立程序集，产生 observed.csv 与 hashes.csv。工具或预期不符应停止。不得使用已存在目录覆盖证据。两份程序集仅 KernelCases.dll 交给被测运行时，Reference.dll 只由微软执行。

**准备期自检**　2026-12-29 Windows x64，使用已核对官方发行清单摘要的独立 SDK 10.0.403，目标 .NET 10.0.14。四次独立目录编译，11 行均匹配手算断言，KernelCases.dll 的 SHA-256 均为 `8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3`。指定已存在输出目录或只有 11.0.101 的 SDK 目录，脚本按预期拒绝，换回正确工具和空路径后恢复。另有[跨帧异常三条轨迹](../evidence/kernel-inputs.md)，在独立微软进程中实测，不计入上述 11 行。未独立接手，未验证 NovaCLR 新内核运行结果。

## 文件与契约

| 责任 | 预期修改或新建 | 完成后可消费的产物 |
| --- | --- | --- |
| R0 构建 | 根 CMakeLists.txt、cmake 下的目标声明、include/novaclr/api.h、src/host、src/runtime | 唯一运行库目标 novaclr，显式源文件清单、安装头和静态库 |
| R0 验收 | tests/kernel/abi、tests/kernel/consumer、tests/kernel/dependencies | C11 黑盒生命周期测试、安装后独立项目、实际依赖与错误包含负例 |
| R1–R4 核心 | src/metadata、loader、types、il、ir、prepare、interp、vm、gc | 只读映像、方法表、受检 IR、帧图、调用控制器、对象堆 |
| R5–R8 扩展 | src/bcl/net10、aot、threading、pal、tools/aot、tools/audit | 服务与制品清单、平台适配、执行事件、可分发能力清单 |

模块名相对 src，tools 和 tests 相对仓库根。使用[接口草案](../contracts/kernel.md)验证所有权与错误语义。C 函数表前缀只冻结已交付部分，严格准备扩展不进入 R0。只有首批 C 头与调用方一起落地时才更新 ABI、状态码、安装示例、构建及文档检查器中的公开符号校验。保留契约检查强度，替换被验证的契约。微软期望值不可由被测程序生成。

## 实施顺序

**设计先于实施。** R0.0 复核结果见[实施基线](../adr/0020-kernel-baseline.md)。R0.1 至 R0.4 由 [TASK-066](TASKS.md) 和[宿主设计](../design/025-kernel-host.md)约束。下表是依赖关系，不能用序号代替通过证据。R6 与 R7 可以独立验收，涉及线程中运行 AOT 的组合要到两边都通过后再验。

| 阶段 | 前置 | 交付与退出条件 |
| --- | --- | --- |
| R0 唯一构建与宿主 | 本方案 | 单一库可以独立安装。版本查询、创建、关闭、错误线程、句柄失效、诊断查询通过。尚未提供的入口显式拒绝 |
| R1 首条 IL | R0 | 受检 PE/CLI、完整标量签名、基本块验证、寄存器解释、预算。Clamp、Wrap 和非法合流通过。保存 IL 到 IR 映射 |
| R2 类型与方法 | R1 | 映像身份、跨库绑定、泛型替换、初始化、直接调用与闭包缓存。Statics 两次结果正确，错模块同 Token、继承环、缺依赖拒绝 |
| R3 对象与根 | R2 | CoreLib 引导、字段布局、数组、受管地址、显式帧根、全量收集。Interior 正确并有唯一根及不可达回收的专项证据 |
| R4 调用与异常 | R3 | 虚槽、接口、受限调用、装拆箱、异常搜索与展开。先用用户自定义接口和结构体测试，再通过 Unwind 两条路径。异常后再次调用成功 |
| R5 框架原版 IL | R4 | 沿 Fill 和 Dispatch 可达闭包逐项补齐通用能力。核查原版方法进入、GC、接口槽和枚举清理。全部 11 行通过，增加陌生用户类型不改内核 |
| R6 选择性 AOT | R5 | 离线 C++ 生成、制品校验、双向调用与含引用帧。错协议不发布。分别记录 x64 和 Wasm32 所支持的闭包 |
| R7 执行权与平台 | R5 | 线程根、协作暂停、阻塞和关闭，随后验证同步、异步与平台服务。先单测再组合，增量回收需单独放行 |
| R8 产品化 | R6、R7 | 外部宿主消费、完整目标清单、C# 14 与 BCL 行为、许可、性能及发布验收。DHE 另行评估 |

### R0.0 · 先在纸面走通三个案例

1. **Fill**。从入口 IL_0028 开始，逐项标注声明、转发、闭合实例、托管算法、服务、条件依赖和根。依据见[实物取证](../evidence/kernel-inputs.md)。要求解释为何 SpanHelpers 的向量局部仍需验证，省略向量路径的代码生成需要哪些证明。
2. **跨帧过滤器**。依[时序](../architecture/diagrams/execution.md)交换解释与编译帧。列出每一步的活动帧、异常根、清理续点、写入顺序和释放动作。若某个后端不能保留帧，明确降为不支持的能力组合。
3. **未知接收者**。按[普通与严格请求推演](../development/kernel-validation.md)检查调用方在接口分派前写一个字段的情形，接收者由外部回调决定。区分普通模式的受控晚绑定与严格请求的进入前拒绝。分别标明适用的失败码、输出区、静态字段、准备计数与凭证状态。

**作者推演结论**　微软 IL 与跨帧参照支持将布局查询交给类型服务、将异常搜索交给 VM。未决分派说明严格准备应保持可选。三项结论的可推翻条件如下。交叉评审已提出并纳入局部反例。独立接手和新内核专项实测另记。

| 提交复核的设计 | 哪种结果会否定它 | 责任人和处置 |
| --- | --- | --- |
| 布局事实可裁剪部分执行依赖 | P04 更换字段或目标后仍错误复用相同证明，或裁剪掉必须执行的检查 | 前端维护者撤回该裁剪，保留完整边。K09 重新核对结果和路径 |
| 逻辑帧能承接两阶段异常 | K08 或 K11 中过滤器提前读到 2，处理器选择错误，或下层唯一根丢失 | VM 与后端维护者先修复帧寿命和续点。错误组合不进入能力清单 |
| 预备已知目标可把关键路径的准备成本前移 | P03 出现重复写入或 P05 持证期间新增准备。若语义成立但测得收益不足，也应重审公共接口 | 宿主与 VM 维护者分别核对事件和 BM-102、103。保留普通调用，暂缓严格扩展 |

### R0.0 补充推演 · 一次浅复制

按照[两份实物](../evidence/corelib-boundaries.md)在纸上画出源 this、局部 0、临时根、目标、两个内部地址和共享子对象。替换成等宽无引用元素，检查每个步骤哪些事实仍相同、哪些必须改变。加入目标位宽错误、服务缺项、私有表额外读取和返回前停顿。评审依据为[边界研究](../research/runtime-boundaries.md)和[联合实验](../development/kernel-validation.md)第 7 节。这项补充不改变独立参照的 11 行输入。

### 专项技术复核与原阶段的对应关系

先看[LeanCLR 与 CoreCLR 的机制对照](../research/runtime-core.md)。下列任务是 TASK-055 各阶段的详细设计提案。各自在相应阶段内选择和验证，不额外引入前置内核或强制准备凭证。

| 评审项 | 最早交付与后续复核 | 实现前可做的检查 |
| --- | --- | --- |
| TASK-057 · [指令](../design/016-slot-interpreter.md) | R1.2 建立值和边，R1.3 验证编码，R3 至 R6 补根与后端映射 | 手算 Clamp 跳距、执行路径和字节数，审查别名写入前取得的副本 |
| TASK-058 · [类型](../design/017-type-system.md) | R2 建身份，R3 出布局，R4 补分派，R5 沿真实转发验证 | 手算两目标上 4 种 Cell 布局，标注 Dispatch 的声明和接收者 |
| TASK-059 · [帧与根](../design/018-frame-roots.md) | R1 预留位置，R3 验收精确根，R4 异常，R6 混调，R7 协作 | 在 Interior 的两次取址路径画出 A、N 和借用关系，逐步对照跨帧实验 |
| TASK-060 · [对象](../design/019-object-model.md) | R3 分配与数据范围，R4 装箱与数组检查，R5 浅复制 | 画两种宽度的数据起点、根图、复制上界与分配块，核对 O1 至 O5 |
| TASK-061 · [调用 ABI](../design/020-managed-abi.md) | R1 标量，R2 直调，R3 借用与服务，R4 异常，R5 原体，R6 混调 | 用同一变量同时做值、ref 和结果目的地，核对 A1 至 A6 |
| TASK-062 · [引导与服务](../design/021-corelib-bootstrap.md) | R3 引导及 Collect，R4 初始化失败，R5 扩展服务闭包 | 写出首次托管操作的前置条件和缺项后果，核对 B1 至 B6 |
| TASK-063 · [能力快照](../design/022-runtime-capabilities.md) | R1 标量身份，R3–R5 引导和探针，R6–R8 制品与目标 | 同补丁不同目标按 C1 至 C6 核实配置写入和分配协议 |
| TASK-064 · [内存](../design/023-managed-memory.md) | R1 表达操作，R3–R5 框架与保活，R7 并发 | 以 M1 至 M6 核对范围、重复清零、引用和竞争下的旧值 |
| TASK-065 · [宿主](../design/024-host-lifecycle.md) | R0 生命周期，R1 故障处置，R7 异步排空 | 分 H1 至 H6 手推线程诊断、取消与原生生产者结束的顺序 |
| TASK-066 · [R0 安装包](../design/025-kernel-host.md) | R0.1 至 R0.4，首个可交付单元 | 独立工程只能看安装树。依赖反例拒绝后恢复，两配置分测 |

### 2026-12-30 R0.0 评审结论

本轮核对 LeanCLR Minimal f8cd639、Full 56ca067、CoreCLR v10.0.14 及[四个实现输入](../evidence/kernel-contracts.md)。从独立 SDK 和全新目录重放 11 行微软输出。以下为可以开始 R0 的工程判断。实际性能和运行时能力均以各阶段事件为准。

| 复核对象 | 结论及首个会推翻它的样本 |
| --- | --- |
| Fill | IL_0028 经声明转发到真实定义。引用图证明该实例到 SpanHelpers 的 IL_0235。需先查完整局部签名、其他入边和异常区，不能直接删掉向量局部。P04 将字段换为整数，要求重新判定 |
| 跨帧异常 | B 写 1，A 筛选，B 清理写 2，A 处理。两个后端保持相同活动根和清理续点。G3 改成子异常在筛选内部被捕获，仍应能匹配。真实根需在 R3 后强制收集验证 |
| 未决分派与增长 | 按 P02、P03 区分缺少当前声明、尚未进入的扩张区域、实际接收者与严格请求。W 分别为 0 或 1。拒绝不能因缓存或候选收窄改变位置 |
| 服务、内存与回收 | x64 首批 2,047 个引用已经写入，目标末槽为空。已复制和未复制两侧各设一个唯一根。不能将另一个 arm64 包的分配入口当成相同服务。O5、B5 与 M3 先分开再组合 |
| 宿主、目标与恢复 | H1、H2 足以证伪 R0 的生命周期。后续 C2 核对实际静态初始化。H3 至 H6 跟踪写入、生产者、注销及故障副本，不把取消视为原生静默 |

R0 仅依赖版本协商、句柄与线程所有权和真实构建输入。严格准备接口、框架探针、并行回收和移动目标仍各有明确拒绝条件，不能在 R0 声明支持。

### R0.1 至 R0.4 · 首个实现单元

本单元的 [TASK-066 复验](../evidence/kernel-r0.md)已完成，实物为[唯一公开头](../../include/novaclr/api.h)、[运行时门面](../../src/runtime/lifecycle.h)、[外部 C11 消费者](../../tests/kernel/consumer/main.c)和[双配置复验](../../tests/kernel/verify_install.py)。只覆盖同步前缀。

| 顺序 | 首条失败断言 | 交付与下一步 |
| --- | --- | --- |
| R0.1 宿主作者 | 全新 C 项目只包含公开头，无法取得约定的版本查询和创建入口 | 在 tests/kernel/consumer 固定调用顺序与结果哨兵。先确认预期缺口，不链接其他运行时 |
| R0.2 构建维护者 | 故意注入非法目标依赖，构建审计必须发现 | 按显式清单建立唯一库与安装导出，测试、制包和文档检查同源。禁用任何非目标运行时输入。提交头依赖及链接证据 |
| R0.3 VM 维护者 | 错版本、表前缀过短、错误线程、重复关闭、诊断缓冲不足 | 实现 C 表必要前缀、上下文、句柄和诊断。未实现项不暴露或按协商显式拒绝。检查异常边界和资源释放 |
| R0.4 SDK 验收者 | 移除源码私有头搜索路径，外部工程必须仍可构建 | 分别从 Debug、Release 安装目录独立链接和执行。R0 产物不需要支持 IL，R1 只依赖已验证的生命周期 |

### R1 至 R8 · 可独立验证的工作单元

**R1 的验收修订。** [TASK-067](TASKS.md) 在 [ADR-0021](../adr/0021-scalar-entry.md) 的单帧边界内通过 R1.1 至 R1.3。按 [R1 复验记录](../evidence/kernel-r1.md)核对当时的源码和头库摘要，复跑安装与跨版本重链，再看独立 C11 差分、准备计数及 BM-101 至 BM-103。R2 引入调用或静态状态后，额度耗尽时是否仍可继续必须重新判断。

R1.1 先从仓库根运行 `./tests/kernel/reference/verify.ps1 -Dotnet dotnet`。若 dotnet 未在 PATH 中，显式给定 10.0.403 下的 dotnet.exe。按[第 6 节的文件、签名与单项变体](../evidence/kernel-contracts.md)核实原始两份 DLL。两处 Clamp 的 Token 都是 06000001、RVA 都是 2050，解析必须能区分定义映像与完整签名。分别校验错堆索引、截断及原输入释放后可解析的情形，再交给 R1.2。两种控制流变体需独立构造，一种违反指令边界，另一种只违反栈约束。此处的参照未链接现有静态库。

每行是一项有首个失败样本、交付物和退出条件的实施工作。目标内按顺序完成。K、P 断言见[验证矩阵](../development/kernel-validation.md)。P 系列只在评估准备提案时要求对外出具严格凭证，普通调用共享的安全不变量始终成立。

| 单元与责任模块 | 先固定的输入或失败 | 可交付成果与退出条件 |
| --- | --- | --- |
| R1.1 metadata / loader | 截断节、错堆索引、同名重载、装载后释放输入 | 只读映像与定义位置，宿主可精确 resolve，失败不发布 |
| R1.2 il / ir | 分支落入操作数、栈高冲突、环与合流复制 | 打印类型、块参数、IL 偏移和拒绝点。K03 的结构失败在进入前 |
| R1.3 prepare / interp | 单、双参数 Clamp，Wrap，合法死循环 | 从宿主到槽位解释器的第一条完整调用，K02、K03。先记录 BM-102、103 的原始成本 |
| R2.1 loader / types | 多映像同 Token、合法引用环、转发环、错误版本 | 作用域绑定表、闭合实参与来源链。合法递归可终止，泛型增长受限 |
| R2.2 vm / prepare | Statics 连续调用，清空执行缓存后再调，缺失直接调用 | 静态区和初始化与代码独立，K04。准备不执行静态构造。评估 P01、P02、P07 |
| R3.1 types / bcl | 错位宽、伪同名服务、字段布局冲突、含引用的等宽值 | 基础类型引导、布局、服务清单、拒绝报告。布局失败禁止分配 |
| R3.2 gc / vm | 仅有内部地址存活、非托管槽伪装引用、不可达环 | 支持对象、数组、字段地址、根枚举及托管包装进入回收服务，K06、K07 |
| R4.1 types / vm | 同槽多接收者、显式接口、受限值类型、歧义默认实现 | 槽与真实目标日志。先用纯用户类型，关闭缓存不改变结果。开放边评估 P03 |
| R4.2 vm / interp | 过滤器读写顺序、替代异常、递归初始化失败 | K05、K08。交付帧续点、两遍展开、初始化失败根和清理平衡 |
| R5.1 bcl / prepare | 四参数 Fill 的每一处依赖缺项 | 按首次受阻原语逐项打通 K09。必须区分托管体、运行时服务和排除分支依据，评估 P04 |
| R5.2 types / vm / bcl | 接口集合空与非空、枚举中抛错、第二个陌生用户类型 | K10 与 11 行完整参照均通过，不新增专用解释循环。按提案评估 P05、P06 |
| R5.3 对象与服务专项提案 | 浅复制的可写槽、错位宽私有读取、两个移动分支和轮询点 | 独立于 11 行参照，按 O5、B5 和联合实验检查身份、引用与来源。无完整执行证据时保持未验证 |
| R6.1 tools/aot / aot | 先无引用标量，再故意损坏最后一条绑定 | 从同源 IR 生成 C++，在首次调用前整批校验，错误时零发布 |
| R6.2 aot / vm | 跨帧过滤器、含引用返回、调用中 GC，交换后端方向 | K11。每一类桥分项证明执行、根和异常，未通过的组合不启用 |
| R7.1 threading / pal | 阻塞持根、暂停超时、关闭竞争 | K12。无单线程退化，超时无半次收集，关闭顺序可复验 |
| R7.2 gc / vm / pal | 同步、异步唤醒和平台拒绝，增量标记时改写引用 | 分项验证恢复与屏障，在同一冻结图核对全量可达集，动态写入按 G5 排除漏活后才做组合 |
| R8.1 SDK 与目标 | 独立目录、目标混装、Wasm 内存增长、带签名回调 | K13。每目标列明通过、拒绝和未测。Wasm 早期先用布局夹具，最终还需真实运行 |
| R8.2 产品验收 | 完整清单、真实应用、性能、发布制品、许可证与证据缺项 | 按 REQ-049 至 054 逐项重建证据。缺证停止相应声明，不能由 R5 推导兼容 |

**实现顺序的补充约束**　R1 预留 EH 和根表字段，R2 确定实例键，R3 首次出现对象时同步进入强制回收测试，R4 验证编译后端必须遵循的异常控制契约。真实 AOT 到 R6 才计入证据。Wasm32 在 R3 起独立计算目标布局，不能等制包才检查指针位宽。

## 验收与失败

| 阶段和输入 | 可观察结果 |
| --- | --- |
| R0 版本号错误，输出预填哨兵 | VersionMismatch，输出不变，无上下文分配。正确版本随后成功 |
| R0 从非所有者线程关闭 | WrongState，原句柄仍有效。所有者关闭成功，再次关闭 StaleHandle |
| R0 诊断容量为零及恰好足够 | 首次给出含终止符长度，二次读取内容完整。不影响业务状态 |
| R1 Clamp(-1, 4, 11) 分三次调用，Wrap(int.MaxValue) | 依次 0、4、10、-2147483648。同一上下文重复准备计数不增长 |
| R1 非法跳转、合流栈高不一致、执行预算耗尽 | 前两项在进入前 BadImage，输出哨兵不变。后者 LimitExceeded，记录最后位置和可恢复性 |
| R2 Statics(0) 连续两次 | 112、324。新上下文第一次仍为 112。int 和 uint 的静态存储分开 |
| R3 Interior(37) | 返回 37。另造受检 IL 或帧级夹具使 byref 成为唯一根，再释放该根证明回收。C# 输出本身不能证明唯一根 |
| R4 Unwind(1) 与 Unwind(int.MaxValue) | 13、51。每次只进入一次 Touch，过滤器和 finally 按序执行，未处理异常另验返回输出不变 |
| R5 Fill(41) 与 Dispatch(7) | 42、8。核对未覆盖区间、引用同一性、接口目标和原版调用。错补丁、缺布局拒绝，不能新建专项指令循环 |
| R6–R8 制品、线程、安装 | 损坏最后一条制品绑定时零发布，阻塞线程持根可恢复，只有公开头与库的独立消费者可执行 |

任一阶段出现外部 VM 代跑、缺少执行证据、以错误码代替结果、失败后偷偷重试、为了测试名添加分派时停止验收。阶段未覆盖的组合单列，不从子集推断整库兼容。

## 复验命令

在 x64 MSVC Developer PowerShell 的仓库根执行 `python -B tests/kernel/verify_install.py --toolchain msvc` 自动验证默认 Release、隔离双配置、搬迁安装和依赖反例。可添加 `--out <仓库外新路径>`。以下为已验证的手工入口，每步非零立即停止。

```powershell
$build = Join-Path $env:TEMP ('nova-build-' + [guid]::NewGuid())
$prefix = Join-Path $env:TEMP ('nova-sdk-' + [guid]::NewGuid())
cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
if ($LASTEXITCODE) { throw 'configure failed' }
cmake --build $build
if ($LASTEXITCODE) { throw 'build failed' }
ctest --test-dir $build -R '^kernel[.]' --no-tests=error --output-on-failure
if ($LASTEXITCODE) { throw 'kernel tests failed' }
cmake --install $build --prefix $prefix
if ($LASTEXITCODE) { throw 'install failed' }
cmake -S tests/kernel/consumer -B "$build-consumer" -G Ninja -DCMAKE_BUILD_TYPE=Debug "-DCMAKE_PREFIX_PATH=$prefix"
if ($LASTEXITCODE) { throw 'consumer configure failed' }
cmake --build "$build-consumer"
if ($LASTEXITCODE) { throw 'consumer build failed' }
ctest --test-dir "$build-consumer" --no-tests=error --output-on-failure
if ($LASTEXITCODE) { throw 'consumer tests failed' }
```

Release 使用另一对空目录重新执行，两个配置的测试均须非空。R1 起每轮给出被测宿主、输入清单、正常和异常运行的路径。证据写到独立输出目录，含修订、编译选项、依赖摘要、实际进入和展开、首错、原始测试输出和未测项。

## 交付与撤回

每阶段提交可重建输入、公开接口或内部描述、正反例和同一候选的验证记录。更新[任务状态](TASKS.md)、[交接](HANDOFF.md)、[验收](../development/acceptance.md)及受影响契约。失败时保留原始样本，修复或撤回当前阶段改动，重新生成制品。接手先复验 R0 安装和独立参照，再按 R1.1 核对首个映像输入、可解析签名和截断拒绝。不得将参考程序通过标记为新内核完成。

**R2 的验收修订。** [TASK-068](TASKS.md) 依据 [ADR-0022](../adr/0022-closed-calls.md) 完成 R2.1、R2.2 的有限调用区和整数静态字段。按 [R2 复验](../evidence/kernel-r2.md) 核对跨库、初始化、驱逐与错误归属。对象、异常与框架授权独立验证。
