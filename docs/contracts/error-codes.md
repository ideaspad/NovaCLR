# 函数表状态码与失败快照

[公开头](../../include/novaclr/api.h) · [调用约定](ABI.md) · [前缀正反例](../../tests/kernel/abi/contract.c) · [失败快照](../../tests/kernel/abi/faults.cpp) · [标量与额度](../../tests/kernel/scalar/scalar.c)

R0 的 0 至 4、7、9、10 保持原值。R1 增加 5、6、8、11。下列编号只用于主版本 1 的函数表协议。

| 值 | 标识 | 触发与处置 |
| ---: | --- | --- |
| 0 | NCR_OK | 读取本次声明的输出。成功关闭后停止使用原句柄 |
| 1 | NCR_VERSION_MISMATCH | 表主版本、所需长度或失败记录版本不符。不得访问未取得的表或记录 |
| 2 | NCR_BAD_ARGUMENT | 缺少必填输出、无效缓冲、诊断输出重叠、句柄格式错误或参数数量不匹配。先纠正请求 |
| 3 | NCR_STALE_HANDLE | 合法类别的代次已失效或当前无该实例。不得对其发起后续操作 |
| 4 | NCR_WRONG_STATE | 重复创建、错误线程、重入或目录阶段不允许。空目录封闭、重复封闭以及封闭后增载均拒绝 |
| 5 | NCR_BAD_IMAGE | 映像结构损坏，或执行准备发现非法 IL 控制流、合流等错误。按阶段核对文件或方法位置，修正输入 |
| 6 | NCR_RESOLUTION_FAILED | 装载同名程序集，或当前映像内没有唯一匹配的方法。已登记映像不替换，核对映像和完整签名 |
| 7 | NCR_LIMIT_EXCEEDED | 映像、方法、代码缓存或执行预算达到上限。按失败阶段核查额度。上下文代次耗尽时该实例不得回绕再创建 |
| 8 | NCR_UNSUPPORTED | 例如封闭时机器类型冲突，或合法操作超出标量执行能力。确认目标和方法所需能力，不将其当成损坏输入 |
| 9 | NCR_BUFFER_TOO_SMALL | 非零容量不足。只更新 needed，按所需容量读取同一诊断文本或记录 |
| 10 | NCR_INTERNAL_ERROR | 内部状态、同步或不变量故障。停止业务并保存首因。上下文已故障时仅允许诊断和受控关闭 |
| 11 | NCR_OUT_OF_MEMORY | 原生存储分配失败。先核对快照、内存条件与上下文资格，不作为托管异常投递 |
| 12 | NCR_MANAGED_EXCEPTION | 托管异常完整展开到宿主边界仍未处理。保留抛出主体和原 IL 位置，普通输出不提交。下一次业务调用须核对健康和处置字段 |
| 13 | NCR_CALLBACK_FAILED | 已进入显式授权的同步回调，回调返回错误。保留副作用记录，禁止重试，只能诊断和关闭 |

R8 的 resolve_values 和 invoke_values 仍使用解析、调用、准备和执行的相应阶段。release_ref 的阶段为 NCR_STAGE_RELEASE_REF，数值 13，和错误码独立解释。仅 [invoke_values](host-values.md) 可在 NCR_MANAGED_EXCEPTION 时提交调用方明确请求的异常租用。先读取线程上的失败记录，再释放句柄。其他非成功返回均不提交该异常句柄。

R3 的 load_framework 复用 NCR_STAGE_LOAD。未通过目标实现包核验返回 NCR_UNSUPPORTED，重复登记同名程序集返回 NCR_RESOLUTION_FAILED，封闭后增载返回 NCR_WRONG_STATE。均不得写入映像句柄。框架授权拒绝不产生托管异常，查询和保存快照的方式与 R1 相同。

R4 的未处理异常可在清理完成后交还健康上下文，已经发生的写入仍然可见。R5 的设计为已核验的不可返回进程终止服务保留独立的拒绝终点。若实际到达该点，状态为 NCR_UNSUPPORTED，阶段为 Execute，上下文为 Faulted，只可读诊断和关闭。该结果和准备前零步拒绝不同，决不能依据状态码单独决定重试。

R6 的 seal_static 不新增状态值或失败记录字段。阶段为 NCR_STAGE_SEAL。先拒绝零编号并返回 NCR_BAD_ARGUMENT。对非零编号按普通 seal 校验上下文、线程和目录状态。空目录及已封闭目录返回 NCR_WRONG_STATE。通过这些检查后，按下表处理静态包拒绝。封闭失败没有进入托管调用，steps 和 effects 均为 0。

| 拒绝原因 | 状态 |
| --- | --- |
| 目标或协议不受支持、未链接包、包编号不匹配 | NCR_UNSUPPORTED |
| 包中声明的用户映像字节、框架授权或受检计划与目录不符 | NCR_BAD_IMAGE |
| 所需符号缺失、重复或无法绑定 | NCR_RESOLUTION_FAILED |
| 包记录或常驻代码超过额度 | NCR_LIMIT_EXCEEDED |

保留原目录，不自动改用普通 seal。后续允许的操作仍由健康状态、处置和当前目录阶段共同决定。

### R7 定时器操作与终态故障

[协作定时器](ABI.md)沿用原有状态值。启动、取消和推进的请求阶段分别为 NCR_STAGE_START_TIMER、NCR_STAGE_CANCEL_TIMER 和 NCR_STAGE_ADVANCE。准备方法体失败记录 NCR_STAGE_PREPARE，关闭请求复用 NCR_STAGE_CLOSE。错误输出参数、零请求号或请求号类型错误返回 NCR_BAD_ARGUMENT。旧上下文或已退役请求返回 NCR_STALE_HANDLE。错线程、重入、无协作上下文时推进或请求关闭、在途时再次提交、进入协作模式后同步关闭均返回 NCR_WRONG_STATE。

区分三个交付位置。advance 返回值表示推进操作本身。成功返回的 NCR_EVENT_FAILED 在 progress.status 中交付方法失败，progress.result 无效。NCR_EVENT_CLOSED 在 report.status 中交付上下文首次终态故障，即使此前业务失败已交付也要检查。执行失败不授权重放。

成功的 request_close、advance 以及最终报告短缓冲保留推进者原线程诊断。报告不足时返回 NCR_BUFFER_TOO_SMALL，仅写 needed，用足够的独立缓冲继续推进。其余推进请求错误替换当前线程诊断。终态故障独立于线程诊断，宿主应按值保存。

### R9 受控配置封闭、终结与追踪故障

`seal_profile` 不新增状态码、阶段码或事件码，统一使用 `NCR_STAGE_SEAL`（5）。任何拒绝均满足 `steps = 0`、`effects = 0`，不启动终结器线程，不调用宿主追踪钩子，并保持目录处于可继续封闭的状态。参数与状态按固定顺序判定：

| 判定阶段与拒绝原因 | 状态 | 快照健康与处置 |
| --- | --- | --- |
| 第 1 步（入口格式校验）：`profile` 为空、`size` 不符、`reserved` 非零、`capabilities` 为 0；或在仅含已知能力位时 `PLATFORM_EVENT_TRACING` 未配 `RUNTIME_LIFETIME`、限额越界、`tracing` 空／非空不匹配、`tracing` 字段或必填钩子非法 | NCR_BAD_ARGUMENT | UNKNOWN / UNKNOWN |
| 第 1 步：`profile->version != NCR_PROFILE_VERSION` 或 `tracing->version != NCR_TRACING_PROVIDER_VERSION` | NCR_VERSION_MISMATCH | UNKNOWN / UNKNOWN |
| 第 2 步（句柄与所有权）：非法句柄、已退役句柄、错线程／重入／已故障上下文 | NCR_BAD_ARGUMENT / NCR_STALE_HANDLE / NCR_WRONG_STATE | 按原句柄规则 |
| 第 3 步（目录状态）：空目录，或目录已由 `seal`、`seal_static`、`seal_profile` 任一操作封闭 | NCR_WRONG_STATE | HEALTHY / CONTINUE |
| 第 4 步（能力与目标准入）：含未知能力位、Wasm32 等不支持目标、目标机器冲突或缺少已认证的 .NET 10.0.14 CoreLib | NCR_UNSUPPORTED | HEALTHY / CONTINUE |

`seal_profile` 成功后，直接调用 R0 `close` 返回 `NCR_WRONG_STATE`；必须调用 `request_close` 并通过 `advance` 推进至 `NCR_EVENT_CLOSED`。托管终结器未处理异常会封闭域健康状态（`NCR_HEALTH_FAULTED` / `NCR_DISPOSITION_CLOSE_ONLY`），并将首因 `NCR_CALLBACK_FAILED` 写入终态 `NCR_CloseReport`（不返回 `NCR_OK` 或 `NCR_MANAGED_EXCEPTION`）。

外部追踪与资源排空遵循单次释放不变量：`register_source` 返回 `NCR_OK` 但写出 `*native_handle == 0` 视作 `NCR_CALLBACK_FAILED` 并立即回滚，不调用 `revoke_source` 或 `release_source`；`poll_quiescent` 返回非 `NCR_OK` 时视为未静默、锁存 `NCR_CALLBACK_FAILED` 且绝不调用 `release_source`；静默且在途回调归零后最多调用一次 `release_source`，若返回非 `NCR_OK` 或 `*outcome` 为 `NCR_TRACE_OUTCOME_UNKNOWN`、`NCR_TRACE_OUTCOME_FAILED` 或非法值，则将 `NCR_CALLBACK_FAILED` 写入 `NCR_CloseReport`、绝不重复释放，并继续完成其余资源与终结器退役以交付 `NCR_EVENT_CLOSED`。`NCR_TracingHostGate` 的异步回调钩子不修改线程诊断：无效参数返回 `NCR_BAD_ARGUMENT`，已退役登记返回 `NCR_STALE_HANDLE`，撤销中或同线程租约不符返回 `NCR_WRONG_STATE`。

### 怎样读取失败

`failure_info` 的返回值描述本次读取是否成功。读取成功后 `NCR_FailureInfo.status` 才描述被查询的失败。先传 `NCR_FAILURE_VERSION` 和零容量查 needed，再传足够字节的记录区。错误版本、缺少 needed、非零容量配空指针或记录区和 needed 重叠，不提交记录或长度。短缓冲不写半条记录。查询成功或失败都保留原快照。文本和结构化记录的清除时机见 [ABI](ABI.md)。

| 字段 | 解释 |
| --- | --- |
| version、size、request_id | 记录版本和字节数。失败请求有非零标识，用于关联该次读取。无记录时 status 为 NCR_OK，stage 为 NCR_STAGE_NONE |
| context、image、method、token | 可用时给出当时的句柄和方法 Token，未知为 0。关闭后它们仅能用于比对，不能作为访问资格 |
| stage | NCR_STAGE_QUERY、CREATE、CLOSE、LOAD、SEAL、RESOLVE 对应各自操作。NCR_STAGE_INVOKE 表示调用边界，NCR_STAGE_PREPARE 表示验证和生成，NCR_STAGE_EXECUTE 表示执行阶段。各常量都带 NCR_STAGE_ 前缀 |
| file_offset、il_offset、steps | 文件内位置和方法 IL 内位置分别以字节计。未知位置用 UINT32_MAX，零是有效位置。steps 是本次已经执行的原始指令数 |
| effects | 位掩码。NCR_EFFECT_ENTERED 为 1，NCR_EFFECT_MAY_HAVE_WRITTEN 为 2，NCR_EFFECT_RESULT_COMMITTED 为 4。进入、可能写入和提交结果分别判断，不能相互推导 |
| health、disposition | 失败返回时的健康与允许动作。NCR_HEALTH_UNKNOWN、HEALTHY、FAULTED 分别表示未知、健康、故障。NCR_DISPOSITION_UNKNOWN、CONTINUE、CLOSE_ONLY 分别表示无可用结论、允许下一次独立操作、仅可诊断和关闭。各组共用相应前缀 |

### 同一上下文能否继续使用

先保存快照，再依处置字段和当前上下文状态决定下一步。CONTINUE 不能授权自动重放。UNKNOWN 时不得靠文案推断执行资格。成功关闭保留失败当时的快照，重新创建后旧标识仍然失效。

- 调用实参数量错误停在 INVOKE。准备时发现合法但未支持的指令停在 PREPARE。例如 `Probe.ViaField` 的首个指令位置是 0。两者均没有进入目标，输出不变。
- 执行预算用尽停在 EXECUTE，状态为 NCR_LIMIT_EXCEEDED，steps 为 1,000,000，位置指向下一条未执行的原始 IL，effects 仅含 ENTERED。R1 标量方法没有可观察的外部写入或待展开的异常清理，允许下一次独立请求。该结论不延伸到后续带对象、服务和回调的执行路径。

## NY23 历史编号

以下编号只适用于原八符号接口，不能按数值映射到新协议。

[函数签名](novaclr.h) · [调用约定](ABI.md) · [排障](../operations/troubleshooting.md)

| 值 | 标识 | 触发条件 | 调用方处理 |
| ---: | --- | --- | --- |
| 0 | OK | 当前操作成功 | 只消费本次声明的输出 |
| 1 | ABI_MISMATCH | 主版本不一致 | 换成配套头和库，禁止继续调用 |
| 2 | INVALID_ARGUMENT | 无效参数、句柄、所属上下文或代次 | 核对生命周期与输入，不复用旧句柄 |
| 3 | INVALID_IMAGE | 映像、表索引、指令边界或栈结构非法 | 保存哈希与位置，更换有效输入 |
| 4 | RESOLUTION_FAILED | 按指定映像解析时找不到唯一类型、重载或成员，或在解析阶段定位依赖失败 | 检查完整签名、类库版本和装载清单 |
| 5 | UNSUPPORTED | 输入合法，所需能力尚未提供。调用时缺少唯一可用的外部实现也可能返回此码 | 检查支持矩阵、依赖是否缺失或重复加载，不静默替换其他运行时 |
| 6 | EXECUTION_FAILED | 未处理的托管异常或内部执行失败 | 保存诊断，核实已发生的副作用 |
| 7 | LIMIT_EXCEEDED | 指令、栈、空间等资源预算耗尽 | 停止执行，定位消耗来源 |
| 8 | INVALID_STATE | 错误线程、重入、重复创建或活动中销毁 | 回到所有者线程或等待排空 |
| 9 | BUFFER_TOO_SMALL | 诊断目标容量不足 | 按 needed 调整并重新读取 |

返回码只描述单次调用。负例得到预期拒绝可以通过测试。不得把未支持的目标功能列作已支持。已有编号不可复用。
