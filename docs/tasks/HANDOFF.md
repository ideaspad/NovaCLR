# 开发交接 · 2026-12-31

## 2026-12-31 Wave 8 ADR-0032 采纳实施（Option C：`NCR_ApiR9` Phase C1 + Phase C2 / `TEST-080.4`）与全阶段同源基线（final11）

**2026-12-31 Wave 8 实施结案（[ADR-0032](../adr/0032-finalization.md) 正式由 `Proposed` 转为 `Accepted`，交付 Option C Phase C1 + Phase C2 并以真实 Win32 ETW 闭合 `TEST-080.4`）与全阶段 15 路同源复验（final11）。** [同源双配复验与隔离安装证据](../evidence/kernel-r5.md)已记录本轮唯一权威构建（`E:/nova-sw-integrator/final11`，`source-{Debug,Release}.json` 377 文件均为 `5e389cda0c43b17838e8ada4dc5deacd5e0a5f3f3277606ef88936da5730a130`）：双配置 CTest 各 **114/114 PASS**（合计 **228/228**，`/W4 /WX` 零警告，新增 5 项 Wave 8 永久 CTest）、精确头依赖 **109 生产单元**（107 运行库 + 2 AOT 工具，149 头）、归档与接口审计 **107 个 x64 生产对象且公开 C ABI 仅 `ncr_query`（0 UCRT 泄漏、0 `advapi32` 导入、`Threads::Threads;bcrypt` 不变）**、`verify_install.py --toolchain msvc --aot-tool` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0。本轮全部交付经双路独立只读健全性审计确认 SOUND（0 遗留缺陷），严格守住 R0..R8 默认封闭与 `SR.UsingResourceKeys() == false` 原版 IL 原则：（1）**`NCR_ApiR9::seal_profile` 协议与契约同步**：[api.h](../../include/novaclr/api.h)（`af03ea36...`）新增 152 B/80 B R9 表尾与 5 个零填充结构，同步 [ABI 契约](../contracts/ABI.md)、[状态码](../contracts/error-codes.md)、`scripts/check_docs.py`（19 声明 + `ABI_SAMPLES[8]`）、`test_contract_docs.py` 与 `kernel.profile_abi`；**42/42 R0..R9 双向重链**（含 `--r8 final10 --r9 final11`）与 Wasm32 R9 布局 `[20,40,44,48,64,76,80,32,96,28,52]` 双配通过；（2）**Phase C1 统一协作终结会话（`NCR_CAP_RUNTIME_LIFETIME`）**：单一共享 `ExecutionGate` 统一 `CooperativeDriver` + `FinalizerExecutor`（硬编码 `LifetimePlanOptions{false, false}`、`SyncScope` 覆盖 `host_publish`、增量 `fell_back = true`、准备期事务性传递终结发现与固定、ECMA-335 `CallVirt` `arg 0 = NonNull`、终结未处理异常经 `NCR_CloseReport` 交付 `NCR_CALLBACK_FAILED`、关闭不代跑用户终结器），`kernel.finalizer_unified` 8/8 × 3 轮压测全绿；（3）**Phase C2 受控平台事件追踪与 `TEST-080.4` 闭环（`NCR_CAP_PLATFORM_EVENT_TRACING`）**：落地 24 项高位服务 `0x80000201u..0x80000218u`（`src/bcl/net10/tracing_services.{h,cpp}`，`kernel.tracing_services`）、`TracingSession` ↔ `vm::ResourceOwnershipTable` 桥接（`src/runtime/tracing_session.{h,cpp}`，`kernel.tracing_e2e`）及 **7/7 真实 Win32 `advapi32` ETW 端到端场景（`kernel.tracing_win32_etw`）**，闭合 `TEST-080.4`；（4）**硬边界与打包补全**：R6 静态 AOT 严格执行子方案 B-1（`protocol = 3`、`NCB1` `0u`、`plan.tracing_enabled` 拒检、`ncr_aot.exe` 2/2 正例 + 26/26 负控）、Wasm32 **8/8** 全绿（`105` 单元 / `105` 对象 / 仅 `ncr_query`，含 `verify_profile_wasm` Node + HeadlessChrome/159 `R9 PROFILE UNSUPPORTED OK`）、`PinningRequired`/`ComInteropRequired`/实验开关/`0x0600058a` 维持硬拒绝、`pack.py` 补全 3 个 `NullableBorrows` 源文件（R8 本地包 **935 文件 / 912 源**，独立解包复跑 `ref_fields.ps1 -Suite NullableBorrows` D+R 40/40 PASS）。同源 `final11` 五维迁移与全阶段验证：**R0..R8 默认宿主零回退零蔓延**（`surface` `5,322/5,322` 与 `final10` 逐行一致、`3,438 MATCH` / `1,122 direct_all_match` / `0 DIFFER`、默认 R5 `188/232`、`extensions` 参数 `320/320`、`readonly_signatures` `45/45`、TEST-050 `1,042/1,436` [`C# 1–13` 628/628 100%]、Wave 7 A/B/C 与 18/18 核心回归 100% PASS、R6/R7/R8/`release_sdk` 100% PASS、`product.py` 仍诚实报告 exit 3 / 11 项发布判据未闭合）；**R9 显式配置实证**：纯 C11 实时推进 `42/42` 与独立纯 C11 新目录复跑（`0` 私有头，Part 1 136/136 + Part 2 R9 C1/C2 3/3 套件 D==R）验证 `DirectEventSource` 仅在 C2 通过、C1 6/6 `.NET 10.0.14` 参照逐位一致、`060039e8` 在 C2 实测清除并诚实推进至下游非 ADR-0032 边界（`06000909` / `06003e16 IL_0072` / `06000286`），`TEST-080.4` 真实平台提供方闭环已成立。保留工作区既有未跟踪文件 `src/interp/内部 header.h`（14 B，`aecb9819...`），按用户要求未执行任何 `git commit`/`push`（工作树仍未提交）。后续推进路径：（a）完成无先验上下文的第三方独立接手复跑（入口见[实施单](077-r5-closure.md)及 `E:/nova-sw-t80-wait-oracle/final11-replay/run_final11_replay.ps1`）并逐项核对 `product.py` 11 项发布判据以签署 TASK-071 / TASK-076..080 结案；（b）针对 C2 清除 `060039e8` 后下游真实暴露的非 ADR-0032 边界——`0x06000909` `SR`/`ResourceManager` 反射与资源链、未获批的 `0x0600058a` 环境变量边界、`SharedArrayPool<T>` 9 项非追踪 OS/通用壁垒（含泛型 `Interlocked::Exchange<T>` `0x06003e16`、`GetCurrentProcessorNumberEx`、`GetEnvironmentVariable`、`Stopwatch`、`GC::GetGCMemoryInfo`）、`Lock::TryEnterSlow` `0x0600402e` 及继续硬封闭的 `PinningRequired`/`ComInteropRequired` 与 `surface` 余下 `390` 条非 ADR-0032 调用——按各自设计决策顺序独立评估；（c）待用户指示后执行可重建 Git 基线整理与提交。TASK-071 与 TASK-076 至 TASK-080 保持 ACTIVE，尚未独立接手。

## 2026-12-31 Wave 7 三组首拒清零、ADR-0032 评审材料与全阶段同源基线（final10）

**2026-12-31 Wave 7 实施结案（Group A + Group B + Group C 全部 116/116 目标 `surface` 首拒清零）与全阶段 14+ 路同源复验（final10）。** [同源双配复验与隔离安装证据](../evidence/kernel-r5.md)已记录本轮唯一权威构建（`E:/nova-sw-integrator/final10`，`source-{Debug,Release}.json` 368 文件均为 `bd83f924a42502092349a60af5c5a1d58ec0be84ca98bd1d308267fe1b2973d3`）：双配置 CTest 各 **109/109 PASS**（合计 **218/218**，`/W4 /WX` 零警告，新增永久 CTest `kernel.array_get_value`）、精确头依赖 **107 生产单元**（105 运行库 + 2 AOT 工具，147 头）、归档与接口审计 **105 个 x64 生产对象且公开 C ABI 仅 `ncr_query`（0 UCRT 泄漏）**、`verify_install.py --toolchain msvc --aot-tool` 退出 0。本轮在严格保持 [ADR-0032](../adr/0032-finalization.md) 为 `Proposed` 且逐字节冻结（`a62c370c...`）的前提下，交付四项核心成果并全部经独立只读健全性审计确认 SOUND（0 缺陷）：（1）**Group A（`06008369` `BitCast` 100 -> 0）**：在不放宽 `src/bcl/net10/bit_cast.h`（逐字节冻结）的前提下，于 `src/il/{verify,borrow}.{h,cpp}` 与 `src/prepare/managed_plan.cpp` 实现纯调用者无关的闭合类型死分支裁剪及主 `analyze` 后置 `InternalError` 不可弱化锁，扩充 `bit_cast_identity_test.cpp`，通过 584/584 位级差分、142+96+64 对抗探针及 `{8,8}`/`{4,8}`/`{4,4}` 三目标矩阵；（2）**Group B（`06000266` `Array::InternalGetValue` 12 -> 0）**：落地 `Service::ArrayGetValueQuery` + `Service::BoxArrayElement`（无原始指针映射、`.read_only()` `ReferenceView`、`byte_distance` 精确步长、空 `Nullable<T>` 零分配、GC 安全重导与 OOM/步限恢复）及 `field_facts.cpp`/`facts.cpp`/`plan_graph.h` 范围守卫补强，4 组合 136 行公开 C ABI 验证 `ref_0266: 128 -> 0`、直接 `MATCH` 跃升至 `44`/配（**176/176**）；（3）**Group C（`0600A28C IL_0039` 4 -> 0 及全部 6 处 CoreLib 受限只读位点）**：落地 `ConstrainedReadonly` 三层证明（`virtual_writer.h`/`verify.cpp`/`transfer.cpp`/`slot_code.cpp`/`call_driver.cpp`，零 IR/AOT 格式变更），双配公开 C ABI 验证直接 `MATCH` **280/280**（含控制流重排等价程序集与 `0600A2CB` `Array.IndexOf<double/float>`）、`0600A28C_IL0039` `176 -> 0` 及 12 类对抗负控 **96/96** 全拒；（4）**Wave 7.1C ADR-0032 决策材料**：交付经独立审计的 [ADR-0032 评审决策材料](../evidence/adr-0032-decision.md)（含 `final10`/`final9` 首拒面、3,860 次 5 模式实测灵敏度对照、四轴边界、八维缺口、三条负责人裁决轴、方案 A–D 权衡及七角色签字清单）。同源 `final10` 全阶段实测：**`surface` `final9 -> final10` 5,322 行逐行对照确认 `match_stable = 3,438`、`still_rejected_moved = 116`（A/B/C 116/116 100% 清零）、`same_rejection = 1,768`、`regression = 0`、`differ = 0`、`spillover = 0`、`direct_all_match = 1,122`（`direct_il_lost = 0`），ADR-0032 占比升至 `1,494 / 1,884`（`79.3%`，`497` 声明；`--extra` `514/548 = 93.8%` 仅余 `34` 条非 ADR-0032、`--numeric` `980/1,336 = 73.4%` 余 `356` 条），总非 ADR-0032 压降至 `390` 条**；**独立纯 C11 新目录复跑**（`0` 私有头）**68/68**/配（136/136，D == R `host.log` 逐字节一致）验证 A/B/C 正例由 `final9` 拒检翻转为 `final10` `.NET 10.0.14` 逐位 `MATCH`、全部负控零步拒绝；**默认 R5 保持 `188/232`**（44/44 全指 `060039e8`）、**`extensions` 参数 `320/320`**、**`readonly_signatures` `45/45` 0 延迟拒绝**、**TEST-050 维持 `1,042/1,436` 零回退**（`C# 1–13: 628/628 = 100.0%` 零拒绝，`C# 14: 414/808 = 51.2%`，`five` `344/394 = 87.3%` 为 ADR-0032）、**TASK-080 20/20 CTest + 纯 C11 12/12 负控 + AOT 84/84 全绿**、**Wasm32 7/7 100% 绿灯**（`103` 单元 / `103` 对象 / 仅 `ncr_query`，Node + HeadlessChrome/159）、x64 **R6**（76 变异、`shapes` 36/36、`compat` 20/20、`cost` 14 拒检、`coverage/il` 218/219）、**R7**（14/14 套件含 R6 `-LegacyPrefix` 重链 + `verify_deferred` 16×3 + 72/72 CTest D+R）与 **R8 / 发行包**（`release_sdk` 9/9、`pack --stage R8` 923 文件 / 900 源 17/17、`product` 6/6 及全部 R8 回归）100% 通过。另已完成只读 P0 可重建 Git 基线清点审计（`E:/nova-sw-spec-audit/git_baseline_curation_audit.md`，将 `HEAD 0368fc2` 上 1,051 项工作树文件互斥归类为 36 项修改 + 1,012 项必需未跟踪源/测/文档 + 1 项待核未注册 R6.1 测试 `tests/kernel/batch/batch_test.cpp` + 1 项须保留未修改且排除提交的哨兵 `src/interp/内部 header.h` + 1 项重复孤儿 `tests/kernel/gc/WeakReferenceCases.cs`，另列 55 项 `.gitignore` 构建残留；本轮未执行任何 `git commit`/`push`）。后续推进路径：（a）**首要治理动作**：由项目负责人基于 [ADR-0032 评审决策材料](../evidence/adr-0032-decision.md) 裁决三条轴（终结调度、允许的宿主组合、真实平台清理与 `TEST-080.4`），直接决定默认 R5 44/232、TEST-050 344/394 与 `surface` 1,494/1,884 去留；（b）**若继续在 ADR-0032 `Proposed` 下推进剩余 `390` 条非 ADR-0032 `surface` 调用**：`--extra` 仅余 34 条（6 处位点），`--numeric` 剩余 356 条以真实 OS/文化/裸指针边界为主（含 `0600058a` 102c + 20 TEST-050 可评估封闭默认空环境只读方案，而 `Lock::TryEnterSlow` 30c、`06001A23` 6c、`06000506` 8c 与 `11000374`/裸 `uint*` 均已取证为非 Wave 7 边界）；（c）完成无先验上下文的第三方独立接手复跑，以及按项目负责人确认执行可重建 Git 基线整理。复跑入口见[实施单](077-r5-closure.md)与 [Wave 7 计划](076-surface-plan.md)。TASK-071 与 TASK-076 至 TASK-080 保持 ACTIVE，尚未独立接手。

## 2026-12-31 Wave 7 实施计划与历史日志复核

下一步按[实施计划](076-surface-plan.md)从仓库根执行 `python -B scripts/check_docs.py`，冻结改动前对照。TASK-076 先记录 BitCast 实际闭合类型，再分别复现数组取值和泛型只读调用。TASK-079、080 同步整理默认宿主授权缺项，ADR-0032 仍为 Proposed。

计划作者仅重放 final9 两批双配置日志并核对摘要。每个配置均为 3,438/5,322 MATCH、1,122 个声明全部匹配且有直接进入证据，0 DIFFER。三组首拒涉及 116 次调用。未重新运行内核，未做隔离构建或独立接手，任务状态不变。

## 2026-12-31 默认 R5 的通用能力、TASK-080 内部语义与全阶段同源基线（final9）

**2026-12-31 Wave 6 通用能力收口、TASK-080 内部生命周期与 R5–R8 / Wasm32 / `release_sdk` 全量 8 路独立同源复验（final9）。** [同源双配复验与隔离安装证据](../evidence/kernel-r5.md)已记录本轮唯一权威构建（`E:/nova-sw-integrator/final9`，`source-{Debug,Release}.json` 均为 `7360e46c8546718e0c944c80b1da8b5cb4519481258a85db98c1eee532e8f839`）：双配置 CTest 各 **108/108 PASS**（+11 项新测试，`/W4 /WX` 零警告）、精确头依赖 **107 生产单元**（105 运行库 + 2 AOT 工具）、归档与接口审计 **105 个 x64 生产对象且公开 C ABI 仅 `ncr_query`（0 UCRT 泄漏）**、`verify_install.py --toolchain msvc --aot-tool` 退出 0。本轮在严格保持 [ADR-0032](../adr/0032-finalization.md) 为 `Proposed` 且公开 C ABI 零终结器/弱引用/ETW/EventPipe/环境变量放行的前提下，完成 3 条主线并全部通过独立只读健全性审计与 4 配置对抗/篡改验证（`816/816` 正例 + `24/24` 准备负控 + `48/48` 计划篡改组，0 遗留健全性缺陷）：（1）**Track 1 固定视图与 `localloc` 组合**：打通 `0x110001e8`（`LocalAllocPlan` + `PinnedStringView`，`refcheck` `Dict` 越过 `110001e8` 进至 `11000eb9` `RandomizedStringEqualityComparer::.ctor`）、`0x11000021`（`Service::PinnedArrayView` + 倒计数 `BelowLength` + `Char::IsLatin1` + `cli_tables.cpp` `#US` `low >= 0x80` 修正，默认宿主解锁全部 12/12 `String::Trim*` 与 12 项 `Char::Is*`）及 `0x110001df`（双固定 `CompareOrdinalHelper` + `ManagedOp::AddressLoad`）；（2）**Track 2 TASK-080 内部生命周期**：按 [DESIGN-036](../design/036-weak-lifetime.md) §6/§7 完成 `PreciseHeap` 重复登记/抑制计数、反序依赖链、全量/增量一致、[外部资源所有权](../../src/vm/resource_ownership.cpp)（`kernel.resource_ownership`）、全部 22 项 CoreLib 生命周期原语纯 `const` 站点校验（`default_authorized = false`）、严格内部选择启用的终结/弱引用/依赖句柄/CWT 运行路径（`kernel.{cwt_lifetime,finalizer_oracle,finalizer_override}` + `verify_cwt_lifetime.ps1` 11/11 参照一致）及静态 AOT `NCB1` 终结边界拒检（`kernel.finalizer_aot`），独立纯 C11 公开 ABI 负控确认 12/12 入口在 R1 `invoke_i32` 与 R8 `invoke_values` 均零步零效果拒绝（`TEST-080.4` 平台资源登记仍诚实阻断于 ADR-0032）；（3）**Track 3 非 ADR-0032 `surface` 收口与健全性加固**：落地 `0x06001982` `IndexOfAnyExcept`（`kernel.index_of_any_except`）、`Service::ByteDistance`（`Overlaps`）、认证 `SZArrayHelper<T>` 5 个泛型数组接口分派与 `DispatchPlan::factories_` 映射、`ValueListBuilder`/`ValueStringBuilder::AsSpan` 及虚接口借用返回（`readonly_signatures` 由 `35/45` 跃升至 **`45/45`，0 延迟拒绝**）、`TryParseDecimal`/`TryParseFloat`/`Enum::Parse` 写摘要、`RuntimeType`/`Enum`/`Array` 认证投影与 `ArrayAssignmentProof::fold`、修正 `src/ir/checked.h:204` `meet_fact` 格健全性缺陷并新增 6 项验收 CTest（`seal_eviction_order`、`borrow_stack_growth`、`callback_controls`、`finalizer_override`、`managed_poll_budget`、`shadow_failfast`）。同源 `final9` 实测结果：**`surface` 合并跃升至 `3,438/5,322 MATCH`（较 `final8` `+115`，较 `final5` `+241`，较 `final2` `+909`）、`1,122` `direct_all_match`（较 `final8` `+50`，较 `final2` `+269`）**（`--extra` `1,594/2,142` 仅余 `46` 条非 ADR-0032、`--numeric` `1,844/3,180`，Release == Debug 零差异，0 `DIFFER`，10 个诊断桶归零，余下 `1,884` 条拒绝中 `1,384` 条 `73.5%` 为 ADR-0032，非 ADR-0032 压降至 `500` 条）；**默认 R5 保持 `188/232`**（44/44 全指 `060039e8`）与 **`extensions` 参数 `320/320`**、**TEST-050 维持 `1,042/1,436 match` 零回退**（`five` 余下 `344/394 (87.3%)` 为 ADR-0032 + `30` `Lock::TryEnterSlow` + `20` `0600058a IL_0049`）；**Wasm32 7/7 100% 绿灯**（`verify_wasm_graph` **103 单元 / 103 对象 / 仅 `ncr_query`**、`verify_wasm` 基础与 `--aot-tool`、`verify_timer_wasm`、`verify_target_layout` D+R，Node + HeadlessChrome/159）；x64 **R6**（76 变异、`shapes` 36/36、`compat` 20/20、`cost` 14 拒检、`coverage/il` 218/219）、**R7**（14/14 套件含 R6 `-LegacyPrefix` 重链 + `verify_deferred` 16×3 + 72/72 CTest D+R）、**R8 与发行包**（`release_sdk` `build --aot-tool` + `verify` + `test_release_sdk.py` 9/9、`pack --stage R8` 922 文件 17/17、`product` 6/6 与全部 R8/BCL/类型/VM 回归）全部 100% 通过。保留工作区既有未跟踪文件 `src/interp/内部 header.h`。后续推进路径：（a）核心治理决策为评审 [ADR-0032](../adr/0032-finalization.md)（裁定默认宿主是否开放终结线程、平台事件源/ETW 与 `TEST-080.4` 平台资源登记，直接决定 R5 默认 44/232、TEST-050 344/394 与 `surface` 1,384/1,884 去留）；（b）若在保持 ADR-0032 `Proposed` 下继续压降 `surface` 剩余 `500` 条非 ADR-0032 拒绝（`--extra` 仅 46 条、`--numeric` 454 条），优先项为 `06008369` `BitCast`（100c）、`11000374` `NumberBuffer` `byte*`（76c）、`060029BA`/`0471`/`047D`/`0475` 裸 `uint*`（114c）及 `06000266`/`06001AEE`/`06003B19`（32c extra），并单独评估 `0600058A IL_0049`（102c + 20 TEST-050）与 `0600402e`（30 TEST-050）两处真实 OS/平台边界。复跑入口见[实施单](077-r5-closure.md)。TASK-071 与 TASK-077 至 080 保持 ACTIVE，尚未独立接手。

## 2026-12-31 默认 R5 的通用能力与全阶段同源基线（final8）

**2026-12-31 Wave 5 通用能力深化与 R5–R8 / Wasm32 / `release_sdk` 全量同源复验（final8）。** [同源双配复验与隔离安装证据](../evidence/kernel-r5.md)已记录本轮唯一权威构建（`E:/nova-sw-integrator/final8`）：双配置 CTest 各 **97/97 PASS**、精确头依赖 **106 单元**、归档符号审计 **104 个 x64 生产对象且公开 C ABI 仅 `ncr_query`**、`verify_install.py --toolchain msvc --aot-tool` 退出 0（含 76 项静态证明变异与 8 项依赖负控）。本轮在保持 ADR-0032 默认拒绝不变的前提下落地 8 项通用能力并全部通过独立只读声音审计与 **520/520** 对抗/篡改测试：（1）修复 `src/prepare/pinned_string.cpp` Emscripten 告警并新增通用多点 `LocalAllocPlan` + `Numeric::MulOvfUnNativeI32`（`kernel.local_alloc_plan`，4 种 Roslyn `stackalloc` 形状含 `.try`，同步更新 `coverage/il/managed.py` 确认非逃逸 `CopiedBuffer` 编码）；（2）放行值类型实例 `out` 局部写摘要（`apply_output_summary` + `plan_graph.h`）；（3）`Unsafe::BitCast<TFrom, TTo>` 4 指令同类型恒等传递与 `fully_covered()` 跨类型重解释（`kernel.bit_cast_identity`）；（4）RuntimeType/Exception/Array 认证投影（`060005a4`/`06000883`/`06000884`/`0600026c`/`0600026e` + `is_byref_like` 防御）；（5）`060034b5` `CultureData::GetLocaleInfoExInt` Win32 PAL（320/320 实测一致，并用显式循环/`reserve`+`push_back` 消除 UCRT `wmemchr`/`wmemset` 泄漏）；（6）无符号位运算/取余 `BelowUnsigned`、RVA 字节表上界、`SpanLength` 传播、`FactKind::Type`、`String::get_Chars` 边界推理及 `NormalFields::spec_table` 推测实例化保护（修复并双配通过 `verify_countdown.ps1` + 补入 `framework_facts_test.cpp` 回归）；（7）`RuntimeHelpers::GetElementSize`、`Buffer::{BlockCopy,GetByte,SetByte}`、`Service::BoxValue`（`06000535`）与 `Service::ProbabilisticCharSearch`（`060019b7`/`060019c3`）；（8）Pass-1 签名检查期非托管指针误报 `BadImage` 修正，并同步更新 `ProofCases.cs`（`verify_closure.ps1` 双配通过）与 `tests/kernel/surface/trace.cpp:130`。同源 `final8` 实测结果：**`surface` 合并跃升至 `3,323/5,322 MATCH`（较 `final5` `+126`，较 `final2` `+794`）、`1,072` `direct_all_match`（`+219` vs `final2`）**（`--extra` 1,526/2,142、`--numeric` 1,797/3,180，Release == Debug 零差异，非 ADR-0032 拒绝降至 `581` 条，Wave 5 全部目标阻塞位点归零）；**TEST-050 维持 `1,042/1,436 match` 零回退**，`five` 较 `final5` 再前移 30 条（`MixedCases::ScalarProperty` 进至 `060039e8`、`G3`/`G4` 越过 `060034b5` 与 `localloc` 进至 `0600058a IL_0049`），**ADR-0032 占比升至 `344/394 (87.3%)`**，常规 CLI/IL/BCL 阻塞清零（仅余 `Lock::TryEnterSlow` 与 `Environment::GetEnvironmentVariableCore` 2 处真实 OS/平台边界共 50 条）；**Wasm32 彻底恢复 100% 绿灯**（`verify_wasm` 基础与 `--aot-tool`、`verify_wasm_graph` 102 单元、`verify_target_layout` D+R、`verify_timer_wasm` Node+Chrome 全通过）；x64 **R6**（含 `shapes` 36/36、`compat` 20/20、`cost`、`coverage/il` 218/219）、**R7**（14/14 套件 + 19/19 CTest D+R）、**R8 与发行包**（`release_sdk` `build --aot-tool` + `verify` + `test_release_sdk.py` 9/9，及全量独立 R8/BCL/类型/VM/打包回归）全部 100% 通过。保留工作区既有未跟踪文件 `src/interp/内部 header.h`。后续若继续推进：核心决策为评审 [ADR-0032](../adr/0032-finalization.md)（决定 R5 默认 44/232、TEST-050 344/394 与 `surface` 1,418/1,999 终结/ETW 路径去留）；若继续压降剩余 `581` 条非 ADR-0032 `surface` 拒绝，优先处理 `06001982`（108c 整数 `Parse` 服务授权）、`0600058a IL_0049`（102c + 20 TEST-050 环境变量边界）及 `Decimal`/`UInt128` 裸指针/未初始化局部地址路径。复跑入口见[实施单](077-r5-closure.md)。TASK-071 与 TASK-077 至 080 保持 ACTIVE，尚未独立接手。

## 2026-12-30 默认 R5 的通用能力

**2026-12-30 Wave 4 / 4B 通用能力扩面与 `surface` / TEST-050 复验（final5）。** [同源双配复验与隔离安装证据](../evidence/kernel-r5.md)已记录本轮统一构建（`E:/nova-sw-integrator/final5`）：双配置 CTest 各 **95/95**、精确头依赖 **105 单元**、`verify_install.py --toolchain msvc --aot-tool` 退出 0（103 个 x64 归档对象，公开 C ABI 仅 `ncr_query`，含 76 项静态证明变异与 8 项依赖负控）。本轮 8 项通用能力全数通过独立声音审计与 440/440 对抗测试，保持 ADR-0032 默认拒绝不变：（1）跨调用 `ReadOnlySpan<T>`/`AsBytes<T>` 借用传播、128 槽前向 CFG 只读 `MemoryMarshal::GetReference` 消费证明与有符号 `AddBytesNativeInt`；（2）`GC::AllocateUninitializedArray`/`AllocateArray`（`06000615`/`06000607`）非固定向量投影；（3）`PinnedStringView` `finally`-only EH；（4）ECMA-335 接口/泛型 `Family` 访问、死块 `conv.u`/`0x0f` 与通用只读 `initonly` `ldflda` + `WriteSummary::is_readonly(0)`；（5）52 项 `Math`/`MathF` 叶子内建与有界 `BitConverter::To*` `ArrayByteSlice`（`kernel.math_bitconverter`，同步将 `ConfigurationCases.cs` 哨兵改为用户 `InternalCall`）；（6）递归区间覆盖 `ManagedLayout::fully_covered()`、`const`-正确 `is_byref_like`、默认受拒 `Service::ReinterpretValue` 与安全清零 `Service::SkipInit`。实测结果：`surface` 合并达到 **3,197/5,322 MATCH（较 `final2` `+668`）**、**1,033 `direct_all_match`（`+180`）**（`--extra` 1,448/2,142、`--numeric` 1,749/3,180，两配零差异，非 ADR-0032 拒绝由 2,103 压降至 649）；TEST-050 维持 1,042/1,436 match 零回退，`five` 较 `final4` 再前移 30 条（`G3`/`G4` 清除 `06001ae7` -> `060034b5`，`MixedCases::ScalarProperty` 清除 `06000615` -> `060005a4`，仅余 3 处非 ADR-0032 共 60 条）；`refcheck` `Dict` 连过 `110001e6` 与 `0600a4bd` 进至 `110001e8`（`capture=0, verify=0, require_all=3`）；x64 R6（含 `shapes` 36/36、`compat` 20/20、`cost`、`coverage/il` 218/219）与 x64 R7（14/14 套件 + 16/16 CTest）全部通过。已知待修：Wasm32 Emscripten `-Werror,-Wmissing-field-initializers` 在 `src/prepare/pinned_string.cpp` `AbsVal::scale_origins` 处单文件报错（102/103 单元通过），将作为下一波首项修复并重跑 Wasm32 套件；下一波主攻通用 `localloc`（194c）、`BitCast`（144c）、`060005a4`/`06000883`/`0600026c`（46c + 10 TEST-050）与 `060034b5` Windows 区域整数查询（20 TEST-050）。复跑入口见[实施单](077-r5-closure.md)。TASK-071 与 TASK-077 至 080 保持 ACTIVE，尚未独立接手。

**2026-12-30 R5 非 ADR-0032 缺口收口与 R6/R7/R8 回归复验（final4）。** [同源双配复验与隔离安装证据](../evidence/kernel-r5.md)已记录本轮统一构建（`E:/nova-sw-integrator/final4`）：双配置 CTest 各 **94/94**、精确头依赖 **105 单元**、`verify_install.py --toolchain msvc --aot-tool` 退出 0（103 个 x64 归档对象，公开 C ABI 仅 `ncr_query`）。本轮在保持 ADR-0032 默认拒绝不变且全量通过 376/376 独立对抗审计的前提下，落地 5 项通用能力：（1）`RuntimeHelpers::InitializeArray`、`params ReadOnlySpan<T>` `ldsflda` RVA 跨度（含独立 `readonly_static_field` 字段借用回调）与 `String::CreateFromChar`；（2）C# 14 `allows ref struct` 同块 `box; brfalse/brtrue` 空检查；（3）`SpanHelpers::IndexOf`、`Span<T>::ToString`、非扩宽只读 `Unsafe.As`（`Service::ReadonlyBytes`）、`table_backed` `Type::op_Equality` 折叠、无条件 `sizeof !!T`、无 `.cctor` ISA 折叠及跨解释/AOT 的 `Op::AddNativeI32`（`kernel.span_search`）；（4）`RuntimeAssembly::get_FullName`（`060085d8`）认证视图与类字段 `ldflda`/`AtomicReferenceView` 非空传播；（5）有界 `PINNED(BYREF(char))` 字符串固定视图及按 IL 偏移限定的 `AddressNull/Cast/Scale/Add/Sub`（`kernel.pinned_string`，不改 `table.locals()`）。结果：`error_behavior` 非匹配项 **60/60 全部收口至 `060039e8`**（`06000850`/`060085d8`/`06001e8a`/`060019b3` 均归零）；`refcheck` `Dict` 越过 `110001e4` 进至 `110001e6`（`capture=0, verify=0, require_all=3`）；`readonly_signatures`（35/45 匹配 + 10 虚接口阶段 8 保守拒绝）与 `pinned_count` 双配通过；TEST-050 提升至 **1,042/1,436 match（+10）**，零回退，`five` 较 `final2` 变化 80 条（较 A16 128 条），余下 394 条中 334 条（84.8%）为 ADR-0032。同工作树 `final2` 基线上 R6（10/10，218/219 IL）、R7（含 Wasm32 定时器，100%）与 R8（11/11 套件组，含 `surface --extra` 1,304/2,142、`tail` 40/40、`release_sdk` 9/9）回归全部通过。余下默认缺口：`060039e8` 与 `WeakReference::.ctor`（需 ADR-0032 决策）、`Dict` `110001e6`（`GetNonRandomizedHashCodeOrdinalIgnoreCase` `eh=1`）及 TEST-050 其余 3 处非 ADR-0032 位点（`0600402e` `Lock::TryEnterSlow`、`06001ae7` `Number::GetTwoDigitsBytesRef`、`06000615` `GC::AllocateUninitializedArray` QCall）。复跑入口见[实施单](077-r5-closure.md)。TASK-071 与 TASK-077 至 080 保持 ACTIVE，尚未独立接手。

**2026-12-30 R5 通用能力深化与安全加固（final2）。** [同源双配复验与隔离安装证据](../evidence/kernel-r5.md)已记录本轮统一构建（`E:/nova-sw-integrator/final2`）：双配置 CTest 各 92/92、精确头依赖 104 单元、`verify_install.py --toolchain msvc --aot-tool` 退出 0（102 个 x64 归档对象，公开 C ABI 仅 `ncr_query`）。已退役并删除 `src/bcl/net10/array_bounds.h` 与 `src/bcl/net10/receiver_initialization.h`，补齐 `ldflda` 与直接借用返回、两层填充字节防泄漏守卫、`RuntimeType::get_Cache`/`ConstructName` 认证视图、跨调用虚接收者闭包、B5 方法表偏移与额外消费者负控、`NCB1` 混调证明段、单块无界 `GetReference(Span<T>)`（含委托）阶段 8 拦截及 TASK-080 内部终结/弱引用执行验证。`extensions.py` 的 `index` 由 0 增至 4/34 全匹配（`06000850` 归零），`refcheck` 的 `Dict` 前移至 `110001e4`（`PINNED` 局部，`capture=0, verify=0, require_all=3`），TEST-050 零回退且 `trio`/`five` 分别前移 28/58 条首拒。复跑入口见[实施单](077-r5-closure.md)（`installed.py`、`extensions.py`、`refcheck/run.py`、`ref_fields.ps1`、`byref_errors/run.py`、`verify_borrows.ps1`、`verify_install.py --toolchain msvc --aot-tool`）。余下默认缺口：`060039e8`（`ArrayPoolEventSource::.cctor` Win32 ETW/EventPipe，需 ADR-0032 评审决策后方可开放，不可静默放行）、`Dict` `110001e4` 固定局部、`COVARIANT`/`PARTIAL` `060085d8`、`COPY_*` `06001e8a` 及 `readonly_signatures/run.ps1:57` 旧诊断文案同步。TASK-071 与 TASK-077 至 080 保持 ACTIVE，尚未独立接手。

**2026-12-30 TASK-078 跨程序集字段身份。** [工作树自检](../evidence/kernel-r5.md)已覆盖原先拒绝的 ExternalField 及新增 ExternalWrite。按[实施单](077-r5-closure.md)准备双配置安装物，运行 `./tests/kernel/bcl/ref_fields.ps1 @public -Suite NullableBorrows -Optimize '+' -OutDir "$work/member-next"`，再换优化关和另一配置，目录分别留存。每组 66 次执行、三次服务拒绝，另有两个映像顺序各 12 次同名字段对照。后续若扩展 `ldflda`，先在独立 DLL 核对空接收者、子字段地址寿命、只读传播和逃逸，不能沿用本轮读写许可。另保留 Dict 泛型激活与默认 R5 的终结依赖。尚未独立接手。

**2026-12-30 TASK-078 同映像字段阶段。** [当时的证据](../evidence/kernel-r5.md)覆盖 A16 后已有的间接访问修正和可空结构体字段读写。每种优化各 60 次匹配，另六次准备拒绝，其中 ExternalField 已由后续工作处理。refcheck 另缺 Dict 五行。默认 R5 仍有 44 条终结服务拒绝，沿 TASK-080 核对真实寿命依赖。未独立接手，未替换 A16 集成基线。

**2026-12-30 已收拢到 A16。** [同源复核](../evidence/kernel-r5.md)确认两配置各 90/90，原 `Novel.dll` 的 `DefaultCase(13)` 返回 14，`DefaultCase(-9)` 返回 -8。已删除按调用形状推定非空的 `incoming_borrow`，并撤下普通的配置、整数解析、资源、字典四种写出专判。A15 的虚目标误拒保留原例，修订区分固定目标和集合成员。A16 在真实空地址解引用时仍有五个执行错误。先按[可空借用与异常](077-r5-closure.md)联验，随后重做统一安装。拒绝仍占 R5 的 44/232。构造器接收者和整数守卫仍有普通实现专项判断待迁移。保留 A10a 以下记录用于对照。

**2026-12-30 集成基线 A10a 已复跑，TASK-071 仍进行中。** [同源证据](../evidence/kernel-r5.md)给出安装库、逐输入表及首拒。两配置各 90 项 CTest 通过，K09 扩展每配 72/90，Assignment 每配 16/20。单输入总计 188/232，两套 C# 框架集合各 1,032/1,436。先用[同一安装物](077-r5-closure.md)复核，再处理默认资源链与终结器依赖。后续隔离实验不更改本次分母。A5 的 RVA 替换省略了真实调用，A6 已撤下。A11 的模块槽转换也省略了普通子调用，未并入本次基线。

从[原始记录与源码取舍](../research/r5-cli.md)进入[分工和命令](077-r5-closure.md)。保留第二版的对应运行时与原测试为比较基线。后续独立实验曾在合并时发现两个相同的 GetRawStringDataAsUInt8 描述，去重后的 Release 仍有一项 dictionary_borrow 失败，未并入本轮基线。所有启动配置差分、后续静态包和产品预演保留原有证据范围。先执行 TASK-077 至 079，再按默认配置重验 TASK-071、R6、R7 和 R8。禁止从某方法的一次首拒直接推导新增特权。

**2026-12-30 文档复核完成，允许进入首轮实现。** 先读[调用义务](../design/033-call-obligations.md)、[区域与摘要](../design/034-cli-summaries.md)、[服务边界](../design/035-runtime-boundaries.md)和实施单末尾的“文档复核与下一步”。作者逐项复核了固定缺件、运行时守卫、预算、禁止重放、EH、GC 与制品。独立只读复核者未参与这三份设计的撰写，确认了首轮有限目标与开放分派分列、Calls.dll 输入和隔离复验路径。其余两项建议已落实，补入部分写后暂停的双引用结构体与正确的交接标题。三段实施命令已静态解析，12 个脚本调用已核对参数。这一结论不包含实现通过或独立运行验收。

首轮从相同默认输入复现 K09 与 K10，在真实用户 DLL 上复现非末尾写出、未写早退、交替目标和别名写入。保留原始拒绝，按 32 岗接口汇合到同一候选。先防止已验证路径回退，再核对新能力。产品预演与非默认配置不进入本轮结案统计。

## 2026-12-30 R8 双配置开发包

先查[R8 实物、命令与缺口](../evidence/kernel-r8.md)，再用 [C11 示例](../examples/kernel/values.md)和[多值契约](../contracts/host-values.md)核对引用释放、异常与回调。preview-02 两种构建分别通过 84 个 CTest，C# 正例 944/1,436，84 个负控另计，IL 编码实际执行 218/219。从 `SpanWritable` 在 `06003a16 IL_0028` 的准备期拒绝继续。换包后重采证据。

按摘要核对 [R5](../evidence/kernel-r5.md)、[R6](../evidence/kernel-r6.md)、[R7](../evidence/kernel-r7.md) 本地归档。文件依次为 `out/NovaCLR-R5-s16c-win-x64-msvc.zip`、`out/NovaCLR-R6-r16-win-x64-msvc.zip` 和 `out/NovaCLR-R7-stage16-win-x64-msvc.zip`。

## 2026-12-30 R4 分派、展开与恢复

按 [R4 实物复跑](../evidence/kernel-r4.md) 第 2 节与第 7 节核对同一批 48 单元、独立驱动与归档。先看同一调用点的两次接收者变化，再看筛选、下层清理、上层处理和公开异常后的下一次调用。保持 5 行资源路径准备拒绝的记录。下一步为 [TASK-071](TASKS.md) 的逐边闭合。R4 能运行部分 Fill 并不证明集合、资源和原始 11 行已通过。

## 2026-12-30 R3 框架装载与托管根

按 [TASK-069](TASKS.md) 生成 DLL 后复跑双配置和独立消费者。以 [R3 实物及重建步骤](../evidence/kernel-r3.md)为准。先核对拒绝 10.0.13 后同域成功装载 10.0.14，再分开核对公开返回、实际调用与唯一根。新输入的验证失败先保存首个方法和 IL 位置。下一阶段的 [TASK-070](TASKS.md) 需额外核对受限调用的写回、筛选期间的真实根与初始化失败的一次性。完整包内的 R3 源码锁定于归档修订，后续工作树不保证用例数和摘要不变。

## 2026-12-30 R2 直接调用

按 [TASK-068](TASKS.md) 从空目录运行三套复验命令。以[归档的生产输入](../evidence/kernel-r2.md)为 R2 判断基准。x64 两配置实物各 19 项、独立安装消费者、跨库失败位置及缓存驱逐通过。R2 发布代码和静态区解耦。准备时缺件零进入，运行中已有静态写入后被强制停止的上下文只接受关闭。新接手者先检查驱逐前后的 112、324、536、748 和重建首值，再在 [R3](055-single-kernel.md) 证明框架输入的来源及精确引用。

## 2026-12-30 R0 交付

[TASK-066](TASKS.md) 的独立安装、C11 生命周期与依赖拒绝已验收。先读[可重建证据与输入摘要](../evidence/kernel-r0.md)，执行 `python -B tests/kernel/verify_install.py --toolchain msvc`。依赖查[开发指南](../development/DEVELOPMENT.md)。Windows x64 作者自检、最小源树隔离复跑及另一名参与过方案讨论的复核者交叉复跑通过，未完成完全独立接手。每个配置 3 个库内用例和 1 个外部消费者。安装包仅交付 [R0 表前缀](../contracts/ABI.md)，无装载或执行入口。

**交付复核**　另把工作树复制到无原仓库 Python 导入路径的新目录，复跑完整文档检查、安装验证和[微软独立参照](../evidence/kernel-contracts.md)。微软 Windows x64 进程重现原 11 行和新增 24 行。后者包括相同 Token 的不同映像、递归泛型、真实托管布局、异常筛选和动态代码开关。它们都不计入 R0 能力。

下游从 [R1.1](055-single-kernel.md) 核对 PE 与 CLI 的读入、封闭和签名解析。先按参照第 6 节分别做截断、错误索引和释放源缓冲的试验，保留原件与恢复结果。R1.2 区分跳入操作数和合法指令头处的栈冲突。R1 改表时须同时复测 R0 调用者只读旧前缀。根构建不接受旧实验开关。历史代码没有部署到新库。

## 2026-12-30 单内核实施基线

[六项取舍](../architecture/ARCHITECTURE.md)与[决策范围](../adr/0020-kernel-baseline.md)是本轮实施入口。[任务 055](055-single-kernel.md)的 R0.0 记录了逐项反例。[输入取证](../evidence/kernel-contracts.md)区分四个 .NET 10.0.14 包。Windows x64 作者在独立目录重放 11 行微软参照，输入摘要一致。其他目标只核指定 IL，未声称运行。交叉评审已纳入增长边内首错、物理根去重、闭包与制品边界、生产者静默和故障交付，仍需后续实测。

按 [TASK-066](TASKS.md) 从[独立 C11 生命周期](../design/025-kernel-host.md)开始。先用 `python -B scripts/check_docs.py` 核对资料。构建和安装按[实施单](055-single-kernel.md)分 Debug 与 Release。首个失败是历史安装包缺少 `novaclr/api.h` 或 `ncr_query`。此处为设计交接，独立接手须另记实际命令和结果。

**开发前核对**　Windows x64，Python 3.11.9，x64 MSVC 与 .NET SDK 10.0.403。运行 `python -B scripts/check_docs.py --all --toolchain msvc` 退出 0，154 页、3,313 条本地链接、66 条追踪关系。另用临时安装的 Mermaid 11 解析总体架构、状态机和执行时序，共 10 图均成功。Git 差异空白检查通过。此时检查器中的八个声明仍是历史接口。此条仅记录开发前状态，后续验证改用 R0 新头及真实安装包。

## 2026-12-29 单内核重构

**本轮边界评审**　先读[从浅复制推导的三项选择](../research/runtime-boundaries.md)，按[输入记录](../evidence/corelib-boundaries.md)核对 x64 与 x86 的元数据和 IL。x64 独立参照重跑 11 行一致。现有守卫拒绝 x86，后者仅有静态对照。按 [TASK-060 至 TASK-062](TASKS.md) 手推局部槽回写、两个复制分支和启动失败，再用 [O1 至 B6](../development/kernel-validation.md)逐项反驳。三份 ADR 均为提案，未实施、未独立复跑，Wasm32 待另证。

**基础机制评审**　[解释、类型与根](../research/runtime-core.md)已按 LeanCLR f8cd639、56ca067 和 CoreCLR v10.0.14 核对。查看[增补的输入统计与 IL 位置](../evidence/kernel-inputs.md)和 [TASK-057 至 TASK-059](TASKS.md)。按[实施单](055-single-kernel.md)手推 Clamp、Dispatch、Interior，先检查每条边的负责模块，再检查[联合反例](../development/kernel-validation.md)。这些专项仍处于提案阶段，无新内核运行、性能或独立接手记录。

当前工作是架构评审。先读[选型与取舍](../research/kernel-options.md)和[目标架构](../architecture/ARCHITECTURE.md)，再看[方法准备提案](../adr/0010-method-preparation.md)。按 [TASK-055](055-single-kernel.md) 的准备期命令复核[微软输入与结果](../evidence/kernel-inputs.md)。微软参照已复核 11 行和单独的三条跨帧异常轨迹。新内核尚未实施，根、异常、准备成本及平台能力均待实测。

下一步按 R0.0 逐项审查 Fill、跨帧异常和未决分派。用[验收矩阵](../development/kernel-validation.md)检查能否排除错误实现。R0.1 起才涉及新构建图和独立 C 宿主。TASK-056 只评估准备提案，严格凭证不进入首批 C 接口。以下 NY 交接仅属于历史修订，无需复采或保留其协议。

## 历史交接 · NY21 至 NY23

<!-- NY23 verification -->
2026-12-29  [NY23 开发快照](../evidence/runtime-joint.md)。恢复 20 个隔离工作项，合入 z844 至 z849 的六项修复及后续联编修正。新增用例采用独立微软参照，完整 .NET 10 BCL 和 C# 14 兼容性、版本发布仍未验收。

先执行 python -B scripts/check_docs.py，再运行 python -B tests/compat/verify_runtime_resumed.py --help。按[联合构建记录](../evidence/runtime-joint.md)准备新的 16 件清单和独立输出目录。已知失败必须保留方法级、输入级对照，不得直接替换历史归档。
<!-- end NY23 -->

<!-- NY22 verification -->
2026-12-29  [NY22 集成及 NY21 扩大复验](../evidence/runtime-joint.md)。在旧基线的 22 个失败入口之外，NY21 新增 20 个混合 JSON 写入和 2 个异步取消入口回归。NY22 隔离组合复跑这 22 项，普通与跟踪宿主分别通过 110 行。TASK-024 至 TASK-053 仍为 ACTIVE，未通过全量兼容及发布验收。

先在 Windows x64 的 MSVC 开发环境下运行 [混用调用复验](../../tests/compat/priority/verify_mixed_calls.py) 的 --help，按联编记录使用空输出目录独立复跑。旧报告中下一批 NY22的叠加顺序现已执行。全量复采必须锁定同批框架、夹具和宿主。
<!-- end NY22 -->

<!-- NY21 verification -->
2026-12-29 · [NY21 联编复验](../evidence/runtime-joint.md)覆盖 31 个增量，Windows x64 原定 CTest 30/30 通过，扩展合计 41/42，历史归档检查 compat_priority_index 失败。双宿主冒烟 46 个入口和 230 个输入，以及 x64、Wasm32 浮点 AOT 图通过。TASK-024 至 TASK-053 保持 ACTIVE，发布预检未通过。

在工作区执行 `python -B tests/compat/coverage/test_preflight.py` 可复现归档问题。原始失败、修复及复跑命令见联编记录。NY20 已同步，旧交接中的待同步命令已失效。下一批 NY22 按 z793、z831 的顺序叠加 AOT 改动，再分别核对两种后端。
<!-- end NY21 -->

2026-12-28 · NY20 联合集成已在 `F:\nclr-build\cx32a\stageNY20`、`relNY20` 与 `frozenNY20` 完成全量 35 项增量合入（`z724`、`z725`、`z730`、`z732`–`z740`、`z742`、`z745`–`z747`、`z749`、`z751`、`z753`–`z762`、`z764`–`z767`、`z771`、`z773`、`z784`，281 个代码与测试文件，公开 ABI 零改动），707/707 Ninja Release 目标 `/W4 /WX` 零警告通过，28/28 定向 CTest、双宿主 46/230 冒烟、28/28 NY20 专项及 3/3 AOT x64/Wasm32 套件全部通过，已关闭 NY19 `List<int>.get_Capacity` 回归（`z766`）与 GetType/InternalCall 实测阻塞（`z760`/`z764`）。详细证据见[联编记录](../evidence/runtime-joint.md)与 `F:\nclr-build\cx32a\ny20_work\report.txt`；待主岗确认无在研工作进程读取旧树后，运行 `python -B F:\nclr-build\cx32a\ny20_work\sync_to_main.py --apply` 原子同步至 `F:\NovaCLR`。

## 早期联编快照

2026-12-28 · F:\NovaCLR 主树已合入 NY18（32 份）、NY19（10 份）及已完成增量 Z719、Z748、Z752（共 279 个文件，未提交）。先执行 `python -B tests/compat/bcl_audit/date_delta.py --help`，按[联编记录](../evidence/runtime-joint.md)使用 `F:\nclr-build\cx32a\relNY19` 复跑。NY18 的 `compat_priority_linked_float_arrays` 回归及 `linked_member_search.inc`、`verify.cpp`、`sync_flush.py` 集成问题已修复并通过 22/22 定向 CTest、9 组 BCL/冒烟与 x64/Wasm32 AOT 验证。未完成的 27 个在研目录（z724、z725、z730、z732–z740、z742、z743、z745–z747、z749–z751、z753–z759，均无 `result.txt`）及 11 个中止项未合入主树。

2026-12-28 · F:\NovaCLR 主树由主岗持有，已合入 NY17，未提交。先执行 python -B tests/compat/bcl_audit/sequence_count.py --help，按[联编记录](../evidence/runtime-joint.md)定位 relNY17。stageNY18 正联编线程和泛型方法、矩阵与比较器，stageNY19 接续集成。

2026-12-28 · 主岗持有 F:\NovaCLR 未提交工作树和联编，已同步 NY16。先执行 python -B tests/compat/priority/verify_method_closures.py --help，按[联编记录](../evidence/runtime-joint.md)用 relNY16 回放。stageNY17、relNY17 已联编，17 项定向 CTest 通过，继续检查装箱复制和集合访问。stageNY18 开发线程、反射与跨模块初始化。

2026-12-28 · F:\NovaCLR 已合入未提交 NY15，主岗持有共享树和联编。先运行 python -B tests/compat/priority/closed_instance_fields/verify.py --help，按[联编记录](../evidence/runtime-joint.md)用 relNY15 复跑闭合字段和结构体存储。stageNY16 正验证泛型方法身份、跨库变体、线程和字符串切片。stageNY17 继续异步、数组和集合。

2026-12-28 · F:\NovaCLR 已合入未提交 NY14，主岗持有共享树与构建。先运行 python -B tests/compat/bcl_audit/memory_views.py --help，沿[联编记录](../evidence/runtime-joint.md)的 relNY14 宿主复跑。stageNY15 和 relNY15 正在联合检查比较器、泛型静态存储、混合数组复制、异步和原版转换。stageNY16 推进更多类型、流及 AOT。

2026-12-28 · F:\NovaCLR 已合入未提交 NY13。主岗负责共享工作区和联编。先运行 python -B tests/compat/bcl_audit/time_span_parts.py --help，再用[联编记录](../evidence/runtime-joint.md)的 relNY13 联跑受约束运算、时间分量和矩阵。后续在 stageNY14 复跑跨库反射、内存视图和多依赖混合执行，在 stageNY15 集成线程、比较器、流和元组。

2026-12-28 · 未提交的 F:\NovaCLR 已合入 NY12，由主岗持有工作区与共享构建。先运行 python -B tests/compat/bcl_audit/value_interfaces.py --help，再使用[联编记录](../evidence/runtime-joint.md)的 relNY12 宿主核对受约束运算。stageNY13 首个组合差异为 TimeSpanParts 调用 Int128 内部构造时被公开宽整数守卫拒绝。已按根和依赖拆开校验，需复跑两组。stageNY14 并行合入内存视图、线程静态结构和跨库异常。

2026-12-28 · F:\NovaCLR 当前为未提交 NY11，主岗持有共享树与构建目录。运行 python -B tests/compat/bcl_audit/convert_dependencies.py --help，再按[联编记录](../evidence/runtime-joint.md)以 F:\nclr-build\cx32a\relNY11 对应宿主复跑。首个后续差异为 class_array_linked 的 Cast 逐项转换仍拒绝。NY12 在 stageNY12 推进原版字符串、JSON、闭合接口和矩阵，异类型数组在 stageNY13 单独集成。

2026-12-28 · 当前主树为 F:\NovaCLR 未提交的 NY10，由主岗整合。先运行 python -B tests/compat/bcl_audit/convert_numeric.py --help，按[NY10 复跑入口](../evidence/runtime-joint.md)核对宿主。构建目录 F:\nclr-build\cx32a\relNY10，最终宿主 readyNY10。NY11 在 stageNY11 单独开发展开泛型、数组、异常及原版数值迁移。首要缺口为未完整登记框架的旧转换与 JSON 异常。

2026-12-28 · 当前主树为未提交的 NY9 开发版。先运行 python -B tests/compat/bcl_audit/linked_smoke.py --help，按[NY9 联编记录](../evidence/runtime-joint.md)核对派生类、虚槽和 Rune 依赖。F:\nclr-build\cx32a\readyNY9 为修正源码，relNY9 的验证器早于派生修正。后续合入泛型运算、引用根、原版数值转换和混合调用。

2026-12-28 · 当前开发版为 F:\NovaCLR 下未提交的 NY8，主岗负责集成。构建根 F:\nclr-build\cx32a，源副本 stageNY8，构建 relNY8，宿主及库摘要 frozenNY8。先运行 python -B tests/compat/bcl_audit/linked_smoke.py --help，再按[复跑记录](../evidence/runtime-joint.md)核对原版图。反射委托和锁等待的首个联编失败已修正。接续 Z306、307、310 的字段、迭代器、反射与数组改件。各岗位只写隔离目录，统一验收后置。

2026-12-28 · 当前源码 F:\NovaCLR 由主岗整合，未提交。构建区 F:\nclr-build\cx32a 的 stageNY7、relNY7、frozenNY7 对应 Windows x64 联编。并行开发各用 zNN 独立目录。先运行 python -B tests/compat/bcl_audit/linked_smoke.py --help，再按[联合记录](../evidence/runtime-joint.md)核对宿主。首个流位置拒绝已修复。下一步合并 Z255、Z256、Z260 等泛型接口、箱内写回和跨库静态字段扩展，统一验收后置。

2026-12-28 · 当前联编为 NY6。主工作区 F:\NovaCLR 由主岗集成，未提交。构建根 F:\nclr-build\cx32a 的 stageNY6 和 relNY6 对应 Windows x64 开发版，组件开发在独立 zNN 目录。先运行 `python -B tests/compat/bcl_audit/test_boundary_coverage.py`，按[联合记录](../evidence/runtime-joint.md)重建和复跑开发组。继续合并跨库闭合虚方法、强弱根寿命、数组和原版调用。第一处待复核的平台差异为 CharCases::Ascii，须以同一对产物和显式框架依赖验证，保留错误码及调用身份。

2026-12-28 · 先在主工作区运行 `python -B tests/compat/bcl_audit/test_boundary_coverage.py` 和 `python -B tools/compat/coverage/sdk_reports.py --kit . tests/compat/typed_sdk`。NY2 的 Windows SDK 位于 `F:\nclr-build\cx32a\kitNY2`。按[联合记录](../evidence/runtime-joint.md)复验制品。交付预检返回 3，余下 18,591 个非常量直接用例缺口。新增原版 IL 归属须对照独立捕获。后续隔离构建未纳入本次 SDK，不能沿用 NY2 的制品摘要。

2026-12-27 · NY2 主工作区 F:\NovaCLR，未提交。构建区 F:\nclr-build\cx32a 的 stageNextW 和 relNY2 用于 Windows Release 联验，frozenNY2 是成对宿主。先执行 `python -B tests/compat/bcl_audit/priority_joint.py --pair Y39-NY2 --verify docs/evidence/bcl-joint-integer`。在相同 Microsoft.NETCore.App 10.0.14 输入上按[联合复验](../evidence/runtime-joint.md)核对分派，再处理未转入的闭合 Create 调用。不要将第 39 批账本和 NY2 的 81 个物理方法直接相加。

U 的 Release 回归已实跑 278/278。运行 `python -B tools/compat/coverage/sdk_reports.py --kit . tests/compat/typed_sdk` 核对本版八份报告。kitR1 和 kitU1 是[双来源复验](../evidence/runtime-joint.md)的原始目录。完整交付预检因 24,168 项缺直接用例退出 3。已核过的第 26 批与后续独立候选分开保存。顺序候选的第 37 批首次合并在 BinaryCases.Slice 的 IL_0020 触发 invalid linked value receiver。修复时保留 Span 构造器的专用校验，并在恢复快照后重新编译受影响的翻译单元。Y37、Y38 与两个 b 版不得用作通过基准。

2026-12-27 · U 批 · 真实源码 F:\NovaCLR，未提交。构建区 F:\nclr-build\cx32a 中 stageU 与 relU 用于联合验证，frozenNU1 对应完整库与成对宿主。stageB24 与 relB24 是按顺序验证各批原版迁移的副本。使用 SDK 10.0.403、本机 Microsoft.NETCore.App 10.0.14 的 Windows x64 实现，三依赖主组输入位于 a32/tmp/prior。先执行 `python -B tests/compat/bcl_audit/priority_span_history.py --verify docs/evidence/bcl-span-history` 和 `python -B tests/compat/bcl_audit/priority_decimal_sign.py --verify docs/evidence/bcl-decimal-sign`。完整重放用第十八批原件和配套九套捕获，见[说明](../evidence/bcl-span-history/README.txt)。

下一步核对 `NumericWide32Cases.Positive` 和 `Range` 的泛型转接。移除 Math 整数重载的旧入口时，受约束的 INumber<int> 还要调用三个已有操作。旧的联合候选在 IL_0025、IL_001E 报 unknown integral Math operation，W28b 的修正只在后续候选上验证。共享文件由主岗合并，各子目录原件只读。

## 先前版本与失败定位

下列记录按当时版本保存。复跑时选择同一批次的源、库、输入及报告，当前版本见页首。

2026-12-27 · R 的工作树在 F:\NovaCLR，构建区 F:\nclr-build\cx32a。stageR 和 relR 是联合源码与构建，frozenK1 含对应静态库和双宿主，r35/tmp/ledgerR21 是主组声明表。R-owners.txt 保存并行分工。证据取自本机 Microsoft.NETCore.App 10.0.14 的 Windows x64 实现。运行 `python -B tests/compat/bcl_audit/test_boundary_coverage.py` 及[定向 CTest](../evidence/runtime-joint.md)后，在独立目录继续核查只读跨度的闭合实例、委托和初始化路径。不要用已启用新委托输入的报告覆盖冻结的 bcl-signed 联合摘要。

Q 的补充复验 · 构建区 F:\nclr-build\cx32a，源码 stageQ 对应 relQ。kitQ1 是普通安装和独立制包、解压的实测目录。旧的 verify 和 shapes 失败在原始构建复现，已替换为对已支持类型的精确正例与非法用法负例。先运行 [Q 的定向命令](../evidence/runtime-joint.md) 及 `python -B tests/compat/coverage/test_preflight.py`，再核对原版声明的闭合类型分派。当前摘要和字面量分区旧版应分开保存。

Q + S2　工作树 F:\NovaCLR，构建区 F:\nclr-build\cx32a。Q-owners.txt 记录隔离所有权，Q12、Q19、Q39 的中断增量未采用。acceptedP 是整合前的主树快照，baseR 是本轮编译时的生产源码。relQ 与 relQA 的两组 Release 库和宿主见[复跑命令](../evidence/runtime-joint.md)。固定主组最新为[第十九批](../evidence/bcl-readonly/README.txt)，完整声明表保存在构建区 r33/tmp/ledgerJ1。工作树仍未提交，保留已有改动。后续候选只在独立目录合并并检查。

先执行 `python -B tests/compat/bcl_audit/priority_readonly.py --verify docs/evidence/bcl-readonly` 和 `python -B tests/compat/bcl_audit/test_linked_events.py`。再用上文两套宿主执行 Sum 和 List.Add 复验。R 批在 stageR 独立集成。首个新缺口为嵌套 Sum 的 Direct.managed.tsv 第 16 行 wrong typed caller，根因为历史服务未记录对本地 Current 的实际回调。重放应同时验证深层回调事件、异常展开和资源拒绝。

P 批的 133 个增量文件已与接手时的 acceptedO 快照逐项核对后合入 F:\NovaCLR 的未提交工作树。构建区 F:\nclr-build\cx32a 的 baseQ 为本次合入之前冻结的 P 源码，relP 由 stageP 构建，frozenQ 保存 Release 库与双宿主。P-owners.txt、blendPall.log、transferP.log 和各 pNN/result.txt 记录分工、增量与单项自测。P13、P19 未合入。Q 批只在各自隔离目录提交候选，主岗合并共享文件。第十五、十六批的原版轨迹和复跑命令见[包装方法](../evidence/bcl-product/README.txt)与[字符重载](../evidence/bcl-char-compare/README.txt)。P16-capture 与 Q-capture 中两份审计流的 SHA-256 分别一致。

从仓库根先运行 `python -B tests/compat/bcl_audit/priority_char_compare.py --verify docs/evidence/bcl-char-compare`。新构建另需显式构建 priority_plain、bcl_audit_host、bcl_core_signature。当前 S 的公开 Sum 执行路径在独立副本 stageS，使用 10.0.14 的确切实现包。S 与 P 使用不同源码和构建目录，不混用对象。缺少 System.Linq 的主组维持历史软件路径。集成时保留独立的四通道和八通道对照，并检查算术异常先搜索筛选器再执行枚举器清理的次序。

最新一批复跑见[联合证据](../evidence/runtime-2431.md)和[98 项 CTest 清单](../evidence/runtime-2431-ctest.txt)。构建区 testsO.log、installO.log、extraO、enumO1、ledgerO3 分别保存联合回归、独立安装、运行时专项、枚举实验和第十四批原版执行统计。公开 Sum 的失败仍保存在 publicO。

最新实施在 F:\NovaCLR 未提交工作树。F:\nclr-build\cx32a 下 stageM 是集成副本，relM 是 Release 构建，frozenO 是两处数组回归修复后的宿主。测试和脚本以工作树为准，离线审计在写回后另有更正。Mset.txt、transferO.log 记录合入范围。M11 中断，未合入。N 的数组克隆和 GC 失败不能用来判定 O，详见[版本、重现和证据](../evidence/runtime-2431.md)。

在 x64 Developer PowerShell 从仓库根执行 `python -B tests/compat/bcl_audit/vector_il.py --build F:\nclr-build\cx32a\frozenO --runtime "$env:ProgramFiles\dotnet\shared\Microsoft.NETCore.App\10.0.14" --out "$env:TEMP\probe-$([guid]::NewGuid())"`。重建时显式构建 priority_plain、bcl_audit_host 和 bcl_core_signature。确认跨度、数组、列表及非连续来源的分支后，继续处理 06000112 的 IL_001B 枚举回退和生产解释器的闭合泛型调用。实验中同型 CreateChecked 绑定到物理方法 060016B0，不可直接推广到其他类型。

追加复验已在隔离环境中执行 IL_001B 以后的枚举和清理。下一步把约束调用和枚举器接口接入生产解释器，移除对测试适配的依赖。公开 Sum 保留默认硬件对照门槛，先复现[长度 32 的输入](TECH_DEBT.md)。仅当普通和审计宿主都匹配且有完整原版调用轨迹时，才计入公开执行。TASK-028 的下一步是扩大含引用值类型跨帧和回收差分，保留 char? 的拒绝对照。L 及更早复跑命令和版本保存在上述证据页。

优先读取[跨程序集增量和复跑命令](../evidence/runtime-2431.md)。工作树在 F:\NovaCLR。F:\nclr-build\cx32a 内 baseline 是接手时的基线，rel 是首轮，rel2 是集成构建，waveC 与 frozen3 分别保留源码快照和第三版双宿主。主开发者合并共享文件，a、b、c、d 加编号的子目录保留独立增量，不能用整份旧副本覆盖当前实现。查看 owners.md 和各目录 result.txt 确认所有权与验证范围。

先运行 `python -B tests/compat/bcl_audit/test_priority_hex.py` 验证[第十三批来源账](../evidence/bcl-hex/README.txt)。stageD、stageF、stageG 各有对应的 relD、relF、relG 构建目录，第十一至十三批分别用 frozenE、frozenF、frozenG。主组 10.0.14 两宿主每批各通过 35,570 行。第十一批首次失败的 14 行已复验。第十二批首次 AOT 生成在 06000028 IL_0001 拒绝，按跨库调用复验后原 22,134 行均通过。额外集合子组不合入主组。所有权见构建区 F-owners.txt、Fset.txt 与 Gset.txt。

stageH 和 relH 是第十三批后的修正版。h15 为嵌套类型初始化，h21 为无关接口继承，h25 为字符跨度防御性复制。主开发者将异常缓存上限测试接入 compat_statics，新增分派证据检查。复验时构建 compat_priority、priority_plain、compat_statics、novaclr_interfaces_test、novaclr_constrained_test，再跑[四项联合复验](../evidence/runtime-2431.md)。首次仅构建 priority_plain，遗漏 compat_priority 时委托快照不会执行。补齐后四项全过。

relG 的 testsG.log 为 242 项全过。relH 的 hFinal.log、replayH.log、installH.log 分别记录四项重测、逐文件比对和独立安装。K 已从真实 MemberRef 追入闭合 Sum&lt;int,int&gt; 并单独执行跨度向量分支。[长度扫描](../../tests/compat/bcl_audit/sum_threshold.py)继续保留公开默认门槛。未执行的原版 IL 不能按解析成功计入。

[任务状态](TASKS.md) · [全量导航](../README.md) · [任务追踪](TRACEABILITY.md)

## 接手第一步

在根目录核对 `git status --short --branch`，保留本轮尚未提交的文件。使用包含[根构建入口](../../CMakeLists.txt)、src/host、tests/host 与文档更新的完整快照。仅检出起点 `3b234c8` 会缺少实现。按[开发指南](../development/DEVELOPMENT.md)准备 x64 Developer PowerShell、Python 依赖和 .NET 10 SDK。

```powershell
python scripts/check_docs.py --all --toolchain msvc
python tests/host/verify_install.py --toolchain msvc
python -B tests/replay_native.py
```

各命令均应退出 0。第一条检查资料、声明、历史归档与参考输出，第二条实测静态库和独立 C11 宿主，第三条回放原生诊断。按[开发指南](../development/DEVELOPMENT.md)的联合构建命令复跑内部实验，须另备 10.0.10 win-x64 实现与引用包。

## TASK-054 审计交付与后续开发 · 2026-12-26

**旧 NY 批次的接手点**　TASK-000 至 TASK-023 与 TASK-054 已完成限定验收，共 25 项。TASK-024 至 TASK-053 仍有 30 项。先按[任务表](TASKS.md)检查前置，当前直接前置已满足的是 TASK-024。运行 `Get-Content tests/compat/loading/README.txt` 查看现有加载夹具，再核对[八处调用位置](../evidence/bcl-signed/icall-first-errors.tsv)及拒绝记录。按[实测阻塞](../evidence/bcl-blockers.md)在两个隔离加载上下文复核 System.Environment.get_ExitCode 的转发、映像和实现身份。随后由 TASK-025 检查完整签名与两个调用位置，待 TASK-048 的前置满足后再验证受控子进程的实际状态。现有实验证明调用时拒绝和上下文仍可用。

[第三阶段](../evidence/bcl-phase3.md)已覆盖普通标量跨库调用、原版抛出辅助方法、异常传播与 48 个基础标量重载。执行 `python -B tests/compat/il/verify.py --patch 10.0.14` 后，按报告构建并运行 [phase3.py](../../tests/compat/bcl_audit/phase3.py)。宿主须在同一上下文显式加载 10.0.14 的 System.Runtime.dll 和 System.Private.CoreLib.dll，VB 还需要 Microsoft.VisualBasic.Core.dll。继续复验[第一阶段](../evidence/bcl-phase1.md)三个 VB 绑定及[第二阶段八个 CoreLib 绑定](../evidence/bcl-phase2/changes.csv)的移除。缺依赖时保留首错，禁止重新加入同签名的 C++ 替代。按[最新分派位置](../evidence/bcl-signed/handlers.txt)查找余项。

[Decimal 按值调用](../evidence/bcl-values.md)与[同类型 Clamp](../evidence/bcl-scale.md)已合入工作区。跨程序集参数、返回、局部取址及只读表访问覆盖五个重载，反序异常消息中原有的 192 行差异已消除。使用同一构建目录执行 [value_cases.py](../../tests/compat/bcl_audit/value_cases.py)，同时核对普通、审计宿主及异常反例。

[第七批](../evidence/bcl-mixed.md)已迁移十个浮点 Min/Max、两个 IsNaN、四个无符号位转换和一个宽乘法入口。先运行 `python -B tests/compat/bcl_audit/mixed_roots.py --hosts $p --runtime $fx --out "$b/mixed"`。[第八批](../evidence/bcl-signed.md)接通 Single、Double 的 IsNegative 和两项有符号位转换。执行 `python -B tests/compat/bcl_audit/signed_cases.py --hosts $p --runtime $fx --out "$b/signed" --phase removed`，再按报告复验同一上下文的依赖补载。保留反向位转换及独立位模式对照。

[剩余四个混合声明](../evidence/bcl-signed/mixed-sites.csv)包括 Decimal 两个比较、带 out 的 BigMul 和只读索引器，需分别解决跨映像值类型、地址寿命与闭合实例语义。按[实测阻塞顺序](../evidence/bcl-blockers.md)先复现四个 InternalCall 绑定首错，再交接两组 GetType 接收者和句柄问题。List 扩容的拒绝仅见于隔离移除，LINQ 求和需同时保留硬件与软件参照。

[标量预算用例](../../tests/compat/bcl_audit/scalar_limits.cpp)中的 Absolute 核验原版路径，WithFallback 保留 int.PopCount 的旧绑定对照。约束泛型、静态接口分派和 UnsafeAccessor 执行仍需单独验证。VM 继续负责指针尺寸与字符串布局。

[实例复验](../../tests/compat/bcl_audit/verify_instances.py)覆盖[集合扩容](../evidence/bcl-054/list-instances.txt)和[求和](../evidence/bcl-054/sum-instances.txt)。剩余 2,331 个泛型候选需要从真实调用点取实参，Sum 先追 TryGetSpan 和静态接口分派。v1 直接边中有 113 个接口虚方法目标，补充分析已将它们分开。317 个[继承候选](../evidence/bcl-054/inherited.txt)仍需验证虚槽。这些未决项归后续模块及 TASK-053 候选包复验。

[ADR-0008](../adr/0008-bcl-il.md) 已采纳。复用 [TASK-054 的证据](054-bcl-audit.md) 时核对批次和声明归属。按 [DESIGN-014](../design/014-bcl-execution.md) 从存量查询映射追到真实调用点，分别列出原版 IL、必须的原生边界、手写替代和未知。优先修复影响多个入口的共同阻塞。以下缺项仍是测试输入，不能直接换算为需手写的 C++ 方法数。

从根执行 `python -B tools/compat/bcl_audit/baseline.py --by-task` 快速核对冻结的 .32.1 归档。按非常量缺项排序只便于核账，后续证据写入[验证记录](verification.md)。

## 优先组续接 · 2026-12-20

从[优先组复跑](../../tests/compat/priority/README.txt)开始，随后按[成员预检](../../tools/compat/coverage/README.txt)产生缺项及差分。dev.20261220.32.1 使用 .NET 10.0.14 清单。Windows 两套宿主各通过主 DLL 的 7114 个入口、35570 行输入。另有无硬件加速时的 9014 个独立异常入口，含 1756 个经空指针验证的重载。54602 个声明中有 30434 个带直接执行索引，余 24168 个。见[验证记录](verification.md)。TASK-024 至 053 维持 ACTIVE，完整兼容与发布验收未通过。 相对 .31 新增 9523 个直接索引，包含 19 个受保护声明。TASK-051 余下 23 个未直接索引的声明均为常量，仍须核验完整 IL、内部调用和异常路径。

先读预检产物 TASK-024-033.csv 与 by-task/index.csv，按完整签名选取失败断言。优先组剩余 46 项均会经编译器内联，按[常量对照](../../tests/compat/priority/literals/README.txt)核对原值。再按[字段访问](../../tests/compat/priority/literal_access/README.txt)分别检查反射、直接加载及本地元数据。再按[反射标志与装箱验证](../../tests/compat/priority/literal_info/README.txt)及[取址写入核对](../../tests/compat/priority/literal_access/storage_replay.py)检查 46 个完整声明。按[全量常量检查](../../tests/compat/priority/README.txt)交叉复验内联和反射的 5577 个字段。对签名不匹配的引用要另测元数据合法性与可捕获异常。在任务组合方面先复验未完成订阅和回调中 GC 根，用[持久任务引用拒绝测试](../../tests/compat/priority/taskexec_rejection/README.txt)区分可保留的对象图和仅在本次调用有效的任务句柄。按[常量分组](../../tests/compat/priority/all_literals/partition32.json)和优先组说明生成 other.csv，从其余 18591 条直接缺项按具体签名抽取下一批失败样本。保留同批普通安装、开发 ZIP 以及各平台的原始结果。

[异步回放](../../tests/compat/priority/async_cases/README.txt)默认验证完成源引起的真实挂起和恢复。切勿用旧版的拒绝判据验证新宿主。已可在调用内等待未完成输入的 WhenAll<int> 和 WhenAny<int>。复跑[待决组合退出](../../tests/compat/priority/async_depth/verify_join.py)，核对跨调用生命周期及线程池调度。浏览器下一步先复核[进程 CPU 计时缺口](../../tests/compat/typed_sdk/priority-wasm.txt)，不得计入已匹配行。合同通知只能通过[隔离驱动](../../tests/compat/priority/contract_refs/README.txt)取得微软参照，阻塞及终止负例只在 NovaCLR 执行。

- TASK-024、032、033 各余 18、11、17 个直接字段缺项。按[逐项记录](../../tests/compat/coverage/literal-fields.csv)核对名称、签名、反射读取次数和缺失字段异常次数。不得为兼容统计给常量分配静态存储。
- TASK-025 至 031 暂无缺索引的声明。继续验证跨程序集依赖与卸载、任意泛型分派、异常传播和固定内存的生命周期。TASK-026 的真实变参当前只覆盖同模块静态 Int32 形状，TASK-031 的字节跨度下标只覆盖受检的单字节间接读写。
- 旧 NY 清单中 TASK-032、033 的行为验证仍需覆盖更多格式提供器、委托继承、订阅及动态分派。当时 TASK-050 的剩余两项仅指 CompilerFeatureRequiredAttribute 上的 RefStructs 和 RequiredMembers 常量，见[内联核对](../../tests/compat/priority/literals/worklist19.json)。新内核按 [TEST-074](../development/acceptance.md) 从完整语言分母重新计数。

对 C# 14 先复跑[组合入口](../../tests/compat/priority/README.txt)，重点检查空条件赋值副作用、委托、按值返回的 ValueTuple 和 Rest 写入。再跑[历史开关](../../tests/compat/language_history/README.txt)和[异步边界](../../tests/compat/priority/async_cases/README.txt)。异步拒绝数不可充当可执行数。归档和手动自检均不能替代独立接手。

## 本轮交付

[TASK-003](003-loader.md) 和 [TASK-004](004-interpreter.md) 使安装的 C 静态库可以加载内存中的标准 DLL、解析方法并解释执行受支持的 i32 方法。每进程只链接一份，所有者须在退出前关闭。先以 C01、C02 及重排样本确认安装包，再检查[验证记录](verification.md)中的错误恢复和内部执行结果。

[TASK-005](005-corelib.md) 使用固定 CoreLib 核验真实布局并执行 C03。[TASK-009](009-threads.md) 在内部协调器上验证等待根、跨线程暂停、执行权和关闭。其他可选测试覆盖精确 GC、C04、泛型、异常、AOT 和启动时差分路由。基础包新增批量调用入口，BCL 和 AOT 由可选扩展库提供。调试增量构建异常时先核对 Ninja 的头依赖，换代码页或工具链后另建目录。

## TASK-008 与 TASK-010 验收范围

按[开发指南](../development/DEVELOPMENT.md)的跨目标一节运行。Windows x64 联合构建验证 53 项，另按 [TASK-008](008-aot.md) 在 Node 中单独验证 Wasm32 引用帧、错包拒绝、四字节槽位和两档优化。目标实现来自微软 dotnet-experimental 的 .NET 10 NativeAOT LLVM 实验包，获取工具有独立包和 DLL 摘要。Chrome、Edge 的测试覆盖标量桥与新实例恢复。不能推定正式版、其他补丁或通用浏览器兼容。

[TASK-010](010-sdk.md) 提供 Windows x64 格式 3 基础 SDK 以及 BCL、BCL+AOT 两个可选扩展包。基础八个入口包含整批输出提交的 i32 调用。请使用对应的独立清单摘要及验证器，给扩展程序单独提供 10.0.10 win-x64 的 System.Private.CoreLib.dll。扩展仅激活受支持的类库子集，AOT 调用要求与已链接包精确匹配。PDB 与调试用 /Z7 包留在私有目录。出错时保留首错和哈希，关闭并排空，再恢复完整旧包。

## 后续边界

TASK-000 至 TASK-012 按[任务表](TASKS.md)限定范围验收。新增兼容性工作按 [DESIGN-013](../design/013-compatibility.md) 和任务表实施。DHE 已完成实验评审，默认关闭。后续扩大 IL、引用混调、完整框架或发布平台范围时，按[技术债务](TECH_DEBT.md)和[部署规程](../operations/DEPLOYMENT.md)重新建立目标证据。当前未提交或发布，外部运行时不随包分发。

## TASK-013 起的兼容性工作

从[扩展回归](../development/DEVELOPMENT.md)开始，先确认 `NOVACLR_COMPAT_TESTS=ON`。TASK-013 至 TASK-023 验收的是清点工具、语言回归矩阵、明确列出的 i32 能力以及可独立调用的组件。TASK-024 至 053 均已启动，整体验收仍未完成，具体证据和未实现部分见[本轮验证](verification.md)。后续按[任务依赖](TASKS.md)接入公开路径。保持旧版样例、真实输入和严格模式，不用新增的成功样例替换已有失败。

先复跑[公开宿主语言矩阵](../../tests/compat/language_host/strict.json)和[语义变体](../../tests/compat/language_variants/strict.json)，严格模式预期分别为 17 和 136 次正确执行。新增场景先生成独立参照，保留原 17 项必过基线。着重补齐托管程序集加载事件、跨模块泛型约束、含引用值类型、持久化堆回收、自定义异常及异步组合。已验证的[历史语言语料](../../tests/compat/language_history/README.txt)分别覆盖 C# 1 至 7.2 和 7.3 至 14 的特定语言形式，继续扩充时保留新旧输出。更新清单时同时检查未覆盖成员与未分类实现。外部类库、微软参考执行、独立 C++ 单测与 NovaCLR 公开宿主结果始终分列。标量 AOT 包已升级至 IR v2，须由新生成器重新生成。

### TASK-024 当前交接

用 `ctest --test-dir $b -R "compat_linked|load_context_test" --output-on-failure` 实测三个 DLL。内部 LoadContext 持有映像，联编图借用映像且只在调用期间使用。回归要同时覆盖同号 Token、替代映像和跨模块首错。合法程序集引用环与显式卫星资源已有差分，类型转发环必须拒绝。按键查找已验证 299 项基础值及区域性回退，另测 10 个资源值和 22 行加载事件及结果。默认 Exact 仍严格绑定，显式 AllowHigherLoaded 策略另有 10 个场景、28 行版本与事件对照。显式 InitializationPolicy::ExplicitI32 已验证三程序集类型初始化与失败缓存。下一步为模块级初始化、BeforeFieldInit、完整文化数据和托管加载事件建立差分，明确上下文销毁和活动帧之间的关系。不要将内部调用作为 C 宿主的公开功能。

### TASK-025 至 TASK-053 联调

先按[增量兼容验证](../development/DEVELOPMENT.md)重建带类型执行器和全部 C11 消费者，再运行 CTest。更新静态引用组时必须配套三列行头，异常组要同时传入原样本和 fault 副本。改变内部类型或枚举后需确保所有使用同一头文件的对象重新编译。对旧缓存有疑问时用新构建目录复验。

已对照同模块静态泛型多实例、含普通引用字段的本地顺序结构体及受约束接口冲突。优先继续泛型类、跨模块泛型虚调用和含引用结构体数组。继续检查长生命周期映像中的强根和委托目标，仅清空字段不会回收整个映像的堆。新的 [TASK-053 成员预检](../../tools/compat/coverage/README.txt)可按任务提取无托管用例索引的声明。先核对 [TASK-049 的不同证据来源](../../tests/compat/coverage/evidence.csv)，再增加真实 DLL 调用。未闭合的组件和未验后端不能标为完成。

上一轮联合构建见[闭合泛型及尾调用复验](verification.md)。按[SDK 回放说明](../../tests/compat/typed_sdk/README.txt)分别核对安装树与本地包，不可混用两份库的摘要。重跑 `ctest --test-dir $b -R "compat_linked|compat_generic_exec|compat_ref_struct_exec|typed_constrained|compat_tail_exec" --output-on-failure`。保留同号字段与方法、交换实例顺序、共享返回及错误目标的对照。TASK-053 预检生成的 members.csv 用于按签名补充调用，退出 3 时保留结果，禁止将其作为发布通过。

## 泛型静态字段与跨目标复验

使用[开发指南](../development/DEVELOPMENT.md)的增量验证命令，从 [TASK-024 至 033 的验证记录](verification.md)核对真实入口和限制。重新构建后先跑下面几组。泛型静态状态涉及字段与初始化器两种身份，重排解析顺序仍应共享同一闭合类型。保持类型参数与方法参数的独立作用域，跨程序集泛型联编和本地公开宿主分别验证。

```powershell
ctest --test-dir $b --output-on-failure --no-tests=error -R 'compat_linked|generic_owner_exec|generic_static_exec|struct_array_exec|fnptr_local|typed_constrained|typed_handlers'
python -B tests/compat/coverage/test_preflight.py
```

[预检](../../tools/compat/coverage/README.txt)会生成 TASK-024-033.csv 和 by-task/index.csv。先核对分表摘要，再按完整声明键补托管调用证据。TASK-025 的七个 TypedReference 成员与 mkrefany 等操作分开计，七个成员均已有托管索引，MakeTypedReference 仅验证公开实例字段和部分装箱结构体路径，终点限 Int32。TASK-029 的四个构造已实际调用，仍须单独验证实例槽分派和泛型行为。对于 TASK-031 继续补多维数组和跨调用根管理，TASK-032 保留 Ordinal 与区域性比较的边界，TASK-033 已验证非虚开放实例，仍需开放虚方法与完整方差。

TASK-052 另按[跨目标命令](../development/DEVELOPMENT.md)同时验证 Windows x64 与 Node Wasm32。使用全新的目录，先生成一次微软参照再分平台编译调用方。保留泛型类和含引用数组的初次失败记录。四字节引用槽存放本次值池内的索引，高位已用于区分字符串，不能截断编号。跨目标复跑与常规 CTest 分开执行。

在保存双端报告的独立摘要后，按[语言矩阵复验](../../tests/compat/typed_sdk/README.txt)运行 language_wasm.py。C# 14 变体和历史开关都要求逐行核对新旧方法名、真实调用结果与诊断。不能用 24 个样本程序集通过替代异步、动态调用及全语言验收。

继续 TASK-034 时，按[向量专项](../../tests/compat/priority/hardware/execution/README.txt)复跑固定宽度向量的软件实现。区分硬件关闭时抛异常的成员与执行计算的成员。分别查验归约顺序、NaN 载荷、负零、X86Base.CpuId 和真实硬件分派。Web 差异按[平台记录](../../tests/compat/typed_sdk/priority-wasm.txt)追踪。按[指针专项](../../tests/compat/priority/hardware/README.txt)复验 1756 项补录。当前预检含 9014 个禁用加速时的异常路径，勿将其计为硬件运算。
