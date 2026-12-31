# DESIGN-029 协作暂停、完整根与独占增量标记

[REQ-073](../product/PRD.md) · [ADR-0025](../adr/0025-cooperative-gc.md) · [BR-073](../domain/business-rules.md) · [TASK-073](../tasks/TASKS.md) · [TEST-073](../development/acceptance.md) · [R7 实施顺序](../tasks/055-single-kernel.md)

## 1. 需求背景

假设挂起的方法等待一次原生定时器投递。任务取消后，所有者可以先消费取消通知。此时平台可能还有一个已进入回调桥的工作线程。若用任务结束作为释放条件，线程稍后返回时会访问已撤销的根或已释放的缓冲。若用指令计数强制终止平台等待，仍然无法证明外部线程已经停止访问。

## 2. 目标

让每个允许回收的位置都能还原完整根。让执行者、阻塞者和清理者的相互排斥可观测。对取消、超时、扫描和关闭的交错，能判断谁还能继续，谁必须等待。对同一对象图，能逐个比较增量与全量保活的对象身份。

## 3. 非目标

Windows x64 只向宿主开放单所有者、单请求的定时器协作路径。Wasm32 仅验证明确拒绝与同步恢复。未开放通用托管线程、Task 调度和执行上下文流动、P/Invoke、反向托管回调、多执行者并行访问托管堆、分代升格、并发标记或移动。没有把协作驱动内的显式 GC 改成增量。没有承诺整个暂停或平台调用的时限。Wasm32 签名回调和其他目标必须独立取证。

## 4. 当前基础

[帧与根提案](018-frame-roots.md)说明哪些位置需要证明。[托管访问提案](023-managed-memory.md)区分写入、同步和保活。[宿主生命周期提案](024-host-lifecycle.md)给出停止接收、继续清理和最终关闭的判据。这里按[既有源码研究](../research/runtime-core.md)和 [ADR-0025](../adr/0025-cooperative-gc.md) 只采用下述子集。前序 [ADR-0024](../adr/0024-static-aot.md) 中后端资格仍需按具体代码和根图判断。

## 5. 总体设计

| 组件 | 所有权与职责 |
| --- | --- |
| [CooperativeDriver](../../src/runtime/cooperative_driver.cpp) | 创建线程拥有推进权。每个作业借用同一静态状态下的已准备程序，保留独立的续体根租用。配置托管服务时只接受同一堆的根 |
| [ExecutionGate](../../src/threading/execution_gate.cpp) | 管理固定容量的参与者槽、暂停代次、执行权和互斥访问。根批次只借用地址与数量，发布者保持内容和存储稳定 |
| [CompletionQueue](../../src/threading/completion_queue.cpp) | 记录请求、预算、首次故障、完成或取消结果、生产者访问数和释放动作。外部工作线程只投递原生值 |
| [CallbackRegistry](../../src/threading/callback_registry.cpp) 与 [TimerProducer](../../src/threading/timer_producer.cpp) | 校验上下文、槽和序号，记录平台登记、桥内计数和撤销进度。生产者根与续体根分开登记 |
| [ManagedHeap](../../src/vm/managed_heap.cpp) 与 [PreciseHeap](../../src/gc/precise_heap.cpp) | VM 按来源枚举，堆按对象代次和类型布局追踪引用。同一非移动堆支持同步全量和独占分片 |

解释和静态 AOT 共用调用驱动，在同一受检站点显式发布根，便于检查异常暂存和内部地址所有者。保守栈扫描无法区分等宽整数。后台并行标记需要另一套同步与屏障证明，暂不选用。

## 6. 详细设计

### 6.1 执行权、暂停与锁序

- 新工作仅在准入开放、健康、暂停空闲且有容量时登记。`try_enter` 取得当前线程执行权。`try_reserve` 只登记阻塞租用。`block` 在交出执行权前提交根，换发新序号，旧票失效。租用是上下文、槽位和序号的组合，暂停代次另计。
- 外部收集者调用 `pause_for`，在准入锁下从 Idle 进入 Gathering 并增加代次，禁止新的执行和恢复。执行者在可停位置 `poll`，把根与 Parked 一起发布。旧代次通知返回 StaleEpoch。未到齐就超时，恢复 Idle，唤醒已停车者，不调用扫描器。
- 执行者全部就绪后进入 Scanning，在准入锁外扫描。期间禁止撤根和恢复，外部完成只能改变堆外记录。扫描抛错会标记故障并唤醒等待者。上一轮停车者完成恢复前不开始下一轮。内部 `scan_owned` 遇到外部请求先协作停车，随后核验自己是唯一健康执行者，再为同步收集开启独立周期。
- 共享访问锁和准入锁不嵌套持有。`ExecutionGate::Access` 只尝试一次。竞争时不提交访问，先回安全点，再重新核验。持访问锁期间不阻塞、不调用用户代码、不进入停车协议。关闭禁止新的独立工作。已有票据恢复时重新检查暂停、状态和资格，故障后只允许 Cleanup。

### 6.2 哪些根在何时可见

纯标量调用区不含对象根，在下一条原始指令扣费前可轮询。含托管值的调用区必须在应用当前位置的根图后通过 `managed_stop` 发布。其余普通指令只观察故障，不能用上一个站点的图停车。长指令段可能导致外部请求超时。

在配置托管服务的驱动中，外部 `collect_for` 和内部同步收集都进入 `trace`。执行器交出完整活值、内嵌引用和内部地址所有者，以及异常分派仍需保留的根。初始化异常离开求值栈后，包装分配前另发布临时引用。再合并静态字段、字面量、递归持有次数尚未归零的 Monitor 对象和所有非空参与者批次。托管批次使用同一堆的 `gc::ObjectRef`，保留地址及分配代次。收集器在本次独占期内同步读取，禁止跨暂停缓存枚举器。没有活动栈时仍须扫描剩余来源。

`ManagedHeap::collect` 的专项调用显式接收值、静态和额外根。活跃异常、服务或生产者不在这些参数中时，调用方须单独补齐，不能直接把少传的根视为不存在。

### 6.3 真实定时器、取消与关闭

1. 所有者按签名与所属静态状态提交一项 `i32(i32)` 作业。登记续体根失败时，只撤回尚未发布的票据。随后用空的独占登记表准备一次性生产者，预留另一份根和未启动的平台资源。准备失败时取消已接手票据并确认生产者停止，清理已取得资源。
2. [Windows 平台实现](../../src/pal/windows_timer.cpp)先由定时器向线程池提交投递项。进入桥时在同一临界区检查停止标记与增加在途数，锁外调用原生结果提供者。完成与取消只有一次投递资格。取消胜出时所有者消费通知但不执行 IL。即使此时续体根已退出，生产者仍可持有独立根。
3. `request_stop` 封住新事件。所有者通过 `pump` 逐步推进。先停止定时器，再由另一工作项等待计时器回调和投递项静默，按此顺序取消待执行项。用[回调返回事件](https://learn.microsoft.com/en-us/windows/win32/api/threadpoolapiset/nf-threadpoolapiset-seteventwhencallbackreturns)确认完成。平台确认与桥内归零两者齐备后，才允许释放原生资源。借入资源只归还租用，自有资源只领取一次。结果未知时保留原释放动作。
4. 若正在扫描，保留待撤根记录，恢复后重新申请清理权。回调内可以请求关闭本登记表，不能同步等待自己或推进关闭。所有者还需停止驱动的新准入，并继续推进在途动作。故障后禁止新的业务续体。定时器、根缓冲、借用的程序与服务都必须由外层保活至各自的最后使用者退出。
5. 驱动每次 `advance` 最多处理一项，截止时间只检查本次推进是否可以开始。超时后保留状态，不能重放已完成的调用。缺少最终故障副本空间返回 NeedSpace，仍有参与者返回 Pending。队列排空、参与者全部退出且暂停空闲后，才允许提交 Closed 并交付首故障。

[R7 函数表](../contracts/ABI.md)在上述机制之上保留一个请求槽。具体入口见[宿主示例](../examples/kernel/timer.c)。[目录](../../src/runtime/catalog.cpp)持有驱动、登记表、生产者和受保护的程序。首次成功启动才切换协作模式。平台只保留 `int32_t` 副本，故这条公开路径无需借用宿主缓冲或托管对象。独立生产者带根的测试另走内部接口。

| 创建线程操作 | 提交点及失败处理 |
| --- | --- |
| `start_timer` | 在切换前解析全部方法。首个已解析续体可先经同步调用缓存，登记时准备支持停车的程序。先登记队列与生产者，后启动定时器并交付请求号。准备失败时私下消费已接手票据的取消与释放，不交付请求号，不留可见事件 |
| `cancel_timer` | 只允许当前活动请求抢占投递。若完成已胜出，取消失败，继续推进原请求。退役后旧请求号不会命中新请求 |
| `request_close` | 停止新准入，封住生产者与登记表，继续推进清理。重复请求不会产生第二次释放。首次启动成功后即使当前槽为空，旧同步调用与直接关闭也不再适用 |
| `advance` | 所有者执行续体。分别检查入口状态和事件。只有 COMPLETED 有业务结果。CANCELED 不执行用户指令。FAILED 交付业务错误。若故障已经撤销续体资格，也可能只交付 RELEASED。队列允许释放时仍须等生产者撤根，RELEASED 后健康且未关闭的上下文才可复用请求槽 |
| 最终推进 | 报告容量不足时只提交所需字节数 32，保留关闭状态、原输出与线程诊断。容量足够时以 CLOSED 交付首个终止故障副本或成功报告，再使用新上下文。旧句柄必须失效 |

[生命周期](../../src/runtime/lifecycle.cpp)在准入锁内核对创建线程、代次和重入状态。销毁时保持槽位占用与重入禁令，在锁外释放内部对象，最后才开放新一代。宿主自行设定等待期限。超时只能暂缓后续推进，不能解除资源责任或抢占已经开始的执行。Wasm32 不链接 Windows 定时器。在有效且健康的上下文上，四项扩展操作返回 `NCR_UNSUPPORTED`，未切换模式，仍可调用原同步接口。

### 6.4 增量标记与写屏障

| 阶段 | 允许操作与停止条件 |
| --- | --- |
| 准备 | 在暂停和写入临界区外预留工作空间。活动周期禁止扩容。容量受对象上限与工作空间字节数共同约束 |
| Begin | 独占时枚举当下所有根，标记并登记首次发现的对象。只记录对象、元素位置与引用槽位置，不清扫 |
| Slice | 每个非零预算单位处理一处引用或一个无须继续扫描的对象。大数组可在元素内部停下。返回 true 表示可以安排最终暂停，不能据此清扫 |
| 片间写入 | 通过 `write_reference` 校验所有者、目标代次和引用槽。已标记的所有者即使只扫了一部分，写入尚未标记的目标前也须将其入队或记录需要全量。含引用值与批量搬移逐槽遵守同一约束，普通字节写入禁止覆盖引用 |
| Finish | 在新的独占期重枚举所有当前根，包含新增的帧、静态与外部根。追完剩余对象才清扫。允许本轮留下已断开旧边的浮动垃圾，稳定后再与全量核对 |

协作驱动在取得独占暂停后才检查 Begin 和 Finish 是否仍适用。Begin 需要非零预算。在有完整根图的普通停车点，所有者轮询成功后可尝试一次独占访问。若有竞争就跳过该片。显式同步收集优先，若已结束原增量周期，迟到的 Finish 被拒绝且输出不变。

队列容量为零或任一入队超过容量时，保留所有对象并设置 `needs_full()`。写屏障内不分配或执行回收。在最终暂停丢弃部分标记，以同一次冻结的可重复枚举根源重新全量追踪。显式全量也可中断未完成的增量。过期根、非法引用或枚举失败清除部分标记并报告失败，不清扫。首次根扫描、最终重扫、全量退回与清扫都可能超过单片工作量。

分配压力提示只决定是否在具备完整根的分配站点请求同步收集。上次清扫后，新增分配占当时剩余字节数或对象额度至少四分之三时触发软提示。无新增时不重复提示。已驻留的字面量和空字符串不触发新分配。硬提示按实际对齐后的单项或固定两项请求判断，空堆也容纳不了的请求由操作本身报告。同一指令的压力检查只允许触发一次安全点收集。提示不授权分配，不允许重试已经产生副作用的半次操作。

## 7. 影响范围

[公开头文件](../../include/novaclr/api.h)以 R6 为前缀追加四个操作、进度与关闭报告。扩展影响宿主适配层、runtime、threading、gc、vm 和 Windows 平台适配层。没有新增持久化、环境变量或跨进程恢复协议。原生资源标识、回调入口与根都不得跨上下文复用。原版框架输入和目标验证继续遵循[开发指南](../development/DEVELOPMENT.md)。

## 8. 风险与应对

首次差异先记录上下文、槽和序号、暂停代次、所在阶段、线程状态、最后的受检站点、根来源和预期对象身份。根提前消失时，先检查头文件与实现是否来自同一修订，再区分根漏报、跨片引用遗漏与错误释放。关闭卡住时分别检查排队项、桥内计数、生产者、待清理租用和报告容量。扫描已开始时不能因宿主超时销毁现场。工作预算不能换算为时延。对外给出性能结论前须按[基准手册](../development/benchmark-suite.md)另测停顿分布、写屏障成本与峰值空间。

## 9. 测试方案

在 Windows x64 MSVC 开发环境从同一修订的仓库根运行。下列两项只需编译器与系统 SDK，不依赖已有安装库。它们覆盖独占分片与原生计时器的关键交错，不能代替整库验收。

```powershell
$src = (Resolve-Path ./src).Path
$tests = (Resolve-Path ./tests/kernel).Path
$work = Join-Path $env:TEMP ("nova-r7-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
Push-Location $work
try {
    $flags = '/nologo','/std:c++17','/EHsc','/utf-8','/W4','/WX','/permissive-','/O2','/MD','/DNDEBUG','/I',$src
    $heap = "$src/types/managed_layout.cpp","$src/gc/precise_heap.cpp"
    $gate = "$src/threading/execution_gate.cpp"
    $timer = "$src/pal/windows_timer.cpp","$src/threading/timer_producer.cpp",
             "$src/threading/callback_registry.cpp","$src/threading/completion_queue.cpp"
    cl.exe @flags @heap $gate "$tests/gc/incremental_gate_test.cpp" /Fe:pause.exe
    if ($LASTEXITCODE) { throw 'pause build failed' }
    ./pause.exe
    if ($LASTEXITCODE) { throw 'pause test failed' }
    cl.exe @flags @timer $gate "$tests/threading/timer_producer_test.cpp" /Fe:timer.exe
    if ($LASTEXITCODE) { throw 'timer build failed' }
    ./timer.exe
    if ($LASTEXITCODE) { throw 'timer test failed' }
} finally {
    Pop-Location
}
```

两项应退出 0，分别打印 `Incremental gate OK` 和 `Windows timer producer OK`。完整验证须同时检查 Debug 与 Release。按[参考输入](../../tests/kernel/reference/verify.ps1)重建 KernelCases.dll，受管测试使用同补丁 Windows x64 10.0.14 的 System.Private.CoreLib、System.Runtime 和 System.Collections 实现 DLL。开发库作者自检的断言如下，最终制品状态另见 [TASK-073](../tasks/TASKS.md)。

| 用例 | 必须观察到的行为 |
| --- | --- |
| [协作驱动](../../tests/kernel/threading/cooperative_driver_test.cpp) | Statics 连续得到 112、324，首次轮询与计费均为 28。写静态区后预算中止，后续业务被拒绝 |
| [托管根](../../tests/kernel/threading/cooperative_managed_test.cpp) | Interior(37) 返回 37。外部暂停与内部同步收集各见 2 根、3 个对象。退出后只保留生产者，撤根后清零。Unwind(INT32_MAX) 强制站点收集得到 51，筛选、清理、处理各一次 |
| [定时器生产者](../../tests/kernel/threading/timer_producer_test.cpp) 与 [VM 交接](../../tests/kernel/threading/timer_vm_test.cpp) | 私有单线程池人为积压与已进桥阻塞分别测试。错误线程不能推进。Wrap(INT32_MAX) 得 INT32_MIN，Clamp(11) 得 10。取消和故障各零条用户指令，报告容量少一字节不能关闭 |
| [增量对照](../../tests/kernel/gc/incremental_test.cpp) 与 [执行门交错](../../tests/kernel/gc/incremental_gate_test.cpp) | 预算 1、2、7、64、1000 的冻结图均保活同一批 128/192 个对象。64 次动态改写后，增量保活 129，全量保活 65，稳定后全量释放 64 个浮动对象，剩余身份逐一一致。32 轮阻塞、超时、旧通知和游标后改写均通过 |
| [引用写入](../../tests/kernel/vm/incremental_access_test.cpp) | 单槽、别名、重叠与跨 16384 字节批次搬移不丢引用。仅在临时副本反转屏障的已标记条件，存活断言必须失败。恢复原文件后应通过 |

[压力提示](../../tests/kernel/gc/pressure_test.cpp)与[托管调用驱动](../../tests/kernel/vm/managed_driver_test.cpp)另验。对象容量为 2 时，同域三次 Interior(37) 的压力收集次数依次为 0、1、1。对象容量为 1 时仅尝试收集一次。字节容量为 1 时直接拒绝。压力判据不覆盖原生分配器真实耗尽。

### 9.1 解释与静态 AOT 联合验证

[混合验证](../../tests/kernel/threading/verify_cooperative_aot.ps1)使用同一修订、启用 `NOVACLR_BUILD_AOT_TOOL` 的单配置 Ninja 构建目录。令 `$build` 指向该目录，`$config` 对应 Debug 或 Release，`$cases` 为原始 DLL，`$fx` 为上述框架目录。运行 `./tests/kernel/threading/verify_cooperative_aot.ps1 -BuildDir $build -Cases $cases -Framework $fx -Config $config`。纯解释对照由托管根用例提供。

- 对 Interior(37)，纯解释、仅入口 AOT、仅被调项 AOT 和全 AOT 的已编译与解释进入次数分别为 0/6、1/5、5/1、6/0。四者均执行 39 步。每组分别检查全量、增量和零队列空间回退。开发库自检的增量路径记录 11 片，写屏障发现 1 个新目标。片数只描述本次输入和配置。
- 显式全量抢先完成时拒绝迟到的 Finish。独立解释的 Unwind 用于异常分派对照。Monitor 递归进入两次，第一次退出后对象仍存活，最后一次退出后重扫释放。该用例不涉及跨线程锁等待。
- [初始化异常](../../tests/kernel/threading/cooperative_initializer_test.cpp)另验三对象上限下的临时引用。包装前压力回收释放一个对象，包装后保活三个对象。下一次调用复用缓存异常。

### 9.2 公开定时器入口

- Windows x64 对安装后的[外部 C11 消费者](../../tests/kernel/drain/verify.ps1)执行 `./tests/kernel/drain/verify.ps1 -Prefix $prefix -Cases $cases -OutDir $new -Configuration $config`。使用与配置匹配的安装前缀、新输出目录和带 10.0.14 实现的 dotnet。可追加 `-LegacyPrefix` 指向同配置旧版 R6 SDK。核对创建线程、重复取消、完成竞争、旧请求号、写后故障与最终报告短缓冲。另用[注册失败用例](../../tests/kernel/threading/timer_context_test.cpp)检查分配失败、重入和复用。单独的生产者测试覆盖桥内阻塞、未出队积压与紧急析构，不能据此允许宿主省略关闭。
- Wasm32 先按[构建脚本](../../tests/kernel/targets/verify_wasm.py)生成迁移前缀。令 `$wasmPrefix` 指向其输出的 relocated，`$packs` 指向同一套 Microsoft Emscripten 3.1.56 工具包根目录，`$new` 为仓库外新目录。运行 `python -B tests/kernel/threading/verify_timer_wasm.py --prefix $wasmPrefix --packs $packs --cases $cases --out $new`。每追加一次 `--browser` 和 Chromium 浏览器程序路径就另验一次。[外部 C11 消费者](../../tests/kernel/threading/timer_unsupported.c)应能协商 64 字节表，四个操作均返回不支持，输出不变。启动失败的执行步数与副作用均为零。Node、Chrome、Edge 自检均能继续同步执行 Clamp(11) 得 10，再直接关闭。浏览器拒绝用例不代表原生定时器可用。

## 10. 迁移与回滚

无磁盘迁移。旧宿主继续协商原前缀。撤回扩展前先停止启动新请求，逐个推进已切换的上下文直至 CLOSED，下一次创建才选择同步模式。发现屏障遗漏时停止创建增量周期。健康堆在下一次完整暂停显式全量重扫。若已误收、根不可信或扫描失败，禁止继续业务，只做有资格的清理。撤回定时器时先停止准入、等待原生静默和桥内归零，逐项确认释放，再退役上下文。不能用重启代替对已发出事件的核对。回到单所有者全量配置后，重新运行同一输入、拒绝用例和[安装回归](../../tests/kernel/verify_install.py)。

## 11. 实施顺序

先验证执行门的阻塞、代次、超时与恢复，再让协作驱动接入已发布的根。随后引入真实生产者及独立清理。增量先做冻结图与动态写入差分，再做执行门、批量写入和末次枚举交错。每项分别记录执行主体和编译配置。缺少相应证明时不启用该组合。

## 12. 验收

按[联合判据](../development/kernel-validation.md)核对 K12、G5 和 H4–H6 对应子项。给定唯一内部地址或阻塞生产者，暂停前后仍可访问其所有者，最后一个根退出后重扫可回收。给定迟到通知、过期代次、扫描超时或清理未完成，不能出现新业务执行、部分清扫或提前关闭。给定写入扫描游标已经越过的引用槽，新目标在最终暂停仍存活。公开分步关闭以单个定时器的 C11 用例为限。内部暂停、增量与混合调用的联合结果未覆盖所有公开入口组合、完整 H5 调度语义、托管多线程或其他目标的原生定时器。
