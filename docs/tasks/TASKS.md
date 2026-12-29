# 任务状态与实施清单

<!-- NY23 verification -->
2026-12-29  [NY23 开发快照](../evidence/runtime-joint.md)。恢复 20 个隔离工作项，合入 z844 至 z849 的六项修复及后续联编修正。新增用例采用独立微软参照，完整 .NET 10 BCL 和 C# 14 兼容性、版本发布仍未验收。
<!-- end NY23 -->

<!-- NY22 verification -->
2026-12-29  [NY22 集成及 NY21 扩大复验](../evidence/runtime-joint.md)。在旧基线的 22 个失败入口之外，NY21 新增 20 个混合 JSON 写入和 2 个异步取消入口回归。NY22 隔离组合复跑这 22 项，普通与跟踪宿主分别通过 110 行。TASK-024 至 TASK-053 仍为 ACTIVE，未通过全量兼容及发布验收。
<!-- end NY22 -->

<!-- NY21 verification -->
2026-12-29 · [NY21 联编复验](../evidence/runtime-joint.md)覆盖 31 个增量，Windows x64 原定 CTest 30/30 通过，扩展合计 41/42，历史归档检查 compat_priority_index 失败。双宿主冒烟 46 个入口和 230 个输入，以及 x64、Wasm32 浮点 AOT 图通过。TASK-024 至 TASK-053 保持 ACTIVE，发布预检未通过。
<!-- end NY21 -->

2026-12-28 · [NY18–NY19 联编](../evidence/runtime-joint.md)已合并 NY18（32 份）、NY19（10 份）及已完成增量 Z719、Z748、Z752 共 279 个文件回主工作区，修复浮点数组借用回归与反射成员复制冲突，定向 CTest 22/22、9 组 BCL/冒烟及 x64/Wasm32 受检转换 AOT 全通过。25 项按原范围 DONE，30 项 ACTIVE。

## 早期联编快照

2026-12-28 · [NY17 联编](../evidence/runtime-joint.md)覆盖闭合泛型调用、异步、集合、异常与五程序集分支图。25 项按原范围 DONE，30 项 ACTIVE。

2026-12-28 · [NY16 联编](../evidence/runtime-joint.md)接入静态结构体数组、方法泛型实参及跨库变体、字符串、线程、LINQ 和双目标布尔调用图。25 项按原范围 DONE，30 项 ACTIVE。

2026-12-28 · [NY15 联编](../evidence/runtime-joint.md)增加闭合泛型字段和元组、接口和委托、异步、原版数值与字符串路径，覆盖五程序集混合调用。25 项按原范围 DONE，30 项 ACTIVE。

2026-12-28 · [NY14 联编](../evidence/runtime-joint.md)增加内存视图、线程值根、可空结构体、跨库委托与异常、原版字符串和时间路径。25 项按原范围 DONE，30 项 ACTIVE。

2026-12-28 · [NY13 联编](../evidence/runtime-joint.md)扩充闭合复合签名、跨库异常帧、默认接口、值类型运算、数组和异步流。25 项按原范围 DONE，30 项 ACTIVE。

2026-12-28 · [NY12 联编](../evidence/runtime-joint.md)新增受约束整数格式化、引用矩阵、泛型诊断、宽异步结果及跨映像混调。撤销字符串、JSON 与不变文化大小写共八个旧绑定。25 项 DONE，30 项 ACTIVE。

2026-12-28 · [NY11 联编](../evidence/runtime-joint.md)已撤销 144 个数值转换重载的旧兜底，扩充跨库泛型引用、异步帧、数组和接口派发。25 项 DONE，30 项 ACTIVE。

2026-12-28 · [NY10 开发联编](../evidence/runtime-joint.md)推进跨库派生调用、静态根、托管地址、数值转换与混合调用。仍为 25 项 DONE、30 项 ACTIVE。

2026-12-28 · [NY9 开发记录](../evidence/runtime-joint.md)收录跨库字段、派生虚方法、泛型迭代器与布尔任务增量。TASK-024 至 053 仍在实施。

2026-12-28 · [NY8 开发联编](../evidence/runtime-joint.md)已补跨库泛型、异常、静态初始化、GC、反射与原版数值调用。25 项 DONE 和 30 项 ACTIVE 保持不变。

2026-12-28 · NY7 已合入泛型、循环装载、终结器、异步等待和原版流调用等增量。[联编记录](../evidence/runtime-joint.md)保留开发小样。25 项 DONE、30 项 ACTIVE，正式计数不变。

2026-12-28 · NY6 联编通过，[开发小组](../evidence/runtime-joint.md)两宿主各通过 46 个方法、230 行。第 48 批有 434 个声明具备原版执行证据。任务按原验收条件保留 25 项 DONE、30 项 ACTIVE。整体验收和发布未完成。

2026-12-28 · NY2 的 Windows x64 普通安装和解压消费已通过[实物核对](../evidence/runtime-ny2-sdk.json)。[交付预检](../evidence/runtime-joint-preflight.json)仍缺 24,168 条直接用例。TASK-024 至 TASK-053 继续开发，发布未通过。

2026-12-27 · NY2 的[Windows 联合回归](../evidence/runtime-ny2-ctest.txt)首次 295/296，修正测试后定向 1/1。第 27 至 39 批与[额外的整数转换](../evidence/runtime-joint.md)已分别复验。仍有 25 项 DONE、30 项 ACTIVE。

2026-12-27 · [U 联合版回归](../evidence/runtime-u-ctest.txt)在 Windows x64 Release 通过 278/278。R、U 的[安装和 ZIP 消费](../evidence/runtime-ru-sdk.json)均通过。完整交付预检仍缺 24,168 个声明的直接用例。任务按原验收范围维持 25 项 DONE、30 项 ACTIVE，发布未通过。

2026-12-27 · U 联合版支持更多闭合跨度和跨库方法。签名探针核实 133 个公开标量目标，普通及审计宿主分别通过 7,114 个入口、35,570 行。第 22 至 26 批移除了整数和浮点绝对值极值、字符空白判定、十进制符号与极值等方法的旧路径。第 26 批的表格、按闭合类型校正和内部调用复查分列在[运行证据](../evidence/runtime-joint.md)。25 项 DONE、30 项 ACTIVE。

2026-12-27 · R 的联合运行覆盖程序集绑定、泛型方差、异常重入和集合回调。初跑 270/273，修正三项回归后定向 6/6。固定组[第二十一批](../evidence/bcl-number/by-task.csv)共 200 个有原版执行证据的声明。对只读跨度的闭合类型补充核对后，195 个仅观察到原版、5 个混合。任务维持 25 项 DONE、30 项 ACTIVE，详见[联合证据](../evidence/runtime-joint.md)。

2026-12-27 · Q 的两项签名回归已修复，复跑 5/5。安装和解压消费均通过，六项预检通过。按其他闭合类型校正只读跨度后，第十九批 194 个原版声明中有 7 个混合。见[联合复验](../evidence/runtime-joint.md)。任务仍为 25 项 DONE、30 项 ACTIVE，交付预检还有 24,168 个声明缺直接索引。

2026-12-27 · Q 和 S2 合并了跨度、闭合泛型、静态接口、异常搜索和集合执行路径。P 的 Release 回归 244/244。Q 的两套宿主均完成公开 Sum 和 List.Add 差分。固定主组[第十九批原表](../evidence/bcl-readonly/by-task.csv)记录原版执行 194 项，原表混合 6 项，校正后混合 7 项。分母为固定版本的 54,602 个公开及受保护声明。25 项 DONE、30 项 ACTIVE，完整兼容与发布仍未通过。复跑见[联合证据](../evidence/runtime-joint.md)。

2026-12-27 · P 批修正流装载身份、跨库和嵌套方差约束、闭合泛型静态引用、结构体数组地址、筛选器异常和矩阵克隆。第十五批与[第十六批原版执行](../evidence/bcl-char-compare/by-task.csv)新增四个声明，累计 171 项有原版证据，含混合 4 项。Release 构建和固定优先集实测通过，其他后端和整体验收另计。25 项 DONE、30 项 ACTIVE。见[本轮交接](HANDOFF.md)。

2026-12-27 · [M 至 O 联合复验](../evidence/runtime-2431.md)覆盖 TASK-024 至 031、034、036、052 的部分场景。修复可空 8 位整数、初始化异常身份、受限闭合接口、数组克隆与 GC 等问题。[第十四批](../evidence/bcl-signed-bigmul/by-task.csv)有 167 个声明观察到原版执行，含混合 4 个，新增 System.Math.BigMul(Int32,Int32) 一个。公开 Sum 仍有默认硬件差异。任务状态维持 25 项 DONE、30 项 ACTIVE。

2026-12-27 后续 L 修正已支持 short?、ushort? 的受限闭合签名、构造、读值与拆装箱。原先拒绝的 280 行均恢复，双宿主各通过 355 行扩展差分。TASK-028 保持 ACTIVE，通用值类型和多后端尚未验收。见[窄整数复验](../evidence/runtime-2431.md)。

2026-12-27 第二次联合修正已写回工作树。[最新复验](../evidence/runtime-2431.md)包含嵌套加载回收、泛型闭合、类型初始化、uint?、Decimal 数组、闭合接口和跨帧数组，另有 TASK-052 单映像受检算术。92 项不同的 CTest 已复跑。公开 Sum 硬件差异和可空窄整数仍见[缺口](TECH_DEBT.md)。未改变任务状态和原版声明计数。

2026-12-27 的[跨程序集增量](../evidence/runtime-2431.md)覆盖 TASK-024 至 031 的部分场景，并推进 TASK-032 至 036、039。第十三批固定主组有 166 个声明观察到原版执行，其中 4 个也见到原生分派。[分类表](../evidence/bcl-hex/by-task.csv)不含额外集合子组。TASK-024 至 053 的完整验收尚未闭合，沿用 ACTIVE。

[交接](HANDOFF.md) · [需求追踪](TRACEABILITY.md) · [路线图](../product/ROADMAP.md) · [债务](TECH_DEBT.md)

**TASK-000 至 TASK-023 及 [TASK-054](054-bcl-audit.md) 已按各自验收范围完成，共 25 项。TASK-024 至 053 共 30 项仍在进行。** 下一项从 TASK-024 的受检装载与解析上下文开始，按[实测阻塞](../evidence/bcl-blockers.md)准备隔离夹具。 基础服务与托管路径分别验收，完整兼容由 TASK-053 最终裁定。本表区分公开 ABI、内部验证与产品交付。DONE 只覆盖实施单列出的平台、输入和用例。完整 .NET 兼容、外部类库再分发和产品发布均未据此批准。微软参考组已首测，LeanCLR 外部基准见债务表，独立于 M1。

首次接手看[开发入口](../development/START_HERE.md)。READY 与 ACTIVE 需要满足[实施单](../templates/task-template.md)七项内容。TODO 代表规划，先验证本任务所需的前置产物，再补齐实施单。按[文档质量验收标准](../development/documentation-quality.md)复核接手路径。DONE 须在对应正文用文字为“复验证据”的相对链接指向仓库内的记录，并核对全部必验项。将阶段内已交付子集作为前置时，注明子集与测试证据，无须等待同任务中更晚的阶段。

| 编号 | 内容 | 状态 | 依赖 |
| --- | --- | --- | --- |
| TASK-000 | 完整文档与本地检查工具 | DONE | 无 |
| TASK-001 | 参考语料与差分 | DONE | 无 |
| TASK-002 | 上下文和 C 宿主 | DONE | 无 |
| TASK-003 | PE 与 CLI 解析 | DONE | TASK-002 |
| TASK-004 | 标量校验与解释 | DONE | TASK-001、TASK-003 |
| TASK-005 | CoreLib 引导与对象布局 | DONE | TASK-004 |
| TASK-006 | 精确根与回收 | DONE | TASK-005 的布局描述 |
| TASK-007 | 泛型、内部引用与异常 | DONE | TASK-006 的 P2 全量回收 |
| TASK-008 | 选择性 AOT 与混调 | DONE | 标量原型依赖 P1，完整验收依赖 TASK-007 与 P2 根协议 |
| TASK-009 | 线程协作和执行权 | DONE | TASK-006 的 P2 全量回收 |
| TASK-010 | 独立分发与证据 | DONE | TASK-008、TASK-009 |
| TASK-011 | 微软参考基准与证据回放 | DONE | TASK-001 |
| TASK-012 | 单基线差分混合执行与评审 | DONE | TASK-008 标量双向桥和依赖证据，独立于 M1 |
| TASK-013 | 公开 API 清点工具 | DONE | TASK-001 |
| TASK-014 | C# 14 语言差分矩阵 | DONE | TASK-004 |
| TASK-015 | i32 指令、合流与回边 | DONE | TASK-004 |
| TASK-016 | 整数内建及引用绑定 | DONE | TASK-015 |
| TASK-017 | 跨模块类型转发解析器 | DONE | TASK-003 |
| TASK-018 | 用户字符串堆读取器 | DONE | TASK-003 |
| TASK-019 | GC 字符串值与序数操作 | DONE | TASK-018 |
| TASK-020 | 实现程序集 IL 清点工具 | DONE | TASK-003 |
| TASK-021 | 原子操作底层实现 | DONE | TASK-009 |
| TASK-022 | 64 位整数值语义 | DONE | TASK-015 |
| TASK-023 | Guid 值语义 | DONE | TASK-019 |
| TASK-024 | 跨程序集加载与解析上下文 | ACTIVE | TASK-017 |
| TASK-025 | 完整签名与类型系统 | ACTIVE | TASK-024 |
| TASK-026 | 带类型 IR 与调用帧 | ACTIVE | TASK-022、TASK-025 |
| TASK-027 | 对象创建与字段布局 | ACTIVE | TASK-026、TASK-006 |
| TASK-028 | 值类型与装箱 | ACTIVE | TASK-027 |
| TASK-029 | 虚调用与泛型调度 | ACTIVE | TASK-028、TASK-007 |
| TASK-030 | 通用异常处理 | ACTIVE | TASK-026、TASK-007 |
| TASK-031 | 数组、Span 与托管地址 | ACTIVE | TASK-028、TASK-030 |
| TASK-032 | 字符串托管链路 | ACTIVE | TASK-019、TASK-027、TASK-030 |
| TASK-033 | 委托、事件与动态调用 | ACTIVE | TASK-029、TASK-030 |
| TASK-034 | 浮点、十进制和通用数学 | ACTIVE | TASK-026、TASK-028 |
| TASK-035 | GC 生命周期与资源管理 | ACTIVE | TASK-027、TASK-030 |
| TASK-036 | 反射与元数据服务 | ACTIVE | TASK-025、TASK-029、TASK-033 |
| TASK-037 | 完整线程与同步 | ACTIVE | TASK-021、TASK-030、TASK-035 |
| TASK-038 | Task 与异步状态机 | ACTIVE | TASK-033、TASK-037 |
| TASK-039 | 集合与缓冲 | ACTIVE | TASK-029、TASK-031、TASK-037 |
| TASK-040 | LINQ、表达式树和动态代码 | ACTIVE | TASK-033、TASK-036、TASK-039 |
| TASK-041 | 编码、正则与全球化 | ACTIVE | TASK-032、TASK-039 |
| TASK-042 | 日期时间与标识符托管调用 | ACTIVE | TASK-023、TASK-034、TASK-041 |
| TASK-043 | 平台调用与非托管互操作 | ACTIVE | TASK-026、TASK-031、TASK-035 |
| TASK-044 | 文件、流与压缩 | ACTIVE | TASK-038、TASK-043 |
| TASK-045 | 网络与 HTTP | ACTIVE | TASK-038、TASK-043、TASK-044 |
| TASK-046 | 安全与密码学平台服务 | ACTIVE | TASK-043 |
| TASK-047 | 序列化和结构化数据 | ACTIVE | TASK-036、TASK-039、TASK-044 |
| TASK-048 | 诊断、进程和操作系统服务 | ACTIVE | TASK-037、TASK-043、TASK-044 |
| TASK-049 | 共享框架全清单差分 | ACTIVE | TASK-013、TASK-020、TASK-040、TASK-042、TASK-045、TASK-046、TASK-047、TASK-048 |
| TASK-050 | C# 14 完整执行与历史语言回归 | ACTIVE | TASK-014、TASK-029、TASK-031、TASK-032、TASK-033、TASK-038、TASK-040 |
| TASK-051 | 完整 IL 与内部调用闭合 | ACTIVE | TASK-020、TASK-026、TASK-029、TASK-030、TASK-043 |
| TASK-052 | 宿主与后端一致性 | ACTIVE | TASK-049、TASK-050、TASK-051 |
| TASK-053 | 完整兼容发布验收 | ACTIVE | TASK-052、TASK-010、TASK-054 |
| TASK-054 | BCL 执行来源与共享依赖审计 | DONE | TASK-013、TASK-020 |

## TASK-000 文档治理

- [x] 迁移原有资料、保留链接，建立完整规范与任务图。
- [x] 编写检查工具，复跑声明、Schema、参考输出和游戏字节向量。
- [x] 将脱离聊天历史的开发要求纳入文档标准、模板和任务检查。

[复验证据](verification.md)见正向检查、检查器负例与文档质量验收记录。完成仅覆盖资料、工具与示例。

## TASK-001 参考语料与差分

[REQ-001](../product/PRD.md) · [ADR-0003](../adr/0003-baseline.md) · [BR-001](../domain/business-rules.md) · [DESIGN-001](../design/001-reference.md) · P0

- [x] 固定 SDK
- [x] 构建样例
- [x] 核对六值与主体

验收见 [TEST-001](../development/acceptance.md)。[复验证据](verification.md)见正向检查与参考制品复现。本项完成范围为正向参考值。其他编译环境和外部引擎不计入本项。

## TASK-002 上下文和 C 宿主

[实施单](002-context.md) · 首个改动从 [C11 上下文样例](../examples/context_consumer.c)和库构建开始。本轮只验收四个符号，按 H01–H08 复验。

[REQ-002](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-002](../domain/business-rules.md) · [DESIGN-002](../design/002-host.md) · P1

- [x] 按 C++17 和 CMake 建立独立库与构建，提供干净目录纯 C 消费测试
- [x] 实现创建、诊断、销毁
- [x] H01–H05 验证 ABI、诊断容量、失败哨兵、生命周期和代次耗尽
- [x] H06–H07 验证线程局部诊断、错误线程拒绝、内部执行态和并发创建
- [x] H08 在独立目录用安装后的头和库链接并运行 C 程序，留存 Debug、Release 记录
- [x] 写回实际构建和测试命令，准备 TASK-003 的交接与实施单

验收见 [TEST-002](../development/acceptance.md)。[复验证据](verification.md)见 TASK-002 H01–H08。仅验证上下文静态库，真实托管栈联验留给 TASK-004。

## TASK-003 PE 与 CLI 解析

[实施单](003-loader.md) · 从独立 C 宿主和真实 Probe.dll 开始，先验证所有权与精确解析。

[REQ-003](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-003](../domain/business-rules.md) · [DESIGN-003](../design/003-loader.md) · P1

- [x] 实现有界视图与节映射
- [x] 解码元数据与签名
- [x] 分离模块内定位、完整符号和句柄。用独立元数据读取结果核对重载、方法重排、签名和原始 IL 偏移
- [x] 对照方法体并验证拒绝路径

验收见 [TEST-003](../development/acceptance.md)。[复验证据](verification.md)覆盖L01–L06、独立元数据参照和目录外加载。

## TASK-004 标量校验与解释

[实施单](004-interpreter.md)

[REQ-004](../product/PRD.md) · [ADR-0005](../adr/0005-execution.md) · [BR-004](../domain/business-rules.md) · [DESIGN-004](../design/004-interpreter.md) · P1

- [x] 校验块与栈
- [x] 生成寄存器 IR
- [x] 执行 C01 与同构方法
- [x] 联合 TEST-002 在真实执行栈上验证拒绝重入和执行中销毁，确认原方法仍能结束
- [x] 加入 C02 静态调用
- [x] C02 记录每个调用点和真实绑定，复核 MOVE、REBIND。对照不优化 IR 与单项优化的结果、首次错误位置和预算
- [x] 扩展后端证据格式，C01 通过后接入 BM-101，P1 补 BM-102/103，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-004](../development/acceptance.md)。[复验证据](verification.md)覆盖C01、C02、原始与优化 IR、安装包消费及 BM-101 至 BM-103 回放。

## TASK-005 CoreLib 引导与对象布局

[实施单](005-corelib.md)

先交付布局与绑定描述供 TASK-006 开始，双方在 P2 联合完成 C03。P5 增量能力不阻塞 P3。

[REQ-005](../product/PRD.md) · [ADR-0002](../adr/0002-net10.md) · [BR-005](../domain/business-rules.md) · [DESIGN-005](../design/005-corelib.md) · P2

- [x] 锁类库输入
- [x] 建立类型描述
- [x] 保存目标位宽、基类、字段布局、引用图和初始化条件，构造同名异布局拒绝样本
- [x] 校验签名与偏移
- [x] 联合 GC 执行 C03

验收见 [TEST-005](../development/acceptance.md)。[复验证据](verification.md)覆盖固定 10.0.10 win-x64 与内部 C03。

## TASK-006 精确根与回收

[实施单](006-gc.md)

[REQ-006](../product/PRD.md) · [ADR-0006](../adr/0006-gc.md) · [BR-006](../domain/business-rules.md) · [DESIGN-006](../design/006-gc.md) · P2 / P5

- [x] 登记根与引用图
- [x] 在 IR 保留可能回收的分配、调用、回边、类型初始化与引用写入语义。与 TASK-008 联验显式根帧
- [x] 完成全量回收
- [x] 联合验证 C03
- [x] P5 加入增量和回退
- [x] P2 执行 BM-201/202，P5 增量路径复测 BM-501，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-006](../development/acceptance.md)。[复验证据](verification.md)覆盖非移动全量回收、增量对照、线程根和内部 AOT 联验。未承诺暂停上界。src/gc、帧布局、宿主根与 AOT 根图，关联跨线程测试。

## TASK-007 泛型、内部引用与异常

[实施单](007-semantics.md)

[REQ-007](../product/PRD.md) · [ADR-0002](../adr/0002-net10.md) · [BR-007](../domain/business-rules.md) · [DESIGN-007](../design/007-semantics.md) · P3

- [x] 增加托管包装器
- [x] 实现实例与内部引用
- [x] 扩充 EH 负例
- [x] 核对闭合类型和方法实参、字典身份、内部引用所属对象及 EH，未知共享实例不得用于跨版本复用
- [x] 按能力分组执行 BM-301 至 BM-303，复核错误路径，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-007](../development/acceptance.md)。[复验证据](verification.md)覆盖受限泛型、C04、跨帧异常与 BM-301 至 303，具体范围按实施单。类型系统、GC、验证器、解释器与兼容清单，现有 i32 接口不传数组地址。

## TASK-008 选择性 AOT 与混调

[实施单](008-aot.md)

[REQ-008](../product/PRD.md) · [ADR-0005](../adr/0005-execution.md) · [BR-008](../domain/business-rules.md) · [DESIGN-008](../design/008-aot.md) · P4

- [x] 从已验证的共享 IR 生成 C++ 标量入口，保留关闭优化的解释对照
- [x] 生成双向桥，按目标位宽、参数和返回协议验证。无内联构建核对进入次数
- [x] 记录原始调用点和最终链接后的直接、稳定间接、内联及折叠依赖，交付给 TASK-012
- [x] 含引用路径使用显式根帧，覆盖临时值、byref、静态初始化、异常展开和帧平衡
- [x] 用 Emscripten 验证 Wasm32 桥签名与表项，分别留存优化前、最终产物和 Node 结果。浏览器另列
- [x] 使用独立、匹配位宽的 .NET 10 Wasm32 CoreLib 联验引用与根图，见 [TEST-008](../development/acceptance.md) 与[分阶段手册](../development/dhe-validation.md)
- [x] 统计真实命中与回退原因，记录链接优化、裁剪、代码增量及普通 AOT 成本
- [x] BM-401 核对真实命中、回退与代价，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-008](../development/acceptance.md)。[复验证据](verification.md)覆盖 Windows x64、Node 的独立 Wasm32 实验类库和浏览器标量桥。引用方法未作浏览器或通用差分兼容声明。

## TASK-009 线程协作和执行权

[实施单](009-threads.md)

[REQ-009](../product/PRD.md) · [ADR-0006](../adr/0006-gc.md) · [BR-009](../domain/business-rules.md) · [DESIGN-009](../design/009-threads.md) · P5

- [x] 登记与让出
- [x] 跨线程枚举根
- [x] 协作暂停
- [x] 并行冲突与关闭测试
- [x] 核对执行后不能重新准备路由，关闭时排空，单线程差分结果不能用于多线程能力声明
- [x] BM-502 对照单线程并核对存活根，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-009](../development/acceptance.md)。[复验证据](verification.md)覆盖内部协调器、跨线程根、关闭和 BM-502。公开 ABI 保留单所有者约束。

## TASK-010 独立分发与证据

[实施单](010-sdk.md)

[REQ-010](../product/PRD.md) · [ADR-0001](../adr/0001-independence.md) · [BR-010](../domain/business-rules.md) · [DESIGN-010](../design/010-sdk.md) · P6

- [x] 组包与许可核对
- [x] 独立链接
- [x] 跨版本拒绝
- [x] 回滚演练
- [x] 按声明能力复测最终包。DHE 按目标单独审核，未启用时验证独立宿主可用普通完整包启动
- [x] BM-601/602 对照完整包、空宿主和批处理，见[基准清单](../development/benchmark-cases.md)

验收见 [TEST-010](../development/acceptance.md)。[复验证据](verification.md)覆盖 Windows x64 格式 3 基础包、配套 BCL 与 BCL+AOT 扩展、私有符号、组合体积和批量执行。DHE 关闭，未发布。

## TASK-011 微软参考基准与证据回放

[REQ-011](../product/PRD.md) · [ADR-0003](../adr/0003-baseline.md) · [BR-011](../domain/business-rules.md) · [DESIGN-011](../design/011-benchmark.md) · P0

- [x] 复核上游方法，确定五项工作量的操作单位、输入生成和独立预期。
- [x] 实现参考工程、隔离采集、JSON 契约、校验和比较。
- [x] 完成同机双组复测，归档原始数据与[实测报告](../evidence/benchmark-20261217/report.md)。
- [x] 将归档回放和拒绝测试纳入契约检查。

验收见 [TEST-011](../development/acceptance.md)。[复验证据](../evidence/benchmark-20261217/report.md)对应同机双组复测，拒绝路径见[归档验证](verification.md)。完成范围限微软 .NET 基准工具。自研后端接入由上面的阶段任务跟进，外部对照见 [DEBT-002](TECH_DEBT.md)。

## TASK-012 单基线差分混合执行与评审

[实施单](012-dhe.md)

[REQ-012](../product/PRD.md) · [ADR-0007](../adr/0007-method-versions.md) · [BR-012](../domain/business-rules.md) · [DESIGN-012](../design/012-dhe.md) · P4

离线工具维护者负责绑定和失效分析，VM 维护者负责完整提交，独立宿主测试负责记录路径和成本。P1–P3 准备工作分别列在 TASK-003 至 TASK-007。现有结果仅覆盖内部标量会话，产品默认关闭。

- [x] 完成[八个项目复核](../research/dhe-review.md)和[两组参考实验](../research/dhe-experiments.md)，明确执行主体。
- [x] 读取 TASK-008 的基线制品、桥与最终调用依赖。验证逻辑键、签名、体版本、基线及候选绑定
- [x] 按[方法契约](../contracts/method-routing.md)计算失效闭包，输出首个原因和传播路径，核对混合多边与调用环
- [x] 在首个业务句柄发布前核对全部可达入口，覆盖错误基线、末项失败及已执行后拒绝
- [x] 独立宿主按[验收手册](../development/dhe-validation.md)复跑 V01–V11，完成基线 → 候选 → 基线三次干净启动
- [x] 计数构建和最终优化构建分别验证。用 [BM-402](../development/benchmark-cases.md) 比较未改、冷改、热改，提交逐目标证据和评审结论

验收见 [TEST-012](../development/acceptance.md)。[复验证据](verification.md)覆盖Windows x64 标量 V01–V11 与 BM-402，评审结论为不启用。其他目标未获批准。结果可以是满足约定语义但成本过高，选择保留普通 AOT。行为错误或缺证据不能按完成处理。运行中替换、整程序集卸载与业务状态迁移不属于本任务。

## TASK-013 公开 API 清点工具

[REQ-013](../product/PRD.md) · [BR-013](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-013](../development/acceptance.md)

- [x] 固定 net10.0 引用包，按程序集、签名和可见性去重并单列转发
- [x] 两次重建摘要一致，损坏依赖或摘要漂移被检出

回归目录为 `tests/compat/surface/`。

[复验证据](verification.md)见 TEST-013。

## TASK-014 C# 14 语言差分矩阵

[REQ-014](../product/PRD.md) · [BR-014](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-014](../development/acceptance.md)

- [x] 正式语法及 SDK 特性分别设编译参照和公开宿主入口
- [x] 正确值逐项一致，降级编译与错误基线失败，严格模式暴露缺口

回归目录为 `tests/compat/language_host/`。

[复验证据](verification.md)见 TEST-014。

## TASK-015 i32 指令、合流与回边

[REQ-015](../product/PRD.md) · [BR-015](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-015](../development/acceptance.md)

- [x] 实现 switch、受检算术和 8/16/32 位整数转换，解释及 AOT 共用语义
- [x] 所有目标和默认路径与参照一致，溢出保留首错，跳入表体被拒

回归目录为 `tests/compat/integer/`。

[复验证据](verification.md)见 TEST-015。

## TASK-016 整数内建及引用绑定

[REQ-016](../product/PRD.md) · [BR-016](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-016](../development/acceptance.md)

- [x] 按完整身份和签名接入 Math、Int32、BitOperations、BinaryPrimitives 的 28 个重载
- [x] 精确结果、异常及批量原子提交一致，换公钥标记后禁止调用

回归目录为 `tests/compat/intrinsics/`。28 个重载保留原有差分输入。[第二阶段](../evidence/bcl-phase2.md)迁移 Math 与 Int32 的六个重载，[第三阶段](../evidence/bcl-phase3.md)再迁移五个。执行这 11 个包装方法时须显式加载 System.Runtime 与 System.Private.CoreLib。余下 17 个重载对应 11 种整数操作。

[复验证据](verification.md)见 TEST-016。

## TASK-017 跨模块类型转发解析器

[REQ-017](../product/PRD.md) · [BR-017](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-017](../development/acceptance.md)

- [x] 索引显式提供的程序集并追踪 ExportedType 链
- [x] 正确定位目标，缺件、歧义和环均不能返回错误类型

回归目录为 `tests/compat/assemblies/`。

[复验证据](verification.md)见 TEST-017。

## TASK-018 用户字符串堆读取器

[REQ-018](../product/PRD.md) · [BR-018](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-018](../development/acceptance.md)

- [x] 按模块和 0x70 Token 校验长度、UTF-16 和尾标记
- [x] 零字符与孤立代理保持，截断和超预算不返回值

回归目录为 `tests/compat/user_strings/`。

[复验证据](verification.md)见 TEST-018。

## TASK-019 GC 字符串值与序数操作

[REQ-019](../product/PRD.md) · [BR-019](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-019](../development/acceptance.md)

- [x] 基于精确根管理不可变文本，提供索引、拼接、子串和查找
- [x] 强制回收前后码元一致，越界异常及释放后根数匹配

回归目录为 `tests/compat/text/`，复跑说明见[文本服务](../../src/vm/text/README.txt)。

[复验证据](verification.md)见 TEST-019。

## TASK-020 实现程序集 IL 清点工具

[REQ-020](../product/PRD.md) · [BR-020](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-020](../development/acceptance.md)

- [x] 遍历目标运行时，区分托管方法体、外部调用和无体方法，统计标量解码器缺口
- [x] 操作数不作指令计数，损坏 switch 和截断指令明确失败

回归目录为 `tests/compat/il/`。

[复验证据](verification.md)见 TEST-020。

## TASK-021 原子操作底层实现

[REQ-021](../product/PRD.md) · [BR-021](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-021](../development/acceptance.md)

- [x] 实现对齐的 i32 与 i64 原子单元及内存可见性原语
- [x] 回绕和比较交换返回值一致，多线程计数正确，无非原子别名

回归目录为 `tests/compat/atomic/`。

[复验证据](verification.md)见 TEST-021。

## TASK-022 64 位整数值语义

[REQ-022](../product/PRD.md) · [BR-022](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-022](../development/acceptance.md)

- [x] 实现 i64 与 u64 算术、比较、位移和转换
- [x] 符号、截断、极值和除余异常逐例核对，失败不提交

回归目录为 `tests/compat/wide/`。

[复验证据](verification.md)见 TEST-022。

## TASK-023 Guid 值语义

[REQ-023](../product/PRD.md) · [BR-023](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-023](../development/acceptance.md)

- [x] 实现 Guid 各种文本格式、字节序与比较
- [x] 大小端往返和排序匹配，非法文本及长度失败状态一致

回归目录为 `tests/compat/guid/`。

[复验证据](verification.md)见 TEST-023。

## 优先十项的共享复验

TASK-024 至 033 使用[优先组](../../tests/compat/priority/README.txt)、[执行站点](../../tests/compat/coverage/priority-sites.csv)及[分项缺口](../../tests/compat/coverage/preflight-counts.csv)追踪。2026-12-18 从 2516 条降至 1870 条，随后经 1353 条、568 条、409 条、203 条、111 条、109 条、58 条、47 条降至 46 条。TASK-025、026、027、028、029、030、031 该组缺索引数为零。dev.20261220.32.1 全局仍缺 24168 条托管索引。[全量常量反射](../../tests/compat/priority/all_literals/summary32.json)已验证 5577 项。[其余缺项](../../tests/compat/priority/all_literals/partition32.json)从 .25 的 41600 条，经 .31 的 28114 条降至 18591 条。累计新增的直接索引中有 9014 项只验证了硬件加速关闭时的异常控制流。优先组尚缺的 46 个声明均为公开常量字段，单独核验编译器内联值、反射值与装箱身份、属性标志，以及强制加载、取址和写入时的缺失字段异常。.22 的[错签名加载](../../tests/compat/priority/missing_literal/README.txt)按异常行为单独验收。任务归属按清单声明计算，举例来说，系统库中的异常构造可能归属对应子系统。每项仍须按原验收集验证行为。后续 TASK-034 至 053 同步使用[验证记录](verification.md)和 TASK-053 的预检命令，禁止仅按入口通过率关闭任务。

## TASK-024 跨程序集加载与解析上下文

[REQ-024](../product/PRD.md) · [BR-024](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-024](../development/acceptance.md)

- [x] 通过 ABI v1 显式加载依赖，验证静态 Int32 叶方法跨程序集执行、同句柄补载与歧义拒绝，见[阶段复验](../evidence/bcl-phase1.md)
- [x] 复用受检 IR 连接多层静态 Int32 调用，按所属映像解释同号 Token，共享调用深度和指令预算，见[五层调用链](../evidence/bcl-phase2.md)

- [ ] 实现 AssemblyLoadContext、版本绑定、依赖闭包、资源模块及卸载
- [ ] 并行上下文同名类型隔离，环、错版本及卸载后句柄有独立测试

### 目标与边界

实现 AssemblyLoadContext、版本绑定、依赖闭包、资源模块及卸载。内部加载器支持合法引用环、按已绑定闭包共享定义、按需卫星资源和显式高版本策略。模块初始化先于类型，支持递归读取、失败缓存和 BeforeFieldInit 首次字段访问。公开 ABI v1 保持每进程一个活动上下文。通过显式登记验证动态加载、完整名称、引用表和嵌入资源。通过可回收上下文验证按流装载、同名隔离和请求卸载后的可见性。完整全球化、任意路径探测及跨程序集 AOT 各有独立边界，见[复验证据](../evidence/loading-frames.md)。

### 前置与现场

从仓库根运行 `Get-Content tests/compat/loading/README.txt`，应看到依赖与加载验证步骤。使用 x64 Developer PowerShell 和[兼容测试配置](../development/DEVELOPMENT.md)。前置为 TASK-017，未验收的前置只允许用独立夹具验证本层。

### 文件与契约

`src/vm/loading` 接收所有者提供的有界映像和平台身份。只发布完整闭包，句柄与加载代次绑定，不探测宿主文件系统。对外 ABI 保持不变。测试材料独立生成，不修改已归档参考值。

### 实施顺序

先运行同一进程的双线程测试，核对同名不同代、显式共享、原定义的静态值、转发和初始化。再验证发布前来源失效、发布后借用保活、卫星资源的预装与后补。最后使用 C11 宿主的单次和批量调用检查同一入口补载、同名冲突、跨代句柄与可回收上下文的强引用。

### 验收与失败

并行上下文同名类型隔离，环、错版本及卸载后句柄有独立测试。内部测试成功只能记录当前子集。缺少任一完整路径的行为证据时保留未完成状态。

### 复验命令

配置启用 NOVACLR_COMPAT_TESTS 后运行 `ctest --test-dir $b -R "assembly_|loading_|load_context|compat_linked" --no-tests=error --output-on-failure`。另按[复验证据](../evidence/loading-frames.md)核对流装载、跟踪位置及真实帧。

### 交付与撤回

装载失败不得发布半个闭包。卸载后撤销原上下文的句柄和新增借用资格。已经发布的借用方保留原定义及其闭包，直至最后一条有效依赖释放。保留失败输入和恢复命令，见[验证记录](verification.md)。

## TASK-025 完整签名与类型系统

[REQ-025](../product/PRD.md) · [BR-025](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-025](../development/acceptance.md)

- [ ] 绑定 TypeSpec、MethodSpec、数组、指针、函数指针、修饰符、嵌套与约束
- [ ] 重载及反射身份与参照一致，递归签名有界，非法实例化拒绝

### 目标与边界

绑定 TypeSpec、MethodSpec、数组、指针、函数指针、修饰符、嵌套与约束。按完整签名定位方法，区分调用者、原引用类型和实际声明。按各自作用域替换声明与方法实参，再验证泛型基类、接口、委托变体与约束。区分元数据可解码、可以闭合和允许执行。通用泛型调度和完整反射调用分别交由 TASK-029 与 TASK-036，见[复验证据](../evidence/loading-frames.md)。

### 前置与现场

从仓库根运行 `Get-Content tests/compat/type_spec/README.txt`，应看到签名样本和读取设计。使用 x64 Developer PowerShell 和[兼容测试配置](../development/DEVELOPMENT.md)。前置为 TASK-024，未验收的前置只允许用独立夹具验证本层。

### 文件与契约

`src/metadata/type_spec.h` 产出带来源的签名树，`method_identity.h` 按实际模块和完整签名定位声明，`linked_generic.h` 结合已登记视图验证闭合。未通过的请求保留原始位置，不新增宿主 ABI。使用独立反射与元数据读取器生成参照，不修改旧归档。

### 实施顺序

先核对 TypeSpec 和 MethodSpec 的结构，再解析实际泛型实参，检查闭合类型与约束后建立跨模块身份。完成组件自检后，用同一真实 DLL 贯通宿主并扩展边界断言。

### 验收与失败

重载及反射身份与参照一致，递归签名有界，非法实例化拒绝。内部测试成功只能记录当前子集。缺少任一完整路径的行为证据时保留未完成状态。

### 复验命令

构建后运行 `ctest --test-dir $b -R "method_signature|method_identity|linked_signature|managed_.*(constraint|type_spec|linked_locals)|compat_generic|typed_signatures" --no-tests=error --output-on-failure`。另按[复验证据](../evidence/loading-frames.md)逐一核对实现与引用目录的元数据表，拒绝非法范围和递归过深的输入。

### 交付与撤回

保留原始签名和模块标识，失败时不发布部分类型，后续由 TASK-026 消费。记录实测和未跑项到[验证记录](verification.md)，移交下游之前先复查 TASK-024 的范围。

## TASK-026 带类型 IR 与调用帧

[REQ-026](../product/PRD.md) · [BR-026](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-026](../development/acceptance.md)

- [ ] 为求值栈、寄存器、局部和返回值引入多类型验证，支持 void、native int 和有址变量
- [ ] 合流保持类型和根图，不兼容边、悬空引用或未初始化局部不得执行

### 目标与边界

为求值栈、寄存器、局部和返回值引入多类型验证，支持 void、native int 和有址变量。受检帧记录布局、可读性、所属映像、方法和逐指令根图。标量解释器及 AOT 桥核对寄存器布局和调用图，类型化执行器按活动帧与挂起求值栈收集根。真实调用覆盖整型、浮点、结构体、托管地址、受限间接调用、尾调用、变参、泛型与异常筛选。宿主入口仍为公开 i32，跨程序集 AOT 另行验收，见[复验证据](../evidence/loading-frames.md)。

### 前置与现场

从仓库根运行 `Get-Content src/ir/program.h,src/vm/typed/frame_map.h`，应看到受检寄存器布局和类型化帧描述。使用 x64 Developer PowerShell 和[兼容测试配置](../development/DEVELOPMENT.md)。前置为 TASK-022、TASK-025。

### 文件与契约

`src/ir/stack_types.h` 对受检描述做栈转移与合流。[受检执行计划](../../src/vm/typed/plan.h)已接到公开调用，按完整 Token 验证可达方法与地址来源。保留根属性、生命周期和 IL 首错，已验证的程序才能交给执行器。对外 ABI 保持不变。测试材料独立生成，不修改已归档参考值。

### 实施顺序

先用合成图验证合流、未赋值和悬空引用的拒绝，再核对真实程序集的参数、返回、隐藏参数、异常路径与回收。替换同形帧图、模块、初始化边和 AOT 槽，检查执行前拒绝及预算不变。最后以同一 DLL 对照托管参照、内部执行、公开单次与批量调用。

### 验收与失败

合流保持类型和根图，不兼容边、悬空引用或未初始化局部不得执行。内部测试成功只能记录当前子集。缺少任一完整路径的行为证据时保留未完成状态。

### 复验命令

用 `ctest --test-dir $b -R "program_test|compat_ir_test|wide_integer_differential|stack_types_test|typed_|csharp14_|frame_layout|generic_storage|compat_native_indirect|compat_native_ref|managed_reflection_invoke" --no-tests=error --output-on-failure` 复核旧路径、调用布局和类型栈组件。

### 交付与撤回

未闭合类型继续拒绝执行，回退需同步恢复对应解释器和 AOT 格式。记录实测和未跑项到[验证记录](verification.md)，移交下游之前先复查 TASK-022、TASK-025 的范围。

## TASK-027 对象创建与字段布局

[REQ-027](../product/PRD.md) · [BR-027](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-027](../development/acceptance.md)

- [ ] 贯通 newobj、ldnull、实例字段、静态字段、线程静态和类型初始化
- [ ] 继承、显式布局及初始化失败可重复观测，空引用和只读写入受控

### 目标与边界

本轮验证 newobj、构造器链、字段取址、模块与类型初始化，按映像保留普通和宽数值、字符串、数组、对象及委托，覆盖混合初始化、失败缓存及普通自动布局类的宽字段读写。泛型声明类型另支持静态 Int32 字段，按闭合类型隔离字段、初始化器和失败状态。仍需覆盖线程静态、持久化堆的根追踪与回收及显式布局类的宿主接入。上游未闭合时只接受已核对的输入形状，不得推断整个任务或发布已通过。

### 前置与现场

先运行 `Get-Content tests/compat/instances/README.txt` 核对输入和独立对照。按[开发指南](../development/DEVELOPMENT.md)配置 x64 兼容测试并构建，前置任务见[依赖表](TASKS.md)。

### 文件与契约

从 `src/vm/typed/storage.cpp` 和 `tests/compat/instances` 开始，按[执行设计](../design/013-compatibility.md)检查计划、调用点和实际输出。对外仍使用现有 [ABI](../contracts/ABI.md)。

### 实施顺序

检查静态字段归属与对象根，再加入跨次调用和类型初始化失败的差分。

### 验收与失败

拒绝未支持的布局和非法写入，普通结果与批次不得部分发布。另按 TEST-027 对照[完整验收集](../development/acceptance.md)，保留未覆盖项。

### 复验命令

`ctest --test-dir $b -R "instances|typed_storage|typed_negative|compat_statics|static_refs|module_init|volatile_exec" --output-on-failure`。确认匹配到目标测试且退出码为零。

### 交付与撤回

把宿主与独立组件的结果分别写入[验证记录](verification.md)。接手时先补线程静态、持久化堆的根追踪与回收及显式布局类的宿主接入。回退相关实现时保留参照和失败输入，同步恢复执行前拒绝。

## TASK-028 值类型与装箱

[REQ-028](../product/PRD.md) · [BR-028](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-028](../development/acceptance.md)

- [ ] 接入结构体拷贝、Nullable、枚举、装拆箱、isinst、castclass、元组与记录
- [ ] 可变副本相互独立，错误拆箱、空值和恒等规则匹配

### 目标与边界

同一模块内 Int32、UInt32、Int16、UInt16、SByte、Byte、Char 和 Boolean 的装箱、按值拆箱、类型测试及引用恒等。公开宿主另验证同模块数值结构体的按值复制、嵌套字段别名、装拆箱及实例构造。独立组件覆盖显式布局复制。顺序布局的本地非泛型结构体已支持普通引用字段、值复制和装箱。一维结构体数组覆盖嵌套引用、复制、清零和原地覆盖。新增 64 位整数按值装拆箱、日期与十进制的受限装箱比较。64 位可写拆箱地址仍不支持。尚缺显式布局引用、多维数组、泛型共享及可空值规则。

### 前置与现场

运行 `Get-Content src/vm/typed/storage.h` 核对对象和数组的内部表示。区分 TASK-027 的映像堆与单次调用值池，在[兼容配置](../development/DEVELOPMENT.md)中复验。

### 文件与契约

`src/vm/typed/plan.cpp` 核对操作数和类型作用域。`storage.cpp` 为八种基本类型维护独立装箱标识，`verify.cpp` 和 `execute.cpp` 区分拆出的值和可写地址。引用不跨出调用边界。

### 实施顺序

先核对装箱类型身份，再检查栈输入、拆箱结果和生命周期。用独立构建的 `tests/compat/boxing` 与存储测试核对引用相等和复制行为。

### 验收与失败

两个独立装箱引用应不同。同一引用的载荷更新不影响已复制的值。空引用和错误拆箱分别检查 NullReferenceException 和 InvalidCastException。栈宽度一致不能替代类型身份。

### 复验命令

`ctest --test-dir $b -R "typed_storage|compat_boxing|managed_value_layout|struct_exec|wide_struct|sizeof_exec" --output-on-failure`。三项均须注册且成功。

### 交付与撤回

将数据范围和失败结果写入[验证记录](verification.md)。后续先补有引用字段的值类型、Nullable 和错误约束。回退时同时撤下操作码绑定和存储标识，保留拒绝断言。

## TASK-029 虚调用与泛型调度

[REQ-029](../product/PRD.md) · [BR-029](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-029](../development/acceptance.md)

- [ ] 实现 callvirt、接口映射、默认实现、泛型虚方法、静态抽象和 constrained 调用
- [ ] 接口菱形、协变逆变及冲突分派逐例对照，非法约束不执行

### 目标与边界

本轮验证同模块类虚槽、非泛型接口的隐式与显式实现、抽象基类、默认接口实现与冲突、重新抽象、结构体受约束调用及装箱默认接口回调。受约束调用在实际分派时报告歧义与重新抽象，支持同模块闭合结构体实参。显式实现独立的静态抽象槽不再阻断实例槽。仍需覆盖泛型虚方法和跨模块 MethodImpl。上游未闭合时只接受已核对的输入形状，不得推断整个任务或发布已通过。

### 前置与现场

先运行 `Get-Content tests/compat/typed_dispatch/README.txt` 核对输入和独立对照。按[开发指南](../development/DEVELOPMENT.md)配置 x64 兼容测试并构建，前置任务见[依赖表](TASKS.md)。

### 文件与契约

从 `src/vm/typed/dispatch.cpp` 和 `tests/compat/typed_dispatch` 开始，按[执行设计](../design/013-compatibility.md)检查计划、调用点和实际输出。对外仍使用现有 [ABI](../contracts/ABI.md)。

### 实施顺序

先检查继承图，再按签名确定槽，最后验证实际接收者。

### 验收与失败

错槽、越过 final、伪造签名和遗漏候选均须使测试失败。另按 TEST-029 对照[完整验收集](../development/acceptance.md)，保留未覆盖项。

### 复验命令

`ctest --test-dir $b -R "typed_dispatch|typed_interfaces|typed_constrained|boxed_dispatch|typed_calli_exec" --output-on-failure`。确认匹配到目标测试且退出码为零。

### 交付与撤回

把宿主与独立组件的结果分别写入[验证记录](verification.md)。接手时先补受约束歧义与缺失槽、泛型虚方法和跨模块 MethodImpl。回退相关实现时保留参照和失败输入，同步恢复执行前拒绝。

## TASK-030 通用异常处理

[REQ-030](../product/PRD.md) · [BR-030](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-030](../development/acceptance.md)

- [ ] 支持 throw、rethrow、筛选器、嵌套 try/finally/fault 和异常栈
- [ ] 跨方法和跨后端展开副作用顺序一致，非法保护区跳转被拒

### 目标与边界

本轮验证 catch、finally、filter、fault、跨帧搜索、嵌套、leave、显式构造异常、重抛及清理异常替换。多段异常表按现有微软参照检查全链、只执行首段。本模块无字段的异常支持直接无参构造链、按类型捕获和跨帧重抛。另查[监听器异常传播与受控拒绝](../../tests/compat/priority/contract_refs/README.txt)、任务取消和阻塞等待的异常包装。仍需覆盖带状态及跨模块异常、其他后端的分段行为和混合后端展开。上游未闭合时只接受已核对的输入形状，不得推断整个任务或发布已通过。

### 前置与现场

先运行 `Get-Content tests/compat/typed_handlers/README.txt` 核对输入和独立对照。按[开发指南](../development/DEVELOPMENT.md)配置 x64 兼容测试并构建，前置任务见[依赖表](TASKS.md)。

### 文件与契约

从 `src/vm/typed/handlers.cpp` 和 `tests/compat/typed_handlers` 开始，按[执行设计](../design/013-compatibility.md)检查计划、调用点和实际输出。对外仍使用现有 [ABI](../contracts/ABI.md)。

### 实施顺序

校验区域端点和 catch 类型身份，建立有序处理器，再验证跨帧搜索。

### 验收与失败

落入操作数、越界区域和错误作用域不得命中，未捕获异常保留首错。另按 TEST-030 对照[完整验收集](../development/acceptance.md)，保留未覆盖项。

### 复验命令

`ctest --test-dir $b -R "typed_handlers" --output-on-failure`。确认匹配到目标测试且退出码为零。

### 交付与撤回

把宿主与独立组件的结果分别写入[验证记录](verification.md)。接手时先补带状态的自定义异常、多段异常表和混合后端展开。回退相关实现时保留参照和失败输入，同步恢复执行前拒绝。

## TASK-031 数组、Span 与托管地址

[REQ-031](../product/PRD.md) · [BR-031](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-031](../development/acceptance.md)

- [ ] 支持多维数组、非零下界、ldelema、ref 返回、ref struct、栈分配及 Memory
- [ ] 检验协变写入、边界、切片和逃逸，GC 期间内部地址有效

### 目标与边界

本轮验证一维 Int32 数组、Copy、Clear、Reverse、Empty、Fill、IndexOf、LastIndexOf、本地结构体数组、受检地址、帧内字节块、动态 stackalloc、Span 构造和嵌套切片、只读静态数据及受限的 Delegate 数组。[字节切片](../../tests/compat/priority/ByteSpan19.cs)覆盖受检元素地址的读写、只读限制和越界。任务组合另使用受检框架内联数组。仍需覆盖多维数组、协变、其他元素类型及完整 ref 安全规则。上游未闭合时只接受已核对的输入形状，不得推断整个任务或发布已通过。

### 前置与现场

先运行 `Get-Content tests/compat/vectors/README.txt` 核对输入和独立对照。按[开发指南](../development/DEVELOPMENT.md)配置 x64 兼容测试并构建，前置任务见[依赖表](TASKS.md)。

### 文件与契约

从 `src/vm/typed/storage.cpp` 和 `tests/compat/vectors` 开始，按[执行设计](../design/013-compatibility.md)检查计划、调用点和实际输出。对外仍使用现有 [ABI](../contracts/ABI.md)。

### 实施顺序

验证数组和地址的来源，区分活动帧与数组，最后检查写入权限和异常位置。

### 验收与失败

越界取址应立即失败，过期地址和只读写入必须被拒绝。另按 TEST-031 对照[完整验收集](../development/acceptance.md)，保留未覆盖项。

### 复验命令

`ctest --test-dir $b -R "vectors|field_data|typed_negative|span_slice|array_ops|block_exec|typedref_exec" --output-on-failure`。确认匹配到目标测试且退出码为零。

### 交付与撤回

把宿主与独立组件的结果分别写入[验证记录](verification.md)。接手时先补多维数组、协变、其他元素类型及完整 ref 安全规则。回退相关实现时保留参照和失败输入，同步恢复执行前拒绝。

## TASK-032 字符串托管链路

[REQ-032](../product/PRD.md) · [BR-032](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-032](../development/acceptance.md)

- [ ] 接入 ldstr、驻留、String、Char、Rune、StringBuilder、插值与格式化
- [ ] 同模块重复字面量恒等，代理项、空值、无效格式和内存压力一致

### 目标与边界

本轮验证字面量及动态字符串的长度、索引、拼接、子串、判空、相等、序数比较与查找、替换、移除、插入、填充、首尾修剪、空白判定、单字符前后缀及跨调用驻留。已验证受限格式提供程序、插值与十进制、时间值的字符串和切片写入。仍需覆盖更多重载、文化相关比较、动态回收和全球化。上游未闭合时只接受已核对的输入形状，不得推断整个任务或发布已通过。

### 前置与现场

先运行 `Get-Content tests/compat/typed_strings/README.txt` 核对输入和独立对照。按[开发指南](../development/DEVELOPMENT.md)配置 x64 兼容测试并构建，前置任务见[依赖表](TASKS.md)。

### 文件与契约

从 `src/vm/typed/bind.cpp` 和 `tests/compat/typed_strings` 开始，按[执行设计](../design/013-compatibility.md)检查计划、调用点和实际输出。对外仍使用现有 [ABI](../contracts/ABI.md)。

### 实施顺序

先对照 #US 码元，再验证不同 Token 指向相同内容，最后破坏程序集身份。

### 验收与失败

孤立代理被替换、嵌入零被截断、异常位置不符或错误绑定均失败。另按 TEST-032 对照[完整验收集](../development/acceptance.md)，保留未覆盖项。

### 复验命令

`ctest --test-dir $b -R "typed_strings|dynamic_string" --output-on-failure`。确认匹配到目标测试且退出码为零。

### 交付与撤回

把宿主与独立组件的结果分别写入[验证记录](verification.md)。接手时先补更多重载、文化相关比较、动态回收和全球化。回退相关实现时保留参照和失败输入，同步恢复执行前拒绝。

## TASK-033 委托、事件与动态调用

[REQ-033](../product/PRD.md) · [BR-033](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-033](../development/acceptance.md)

- [ ] 支持 ldftn、ldvirtftn、委托组合、闭包、事件、调用列表与动态绑定
- [ ] 闭包捕获和多播顺序一致，异常中断、解绑和错误签名可观测

### 目标与边界

本轮验证虚方法委托、静态闭包、Target、HasSingleTarget、结构化相等、组合、移除、RemoveAll、调用列表快照、数组组合、克隆、事件及异常中止。支持以对象或 null 绑定静态首参数，按帧释放局部快照。支持部分开放实例、受保护基类重绑和调用内动态站点。另已验证同步任务延续和异常传播。仍需覆盖通用动态调用、开放虚方法、完整方差和委托列表回收。上游未闭合时只接受已核对的输入形状，不得推断整个任务或发布已通过。

### 前置与现场

先运行 `Get-Content tests/compat/typed_delegates/README.txt` 核对输入和独立对照。按[开发指南](../development/DEVELOPMENT.md)配置 x64 兼容测试并构建，前置任务见[依赖表](TASKS.md)。

### 文件与契约

从 `src/vm/typed/delegates.cpp` 和 `tests/compat/typed_delegates` 开始，按[执行设计](../design/013-compatibility.md)检查计划、调用点和实际输出。对外仍使用现有 [ABI](../contracts/ABI.md)。

### 实施顺序

先验证 Invoke 与函数指针签名，再比对列表，最后通过事件入口观察副作用。

### 验收与失败

错删首段、重复执行、异型合并或超预算后发布半成品均失败。另按 TEST-033 对照[完整验收集](../development/acceptance.md)，保留未覆盖项。

### 复验命令

`ctest --test-dir $b -R "typed_delegates|virtual_delegates|csharp14_" --output-on-failure`。确认匹配到目标测试且退出码为零。

### 交付与撤回

把宿主与独立组件的结果分别写入[验证记录](verification.md)。接手时先补动态调用、开放实例、完整方差和委托列表回收。回退相关实现时保留参照和失败输入，同步恢复执行前拒绝。

## TASK-034 浮点、十进制和通用数学

[REQ-034](../product/PRD.md) · [BR-034](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-034](../development/acceptance.md)

- [ ] 接入 Half、Single、Double、Decimal、Int128、BigInteger、Complex、泛型数学、向量与硬件探测
- [ ] 检查 NaN、负零、舍入、进位、溢出及无硬件加速路径

### 目标与边界

真实 DLL 方法体和内部调用帧支持 Int64、Single 和 Double 算术、分支、分类及转换。已补充 Decimal 算术、舍入、转换、解析、格式化及部分泛型数学，并用[静态字段探针](../../tests/compat/priority/decimal_refs/README.txt)核对五个只读字段。尚缺宽数值 AOT 集成、完整 Half 与 Decimal 行为、通用数学和向量。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/floating/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/vm/numeric/float_ops.h` 及[复跑说明](../../tests/compat/floating/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

对照 IL 原始位模式、NaN 分类和正负零，再验证转换溢出与 ckfinite。固定输入后再接入下游。

### 验收与失败

任意非 NaN 结果的符号位变化、异常类别错误或非法宽度被接受均失败。完整范围仍按 [TEST-034](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R "compat_floating|compat_number_|wide_struct" --output-on-failure` 开始，按上述复跑说明完成独立对照。浏览器按[双端复验说明](../../tests/compat/typed_sdk/priority-wasm.txt)运行 priority_browser.py 并用 replay_browser.py 核对。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施宽数值 AOT 集成、Decimal、Half、通用数学与向量。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-035 GC 生命周期与资源管理

[REQ-035](../product/PRD.md) · [BR-035](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-035](../development/acceptance.md)

- [ ] 覆盖弱引用、终结、固定、依赖句柄、复活、分代通知、SafeHandle 和 IDisposable
- [ ] 强制回收及重复释放不泄漏、不重复终结，钉住和终结顺序可验证

### 目标与边界

当前开发范围为受控终结队列、长短弱引用、复活、依赖句柄、句柄换绑、14 种原始元素数组和 UTF-16 字符串固定和显式分代晋升。另有同步托管终结及复活对照。尚缺一般 Finalize 调度、独立终结线程与完整 SafeHandle 行为。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/gc_lifetime/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/gc/heap.h` 及[复跑说明](../../tests/compat/gc_lifetime/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

分别执行全量和增量回收，按阶段核查入队、复活、再次注册和句柄释放。固定输入后再接入下游。

### 验收与失败

终结前弱引用次序错误、存活图提前释放、重复领取或残留根均失败。完整范围仍按 [TEST-035](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R "managed_gc_lifetime|managed_gc_interactions|heap_test" --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管 Finalize 调度、独立终结线程与 SafeHandle。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-036 反射与元数据服务

[REQ-036](../product/PRD.md) · [BR-036](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-036](../development/acceptance.md)

- [ ] 实现 Type、MemberInfo、特性、反射调用、运行时句柄、资源读取和 MetadataLoad 行为
- [ ] 泛型与私有成员可见性正确，参数绑定失败和包装异常符合参照

### 目标与边界

当前开发范围为同一映像的类型、方法、字段与属性查询、特性数据解码及静态标量调用映射。可只读解析类型参数、本地整数枚举、装箱数据及异构数组。已验证本地泛型方法定义、显式构造和带上下文的 MethodSpec 查询。已覆盖常量元数据读取及选定日期、十进制特性的受限调用。尚缺跨模块泛型成员、通用特性实例化、对象反射调用和异常包装。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/reflection/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/vm/reflection/catalog.h` 及[复跑说明](../../tests/compat/reflection/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

核对可见性、继承和重载歧义，再通过公开宿主调用选出的标量方法。固定输入后再接入下游。

### 验收与失败

返回错误元数据令牌、错误的继承集合或吞掉歧义均失败。完整范围仍按 [TEST-036](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R managed_reflection --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施跨模块与泛型成员、特性实例化、对象反射调用和异常包装。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-037 完整线程与同步

[REQ-037](../product/PRD.md) · [BR-037](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-037](../development/acceptance.md)

- [ ] 将原子原语接入 byref，支持锁、等待句柄、线程池、计时器与上下文传递
- [ ] 竞争和取消有界，验证内存顺序、超时、退出和 GC 协作

### 目标与边界

当前开发范围为原生 Monitor 的递归所有权、Wait、Pulse、PulseAll、等待及竞争进入时的中断和暂停协作。已验证独立定长工作线程和有界队列。尚缺托管 Monitor 绑定、默认线程池和完整内存序。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/monitor/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/threading/monitor.h` 及[复跑说明](../../tests/compat/monitor/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

先验证递归释放与重新获得，再核对阻塞期间根发布、超时和唤醒顺序。固定输入后再接入下游。

### 验收与失败

错误所有者获准操作、超时提前返回、唤醒后未恢复深度或根泄漏均失败。完整范围仍按 [TEST-037](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R "monitor_differential|coordinator_test" --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管 Monitor 绑定、线程池、取消和完整内存序。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-038 Task 与异步状态机

[REQ-038](../product/PRD.md) · [BR-038](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-038](../development/acceptance.md)

- [ ] 支持 Task、ValueTask、async/await、异步迭代、取消、通道及调度器
- [ ] 同步完成、挂起、异常、取消及异步清理均由真实状态机触发

### 目标与边界

当前开发范围为原生完成状态、取消令牌、关联令牌、异常、内联及排队继续、WhenAll、WhenAny、可取消的 WaitAsync 与 Unwrap。固定工作线程、有界队列及任务、延续、取消回调的执行上下文捕获已通过内部差分。公开宿主通过[任务对照](../../tests/compat/priority/async_cases/README.txt)和[深链验证](../../tests/compat/priority/async_depth/verify.py)执行受支持的 Task<int>、显式完成源、配置等待器和 Release 结构体状态机。限单次调用内、单线程显式完成。未完成任务组合、跨调用挂起、定时取消、默认线程池与通用异步状态机仍未闭合。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/tasks/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/threading/task.h` 及[复跑说明](../../tests/compat/tasks/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

先检查单次完成和多线程竞争，再按顺序核对继续链和异常聚合。固定输入后再接入下游。

### 验收与失败

重复领取成功、继续丢失、异常乱序或等待对象泄漏均失败。完整范围仍按 [TEST-038](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R tasks_differential --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管 Task 绑定、定时取消、上下文变更通知、默认线程池与 async 状态机。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-039 集合与缓冲

[REQ-039](../product/PRD.md) · [BR-039](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-039](../development/acceptance.md)

- [ ] 接入通用、不可变、冻结、并发集合，比较器、迭代器、池和序列
- [ ] 扩容、重复键、碰撞、枚举失效、并发和归还后访问逐项核对

### 目标与边界

当前开发范围为以 GC 存储支撑的整数列表和字典。托管 List<int> 已支持委托和只读包装。来源限数组、整数列表和受检只读包装。尚缺通用泛型绑定、自定义比较器、并发与不可变集合和缓冲池。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/collections_runtime/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/vm/collections/runtime/containers.h` 及[复跑说明](../../tests/compat/collections_runtime/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

先核对容量变化、冲突和删除槽复用，再验证枚举失效及异常次序。固定输入后再接入下游。

### 验收与失败

覆盖重复键、枚举提前失效、丢失存活元素均失败。完整范围仍按 [TEST-039](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R compat_collections_runtime --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管泛型绑定、比较器、并发与不可变集合和缓冲池。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-040 LINQ、表达式树和动态代码

[REQ-040](../product/PRD.md) · [BR-040](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-040](../development/acceptance.md)

- [ ] 覆盖查询、延迟枚举、并行查询、表达式解释、动态方法与 Reflection.Emit
- [ ] 检查求值次数、闭包、释放及异常，按目标核对动态代码限制

### 目标与边界

当前开发范围为原生整数序列的 Where、Select、Skip、Take、Distinct、Union、Intersect、Except 延迟组合及托管 Int32 数组的 22 个无谓词重载。[托管整数查询](../../tests/compat/priority/Linq19.cs)另含谓词、选择器和聚合。表达式树可构造和读取若干节点。尚缺通用 IEnumerable、并行查询、表达式树编译与动态方法。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/linq/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/vm/linq/query.h` 及[复跑说明](../../tests/compat/linq/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

以真实枚举轨迹核对闭包变化、重复枚举、提前停止和异常清理。固定输入后再接入下游。

### 验收与失败

提前取值、谓词调用次数偏差和漏掉 Dispose 均失败。完整范围仍按 [TEST-040](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R compat_linq --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施通用 IEnumerable、托管谓词、并行查询、表达式树与动态方法。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-041 编码、正则与全球化

[REQ-041](../product/PRD.md) · [BR-041](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-041](../development/acceptance.md)

- [ ] 支持编码转换、回退、排序、文化、区域、资源与正则执行
- [ ] 流式截断、代理项、文化切换、回溯超时与目标数据库版本一致

### 目标与边界

当前开发范围为原生流式 UTF-8、UTF-16LE、UTF-16BE 编解码、前导字节、严格及替换回退。尚缺托管绑定、自定义回退、其他编码、正则及全球化。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/encoding/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/bcl/net10/encoding/utf8.h` 及[复跑说明](../../tests/compat/encoding/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

在代理对、截断序列和不足的输出缓冲处切分，再与微软参照逐步比较。固定输入后再接入下游。

### 验收与失败

字节和码元消费量、错误位置、重试状态任一不符均失败。完整范围仍按 [TEST-041](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R managed_utf8_encoding --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管绑定、自定义回退、其他编码、正则及全球化。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-042 日期时间与标识符托管调用

[REQ-042](../product/PRD.md) · [BR-042](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-042](../development/acceptance.md)

- [ ] 接入 Guid、DateOnly、TimeOnly、DateTime、DateTimeOffset、TimeSpan、时区与日历
- [ ] 跨夏令时、闰日和格式往返核验，错误文本和越界值按参照失败

### 目标与边界

当前开发范围为真实 DLL 内部三个静态公历及 ISO 周历方法。托管 DateTime 与 TimeSpan 已支持部分实例运算、解析、标准格式和切片读写。尚缺完整标识符处理、区域性、时区及其他日历。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/calendar_exec/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/bcl/net10/calendar.h` 及[复跑说明](../../tests/compat/calendar_exec/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

通过公开 C11 批次遍历合法年月，再核对异常、恢复及非法签名。固定输入后再接入下游。

### 验收与失败

世纪闰日、长周年、参数越界处理和批次失败写回任一出错均失败。完整范围仍按 [TEST-042](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R compat_calendar_exec --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施日期实例、标识符、解析、格式化、时区及其他日历。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-043 平台调用与非托管互操作

[REQ-043](../product/PRD.md) · [BR-043](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-043](../development/acceptance.md)

- [ ] 实现 P/Invoke、calli、回调、封送、NativeMemory、Unsafe、受支持平台 COM 与原生依赖选择
- [ ] 对自有夹具验证调用约定、错误码、固定与释放，未授权模块拒绝加载

### 目标与边界

当前开发范围为读取真实导入元数据并绑定自有的显式登记整数函数。尚缺托管调用、封送、回调、固定和跨平台原生依赖选择。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/interop/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/vm/interop/imports.h` 及[复跑说明](../../tests/compat/interop/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

先核对模块、方法和调用约定，再调用已登记组件并验证撤销。固定输入后再接入下游。

### 验收与失败

未登记目标被调用、签名错配、错误后输出改变均失败。完整范围仍按 [TEST-043](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R managed_interop --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管调用、封送、回调、固定和跨平台原生依赖选择。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-044 文件、流与压缩

[REQ-044](../product/PRD.md) · [BR-044](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-044](../development/acceptance.md)

- [ ] 接入文件系统、路径、控制台、同步异步流、管道、内存映射、压缩及归档
- [ ] 只在隔离目录对照短读、共享冲突、取消、损坏归档与异常后释放

### 目标与边界

当前开发范围为原生可增长及固定区间内存流的同步数组操作、CopyTo、WriteTo、ReadExactly 与 ReadAtLeast。尚缺托管流、文件系统、异步、管道与压缩。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/streams/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/bcl/net10/streams/memory_stream.h` 及[复跑说明](../../tests/compat/streams/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

按操作序列核对偏移、短读、重叠读写、扩容与关闭后的状态。固定输入后再接入下游。

### 验收与失败

越过视图区间、错误时状态不符或错误类型异常均失败。完整范围仍按 [TEST-044](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R streams_differential --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管流、文件系统、异步、管道与压缩。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-045 网络与 HTTP

[REQ-045](../product/PRD.md) · [BR-045](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-045](../development/acceptance.md)

- [ ] 接入 URI、DNS、套接字、HTTP、WebSocket、TLS 与平台网络能力
- [ ] 只用本地受控服务核对连接、证书拒绝、断流、取消及资源回收

### 目标与边界

当前开发范围为原生 HTTP 和 HTTPS URI 解析、规范化与相对合并。现已接入有限的托管 Uri、相对引用、UriBuilder 和组件比较，仅在内存中执行。尚缺完整 IRI、其他协议、DNS、传输、HTTP、WebSocket 和 TLS。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/uri/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/bcl/net10/uri/uri.h` 及[复跑说明](../../tests/compat/uri/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

只用合成字符串，比较属性、失败行为和空引用语义，不访问网络。固定输入后再接入下游。

### 验收与失败

合并错误、异常次序错误和失败后残留结果均失败。完整范围仍按 [TEST-045](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R compat_uri --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管 URI、DNS、传输、HTTP、WebSocket 和 TLS。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-046 安全与密码学平台服务

[REQ-046](../product/PRD.md) · [BR-046](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-046](../development/acceptance.md)

- [ ] 按平台提供标准密码 API、随机数、证书、身份与权限接口，使用既有受支持提供程序
- [ ] 以公开测试向量核对可用算法，检查无效输入、密钥释放与平台不支持行为

### 目标与边界

当前开发范围为Windows 系统提供程序的 SHA-256、SHA-384、SHA-512 原生无密钥摘要。尚缺托管绑定、其他平台、随机数、密钥、证书与身份服务。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/hashing/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/bcl/net10/hashing/hash.h` 及[复跑说明](../../tests/compat/hashing/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

用公开向量核对分块、快照、重置与释放，再运行提供程序关闭的构建。固定输入后再接入下游。

### 验收与失败

摘要不符、释放后继续访问或不可用时误报成功均失败。完整范围仍按 [TEST-046](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R hashing --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管绑定、其他平台、随机数、密钥、证书与身份服务。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-047 序列化和结构化数据

[REQ-047](../product/PRD.md) · [BR-047](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-047](../development/acceptance.md)

- [ ] 支持 JSON、XML、数据契约、数据集、数据库公共抽象和类型转换
- [ ] 与参照交叉读写，核对循环、无效数据、深度上限和失败后状态

### 目标与边界

当前开发范围为原生单段 UTF-8 JSON 读取、令牌、整数、深度和错误定位。优先组另已覆盖部分 Convert 数值、进制、Base64、十六进制及装箱类型转换。尚缺托管序列化、流式读写、XML、数据契约及数据库公共抽象。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/json/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/bcl/net10/json/reader.h` 及[复跑说明](../../tests/compat/json/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

同一份输入先用 System.Text.Json 生成基线，随后核对偏移、值和失败前缀。固定输入后再接入下游。

### 验收与失败

接受非法文本、吞掉深度错误或整数转换错误均失败。完整范围仍按 [TEST-047](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R compat_json --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管序列化、流式读写、XML、数据契约及数据库公共抽象。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-048 诊断、进程和操作系统服务

[REQ-048](../product/PRD.md) · [BR-048](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-048](../development/acceptance.md)

- [ ] 覆盖环境、进程、跟踪、活动、指标、事件、调试接口、注册表和平台专属程序集
- [ ] 在受控子进程核对退出、权限、事件订阅与句柄释放，逐目标列限制

### 目标与边界

当前开发范围为Windows 受控子进程的标识、位宽、页大小、退出及进程环境行为。另覆盖部分托管环境、系统版本、OSPlatform 和诊断监听器。尚缺完整诊断事件、跟踪、活动、注册表和多平台进程服务。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/process/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/bcl/net10/process/process.h` 及[复跑说明](../../tests/compat/process/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

使用全新合成环境启动测试子进程，逐项比较读写、删除和退出状态。固定输入后再接入下游。

### 验收与失败

缺少启动标志仍处理请求、访问父进程真实变量或泄漏句柄均失败。完整范围仍按 [TEST-048](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R compat_process --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施托管绑定、诊断事件、跟踪、活动、注册表和多平台进程服务。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-049 共享框架全清单差分

[REQ-049](../product/PRD.md) · [BR-049](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-049](../development/acceptance.md)

- [ ] 按完整成员键归并受保护成员、接口、转发、继承、内部调用、剩余程序集和未分类行为
- [ ] 每条清单都有可复跑证据，分母漂移、未分类、跳过或运行主体错配均阻断

### 目标与边界

将共享框架声明逐项关联到实施任务和可复跑的行为差分。当前已完成直接公开声明的任务分配，并独立清点受保护声明。声明归属、差分用例索引和实际行为结果分开记录，不能据此计算兼容率。

### 前置与现场

在仓库根的 PowerShell 运行 `python -B tests/compat/coverage/test_coverage.py`。按[清点说明](../../tools/compat/coverage/README.txt)准备 Python 3.11+、.NET SDK 10.0.403 及 10.0.14 的引用包和运行时。差分执行另需[兼容测试配置](../development/DEVELOPMENT.md)。前置为 TASK-013、TASK-020、TASK-040、TASK-042、TASK-045、TASK-046、TASK-047、TASK-048，未验收的前置只允许用独立夹具验证本层。

### 文件与契约

以 TASK-013 的 167 个程序集为输入，按程序集身份、声明类型、成员种类、名称和完整签名核对 52,442 条直接公开声明。[任务统计](../../tests/compat/coverage/tasks.csv)中 49,733 条归其他任务，2,709 条归 TASK-049。原待复核的 3,512 条中，803 条改派至 20 个已有任务，其余归入 [33 个专项](../../tests/compat/coverage/specialties.csv)，未归类 0 条。可按[外层类型](../../tests/compat/coverage/review.csv)查复核结果。

[用例索引](../../tests/compat/coverage/intrinsics.csv)精确匹配 TASK-016 的 28 个重载，另 52,414 条记为 `NOT_RUN`。[受保护清单](../../tests/compat/coverage/protected.json)单列 6 个嵌套类型和 2,160 条成员声明。另列 162 个访问器和公开属性或事件上的 30 个受保护访问器，均不重复计入成员。保留原公开清单及对外 ABI。

### 实施顺序

受保护声明已分配至 24 个任务。早期派生类启动用例只在微软参照执行。上述 TASK-016 的 28 项和这里的启动用例均有独立分母。[本轮预检](../evidence/bcl-signed/preflight-summary.json)记录 30,219 个公开、215 个受保护的托管用例索引。继续按实际宿主结果逐签名核对。再归并接口映射、继承、转发、内部调用和剩余程序集，逐专项补齐真实 DLL 差分。按平台和后端记录执行主体、结果、异常和副作用，从分母反向检查缺失的运行记录。

### 验收与失败

清点回归须拒绝分母、版本或摘要漂移、重复键、错签名和缺失重载。用测试程序集核对嵌套可见性及混合访问器，按程序集和元数据 Token 检查两份清单无重叠。最终验收还须逐项提供行为证据，未分类、跳过、运行主体错配或缺失目标平台结果均阻断验收。

### 复验命令

2026-12-18 Windows x64 作者自检分别从空目录重建和复用本轮 TASK-013 输出，两次均退出 0。公开声明分为 295 组，受保护清单与公开清单无重叠。以下命令可保留明细并执行同一检查。此回归不执行 NovaCLR 行为差分。

```powershell
$work = Join-Path $env:TEMP ("novaclr-coverage-" + [guid]::NewGuid().ToString("N"))
$surface = Join-Path $work "surface"
python -B tools/compat/surface/run.py --out $surface
python -B tools/compat/coverage/assign.py --surface $surface --out "$work/tables"
python -B tools/compat/coverage/protected.py --out "$work/family"
python -B tests/compat/coverage/test_coverage.py --surface $surface
```

### 交付与撤回

不覆盖历史分母，摘要漂移时隔离新清单并重做版本审核。记录实测和未跑项到[验证记录](verification.md)，移交下游之前先复查 TASK-013、TASK-020、TASK-040、TASK-042、TASK-045、TASK-046、TASK-047、TASK-048 的范围。

## TASK-050 C# 14 完整执行与历史语言回归

[REQ-050](../product/PRD.md) · [BR-050](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-050](../development/acceptance.md)

- [ ] 跑通全部语言矩阵，覆盖旧版语言保留行为、编译器生成类型和特性组合
- [ ] 严格模式零拒绝，正反例、优化与调试版、异常和可观察副作用一致

### 目标与边界

现有 17 个入口、改名重排和改值变体，以及 C# 7.3 至 14 的部分历史语言用例已完成 Windows x64 和 Node Wasm32 双端对照。另有[十个组合入口](../../tests/compat/priority/combinations/MixedCases.cs)核对空条件赋值、元组按值返回、扩展属性、委托与跨度。使用同一套 .NET 10 SDK 的语言开关。[早期语言开关](../../tests/compat/language_history/README.txt)增加 C# 1 至 7.2 的 18 份程序集，Windows 双宿主各通过 450 组输入。[主组](../../tests/compat/priority/README.txt)及独立探针增加异步恢复、动态绑定和表达式节点。仍需覆盖通用异步与动态调度、表达式编译及更广泛特性组合。上游未闭合时只接受已核对的输入形状，不得推断整个任务或发布已通过。

### 前置与现场

先运行 `Get-Content tests/compat/language_variants/README.txt` 核对输入和独立对照。按[开发指南](../development/DEVELOPMENT.md)配置 x64 兼容测试并构建，前置任务见[依赖表](TASKS.md)。

### 文件与契约

从 `src/vm/typed/execute.cpp` 和 `tests/compat/language_variants` 开始，按[执行设计](../design/013-compatibility.md)检查计划、调用点和实际输出。对外仍使用现有 [ABI](../contracts/ABI.md)。

### 实施顺序

独立生成参照，核对输入摘要，再由 C11 宿主加载相同 DLL。

### 验收与失败

任一已知拒绝、错误结果、旧名仍能解析或缺少输出均失败。另按 TEST-050 对照[完整验收集](../development/acceptance.md)，保留未覆盖项。

### 复验命令

`ctest --test-dir $b -R "csharp14_|csharp_language_history|csharp_history_checks" --output-on-failure`。确认匹配到目标测试且退出码为零。双端另按[安装复验](../../tests/compat/typed_sdk/README.txt)运行 [language_wasm.py](../../tests/compat/typed_sdk/language_wasm.py)。

### 交付与撤回

把宿主与独立组件的结果分别写入[验证记录](verification.md)。接手时先补更早的语言版本、异步、动态、表达式树及更广泛特性组合。回退相关实现时保留参照和失败输入，同步恢复执行前拒绝。

## TASK-051 完整 IL 与内部调用闭合

按 [TASK-054](054-bcl-audit.md) 的实测阻塞清单补齐共享绑定。逐项复核原生替代，迁回原版路径。确需保留时，提供运行时契约或热点实测依据。

[REQ-051](../product/PRD.md) · [BR-051](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-051](../development/acceptance.md)

- [ ] 补齐未覆盖指令、前缀、尾调用、块操作、运行时支持函数与动态依赖
- [ ] 合法路径按目标执行，未识别指令、未绑定内部调用和无证据捷径数为零

### 目标与边界

当前开发范围为真实框架 IL 编码清点、独立解码探针与执行访问记录。尚缺非标量间接调用、跨帧地址、完整块操作、尾调用和内部调用闭合。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/typed_decode/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `src/vm/typed/decode.cpp` 及[复跑说明](../../tests/compat/typed_decode/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

独立构建 typed_audit，按两份 IL 清单构造探针，再用实际 DLL 核对返回值和访问次数。固定输入后再接入下游。

### 验收与失败

探针越界、执行结果偏离参照或把解码当作执行均失败。完整范围仍按 [TEST-051](../development/acceptance.md) 逐项核验。

### 复验命令

从 `ctest --test-dir $b -R "compat_typed_decode|typed_calli_exec|compat_block_exec|typedref_exec" --output-on-failure` 开始，按上述复跑说明完成独立对照。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施非标量间接调用、跨帧地址、完整块操作、尾调用和内部调用闭合。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-052 宿主与后端一致性

[REQ-052](../product/PRD.md) · [BR-052](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-052](../development/acceptance.md)

- [ ] 通过版本化宿主入口传递多种值、对象、异常与回调，验证解释、AOT 及目标平台限制
- [ ] 安装后独立运行同一应用，Windows x64、Wasm32 按正式实现分别验收，无代跑或隐式回退

### 目标与边界

Windows x64 安装树和解压包分别运行 23 组实时差分。Windows x64 与 Node Wasm32 可在静态解释器上运行相同的 C ABI 消费者、DLL 和参照行。Chrome 与 Edge 各有 5 个进程 CPU 计时输入返回状态 5。尚缺多种宿主值、回调、AOT、浏览器及正式目标的完整一致性。上游任务未闭合时，只使用有独立证据的组件或夹具。

### 前置与现场

先执行 `Get-Content tests/compat/typed_sdk/README.txt` 核对支持范围。按[开发指南](../development/DEVELOPMENT.md)准备 MSVC x64、SDK 10.0.403 及对应补丁的运行库，前置见依赖表。

### 文件与契约

检查 `tests/compat/typed_sdk/extra.py` 及[复跑说明](../../tests/compat/typed_sdk/README.txt)。保持[兼容设计](../design/013-compatibility.md)中的主体区分和公开 ABI 边界。

### 实施顺序

先准备真实 DLL 和参照，随后仅以安装头库编译调用方。跨目标验证使用同一份 DLL，保留 Windows 及 Wasm32 各自的调用方、输入文件和结果摘要。

### 验收与失败

库摘要不一致、失败改写结果、参照变动或调用者编译不通过均失败。完整范围仍按 [TEST-052](../development/acceptance.md) 逐项核验。

### 复验命令

从 `python -B tests/compat/typed_sdk/extra.py --help` 开始，按上述复跑说明完成独立对照。Node 的 Wasm32 验证另用 [wasm.py](../../tests/compat/typed_sdk/wasm.py) 和 [check_pair.py](../../tests/compat/typed_sdk/check_pair.py)。仅检查帮助、成功编译或生成参照均不能计为通过。

### 交付与撤回

在[验证记录](verification.md)中分列组件和应用结果。接手时优先实施多种宿主值、回调、AOT 与 Wasm32 后端一致性。撤回该阶段的入口时保留原始用例与首次失败记录。

## TASK-053 完整兼容发布验收

发布前用同一候选制品重建 [TASK-054](054-bcl-audit.md) 的来源与依赖清单。历史索引不可代替真实路径，保留未知、无依据替代或目标缺证时停止发布。

[REQ-053](../product/PRD.md) · [BR-053](../domain/business-rules.md) · [DESIGN-013](../design/013-compatibility.md) · [TEST-053](../development/acceptance.md)

- [ ] 同补丁版本清单和实现重新锁定，完成上游测试、实际应用、部署、符号、安全、许可、性能和回滚验收
- [ ] 所有声明平台未验项为零，核对差异、实际调用与批准记录，缺证不得宣布兼容或发布

### 目标与边界

先生成同版本的未覆盖成员明细，复核安装解释器的头库一致性、IL 缺口和证据分层。这是发布前的部分检查，不签发兼容结论。

### 前置与现场

执行 `python -B tests/compat/coverage/test_preflight.py`。按[清点说明](../../tools/compat/coverage/README.txt)生成同补丁公开与受保护清单。保留独立安装树和原始运行结果。

### 文件与契约

[预检](../../tools/compat/coverage/preflight.py)使用完整成员键、调用来源、受保护可见性、IL 解码探针和三份安装回放报告。上游接口见[兼容设计](../design/013-compatibility.md)。

### 实施顺序

先复核分母和运行主体，再按归属回填缺失用例。清单闭合后仍需真实应用、各平台和各后端差分、部署与回滚演练、许可及批准记录。

### 验收与失败

输入缺失或错配拒绝生成结果。任何缺失索引都阻断预检。逐项执行 [TEST-053](../development/acceptance.md)，禁止用预检代替发布验收。

### 复验命令

按[预检命令](../../tools/compat/coverage/README.txt)运行 `preflight.py`。同时检查 TASK-024-033.csv 和 by-task/index.csv。退出 3 表示已生成未闭合明细，退出 1 表示输入或执行失败。检查报告中的补丁版本、头库摘要和成员清单摘要。

### 交付与撤回

把结果和未验项写入[验证记录](verification.md)。出现混用版本或运行主体时停止发布，保留原始结果，重建完整清单并重跑。

## TASK-054 BCL 执行来源与共享依赖审计

[REQ-054](../product/PRD.md) · [ADR-0008](../adr/0008-bcl-il.md) · [BR-054](../domain/business-rules.md) · [DESIGN-014](../design/014-bcl-execution.md) · [TEST-054](../development/acceptance.md) · [实施单](054-bcl-audit.md)

- [x] 对账全部声明、实现方法体、原生边界候选与未解析项，分开报告静态和实测路径
- [x] 用真实调用证明原版方法体与原生路径的区别，列明历史缺证与存量替代
- [x] 在普通静态 Int32 子集优先选择可执行的原版方法体，实测跨程序集多层调用，撤销 CoreLib 的八处精确绑定并复验
- [x] 验证跨程序集标量参数与结果、原版抛出辅助方法及异常传播，撤销 Abs、Clamp、CopySign 的 48 个基础标量重载的直接替代路径
- [x] 核实跨映像 Decimal 类型身份、值复制、私有构造、只读数据和异常，撤销 Math 与 Decimal 的五个值类型入口的直接替代
- [x] 按闭合实例去重[静态候选](../evidence/bcl-candidates.md)，复现 List 扩容、数组求和、运行时类型和空参数抛出的实际执行来源及受限场景
- [x] 对 17 个混合声明迁移直接调用，核对 1,420 次执行切换及 105 次需保留的同号分派，复验缺件、位模式、跨库调用和恢复
- [x] 核对四项有符号位转换与符号判断的 6,651 次切换，验证原版进入、保留的反向入口、错误签名和同句柄恢复
- [x] 提供按唯一阻塞依赖归并的影响清单、迁移顺序、拒绝与恢复复验

[复验证据](../evidence/bcl-blockers.md)对应 TEST-054 的来源与影响清单。[16 项验收索引](verification.md)及[第八批执行报告](../evidence/bcl-signed.md)保留 Windows x64 的输入、差分、首错和恢复。完成范围为审计及代表路径迁移，仍未证明全部动态目标、Wasm32 或完整后端兼容。

[初次审计](../evidence/bcl-054.md)保留全量声明账、隔离删减与恢复实验。[第一阶段](../evidence/bcl-phase1.md)撤销三个 VB 绑定，[第二阶段](../evidence/bcl-phase2.md)再撤销八个 CoreLib 绑定。[第三阶段](../evidence/bcl-phase3.md)后，75 个声明已有原版执行证据，其中 16 个在其他调用点仍有原生分派。[Decimal 符号处理](../evidence/bcl-values.md)和[范围限制](../evidence/bcl-scale.md)完成后，原版执行证据覆盖 85 个声明，其中 21 个还有原生调用点。[第七批](../evidence/bcl-mixed.md)移除上述 21 项中的 17 个直接绑定，新增四个有内部执行证据的混合声明。[第八批](../evidence/bcl-signed.md)再撤销这四项的直接入口。当前原版 89 个、原生 19,993 个、交集 4 个、未知 34,524 个。剩余 13,209 个普通托管候选中，10,878 个非泛型候选已展开可确定的直接依赖。继续按真实调用者补齐 2,331 个泛型入口的实参，逐一核验缺失绑定与动态目标。静态可达数不能代替实测阻塞数。
