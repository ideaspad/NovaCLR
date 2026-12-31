# NovaCLR 宿主 C ABI、执行授权和对象租用

[公开头](../../include/novaclr/api.h) · [状态码](error-codes.md) · [R0 消费者](../../tests/kernel/consumer/main.c) · [R1 消费者](../../tests/kernel/scalar/scalar.c) · [标量入口决策](../adr/0021-scalar-entry.md) · [后续扩展草案](kernel.md)

## 当前交付边界

Windows x64 静态库。主版本 1 属于 `ncr_query` 函数表协议。使用 C 链接和 NCR_CALL，Windows 上为 __cdecl。链接目标为 `NovaCLR::novaclr`。公开头路径为 `<novaclr/api.h>`。唯一公开 C 函数返回状态，将库持有的只读表指针写到调用者提供的输出位置。表在运行库有效期间可用，宿主不得改写、释放或在卸载后使用。

R7 起，MSVC Debug 的 C++ 目标通过 CMake 的 `NovaCLR::novaclr` 继承 `_ITERATOR_DEBUG_LEVEL=0`。直接链接的 C++ 调用方、同次构建的生成代码及含 C++ 标准库类型的辅助对象均使用 `/MDd /D_ITERATOR_DEBUG_LEVEL=0`，并在更改后重编相应对象。C11 调用方仍用 `/MDd`，无需 C++ 宏。Release 使用 `/MD`。不要混用不同配置的对象和库。

### 协商 R0、R1、R3、R6、R7、R8 或 R9 函数表

保留 [R0 定义](../design/025-kernel-host.md)。`NCR_Api` 的前两个字段 size、major 均为 32 位无符号整数。Windows x64 上三个函数指针依次位于字节偏移 8、16、24，前缀长 32 字节。`NCR_ApiR1` 的首成员 base 是完整的 NCR_Api，随后五个函数指针依次位于 32、40、48、56、64，表长 72 字节。size 报告库实际提供的表长，可以超过调用方所需前缀。NCR_Status 为 32 位有符号整数，NCR_Handle 为 64 位无符号整数。

1. 只用 R0 的程序按目标头请求 `sizeof(NCR_Api)` 或所需字段的结束偏移。不得要求返回的 size 恰好等于前缀长度。
2. R1 调用方先持有 `const NCR_Api *base`，调用 `ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base)`。短表必须返回 NCR_VERSION_MISMATCH。仅当成功且 base 非空、major 匹配、size 足够时，才能把 base 转为 `const NCR_ApiR1 *`。禁止转换二级输出指针。
3. 通过扩展表的 base 调用原有三个操作，通过其余字段调用 R1 操作。偏移只描述上述目标布局。跨平台请从目标头重新计算所需字节数。不得读取未协商的字段。
4. [R3 消费者](../../tests/kernel/framework/framework.c)请求 `sizeof(NCR_ApiR3)`，仍用 `const NCR_Api **` 接收。成功并核对长度后才可转为 `const NCR_ApiR3 *`。NCR_ApiR3 的首成员 base 是完整的 NCR_ApiR1。Windows x64 上新增的 load_framework 偏移为 72 字节，表长 80 字节。请求完整表时，只有 R1 前缀的库必须拒绝。R2 的直接调用仍沿用 R1 表。
5. [R6 消费者](../../tests/kernel/compat/r6_consumer.c)请求 `sizeof(NCR_ApiR6)`。主版本仍为 1。先用 `const NCR_Api *` 接收返回值，确认查询成功、表非空、major 匹配、size 至少为所需长度，再转为 `const NCR_ApiR6 *`。首成员 base 为完整的 NCR_ApiR3。Windows x64 上 seal_static 位于字节偏移 80，表长 88 字节。R4 和 R5 沿用 R3 表。短表必须拒绝完整的 R6 请求并保留调用者原指针。
6. [R7 定时器宿主](../examples/kernel/timer.c)同样协商 `sizeof(NCR_ApiR7)`，首成员 base 为完整的 NCR_ApiR6。Windows x64 上 start_timer、cancel_timer、request_close、advance 的偏移依次为 88、96、104、112 字节，表长 120 字节。协商表长不改变上下文模式。平台不具备定时器时，调用扩展操作返回 NCR_UNSUPPORTED，原有同步调用仍然可用。
7. [R8 多值消费者](../../tests/kernel/host_values/consumer.c)请求 `sizeof(NCR_ApiR8)`。首成员 base 为完整的 NCR_ApiR7。Windows x64 新增三个指针的偏移为 120、128、136 字节，表长 144 字节。Wasm32 表长 76 字节，仍须单独核验该目标的框架和运行能力。
8. [R9 受控配置消费者](../../tests/kernel/profile/consumer.c)请求 `sizeof(NCR_ApiR9)`。主版本仍为 1，首成员 base 为完整的 NCR_ApiR8。Windows x64 上新增的 `seal_profile` 偏移为 144 字节，表长 152 字节；Wasm32 偏移为 76 字节，表长 80 字节。协商 `sizeof(NCR_ApiR9)` 不会启用终结器、弱引用或事件追踪，也不改变普通 `seal` 与 `seal_static` 的默认关闭语义。Wasm32 暴露统一表结构，调用 `seal_profile` 返回 `NCR_UNSUPPORTED` 且保持目录未封闭。

### 操作与输出

| 操作 | 前置条件和借用 | 成功或拒绝 |
| --- | --- | --- |
| ncr_query | major 为 NCR_API_MAJOR，minimum_size 以字节计，允许 0，api 必须可写 | 返回只读表。主版本不匹配或请求超过可用长度返回 NCR_VERSION_MISMATCH，输出指针不动 |
| create | context 必须可写。同一运行库实例只允许一个活动上下文 | 成功写非零句柄并将当前线程登记为所有者。重复创建为 NCR_WRONG_STATE，不改变原实例或输出 |
| diagnostic | needed 必填。容量为零时可用空目标。其他情况目标须可写且不与 needed 重叠 | 返回调用线程的最近失败文本。非零容量不足返回 NCR_BUFFER_TOO_SMALL，仅写 needed |
| close | 所有者在没有活动调用且未进入协作定时器或受控配置（`seal_profile`）模式时提交上下文句柄 | 零或错误类别为 NCR_BAD_ARGUMENT。过期为 NCR_STALE_HANDLE，错线程、运行中或已进入协作／受控配置退役模式为 NCR_WRONG_STATE。成功使所有关联句柄失效，允许重建 |
| load | 目录尚未封闭。pe 是有效的非空程序集字节区，image 可写 | 成功登记自有副本并写回映像句柄。拒绝时不登记。同名程序集返回 NCR_RESOLUTION_FAILED，原登记不变 |
| seal | 在加载成功后封闭当前目录 | 空目录或重复封闭（含已由 `seal_static` 或 `seal_profile` 封闭）返回 NCR_WRONG_STATE。机器类型冲突返回 NCR_UNSUPPORTED。仅成功后才能解析，封闭后不得继续加载 |
| resolve | 封闭后指定同一上下文的映像、完整类型名、方法名和签名。method 可写 | 唯一匹配时写方法句柄。不存在或歧义返回 NCR_RESOLUTION_FAILED。解析成功不保证方法体可执行 |
| invoke_i32 | 方法属于当前上下文。count 与声明一致，非零时 args 必须含相应数量的 int32_t，零时可为空。result 可写 | 仅成功写回单个 int32_t。入参检查、方法准备、实际执行分别记录失败阶段。拒绝不写结果，不重放 |
| failure_info | 传入 NCR_FAILURE_VERSION、记录指针、字节容量和必填的 needed。容量零可用空记录指针，两个输出区不得相交 | 复制线程最近失败的定长记录。短缓冲只写 needed，版本不符保留两个输出。查询本身不替换诊断 |
| load_framework | R3 及以上。封闭前由所有者提交单个获准的框架实现映像，pe 与 image 的借用及输出规则同 load | 成功复制、核验并登记框架角色。只在成功时写回映像句柄。失败保留原目录，阶段为 NCR_STAGE_LOAD |
| seal_static | R6 及以上。所有者向未封闭的非空目录提交非零 uint32_t 静态包编号 | 目录与包通过检查后一起发布。失败不提交，记录 NCR_STAGE_SEAL。与 `seal`、`seal_profile` 三选一互斥，任一封闭成功后再次封闭均拒绝 |
| start_timer | R7 及以上。创建线程提交本上下文的已解析 i32(i32) 方法、毫秒延迟、单个 int32_t 值和必填请求号输出 | 成功复制输入值并写非零请求号。每次只准一个在途请求。第一次成功后进入协作模式 |
| cancel_timer | 创建线程提交活动请求号 | 取消抢先投递才成功。另一个结果已投递、已取消或正在关闭返回 NCR_WRONG_STATE。已释放请求返回 NCR_STALE_HANDLE |
| request_close | 创建线程在协作定时器或 `seal_profile` 受控配置模式下停止接收新请求 | 请求撤销尚未投递的定时器、外部追踪登记与未认领终结项。已投递的健康续体仍可推进。重复请求幂等，成功不表示已关闭 |
| advance | 创建线程在协作定时器或 `seal_profile` 受控配置模式下提供 progress、最终报告缓冲、字节容量和 needed | 每次推进一步并轮询在途生产者与外部追踪静默。只有 CLOSED 才提交最终报告、退役句柄并允许重建。读取结果时同时检查操作状态和事件类型 |
| resolve_values | 普通 `seal` 或 `seal_profile` 封闭目录、实际认证的框架、精确公开静态签名与本上下文映像（`seal_static` 拒绝） | 成功时交付单独种类的方法句柄，不能交给 invoke_i32 |
| invoke_values | 本上下文的多值方法、类型与数量相符的值、可选当次回调、必填结果及可选的独立异常句柄输出 | 成功只写普通结果。仅在 NCR_MANAGED_EXCEPTION 且请求导出异常时写异常句柄。其他失败两处均保留 |
| release_ref | 创建线程传入本上下文当前代有效的非空对象租用 | 只撤销此份强根。其他别名继续有效，使用已撤销的句柄返回 NCR_STALE_HANDLE |
| seal_profile | R9 及以上。所有者向未封闭且已认证 CoreLib 的非空目录提交必填的 `NCR_Profile` 及可选 `NCR_TracingProvider`（仅当 `NCR_CAP_PLATFORM_EVENT_TRACING` 置位时必填且非空，否则必须为空）；两份结构指针仅借用至返回 | 成功按不可变能力掩码与限额封闭目录、清除线程诊断并进入受控退役模式（须经 `request_close` + `advance` 至 `NCR_EVENT_CLOSED`）。失败保留未封闭目录，不启动后台线程也不调用宿主追踪钩子 |

[宿主值契约](host-values.md)给出数值位、保留字段、强根上限与回调授权规则。值方法当前使用同步托管执行路径，非空结果和导出的异常各自持有一份租用。普通宿主指针不得进入托管堆。

### R9 受控生命周期与事件追踪配置

[ADR-0032](../adr/0032-finalization.md) 仅允许通过 `NCR_ApiR9::seal_profile` 按域不可变 opt-in 授权运行期生命周期与受控平台事件追踪。默认 `seal`、`seal_static` 以及所有 R0 至 R8 调用方保持原关闭边界不变。`seal`、`seal_static` 与 `seal_profile` 三选一互斥；R6 静态包沿用方案 B-1（`protocol = 3` 与 `NCB1` 非终结见证保持不变，不支持 `seal_profile` 或终结／追踪程序）。

- **`NCR_Profile`（Win-x64 与 Wasm32 均为 32 字节、8 字节对齐、零填充）**：包含 `version`（`NCR_PROFILE_VERSION = 1`）、`size`（`sizeof(NCR_Profile)`）、`capabilities`、`max_tickets_per_wait`（0 取默认 64，上限 65,536）、`max_worker_steps`（0 取默认 1,000,000，上限 100,000,000）、`max_resources`（未启追踪时必须为 0；启用时 0 取默认 64，上限 1,024）与 `reserved`（必须为 0）。能力掩码仅定义 `NCR_CAP_RUNTIME_LIFETIME`（1）与 `NCR_CAP_PLATFORM_EVENT_TRACING`（2，要求同时置位 1）；不开放对象固定、COM 互操作或诊断实验开关。
- **`NCR_TracingProvider`（Win-x64 80 字节、Wasm32 52 字节、零填充）**与 **`NCR_TracingHostGate`（Win-x64 48 字节、Wasm32 28 字节、零填充）**、**`NCR_TraceEvent`（两目标均为 96 字节、零填充）**：`tracing` 仅在置位 `NCR_CAP_PLATFORM_EVENT_TRACING` 时传入且必填，其余情形必须为空。`quiescence_mode` 取 `NCR_TRACE_QUIESCENCE_LOCAL`（0）或 `EXTERNAL`（1）；`max_transfer_bytes` 0 取默认 4,096，上限 65,536；`provider_mask` 0 取默认 `NCR_TRACE_PROVIDER_ETW`（1），可与 `NCR_TRACE_PROVIDER_EVENTPIPE`（2）按位组合。所有 `NCR_Trace*` 回调使用 `NCR_CALL` 纯原生约定，不得重入上下文、抛出 C++ 异常或保留借用字节跨度；`tracing->user` 与回调函数指针须保持有效直至 `NCR_EVENT_CLOSED`。`NCR_TracingHostGate` 的四个回调可在异步 OS 追踪线程安全调用，不接触线程诊断与 VM `ExecutionGate`。
- **同步调用与受控退役**：`seal_profile` 成功后，在首次 `start_timer` 或 `request_close` 之前仍可执行同步 `resolve`、`resolve_values`、`invoke_i32`、`invoke_values` 与 `release_ref`。直接调用 R0 `close` 返回 `NCR_WRONG_STATE`；退役必须调用 `request_close` 并经 `advance` 推进至 `NCR_EVENT_CLOSED` 以交付 32 字节 `NCR_CloseReport`（含首次终结器或追踪终态故障）。关闭或故障期间绝不执行未认领的托管终结器，不向默认链接接口增加 `advapi32`。Wasm32 调用 `seal_profile` 返回 `NCR_UNSUPPORTED`，不降级为同线程同步终结，且不阻断随后的普通 `seal` 与同步调用。

### 从定时器投递到关闭

在第一次 start_timer 前完成所有方法解析。此前仍可用 invoke_i32。进入协作模式后，原来的同步业务入口和 close 返回 NCR_WRONG_STATE。定时器线程只投递原生值。创建线程调用 advance 时才可能执行该值对应的托管方法。宿主可以在两次推进间处理自己的消息。单次推进最多交付一个事件，执行一次续体仍可能耗尽完整指令预算。该接口不提供计时精度或最长暂停保证，也不提供托管 Task、ExecutionContext 传播或任意原生回调。

advance 成功时，40 字节的 NCR_AsyncProgress 包含请求号 request、执行步数 steps、事件 event、未释放请求数 live、未退役生产者数 producers、队列可领取数量 ready、单个 result 和业务状态 status。请求号只用于标识，不能充当上下文或方法句柄。计数是当前观察值，不能替代释放或最终关闭事件。

| event | 调用方的下一步 |
| --- | --- |
| NCR_EVENT_PENDING | 保持上下文有效，稍后再次推进 |
| NCR_EVENT_COMPLETED | 读取该请求的 result 和 steps，继续等待释放 |
| NCR_EVENT_CANCELED | 本次没有运行托管方法，继续等待生产者静默和资源释放 |
| NCR_EVENT_FAILED | 读取该次执行的 status 和 steps，保存事件并请求关闭。结果无效，不能自动重放 |
| NCR_EVENT_RELEASED | 对应资源已退役。健康且未关闭时可提交另一条已解析方法。故障撤销续体资格时可能直接收到释放事件 |
| NCR_EVENT_CLOSED | 读取 NCR_CloseReport 并停止使用该上下文及全部关联句柄 |

progress 和 needed 必填。capacity 为零可以传空 report，其他情况 report 必须可写，三个输出区不得重叠。尚未到最终交付时 needed 为 0，report 不变。最终交付要求 32 字节。容量不足时即使为零也返回 NCR_BUFFER_TOO_SMALL，只更新 needed，保留 Closing 和线程诊断。补足容量后再次推进。此时禁止重建、改用同步 close 或释放运行库。缓冲充足时写回 CLOSED、needed 和独立的最终报告。报告包含原上下文、首次终态故障的请求号、状态、IL 偏移及两个保留零字段。无故障时请求号为 0，状态为 NCR_OK，未知偏移为 UINT32_MAX。一次可恢复的业务失败与上下文终态故障分别交付。

在仓库根目录的 MSVC x64 开发环境中，指定 Release 安装前缀和[原始夹具](../../tests/kernel/reference/verify.ps1)生成的 KernelCases.dll。以下命令将宿主编译到新建临时目录。示例先同步执行 Clamp(11)，再由定时器推进同一方法，两次结果均应为 10，收到 RELEASED 和 CLOSED 后才以零退出。

```powershell
$work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid()))
cl.exe /nologo /std:c11 /TC /W4 /WX /MD /I "$prefix/include" docs/examples/kernel/timer.c "/Fo$work/timer.obj" "/Fe:$work/timer.exe" /link "$prefix/lib/novaclr.lib" bcrypt.lib
if ($LASTEXITCODE) { throw 'C11 host compilation failed' }
& "$work/timer.exe" $cases
if ($LASTEXITCODE) { throw 'Timer host failed' }
```

### 选择静态包

[ADR-0024](../adr/0024-static-aot.md)限定为 Windows x64 上随宿主静态链接的受信代码。按照[静态包示例](../../tests/kernel/static/verify.ps1)将生成的目标文件直接链接到宿主，使用同次构建的运行库。直接使用 MSVC 链接时把生成的目标文件放在 `novaclr.lib` 之前，另加 `bcrypt.lib`。只链接默认 SDK 时没有静态包。编号由离线生成步骤与宿主约定，不能传文件路径、函数地址或 VM 指针。

用 load 和 load_framework 按生成时的目录次序提交相同映像和授权，再用 `seal_static(context, package_id)` 代替本次 seal。成功后仍经 resolve 和 invoke_i32 调用。选择只覆盖包声明的入口及受检调用计划，其他入口继续使用普通路径。普通 seal 始终不选包。协商到 R6 表不能证明链接了静态包，也不能据此判断某个方法实际走了 AOT。

封闭前的可恢复拒绝保留已装载映像。先读取[失败快照](error-codes.md)，再决定更正编号、另建目录或显式调用普通 seal。运行库不会因缺包或校验失败自动改走普通封闭。

### 框架输入的授权边界

宿主分别用 load 提交普通 IL-only 业务程序集，用 load_framework 提交实际依赖的实现 DLL，再在同一上下文调用 seal。后者要求匹配[目标清单](../../src/loader/framework_input.cpp)中的 Windows x64 .NET 10.0.14 实现，逐份核对长度、摘要及程序集身份。角色取自已核准的字节，不能由调用方指定。宿主可在各次装载返回后释放对应输入。验证与装载不授予执行映像内预编译机器码的权限。

普通 load 不附加框架授权，同名业务 DLL 不能冒充实现包。包含 ReadyToRun 数据的该版 CoreLib 经普通 load 会被拒绝。将用户 DLL 或摘要不符的实现包提交给 load_framework 返回 NCR_UNSUPPORTED，重复登记已通过核验的同名程序集返回 NCR_RESOLUTION_FAILED。授权只确定输入身份，仍须逐入口完成绑定和准备。[实现包清单](../../tests/kernel/framework/manifest.txt)固定 172 个托管文件及 126 条与请求版本不同的引用解析记录。总表不要求每次提交全部文件。缺失的依赖不得通过宿主文件搜索补齐。R8 可传对象租用，所有表均不传递托管对象地址。

### 标量输入与额度

输入范围由 [ADR-0021](../adr/0021-scalar-entry.md) 约束。使用内存中的标准 IL 程序集。load 在返回前完成复制，随后调用方可覆盖或释放原缓冲。加载检查映像结构，执行准备按请求入口验证控制流、合流和已支持指令。无关方法包含尚未支持的操作，不足以判定整个文件不可加载。

类型名、方法名使用 `NCR_Bytes` 传递 UTF-8，长度各不超过 1,024 字节，不含终止零且不允许嵌入零。类型名含命名空间，按大小写精确匹配公开顶层类型下的公开静态非泛型方法。签名是至多 4,096 字节的无空格 ASCII，由返回值 `i32`、左括号、零至 1,023 个用逗号分隔的 `i32`、右括号组成。例如 `Nova.Tests.KernelCases` 的 `Clamp` 用 `i32(i32)`，另一映像中 `Probe` 的 `Clamp` 用 `i32(i32,i32)`。即使两个方法的 Token 相同也必须分开解析。仅支持这组标量签名和已验证的方法体子集。

| 资源 | R1 限制与计量 |
| --- | --- |
| 映像 | 单份至多 64 MiB，每上下文至多 64 份，原始字节合计至多 256 MiB |
| 准备 | [单方法验证](../design/026-scalar-entry.md)限制为 1 MiB IL、262,144 条指令。此处统计方法体，与循环重复执行的步数分开 |
| 方法与代码 | 每上下文至多 65,536 个已解析方法句柄。执行代码缓存限 64 MiB，按编码、常量及 IL 位置表的保留容量计。上述各项不代表总进程内存上限 |
| 执行 | 每次调用至多执行 1,000,000 条原始 IL 指令。超额时报告已执行步数和下一条未执行指令的位置。下一次独立调用重新计费 |

### 生命周期与错误恢复

1. 安装后用配套头协商表长。普通输出只在成功时写入一次。调用者负责保证借用区间有效。不得把标识当地址或跨独立链接的库副本传递。
2. 创建线程独占上下文，退出前必须关闭。线程 ID 复用不继承权限。运行中不得重入或关闭。代次耗尽永久退役。关闭后旧映像和方法句柄不能用于新上下文。C++ 异常不穿过边界。
3. 两种诊断查询共用当前线程的失败记录。成功和失败的读取都不替换记录。成功协商、关闭请求、推进与最终关闭保留记录。成功创建、加载、封闭（含 `seal_static`、`seal_profile`）、解析、调用、提交或取消定时器均清除记录。除最终报告容量不足外，其他操作失败替换记录。需保存多次失败时，先由宿主复制。
4. 容量为零查询所需字节数。diagnostic 包含 UTF-8 终止零，无记录时为 1。failure_info 的版本为 1，Windows x64 所需长度为 80 字节，无记录时仍返回完整结构，其中 status 为 NCR_OK，stage 为 NCR_STAGE_NONE。详细字段与下一步见[状态码和恢复](error-codes.md)。

[前缀测试](../../tests/kernel/abi/contract.c)、[失败快照与旧句柄测试](../../tests/kernel/abi/faults.cpp)和[独立标量消费者](../../tests/kernel/scalar/scalar.c)分别覆盖不同边界。准备凭证、托管对象、跨方法调用、多线程和 AOT 均不属于 R1 公开表。

### 重链兼容性验证

在仓库根目录的 MSVC x64 开发环境运行[重链脚本](../../tests/kernel/compat/relink.py)。将 R0、R1 的 Windows x64 归档放在 out 下，或用 `--r0-zip` 和 `--r1-zip` 指定路径。以下变量依次指向各版同配置安装目录、[参考夹具](../../tests/kernel/reference/verify.ps1)生成的 original/KernelCases.dll 和全新输出目录。R3 变量需要实际返回 80 字节表的旧库，R6 使用未另链生成包的默认 SDK。

```powershell
python -B tests/kernel/compat/relink.py --config Release --r2 $sdk2 --r3 $sdk3 --r6 $sdk6 --cases $cases --out $newDir
```

R0、R1、R3、R6 四个 C11 消费者逐一重链 R0、R1、R2、R3、R6 五套库。每一行使用同一个目标文件，成功记录见 relink.json。短表拒绝时保留输出指针。R6 默认库另验空目录、零编号、未链接、普通封闭后重复封闭和旧句柄。可选 `--r8` 与 `--r9`（或 `--r9-include`）补充 R8／R9 双向重链（同一冻结 R8 目标文件重链 R9，同一 R9 目标文件拒绝旧 R8 并回退至 144 字节前缀）。可选 `--prior` 复用 [verify.py](../../tests/kernel/compat/verify.py) 同配置记录的 R0、R1 目标文件。可选 `--wasm-bin` 指向 Emscripten 的 clang 和 wasm-ld 所在目录，另需 Node。wasm32 核对各代前缀表长与数据布局，不执行运行库。

## NY23 历史接口

以下八符号接口、扩展和原验证入口仅记录重构前的修订，当前安装包不提供。历史主版本号和错误编号不能套用到函数表协议。

[签名定义](novaclr.h) · [错误码](error-codes.md) · [设计](../design/002-host.md)

* **所有权**　0 为无效句柄，其余由运行时按上下文、种类、槽位和代次校验，代次耗尽退役。输入仅借用到返回，加载器复制并持有所需字节。首版一个进程一个活动上下文，创建线程独占访问，拒绝重入与外部线程。
* **解析**　M1 限无泛型静态方法，例如 `Probe`、`Clamp`、`i32(i32,i32)`。按程序集、类型、方法与完整签名解析，重载歧义失败。输入是有界零结尾 UTF-8，类型或方法名最多 1024 字节，签名最多 4096 字节。`count=0` 时参数指针可空。
* **错误**　返回值见[错误码表](error-codes.md)。失败时不提交结果，无异常跨 ABI。诊断保存线程最近一次失败，包含模块、方法、IL 偏移和原因。允许空目标查询含终止符的所需长度。
* **退出**　拒绝执行中销毁，销毁后所有子句柄失效。单次生命周期、重复创建销毁、单程序集卸载分别验收。任意方法的外部副作用不会由 VM 自动回滚。

### 历史函数契约

| 函数 | 前置与借用 | 成功与失败 |
| --- | --- | --- |
| novaclr_abi_version | 无上下文 | 返回 ABI 主版本 1，唯一不使用状态码的入口 |
| novaclr_create | abi 匹配，context 可写 | 成功写非零句柄。已有实例时拒绝新请求并保留原实例 |
| novaclr_load | 有效上下文，pe 指向 size 个可读字节，长度大于零 | 复制并完成结构校验才写回 assembly。输入可在返回后释放 |
| novaclr_resolve | 同一上下文内的 assembly，三个名称与签名指针有效 | 类型按命名空间限定名区分大小写，签名无空白，找不到或歧义返回 4 |
| novaclr_invoke_i32 | method 属于上下文，参数区至少 count 个 i32，数量与类型已验证 | 仅成功时写一次 result。已有副作用不可自动撤回 |
| novaclr_invoke_i32_batch | 同一 method，按行连续存放 batch_count 组参数，每行 arg_count 个 i32，results 可写 batch_count 个 i32 | 顺序执行，全部成功才写入结果。首个失败行终止整批 |
| novaclr_diagnostic | needed 必填，dest 为空且容量零表示查询 | 查询成功返回 0。容量不足返回 9，仍更新 needed，不改原诊断 |
| novaclr_destroy | 所有者线程且已排空 | 撤销所有子句柄。重复请求返回 2 |

调用方保证非空指针指向真实可访问区。仅批量调用允许参数区与结果区重叠。UTF-8 长度上限不含终止符。诊断使用 UTF-8 及末尾零，无记录返回空串且 needed=1。诊断查询不改变错误。其他错误优先判定参数、上下文、线程、状态与最后的业务阶段。同一输入在同一配置下应稳定返回同一首错。

## TASK-002 的最小可验证边界

先交付 `novaclr_abi_version`、`novaclr_create`、`novaclr_diagnostic`、`novaclr_destroy` 四个符号，见[上下文消费样例](../examples/context_consumer.c)。加载、解析与解释由 TASK-003/004 接入。静态制品供开发验证。公共声明保持单一来源，构建时可以复制到安装目录。

- `create` 输出指针为空返回 2。输出有效且 ABI 主版本不匹配返回 1。参数及 ABI 正确时已有活动上下文返回 8。失败不写输出，也不替换原有实例。
- `destroy` 验证句柄、线程、活动执行状态。零、过期或重复销毁返回 2。对有效上下文的错误线程或执行中销毁返回 8。失败保持上下文可由原所有者继续使用。并发创建最多一次成功。
- 每个线程初始无错误。成功操作不清除该线程最近一次失败。诊断查询本身不覆盖该记录，含失败查询。错误文本必须可区分原因，尚无模块或 IL 位置时不编造数值，测试不绑定整条文案。
- `needed` 为空，或 `dest` 为空且 `capacity` 非零，返回 2 且不写任何输出。`dest` 为空且容量为零时返回 0 并写含终止符的字节数 N。目标非空且容量小于 N 时返回 9，仅写 N，目标区保持原样。恰好 N 时写完整 UTF-8 和末尾零并返回 0。重复查询同一记录的 N 和内容一致。

## 加载、解析与标量执行

- 公开函数从内存读取受信 PE/CLI DLL。单个文件至多 64 MiB，TypeDef 和 MethodDef 各限 262144 行。字符串重复扫描和符号展开分别限 64 MiB。签名深度至多 64。上下文内映像、元数据与绑定的逻辑预算合计 256 MiB，未计分配器和临时解析空间。超限返回 7。
- 同一上下文可加载不同版本的同名程序集。记录 SHA-256、MVID、程序集身份与方法行号。模块内的 Token 不跨映像通用。上下文使用奇数身份，程序集和方法使用分种类递增的非零偶数资格，关闭后永久退役。多次解析同一入口返回同一方法句柄。
- 传入的名称和签名必须是非空 UTF-8。签名含 ASCII 空白返回 2。有效拼写查无唯一匹配返回 4。精确匹配到合法但非标量的已识别签名返回 5。当前公开执行子集为非泛型静态 i32 返回、参数全为 i32，方法体需另经校验。
- 标量路径首次调用按方法句柄缓存验证后的寄存器程序。带类型的执行计划逐次建立，批次内共享。两条路径均先验证可达目标，再执行。默认解释路径不启用可选优化。每个程序累计可达 IL 最多 1 MiB，程序缓存按指令、块、跳转表与函数容量估算 128 MiB。调用树共享一百万条指令预算，最多 64 层、单帧 65536 个寄存器。关闭先释放程序再撤销绑定与映像。
- 每线程错误文本含末尾零最多 1024 字节，截断保留完整 UTF-8。映像错误给出文件偏移，指令失败给出方法 Token、原始 IL 偏移和原因。参数错误不伪造位置。拒绝时可在原上下文重试。
- 对象与 Span 的部分方法体已经接入公开调用，AOT 和启动路由实验另有独立测试入口。公开 v1 没有传递托管地址、注册候选包或多线程调度的入口。

## 批量调用

`novaclr_invoke_i32_batch` 对同一方法执行 1 至 65536 行。参数和结果均按元素计数。第 `r` 行第 `c` 个参数位于 `args[r * arg_count + c]`，结果位于 `results[r]`，下标从零开始。以 `Probe.Clamp` 为例，连续输入 `{-1, 10, 4, 10, 11, 10}`，传入 `arg_count=2`、`batch_count=3`，成功返回 0 并写入 `{0, 4, 10}`。

- 行数越界、输入总字节数超出 `size_t`、`results` 为空、参数数量与方法签名不符，均返回 2。仅零参数方法允许 `arg_count=0` 且 `args` 为空，仍需提供每行的结果空间。
- 整批共用一次上下文、方法和程序校验。每行按标量调用的规则重新计算指令预算。执行中不允许重入或销毁。
- 结果区可与参数区部分或完全重叠。运行库暂存结果，读取完所有行且全部成功后统一写回。失败时整个结果区保持原值，已有外部副作用不回滚。
- 执行在首个失败行停止，返回该次调用的错误码。诊断中 `row=N` 表示从零开始的行号，同时保留方法和 IL 位置。方法体校验失败标为 `row=0`。参数、句柄等前置校验失败时没有执行行号。

## Windows x64 开发扩展

普通链接只需要 novaclr.lib。使用[扩展头](../../tools/sdk/extensions/novaclr_extensions.h)时按[本地开发包](../tasks/010-sdk.md)选择 novaclr_bcl.lib 或 novaclr_bcl_aot.lib 中的一份，并链接配套的基础库。不可将两组实现混入同一进程。扩展与基础库共享上下文和句柄代次，沿用所有者线程、执行期拒绝重入和失败输出保护规则。扩展符号按包分开核验，未修改 ABI v1 既有签名。

| 扩展入口 | 调用条件 | 结果与拒绝 |
| --- | --- | --- |
| `novaclr_activate_corelib_v1` | 传入配套的 10.0.10 win-x64 实现字节，借用至返回 | 校验后按上下文代次激活。错配为 5，重复激活返回 8。销毁后新上下文须重新激活。 |
| `novaclr_invoke_object_i32_v1` | 激活后调用支持的静态 i32(i32) 方法，传入一个整数 | 对象与回收堆限于本次调用，成功才写入整数。未激活为 5。 |
| `novaclr_invoke_aot_i32_v1` | 仅 BCL+AOT 包，使用 `NOVACLR_WITH_AOT=1`，传入参数区、互不别名的结果和编译入口计数 | 逐项确认整条可达调用链与链接制品匹配。错配为 5。成功才写结果和真实 AOT 进入数，失败不重放。 |

上述接口不接收 VM 对象指针。第三方 CoreLib 由调用者单独提供，无法激活时不自动换用其他实现。示例和负例见[独立 C11 消费者](../../tools/sdk/extensions/consumer.c)。

## 兼容与测试

基础头 `novaclr.h` 定义八个 C 函数。批量入口沿用 ABI 主版本 1，保留原七个函数的签名与语义。旧静态库缺少批量符号，使用新入口时须与配套库重新链接，仅检查 ABI 主版本不能确认符号可用。改变已有布局、语义或调用约定时另升 ABI 主版本。

Windows x64 使用 MSVC 默认 C 调用约定。进程内只链接一份运行库，避免不同动态模块各自静态链接形成多份状态。所有者须在线程退出前销毁实例，退出不转移资格。代次耗尽返回 7，保留输出。动态导出与其他平台尚待验证。

`python scripts/check_docs.py --all --toolchain msvc` 核对基础头、函数表及[上下文](../examples/context_consumer.c)与[调用样例](../examples/consumer.c)涉及的入口，按 C11 和 C++17 检查声明。实际链接与运行另见 [TASK-010](../tasks/010-sdk.md) 的[标量消费者](../../tests/scalar/scalar_consumer.c)和[批量消费者](../../tests/scalar/batch_consumer.c)。

## 标量指令的兼容性扩展

ABI v1 的参数和八个符号保持不变。静态 i32 方法内部可使用受检整数运算、窄化、跳转表和[已核对完整签名的整数内建](../../src/ir/intrinsic.h)。没有可验证的托管目标且无明确内建绑定时返回 5。损坏的跳转目标返回 3。托管溢出等异常仅在未处理并逃逸至 ABI 时返回 6。已捕获且正常完成的调用返回 0。单次及批量调用遵守原有首错与输出规则。程序缓存限额包含所有跳转表容量。标量 AOT 的内部 IR 格式升为 2，旧版须重建，不能依靠 ABI 版本判断生成代码可复用。

### 受检解释路径补充

公开入口和返回值仍限现有 i32 形式。对于同模块的受支持方法体，调用前可以生成[带类型的执行计划](../design/013-compatibility.md)，在运行库内部使用实例、数组、委托和受检地址。未添加符号或公开对象句柄。调用失败时不重跑方法，单次结果与整批输出仍只在成功时写入。每个加载映像独立保存普通静态 Int32、Int64、UInt64、Single、Double 字段和受支持的字符串、Int32 数组、类实例与委托引用，单次调用与同一批次的各行共享。显式类型初始化成功后不重复执行。初始化产生托管异常时记住失败及原始位置，后续访问报告 System.TypeInitializationException。重复加载相同 DLL 会建立独立状态。关闭上下文时清空这些状态。

对于[第一阶段](../evidence/bcl-phase1.md)、[第二阶段](../evidence/bcl-phase2.md)和[第三阶段](../evidence/bcl-phase3.md)已迁移的外部静态方法，宿主在调用前通过 novaclr_load 向同一上下文提供依赖映像。运行时不按文件名搜索 DLL。相同程序集身份有多个加载实例时，显式句柄仍然各自有效，但仅有 AssemblyRef 的外部调用不能选择其中之一。缺少唯一受支持目标时返回 5，保留输出。首次调用所需依赖必须在执行前准备好。示例见 [C11 测试宿主](../../tests/compat/priority/consumer.c)。

通过 System.Runtime 引用的 Int32 与 Math 的 Sign、Min、Max 整数重载、Array.MaxLength 和 Convert.ToInt32(Int32) 需要同补丁、同目标的 System.Runtime.dll 转发程序集及 System.Private.CoreLib.dll 实现程序集。[Abs、Clamp、CopySign 基础标量重载](../../tests/compat/bcl_audit/math_cases.py)、[五个 Decimal 重载](../evidence/bcl-scale.md)、[浮点极值、无符号位转换与宽乘法](../evidence/bcl-mixed.md)以及 [Single 和 Double 的 IsNegative、SingleToInt32Bits、DoubleToInt64Bits](../evidence/bcl-signed.md)遵循相同规则。反向的 Int32BitsToSingle、Int64BitsToDouble 和 UInt32.BigMul 仍保留原生绑定。主组使用 Windows x64 10.0.14 的两份依赖，宿主负责核验版本和文件摘要。依赖缺失时可以补载后重新调用原显式句柄，同身份重复时应使用新的上下文。加载成功后，所有标量程序缓存失效，已签发的显式方法句柄与已发生的静态写入保留。再次调用时按最新依赖集合验证整条调用链。外部调用受同一行的总步数和栈深度限制，诊断在可定位时保留失败方法所属模块、定义和 IL 位置。

带类型的跨程序集调用可在内部传递已支持的宽整数、浮点值、托管异常和受检静态方法间的 `ref int`、`out int`、`in int` 借用，不改变 v1 的 i32 参数与返回值。未处理的托管异常返回 6。跨库诊断保留发起调用的位置、批次失败行及异常原因，`origin=` 后附真实抛出模块、MethodDef 与 IL 偏移。托管方法已对所借位置的写入随异常保留。执行前拒绝或执行失败均不得改写宿主的输出缓冲区。

若标量验证在入口拒绝，带类型验证继续到另一个可达方法后才失败，诊断保留该方法的原始 Token 与 IL 位置。当标量验证停在本映像的辅助方法，带类型验证进入已注册的另一映像后返回 5，且两处都能定位到真实方法时，诊断也指向后者。两个不同的本地辅助方法之间不据此改序，首次失败已在外部映像时也不据此改序。比较两个验证位置时先区分映像，不能用同号 Token 的数值判断先后。验证期依赖缺失或歧义返回 5。已进入托管代码后，显式动态加载缺件可引发 `FileNotFoundException`，身份歧义可引发 `FileLoadException`，托管捕获后按正常控制流继续，未捕获时返回 6。新增依赖后的重试与销毁后旧句柄的拒绝分别见[装载与帧复验](../evidence/loading-frames.md)。

标量路径遇到其不支持的指令后，若类型验证在同一方法内继续前进并遇到另一条不支持的指令，诊断指向后者。静态 volatile Int32 只验证了单线程调用顺序。宽数值字段支持静态存储和受支持结构体的实例读写。解释器可为已验证的结构体数值字段生成托管地址，保留元素类型、权限和寿命。该地址不对宿主公开。模块初始化器及其调用图在首次进入前验证。模块初始化成功与托管异常失败状态按加载映像保存。

批次失败时此前已经发生的静态写入仍然生效，首错之后的行不执行。引用静态字段可保持对象身份及闭包捕获状态。加载映像的持久化堆与字符串池各有 16 MiB 逻辑预算，未按可达性自动回收，耗尽时返回 7。值类型临时副本和帧内字节块各按调用另计 16 MiB。预算不代表进程总内存上限。不支持线程静态、跨上下文对象、并发初始化或向宿主导出引用。
