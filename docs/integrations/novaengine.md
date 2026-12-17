# NovaEngine 接入提案

[返回 NovaCLR](../../README.md) · [独立运行时接口](../architecture/ARCHITECTURE.md) · [引擎验收](novaengine-validation.md)

此处只定义候选宿主的适配方案。NovaCLR 可脱离本目录和引擎完成开发与发布。真正接入时，适配器与脚本包由引擎项目维护，显式锁定一个 NovaCLR SDK 版本。现有脚本后端继续可用。

## 1. 适配器职责

`IScriptHost2D` 的实现拥有运行时上下文、已解析入口、字段模式和最后成功的字段集。加载包时先核对内容哈希、SDK ABI、目标位宽、运行时能力与字段版本。编译 C# 规则时使用与该 SDK 匹配的引用程序集。包内程序集由适配器读取，传给 `novaclr_load`，解析后缓存入口。任一步失败都不得替换活动版本。

## 2. 单步调用

```text
固定步输入 + 旧字段 → 适配器编码 → novaclr_invoke（未来缓冲区变体） → 业务包装方法
                  ← 候选输出与字段 ← 校验完成后提交或回滚
```

首版先在独立测试壳用标量方法验证逻辑。完整规则包需要运行时支持有界字节缓冲与托管绑定后再接入。`step`、计分、关卡及热重载均归适配器所有。运行时不解析这些字段。

## 3. 引擎适配器私有协议 v1

下列 `nova_rules_*` 为适配器示例符号，不能加入 NovaCLR SDK 的导出表。示例 C 接口使用 `stdint.h`，异常不穿越边界，借用指针只在当前调用内有效。句柄使用带代次的非零整数。

```c
uint32_t nova_rules_abi_version(void);
int32_t nova_rules_create(const uint8_t* package, uint32_t size, uint64_t* context);
int32_t nova_rules_step(uint64_t context, const uint8_t* input, uint32_t input_size,
                  uint8_t* output, uint32_t capacity, uint32_t* written);
int32_t nova_rules_diagnostic(uint8_t* utf8, uint32_t capacity, uint32_t* written);
int32_t nova_rules_destroy(uint64_t context);
```

`create` 校验清单和长度后持有自身需要的副本，调用方可释放传入包。`step` 禁止重入、缓冲区重叠和跨线程调用。返回 0 成功，1 版本错误，2 无效句柄，3 数据或容量错误，4 脚本异常，5 资源不足，6 不支持，7 线程或重入错误。失败时合法的 `written` 指向 0，丢弃输出。`diagnostic` 取所有者线程最近一次失败的有界 UTF-8 副本，包含模块、版本、tick、方法、偏移和错误码。`destroy` 仅释放本上下文拥有的资源，禁止隐式关闭进程级运行时。

**字节布局提案**　偏移单位为字节，小端，显式编码，禁止 memcpy 宿主结构体。状态仅在宿主适配层持久化。输入与输出分别携带完整字段集，首版无需额外跨界快照 API。

| 数据 | 偏移和类型 | 约束 |
| --- | --- | --- |
| 输入头 32 B | 0 版本 u32，4 字段数 u32，8 tick u64，16/20 移动量 f32，24 按键 u32，28 关卡 u32 | 按键低四位依次跳跃、主键、副键、UI。其余置零。移动量有限，负零归一 |
| 输出头 96 B | 0 版本 u32，4 字段数 u32，8/12 得分与进度增量 i32，16 速度倍率 f32，20 标志 u32，24 文本长度 u32，28 保留 u32，32 文本 64 B | 标志低两位依次切关、状态更新。倍率有限且正。文本最多 63 B、合法 UTF-8、无内嵌零，剩余补零。保留位为零 |
| 两端各自尾部 | 每项 16 B，字段 ID u64 + 值 i64 | ID 非零、严格递增、无重复、与清单一致。NovaEngine 样例最多 16 项，输入最多 288 B，输出最多 352 B |

头内版本为 ABI 版本。业务 `scriptVersion` 来自适配层当前成功加载的模块代次，脚本不可伪造。解码先限制字段数再算总长度，要求实际长度精确匹配。状态更新标志为零时文本为空。跨边界的字符串、数组、异常及托管对象均无悬挂借用。高频路径每固定步调用一次，事件再多也只交给批处理。若未来需要实体数组，增加经协商的新协议版本并单独测量。

## 4. NovaEngine 候选接入

本地依据为相邻工作区 `C:\AA\tools\GameEngine` 的只读快照。下表路径相对该目录。此接入方案遵守 `docs/adr/0021-drop-native-windows.md` 与 `docs/adr/0012-stl-boundary.md`。Web 双浏览器环境分别验收，Android Native 只作开发验证。自有桥接使用 Foundation，第三方内部实现与公有头隔离。

| 已核对位置 | 对接方式 |
| --- | --- |
| `engine/runtime_2d/runtime2d_types.hpp` 的 `IScriptHost2D`、`ScriptFieldKV`、`ScriptTickInput/Output` | 新建独立适配器实现同一接口，用 `uint64_t/int64_t` 字段。`engine/scripting/scripting.hpp` 的 `IScriptLanguage` 和 Int32 字段属于另一条调用链 |
| `engine/runtime_2d/runtime_app.cpp` 的驱动选择与初始化，约 4653、5149 行 | 适配器先通过自有 `LoadPackage` 激活模块，`CurrentVersion()>0`。设置 `scriptHost`、`ScriptDriven`、`ExplicitRequired`，保持 `dasScriptSource` 为空、`simulation == nullptr`，宿主持有适配器直到 `Shutdown()` 完成。验证显式模式无静默回退 |
| `engine/runtime_2d/script_bridge_das.cpp` 的 `DasScriptHost2D::Step` | 对照现有候选字段、候选输出、异常诊断和容量保护。预编译版本的 `LoadSource/TryReload` 对文本明确报不支持，包切换单独实现 |
| `runtime_app.cpp` 约 3871、3698 行 | `Step` 成功后还有 `ExportState` 和模拟。若之后失败，运行时调用 `ImportState` 恢复备份。恢复失败进入世界隔离。适配器必须保存完整可恢复状态 |

**事务边界**　开始固定步前导出旧字段。脚本只写临时区，异常、输出越界或模式错误时保留原字段和默认输出。成功后适配器暂存新字段供 `ExportState` 读取。世界提交前不发送不可撤销事件。后续阶段失败则导回旧字段，重试使用同一输入。`Reset` 原子恢复声明的默认值，`ImportState` 先全量校验再替换。禁止可变静态字段、后台任务或隐藏的随机源跨步保存玩法状态，否则字段备份无法恢复全部行为。

## 5. 回收、调度与热重载

| 所有者 | 允许保存 | 生命周期与验证 |
| --- | --- | --- |
| 宿主帧或任务分配器 | 无托管引用的临时字节、数值数组 | 最后一个消费者完成后重置。任务跨帧时由任务拥有，不能随帧释放 |
| 世界和场景 | 资源 ID、带代次实体句柄、规则字段 | 卸载先停调度并等待任务完成，再撤销句柄。旧代次访问必须失败 |
| 运行时 | 对象、数组、字符串、异常、元数据 | 使用该运行时的 GC 与根机制。池中清除引用、限制容量，分别测分配率和存活集 |
| 运行时内部（独立验收） | 第一版纯标量，随后引入精确根 | 每个分配、调用、回边安全点可定位活引用。先实现非移动、暂停式标记清扫和强制回收测试，再评估写屏障与增量切片 |

验证 NovaCLR 实际构建和运行时 GC 模式，禁用回收的成绩不得作为稳态验收。内存增长可能来自元数据、原生池、Wasm 线性内存扩容或 JS 持有，分别记录。引擎 Job 只接收独立数值块，主线程按确定顺序合并。首轮 Web 单线程。引入 pthread 前验证 [SharedArrayBuffer、COOP 与 COEP](https://emscripten.org/docs/porting/pthreads.html) 以及部署环境。

**版本切换**　先做随包替换与完整重启。开发期需要在线切换时，在固定步之间停止新调用，等活动调用和任务清零，导出旧字段。在隔离候选中按稳定 ID 迁移，同类型保留值，新增字段用默认值，删字段保留禁用 ID，类型冲突拒绝。自检通过才交换活动指针和版本，失败继续旧版。若后端无法隔离候选或释放旧程序集，保持重启方案。NativeAOT 固定库不卸载。记录百次切换的残留根、元数据和峰值，超过预算就停止在线切换。远程代码分发另行评审。

下一步按 [引擎验收规程](novaengine-validation.md) 验证纯规则、适配器和真实帧三层结果。
