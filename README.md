# NovaCLR

**单内核重构**　[六项技术选型](docs/architecture/ARCHITECTURE.md)和[实施基线](docs/adr/0020-kernel-baseline.md)已写入仓库。可从[锁定包取证](docs/evidence/kernel-contracts.md)和[联合验收](docs/development/kernel-validation.md)核对依据。首个开发单元为 [R0 独立宿主](docs/design/025-kernel-host.md)。见[任务表](docs/tasks/TASKS.md)与[逐步实施](docs/tasks/055-single-kernel.md)。下列历史能力不计入新内核验收。

**当前先闭合默认 R5**　[首拒复核与两套运行时的取舍](docs/research/r5-cli.md) · [通用能力的实施顺序](docs/tasks/077-r5-closure.md) · [已有开发包的实测范围](docs/evidence/kernel-r8.md)。完整 .NET 10 兼容和正式发布仍待验收。

面向游戏和其他原生宿主的独立、可嵌入式 .NET 运行时项目。只走 **.NET 10 BCL / C# 14** 技术路线。以微软 .NET 10 为行为参照，以 LeanCLR 为工程对照。NovaEngine 通过 SDK 独立接入。Git 分支按开发需要管理。

**Windows x64 与 Wasm32 开发包**　单内核静态库只公开 `ncr_query`。[版本化函数表](docs/contracts/ABI.md)保留旧前缀（R0 至 R9）。Windows x64 可装载标准 DLL 与已认证的框架实现，按精确签名调用[标量与多值入口](docs/contracts/host-values.md)，选择[静态 AOT](docs/design/028-static-aot.md)、[所有者推进的定时器](docs/design/029-cooperative-gc.md)，或通过已采纳的 R9 `seal_profile`（[ADR-0032](docs/adr/0032-finalization.md) Option C）显式启用受控生命周期与宿主注入事件追踪（R0 至 R8 默认宿主维持封闭）；Wasm32 提供独立静态库开发包验证（支持标量、静态 AOT 与对象布局，对 R7 定时器与 R9 `seal_profile` 返回 `NCR_UNSUPPORTED`）。每种组合分别验收。当前证据入口是[任务交接](docs/tasks/HANDOFF.md)。完整 BCL、C# 14、正式 Wasm32 框架和发布仍待验收。

NovaCLR 自研代码、文档和示例采用 [MIT 许可证](LICENSE)。分发副本或实质性部分时请保留版权和许可声明。外部依赖及单独取得的工具、运行库遵循各自的许可，见[第三方说明](THIRD_PARTY_NOTICES.txt)。

[已采纳的研发路线](docs/adr/README.md)采用 C++17、CMake 和版本化 C 接口，以共享寄存器 IR 支撑解释执行与选择性 AOT。精确 GC 从非移动全量回收起步。方法身份从 P1 分离，P4 验证启动时差分混合执行（DHE）。这些均为研发目标，默认启用取决于各目标的独立验收。

## 从这里开始

NovaCLR 的长期文档验收标准是**脱离聊天历史仍然可以独立开发**。写实施单、做审查或移交工作时，按[文档质量验收标准](docs/development/documentation-quality.md)检查接手者能否只凭仓库和任务号完成工作。

| 目的 | 入口 |
| --- | --- |
| AI 接手或继续上次开发 | [AGENTS.md](AGENTS.md) · [当前任务](docs/tasks/TASKS.md) · [交接](docs/tasks/HANDOFF.md) |
| 了解目标与范围 | [产品需求](docs/product/PRD.md) · [研发路线](docs/product/ROADMAP.md) · [兼容目标](docs/product/compatibility.md) |
| 设计与实现 | [系统架构](docs/architecture/ARCHITECTURE.md) · [宿主 C ABI](docs/contracts/ABI.md) · [开发指南](docs/development/DEVELOPMENT.md) · [编码规范](docs/development/coding-style.md) |
| 跑性能基准 | [操作手册](docs/development/benchmark-suite.md) · [负载清单](docs/development/benchmark-cases.md) · [微软参考组实测](docs/evidence/benchmark-20261217/report.md) |
| 评估 AOT 差分复用 | [八项目调研](docs/research/dhe-review.md) · [独立实验](docs/research/dhe-experiments.md) · [方法契约](docs/contracts/method-routing.md) · [阶段设计](docs/design/012-dhe.md) |
| 跟踪完整 .NET 10 与 C# 14 缺口 | [兼容性设计](docs/design/013-compatibility.md) · [任务与依赖](docs/tasks/TASKS.md) · [实测记录](docs/tasks/verification.md) |
| 找某项约束、证据或历史调研 | [完整文档目录](docs/README.md) · [追踪矩阵](docs/tasks/TRACEABILITY.md) · [变更记录](CHANGELOG.md) |

## 本地复核

在仓库根目录执行。基础检查只需 Python 3.11。完整检查另需 .NET 10 SDK、MSVC 或 GCC/G++ 及两项 Python 依赖，安装方式见[环境指南](docs/development/DEVELOPMENT.md)。

```powershell
python scripts/check_docs.py
# 以下在 x64 MSVC Developer PowerShell 中执行
python scripts/check_docs.py --all --toolchain msvc
python -B tests/kernel/verify_install.py --toolchain msvc
```

第一条检查链接、目录、编号和追踪关系。第二条还会回放基准归档、校验数据契约、编译检查 C/C++ 声明、执行微软 .NET 参考样例和引擎协议向量。第三条用 CMake 与 Ninja 分别构建 Debug、Release 并测试安装产物。范围见[测试规范](docs/development/TESTING.md)。

## 项目边界

只适配 .NET 10 基础类库，不实现 Mono 或其他 BCL 的切换与回退。执行器、AOT、GC 和线程在同一内核中逐步演进。对标项目的不同分支仅用于[外部研究](docs/research/leanclr.md)。[NovaEngine 适配器](docs/integrations/novaengine.md)与[游戏验收](docs/integrations/novaengine-validation.md)独立维护，游戏状态、帧预算及恢复策略由宿主拥有。

## 重构前的历史资料

以下记录只对应各自修订。当前根构建不接受这些目标、测试开关或接口。复查旧实验要使用对应修订的完整源树。

**历史 Windows x64 静态库曾支持独立 C11 宿主按完整签名调用标量方法。** [八个基础 ABI 入口](docs/contracts/ABI.md)覆盖版本、上下文、内存加载、解析、单次与批量 i32 调用、诊断和关闭。自研 PE/CLI 加载器和寄存器解释器执行标准 DLL 中的 `Probe.Clamp` 得到 `0、4、10`，`ViaExtension(12)` 得到 `10`。执行这两项无需启动其他 CLR。

Windows x64 的同模块解释路径还可在方法内部使用受限实例、非泛型接口及默认实现、静态引用、数值结构体、基本类型装拆箱、宽数值运算、托管静态间接调用、帧内字节块、一维 Int32 数组及部分 LINQ 方法、Span 切片、虚方法委托、序数字符串操作和带过滤器的异常处理。公开参数及返回仍为 i32。[C# 14 严格矩阵](tests/compat/language_host/strict.json)的 17 个入口与[语义变体](tests/compat/language_variants/strict.json)的 136 次调用均已对照。完整语言和框架兼容仍在开发，参见[对应修订的边界](docs/design/013-compatibility.md)。

Windows x64 开发包可另选 [BCL 和 AOT 扩展](docs/tasks/010-sdk.md)。Wasm32 使用独立锁定的 .NET 10 NativeAOT 实验类库，验证范围见 [TASK-008](docs/tasks/008-aot.md)。Span、GC、线程和启动差分仍有独立内部入口。支持的操作和未覆盖项见[任务表](docs/tasks/TASKS.md)和[验证记录](docs/tasks/verification.md)。SDK 尚未发布。

[第一阶段](docs/evidence/bcl-phase1.md)已撤销三个 VB 的 Int32 绑定。[第二阶段](docs/evidence/bcl-phase2.md)在 Windows x64 打通多层静态 Int32 调用，八个 CoreLib 成员已迁回原版方法体。[第三阶段](docs/evidence/bcl-phase3.md)打通基础标量跨程序集异常传播，48 个 Abs、Clamp、CopySign 重载的普通静态调用执行微软原版 IL。后续又覆盖 [5 个 Decimal 重载](docs/evidence/bcl-scale.md)、[17 个浮点及宽乘法签名](docs/evidence/bcl-mixed.md)和 [4 个符号位及位转换签名](docs/evidence/bcl-signed.md)。宿主通过 novaclr_load 显式提供依赖，涉及类型转发时须在同一上下文加载 System.Runtime.dll 和 System.Private.CoreLib.dll。VB 入口另需 Microsoft.VisualBasic.Core.dll。缺件时已撤销的直接绑定不会回退。完整兼容性仍按[任务表](docs/tasks/TASKS.md)验收。

扩展 .NET 10 BCL 时先读[原版 IL 执行决策](docs/adr/0008-bcl-il.md)、[最新执行路径](docs/evidence/bcl-signed.md)与[共享阻塞](docs/evidence/bcl-blockers.md)。首批移除实验见[冻结审计](docs/evidence/bcl-054.md)。在仓库根运行 `python -B tools/compat/bcl_audit/baseline.py --by-task` 可离线核对现有声明索引与缺项。该命令不启动 VM，实际取证步骤见[审计实施单](docs/tasks/054-bcl-audit.md)。

第一次打开仓库，先看[接手指南](docs/development/START_HERE.md)，再从[任务表](docs/tasks/TASKS.md)选择已就绪的工作。从[上下文](docs/tasks/002-context.md)、[加载器](docs/tasks/003-loader.md)到[解释执行](docs/tasks/004-interpreter.md)复验主路径。无需历史聊天记录。
