# TASK-054 BCL 执行来源与共享依赖审计

<!-- NY23 verification -->
2026-12-29  [NY23 开发快照](../evidence/runtime-joint.md)。恢复 20 个隔离工作项，合入 z844 至 z849 的六项修复及后续联编修正。新增用例采用独立微软参照，完整 .NET 10 BCL 和 C# 14 兼容性、版本发布仍未验收。 保留原审计归档及历史限制，未按增量测试改写正式审计统计。
<!-- end NY23 -->

<!-- NY22 verification -->
2026-12-29  [NY22 集成及 NY21 扩大复验](../evidence/runtime-joint.md)。在旧基线的 22 个失败入口之外，NY21 新增 20 个混合 JSON 写入和 2 个异步取消入口回归。NY22 隔离组合复跑这 22 项，普通与跟踪宿主分别通过 110 行。TASK-024 至 TASK-053 仍为 ACTIVE，未通过全量兼容及发布验收。 不按本次差分结果调整正式 IL 审计计数。
<!-- end NY22 -->

<!-- NY21 verification -->
2026-12-29 · [NY21 联编复验](../evidence/runtime-joint.md)覆盖 31 个增量，Windows x64 原定 CTest 30/30 通过，扩展合计 41/42，历史归档检查 compat_priority_index 失败。双宿主冒烟 46 个入口和 230 个输入，以及 x64、Wasm32 浮点 AOT 图通过。TASK-024 至 TASK-053 保持 ACTIVE，发布预检未通过。 本批为组合回归，不累加正式清单中的方法声明或原版命中数。
<!-- end NY21 -->

2026-12-28 · [第 40 至 48 批与 NY6](../evidence/runtime-joint.md)分别保留顺序声明归属与联合开发结果。第 48 批的正式采集使用 Y48r。411 个仅见原版，23 个混合。跨批调用增量和孤立样本不得重复计入。

2026-12-28 · [第 27 至 39 批和 NY2](../evidence/runtime-joint.md)分别保留顺序迁移与联合对照。七份探针报告使用同批宿主重新采集，历史第八批的输入单独保留，主组调用点表未变。直接索引、物理方法和执行来源按各自证据计数。

2026-12-27 · [第二十二批](../evidence/bcl-int-magnitude/README.txt)迁移八个整数声明，[第二十三批](../evidence/bcl-magnitude/README.txt)迁移十二个浮点声明。[第二十四批](../evidence/bcl-readonly-remaining/README.txt)迁移剩余七种只读索引器实例。[第二十五批](../evidence/bcl-whitespace/README.txt)和[第二十六批](../evidence/bcl-decimal-sign/README.txt)迁移一个字符入口与十个十进制入口。原始表、跨度更正和其他内部子调用另列，参见[联合构建](../evidence/runtime-joint.md)。

2026-12-27 · [第二十批](../evidence/bcl-bit-operations/README.txt)迁移 BitOperations 的四项旋转重载，两项从混合转为纯原版。[第二十一批](../evidence/bcl-number/README.txt)将四个浮点数值极值入口迁至原版。两轮合计新增 6 个曾实际进入原版的声明。最新总计仅原版 196、混合 4、仅原生 19,881、未知 34,521。联合 K1 的双宿主原始记录和第二十一批相同。

2026-12-27 · [第十九批](../evidence/bcl-readonly/README.txt)逐条核对 3,775 次只读跨度变化。get_Length 改为仅原版，get_Item 尚有 225 次其他处理。仅原版 188、混合 6、仅原生 19,887、未知 34,521。另有[九项依赖对照](../evidence/runtime-joint.md)证明公开 Sum 和 List.Add 的特定执行路径，保留不同输入与依赖集合的边界。

2026-12-27 · [第十七批](../evidence/bcl-rotate/README.txt)迁移七种整数类型的左右旋转，新增 BitOperations 子调用的真实执行记录。[第十八批](../evidence/bcl-extrema/README.txt)迁移 Single、Double 的 MaxNative 和 MinNative。两批沿用固定主组和相同的三份框架实现依赖。后者账本仅原版 187、混合 6、仅原生 19,888、未知 34,521，共 54,602。与全量 BCL 可执行范围和发布验收分开计算。

2026-12-27 · [第十五批](../evidence/bcl-product/README.txt)把 Int32 和 UInt32 的 BigMul 包装方法迁至原版 IL。[第十六批](../evidence/bcl-char-compare/README.txt)继续迁移 Char.CompareTo(Char) 和 Char.Equals(Char)。同一主组每批两台宿主各 35,570 行。公开及受保护声明共 54,602 项，其中仅原版 167、混合 4、仅原生 19,908、来源未知 34,523。此口径只计固定优先集实际观察到的来源，后续应用须独立审计。

2026-12-27 · 第十四批[复验入口](../evidence/bcl-signed-bigmul/README.txt)和[变化表](../evidence/bcl-signed-bigmul/changes.csv)记录 Math.BigMul 有符号重载。来自 Int32 的同名、同参方法仍在旧处理器。按程序集、声明方、签名和实际调用点识别，不得只按处理编号匹配。公开 Sum 的轨迹仍在原生分派，见[隔离复验与公开差异](../evidence/runtime-2431.md)。

兼容性阶段，由兼容工具和运行时维护者共同交付。状态见[任务表](TASKS.md)。[REQ-054](../product/PRD.md) · [ADR-0008](../adr/0008-bcl-il.md) · [BR-054](../domain/business-rules.md) · [DESIGN-014](../design/014-bcl-execution.md) · [TEST-054](../development/acceptance.md)

## 目标与边界

对 .NET 10.0.14 的全量公开及受保护声明建立路径台账。先以 Windows x64 复核存量，分别列明已有证据、需重跑和未知。交付可重建的来源统计、共享阻塞清单和首批迁移用例。该任务负责审计和代表路径取证，具体能力补齐归原模块，Wasm32 和完整后端验收归 TASK-052。不更改 ABI，不以审计代替完整发布验收。

## 前置与现场

只整理归档时从仓库根运行 `python -B tools/compat/bcl_audit/baseline.py --by-task`。仅需 Python 3.11+，按任务对账存量索引和缺项。退出 0 表示归档一致，1 表示缺件、摘要或计数异常。它不会生成执行来源、替换原始证据或授予发布资格。复验该入口用 `python -B tests/compat/bcl_audit/test_baseline.py`。

从完整工作区根目录按[环境说明](../development/DEVELOPMENT.md)准备 Windows x64、Python 3.11+、.NET SDK 10.0.403、10.0.14 引用包与实现包。先执行

```powershell
python -B tests/compat/il/verify.py --patch 10.0.14
```

应退出 0 并通过 [TASK-020 清点](../../tools/compat/il/README.txt)与已存报告的比较。随后按复验命令检查 TASK-013 声明归属。两者均为离线检查。缺包按指定补丁安装或按说明指定来源，禁止换补丁凑数。实际取证另需 MSVC x64、[宿主复跑输入](../../tests/compat/typed_sdk/README.txt)和对应批次构建，缺失时先完成静态分析并列出缺件。

## 文件与契约

先读 [tests 指令](../../tests/AGENTS.md)、[src 指令](../../src/AGENTS.md)及受影响子目录指令。复用 [声明扫描](../../tools/compat/surface/Program.cs)、[IL 清点](../../tools/compat/il/Inventory.cs)、[预检](../../tools/compat/coverage/preflight.py)和[存量对账](../../tools/compat/bcl_audit/baseline.py)。在 tools/compat/bcl_audit 和 tests/compat/bcl_audit 下扩展逐方法审计及回归。运行时维护者从 [计划构建](../../src/vm/typed/plan.cpp)、[执行](../../src/vm/typed/execute.cpp)和[查询实现](../../src/vm/linq/query.cpp)核对真实调用。只采集内部诊断，离线工具负责关联和汇总。按 DESIGN-014 第 6 节定义证据，新增持久格式时先补版本、Schema、样例与迁移测试。保留原历史报告和预检退出码。

## 实施顺序

1. 先写反例。给同一声明两份返回值相同的记录，一份只有用例索引，一份有 C++ 查询命中。断言原版方法体命中数为零。现有索引不能回答这个问题。
2. 用锁定输入连接声明、转发、实现与调用点。输出带 IL、无体、访问器、字段和未解析项，按模块和闭合实例处理循环。单独列出四类原生边界、已有替代和缺失绑定。
3. 先在独立宿主取得一条可追溯的原版 BCL 方法体和一条实际原生路径。以 `List<int>.Add(int)` 扩容、`Enumerable.Sum(IEnumerable<int>)` 传入整数数组和 `Object.GetType()` 为候选，保留失败及未命中。候选被阻塞时按首错交回所属任务，不得用预期路径填数。
4. 合并同批逐项记录，为每个缺失绑定列去重入口、实测首错、潜在影响、首个用例和归属。按实测影响排序，分别交接给 TASK-024～048。先补共享能力，再逐批验证替代路径是否可撤。

## 闭合实例复核

保持 v1 清单原样。对调用点补读类型与方法实参，按模块、MethodDef、类型实参及方法实参组成实例键。先用同定义不同实参、重复边、循环、未替换参数、虚调用和静态接口调用作为反例。只沿可确定的 call 和 newobj 展开。接口、虚调用、间接调用、无法解析的引用与超出预算的路径必须单列。先重建 List&lt;int&gt;.Add 与 Enumerable.Sum 的直接依赖，核对调用位置和原始签名，再给出全量调用点的补充诊断。这些结果不改变 v1 的静态统计或实测来源。

## 迁移第一阶段

按 ADR-0008 推进 TASK-024、025、026、049、051。先用冻结的 Priority.dll、Widthint 五组输入和六个装载首错复现。保持现有 ABI，由宿主在同一上下文通过 novaclr_load 显式提供依赖，不搜索磁盘。只接入可验证的公开静态 Int32 叶方法，完整匹配程序集身份、类型、名称和签名。计划在执行前验证目标，执行时共享深度和步数预算。不支持的初始化、缺件、重复身份或签名冲突必须拒绝，不能转入旧替代或重放已执行代码。

装载器分别验证 PTR 后的 TypedReference 与 UnsafeAccessor 特性元数据。允许合法声明留在映像内，尚未实现的访问器禁止执行。普通缺体、错误构造函数或损坏的特性数据仍拒绝。只在原业务调用者实际执行官方方法体、与参照一致后撤销三个 Int32 绑定。冻结旧证据并为新路径单独记录结果。

## 迁移第二阶段

按 [DESIGN-014](../design/014-bcl-execution.md) 第 6.3 节接通两种调用者。先构建未删除绑定的基线，检查同一调用点能否观测到实际进入原版方法。用独立编译的多程序集链验证跨模块同号 Token、缺件、歧义、初始化、签名错配、深度和指令预算。显式提供同一批 System.Runtime 与 System.Private.CoreLib，验证 Math 和 Int32 的 Sign、Min、Max 六个 Int32 重载。实际采集还命中 Array.MaxLength 和 Convert.ToInt32(Int32)，同批验证并撤销普通绑定。指针尺寸与字符串偏移按目标布局交给 VM。确认解释路径后移除对应 C++ 绑定及实现，保留其他位宽和异常分支。重跑纯 C 宿主、带类型验证器、整数差分及审计，单独留存证据。第一阶段的 Visual Basic 调用和历史回放必须继续通过。

## 第三阶段实施顺序

先执行 `python -B tests/compat/il/verify.py --patch 10.0.14`，锁定同补丁调用者与实现映像。按[类型化调用设计](../design/014-bcl-execution.md)核验不同宽度、跨模块捕获与重抛，再按实际声明迁移 Abs、Clamp、CopySign。先用仍有旧绑定的构建证明原版优先，再移除相应绑定和专用执行体。相同输入复跑，分别核对正常返回、真实抛出位置、缺件拒绝、重复调用和副作用。保留上一阶段的原始快照。

本批按 48 个普通静态基础标量重载验收。运行[专项入口](../../tests/compat/bcl_audit/phase3.py)时必须使用新目录，核对原版方法、运行时服务、闭合实例、返回与异常退出。使用同一台机器的默认 1 MiB 本机栈检查 64 层调用及 65 层拒绝。按[图规模](../../tests/compat/bcl_audit/graph_limits.py)和[计划总预算](../../tests/compat/bcl_audit/scalar_limits.cpp)分开核对拒绝位置。反例覆盖错误实现标志、关联错位、输入之间调换调用树、错误父子关系及调用图被替换。完成后对照[基础标量审计](../evidence/bcl-phase3/summary.json)和[上批审计](../evidence/bcl-phase2/summary.json)。同一个声明可以在不同调用点走不同路径，按声明去重并保留重叠统计。

### 第三阶段的值类型验收

先复核[按值调用](../evidence/bcl-values.md)和 [Clamp 的完整调用链](../evidence/bcl-scale.md)。从仓库根目录按报告构建同一配置的两个宿主和五个检查程序，然后运行 `python -B tests/compat/bcl_audit/value_cases.py --hosts $p --runtime $fx --out "$b/values"`。目标目录必须尚不存在，退出 0 后再对照本批主组的 [85 个原版执行声明](../evidence/bcl-scale/summary.json)。

验收各签名两端、四字位模式、构造器独立性、只读静态数据、不同缩放位数、软件乘法、真实抛出位置、跨库处理与恢复。同名应用库分别核对完整身份和加载顺序。缺少实现库、类型身份错误、计划被替换、伪造返回或服务以及摘要不一致均须失败。普通宿主和审计宿主的观测结果一致。失败只留在新的工作目录，旧报告和输入保留。

### 按实际调用方区分静态和动态证据

从[四个代表调用](../evidence/bcl-candidates.md)起步，用 `python -B tests/compat/bcl_audit/test_potential.py` 检查静态归并和负例。再按页面命令分别采集 `List<int>.Add`、Enumerable.Sum、Object.GetType、ArgumentNullException.ThrowIfNull。对照完整身份、IL 位置、真实事件、异常、副作用和恢复。先记录调用方实测的第一处阻塞，再向所属任务交接。静态图未展开的位置和未复现的边保留未知。不得将可达声明数当作受阻声明数。

### 混合声明的直接调用

[第七批报告](../evidence/bcl-mixed.md)给出完整构建与执行命令。在已有普通与审计宿主和签名验证程序时，从仓库根执行 `python -B tests/compat/bcl_audit/mixed_roots.py --hosts $p --runtime $fx --out "$b/mixed"`，预期退出 0。另用[两批差异核验](../../tests/compat/bcl_audit/test_mixed_delta.py)对照原始记录，缺失来源、改写分支、删除合法别名或换错批次均须拒绝。

### 有符号位转换与同名对照

按[第八批命令](../evidence/bcl-signed.md)构建普通和审计宿主。先执行 `python -B tests/compat/bcl_audit/test_float_bits.py`，再核验原版直接调用、错误签名、逆序装载和缺件首错。用 `test_signed_delta.py` 对照第七批原始捕获。除四项直接调用外，任何其他分派偏移、反向位转换被移除、同值操作替换或原有托管事件丢失都必须拒绝。

从[共享阻塞清单](../evidence/bcl-blockers.md)按实测的不同声明和调用点分配后续工作。对缺少动态实参、仅有静态路径、缺少指定平台记录的项保留未知。验证新版本时须对同批同目标的输入独立采证。

## 验收与失败

执行 TEST-054 全部断言。全量对账允许显式未知，代表路径的真实取证不能省略。输入错配、伪造来源和汇总不平应使审计失败，指明首错并保持上批有效输出。工具中断后可从同一输入重建，报告排序和去重结果稳定。未知项继续阻断最终兼容。

## 复验命令

当前从根目录依次运行前置命令和下列检查，每条均须退出 0。

```powershell
python -B tests/compat/coverage/test_coverage.py
python scripts/check_docs.py
```

第一条验证归属表和负例，第二条验证文档结构。按[第八批报告](../evidence/bcl-signed.md)构建主组、审计与预算测试宿主，原始标量路径见[第三阶段报告](../evidence/bcl-phase3.md)，使用 [verify.py](../../tests/compat/bcl_audit/verify.py) 的 --hosts 采集或 --replay 回放。第一阶段的三个 VB 绑定已移除，[ablate.py](../../tests/compat/bcl_audit/ablate.py) 在当前源码中会改跑 [migration.py](../../tests/compat/bcl_audit/migration.py)，原隔离移除实验见[冻结审计](../evidence/bcl-054.md)。成功退出 0，漏证或误判退出非零。原始记录留在本次工作目录，禁止复用已存在的输出目录。

## 交付与撤回

在[验证记录](verification.md)链接冻结输入、清单、调用证据、去重统计、未测项和恢复实验，按作者自检、隔离复跑、独立接手注明来源。失败时隔离新报告，撤回本批采集改动，保留失败用例与上批证据。下一位从首个共享阻塞的最小复现开始，比对迁移前后原版路径、异常和副作用，更新[交接](HANDOFF.md)。
