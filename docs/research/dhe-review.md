# 轻量 CLR 报告复核与 NovaCLR 选型建议

2026-12-17 · 对照本仓库 d96a817 · [独立实验证据](dhe-experiments.md) · [ADR-0007](../adr/0007-method-versions.md) · [差分设计](../design/012-dhe.md) · [研发路线](../product/ROADMAP.md)

> 采纳记录（2026-12-17）　下文保留调研时刻 d96a817 的原始对比。其后 ADR-0004 至 ADR-0007 已采纳，具体执行范围以[决策索引](../adr/README.md)和[阶段任务](../tasks/TASKS.md)为准。

## 结论

**保留当前内核方案，尽早把方法身份、方法体版本和实际执行入口分开。** 首个值得做的差分混合执行（DHE）实验，是在受信版本启动时让没变的调用方继续使用 AOT，让变化的方法解释执行。先证明旧代码能正确复用，再评估运行中换版本。若用户只要求下次启动生效，根本不需要并发替换活动方法。

最具决定性的本地证据是[四份 DLL 和两条 Wasm 调用路径](dhe-experiments.md)。同一串 IL 可以调到不同的函数。全部改成经表调用也有成本，需要按调用点是否允许替换来设计。即便结果是 18 → 28 → 18，仍可能一直在同一后端执行。运行时必须另证实际路径。

本次附件只有文字，未提供可读取的原型文件。报告中的 Node、模拟 DOM 和 1,001 组测试属于作者陈述。以下区分源码观察、上游自述、本地实验与工程提案。上游代码只用于阅读，没有并入项目。

## 一、与现有方案逐项比较

| 附件建议 | d96a817 的现状 | 处理与理由 |
| --- | --- | --- |
| 沿用 Roslyn、ECMA-335 和 CIL | [已有同一前端](../architecture/ARCHITECTURE.md) | 保留。自定义字节码演示不能替代标准 PE/CLI 的 C01 |
| 运行时 C++20 | [ADR-0004](../adr/0004-native-abi.md) 暂定 C++17 | 不升级。当前没有必须依赖 C++20 的能力，先验证编译器、C ABI 和 Wasm 工具链 |
| Mono 或 .NET BCL | [ADR-0002](../adr/0002-net10.md) 只接受 .NET 10 | 固定 .NET 10 / C# 14。Mono.Cecil 的名字与选择运行时 BCL 无关 |
| 共用类型、元数据、布局和 IR | [ADR-0005](../adr/0005-execution.md) 与 [DESIGN-008](../design/008-aot.md) 已覆盖大部 | 增加稳定的语义信息和后端专有降级记录。优化后的寄存器编号不能作跨版本身份 |
| 预留 MethodVersion 和入口 | 目前只规定按方法实例选后端 | 最值得补。区分方法定义、实例、方法体、机器制品、上下文发布代次 |
| Frozen / Patchable / Dynamic | 现有设计以执行后端分类 | 分开记录替换策略、代码来源和实际后端。Patchable 初始可走 AOT，解释执行也可能是不可变的 |
| 自研差分、入口切换和回退 | [BR-008](../domain/business-rules.md) 约束同次调用不重放，宿主管整包切换 | 新提案先做离线分析和初始化选路。运行中切换另做静止点实验，永不把换回代码当作撤销业务状态 |
| 对象扩展槽和布局版本化 | [DESIGN-005](../design/005-corelib.md) 已有布局验证 | 先记录布局及根图指纹。增删字段、基类、接口槽或静态初始化行为变化时拒绝首版差分 |
| 精确 GC 与 AOT 影子栈 | [ADR-0006](../adr/0006-gc.md) 已含非移动全量、增量和协作线程 | 试验显式根帧与活跃槽映射，补充隐式托管调用点。分代、移动、并发按碎片与停顿证据决定 |
| C++ → Emscripten，再直接生成 Wasm | 已有 IR → C++ 提案，未定直接 Wasm 后端 | 先复用 C++ 和同一调用协议。直接生成会增加另一套 ABI、调试和根图验证，等构建时间或体积成为瓶颈 |
| 统一源码目录、DAP、完整调试器 | [模块边界](../architecture/modules.md) 已建立，运行库尚未实现 | 不搬目录或预建空模块。先保存方法版本、原始 IL 偏移和可选的 PDB 映射，再评价 DAP |
| 12～24 个月估计 | 没有本项目实际吞吐数据 | 不承诺工期。以 C01、跨方法调用、活根、混调和差分复用五个可演示结果重新估算 |

## 二、八个项目的源码与工程取舍

本次以五个项目的 Git 快照、此前固定并复核分支头的 LeanCLR、.NET 10 版本源码及 LLVM 官方设计文档为依据。固定链接可定位本轮阅读位置。没有构建这八个项目进行横向跑分。

### 1. LeanCLR · AOT 注册、返回与根

[注册与泛型查找](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/metadata/aot_module.cpp)在改变注册表前检查返回协议、入口指针和泛型索引顺序。查找先按哈希缩小候选，再核对定义及实参。这个索引服务于一个已绑定构建，不能直接当跨 DLL 的永久身份。

[.NET 10 AOT 契约](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/docs/coreclr-net10-aot-contract.md)还区分运行时绑定与可编译 IL、托管调用前的活跃值、静态字段触发初始化以及异常快照。上游有按异常位置转交解释器的路径。NovaCLR 在能证明完整恢复前仍然只在入口选路。

**吸纳到 P2/P4**　运行时绑定和未知 intrinsic 单独分类。根帧覆盖参数、局部值、求值临时值、byref 所属对象及可能触发类型初始化的操作。先对照引用、i32 和结构体返回的通用桥，确认正确再做特化。启动故意破坏最后一项注册，验证没有部分生效。见[四分支复核](leanclr.md)。

### 2. HybridCLR · 桥接、DHE 与 MetaVersion

[开源调用桥](https://github.com/focus-creative-games/hybridclr/blob/9efffe6d22efa1a517428e395542a6867601f3bf/hybridclr/interp/MethodBridge.cpp)按返回值、接收者和参数形成桥签名，普通托管到原生调用和函数指针调用有各自的缺失处理。其实现依赖 IL2CPP。NovaCLR 可以生成按签名、位宽、调用约定和返回协议索引的桥，缺失时仅选可验证的入口，禁止强转不兼容的函数指针。

[9.x DHE 说明](https://www.hybridclr.cn/docs/9.x/business/differentialhybridexecution)描述离线差异和初始化顺序约束。[MetaVersion 工作流](https://www.hybridclr.cn/docs/9.x/business/ultimate/metaversionworkflow)区分早期逐主包 DHAO 与后续按类型、函数生成版本的快照，包含签名映射和可读差异。记录注入也会产生体积与运行开销。[10.x 产品说明](https://www.hybridclr.cn/docs/ultimate)仍将 DHE 列入旗舰版。商业实现未审阅，9.x 细节不外推到 10.x，性能宣传不作为门槛。

**吸纳到 P4**　先让每份候选绑定唯一基线，工具输出可读变化原因与调用链。只有实际出现多基线维护问题，再衡量独立快照和跨版本签名词典。将“加载时差分复用”“调用间切换”“程序集卸载重载”分别验收。

### 3. CoreCLR · 方法版本与内联调用者

[.NET 10 codeversion.h](https://github.com/dotnet/runtime/blob/v10.0.0/src/coreclr/vm/codeversion.h)区分 ILCodeVersion 与 NativeCodeVersion。[ReJIT 实现](https://github.com/dotnet/runtime/blob/v10.0.0/src/coreclr/vm/rejit.cpp#L724-L784)能追踪被内联方法的调用方。[MetadataUpdater.ApplyUpdate](https://learn.microsoft.com/en-us/dotnet/api/system.reflection.metadata.metadataupdater.applyupdate?view=net-10.0)说明活动方法与新调用的版本行为。三者各自服务不同机制，不能推导出通用 AOT 补丁服务。

**吸纳到 P1/P4**　方法体版本与后端产物分离。首版禁止跨可替换入口内联，保留直接调用、内联、去虚拟化及共享实例的反向依赖。未知依赖保守失效。先限制无活动执行再发布，避免一条调用链出现新旧混用。

### 4. ILRuntime · 把解释器优化拆成可关的步骤

[寄存器转换](https://github.com/Ourpalm/ILRuntime/blob/33c521f90ef4aedd0b06818bc759bea7541e5b89/ILRuntime/Runtime/Intepreter/RegisterVM/JITCompiler.cs#L121-L216)先构造基本块，再做前后向复制传播和冗余常量加载消除。[内联实现](https://github.com/Ourpalm/ILRuntime/blob/33c521f90ef4aedd0b06818bc759bea7541e5b89/ILRuntime/Runtime/Intepreter/RegisterVM/Optimizer.InlineMethod.cs)保留内联边界。这里的寄存器转换不能据其类名直接归类为原生 JIT。

**吸纳到 P1**　保留不优化 IR，先按单个优化开关复跑 C01/C02。记录转换时间、指令数、最大活跃寄存器、IR 大小与稳态时间。合流复制、异常边和引用活跃区先过差分，才放开融合。

### 5. Mono.Cecil · 方法体的可比较表示

[CodeReader](https://github.com/jbevain/cecil/blob/f07b281813008364b504e8455d7102fe50d9d4e4/Mono.Cecil.Cil/CodeReader.cs#L141-L363)按操作数类型读取指令和元数据引用，解析分支并读取异常处理区域。直接散列 IL 数据段会漏掉局部签名、异常表及操作数指向的真实对象。

**吸纳到工具侧**　先用 SDK 自带 System.Reflection.Metadata 生成独立事实表。比较调用目标、字段、字符串、类型和异常区间。Cecil 可做第二读取器或离线改写实验，不随运行时分发。

### 6. AsmResolver · 原始表示和解析结果分开

[反汇编器](https://github.com/Washi1337/AsmResolver/blob/2ab46bf4aa2ed6d876cf01c5b025bc2a9b77d391/src/AsmResolver.PE/DotNet/Cil/CilDisassembler.cs)提供独立操作数解析器及可选分支目标解析。[方法体写出器](https://github.com/Washi1337/AsmResolver/blob/2ab46bf4aa2ed6d876cf01c5b025bc2a9b77d391/src/AsmResolver.DotNet/Code/Cil/CilMethodBodySerializer.cs#L315-L323)把标签与最大栈检查做成显式步骤。

**吸纳到 P1**　先记录原始 RVA、指令边界和未解析引用，再生成符号化操作数。分支进入操作数中间、非法 EH 边界、声明 MaxStack 不足分别拒绝。保留输入偏移便于定位。无需在首版引入第二个 PE 库。

### 7. LLVM · 精确根需要语义信息

[GC 支持](https://llvm.org/docs/GarbageCollection.html)和 [Statepoints](https://llvm.org/docs/Statepoints.html)解释了根位点、基对象、派生指针及重定位。非移动 GC 即使无需修正地址，内部引用仍需保活所属对象。未来移动 GC 还需更新活跃引用及后续使用位置。

**吸纳到 P2/P4**　IR 标记潜在回收点、引用写入、基对象与偏移。C++ 后端先试显式根帧，逐分配强制回收，异常退出检查弹帧平衡。若根帧成本实测成为瓶颈，再比较栈图和 LLVM 后端，避免为未证实的性能收益引入完整工具链。

### 8. Binaryen · 防止优化破坏可替换调用

[Directize](https://github.com/WebAssembly/binaryen/blob/223dc62eb443a71d3d55f2d464662574c75b30b5/src/passes/Directize.cpp#L17-L129)在可证明或被告知表项不变等条件下可将间接调用直接化。[验证器](https://github.com/WebAssembly/binaryen/blob/223dc62eb443a71d3d55f2d464662574c75b30b5/src/wasm/wasm-validator.cpp#L1020-L1050)会检查间接调用的目标和参数约束。不要把可写表错误声明为初始内容不可变，也不能假定所有优化都会破坏热替换。

**吸纳到 Wasm 发布验证**　按 [Emscripten 函数指针约束](https://emscripten.org/docs/porting/guidelines/function_pointer_issues.html)生成严格匹配的包装器。对最终优化产物重跑表项变更、签名错误和恢复，检查编译前后的调用图与实际计数。[Table.set](https://developer.mozilla.org/en-US/docs/WebAssembly/Reference/JavaScript_interface/Table/set)只提供换表原语，多入口一致发布需由运行时另行实现。

## 三、投入顺序和退出条件

| 时点 | 最小产出 | 何时停下或缩小范围 |
| --- | --- | --- |
| 现在 | 保留独立 .NET 与 Wasm 样本，记录身份、绑定、依赖规则 | 研究阶段保持现有 ABI，不接远程补丁或引擎依赖 |
| P1 | 方法符号与模块内定位分离，调用边能说明原始目标与解析原因 | 基础调用不能稳定复现时继续修正解释链 |
| P2/P3 | 签名与布局一致性、根帧、byref、类型初始化、EH 的拒绝样例 | 引用路径不能证明安全时只支持静态标量 |
| P4 | 单基线、单程序集、受信包、初始化前选择，保留完整解释对照 | 实际热点失效范围过大或同步成本超过收益，退回普通选择性 AOT 与完整包 |
| 后续选做 | 独立评估空闲时切换、多基线快照、直接 Wasm、LLVM | 先有明确宿主需求与测量证据，分别立项 |

语言与格式依据为 [ECMA-335](https://ecma-international.org/publications-and-standards/standards/ecma-335/) 第 II、III 部分和 [MetadataToken 的模块范围](https://learn.microsoft.com/en-us/dotnet/api/system.reflection.memberinfo.metadatatoken?view=net-10.0)。现有开发顺序保持 TASK-002 → TASK-003 → TASK-004，差分实验不阻塞 M1。
