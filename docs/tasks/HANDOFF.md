# 开发交接 · 2026-12-28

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

TASK-000 至 TASK-023 与 TASK-054 已完成限定验收，共 25 项。TASK-024 至 TASK-053 仍有 30 项。先按[任务表](TASKS.md)检查前置，当前直接前置已满足的是 TASK-024。运行 `Get-Content tests/compat/loading/README.txt` 查看现有加载夹具，再核对[八处调用位置](../evidence/bcl-signed/icall-first-errors.tsv)及拒绝记录。按[实测阻塞](../evidence/bcl-blockers.md)在两个隔离加载上下文复核 System.Environment.get_ExitCode 的转发、映像和实现身份。随后由 TASK-025 检查完整签名与两个调用位置，待 TASK-048 的前置满足后再验证受控子进程的实际状态。现有实验证明调用时拒绝和上下文仍可用。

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
- TASK-032、033 的行为验证仍需覆盖更多格式提供器、委托继承、订阅及动态分派。TASK-050 所余两项是 CompilerFeatureRequiredAttribute 上的 RefStructs 和 RequiredMembers 常量，见[内联核对](../../tests/compat/priority/literals/worklist19.json)。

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
