TASK-054　Priority 第 19 至 26 批闭合跨度声明复核，v1

适用范围
Windows x64，Microsoft.NETCore.App 10.0.14，SDK 10.0.403，Python 3.11+。
来源限定为归档 Priority.dll、每批 7,114 个入口和 35,570 行的普通及审计宿主记录。
这里复核十个 Span<T> 和 ReadOnlySpan<T> 声明。其余声明沿用相应批次原件。
结果用于解释旧账表，未运行新宿主，不扩大产品兼容范围，不代表发布验收。

更正依据
第 19 批改变了 ReadOnlySpan<byte>.Length 的 1,930 次直接调用。
原始迁移脚本只选取这个属性的 Byte 实参，却将泛型声明整体归为仅原版。
逐条核对类型和方法完整签名、MemberRef、调用方 MethodDef、入口、IL 偏移、
下一条实际分派及托管根帧后，第 19 至 26 批的该属性每批有 10 个闭合实例，
96 个物理位置，按入口展开 110 个位置，4,171 次直接调用。
Byte 35 个物理位置、48 个展开位置，1,930 次原版返回。其他九个实例合计
2,241 次原生，分布为 Char 2,056、Int32 75、Object 30、String 15、
Single 5、Task 5、Task<Int32> 5、GCGenerationInfo 40、TimeSpan 10。
第 25 和 26 批各另有 50 次 CoreLib 内部的 Length 进入，来自调用方
06000E18、IL_0009、操作数 0A000273。子帧不当作 Priority 的直接调用。

每一批仅 ReadOnlySpan<T>.Length 的来源分类需要由 ORIGINAL 改为
NATIVE+ORIGINAL。其余八个仍有原生路径的对照声明也补齐真实处理器集合。
ReadOnlySpan<T>.Item 保留第 24 批的 225 次迁移，其中 45 次展开。
全部十个声明共 1,086 个物理位置，按入口展开 1,116 个，每批共 25,083 次直接调用。
第 19 至 23 批的 TASK-031 共 681 项，其中仅原生 587、仅原版 1、混合 2、未知 91。
第 24 至 26 批依次为 587、2、1、91。其他任务的筛选及口径不变。
全组每批仍有 54,602 项，其中未知 34,521 项。逐批差异见 totals.csv。
更正不改变执行次数、行为或输入。比较后续迁移时，原始脚本继续读取原始账表。

复跑
在含对应批次脚本的仓库根目录中执行，默认退出 0 表示通过。错误会停止，
生成过程只向新目录发布。--verify 只验存档及其字节摘要，不读取原始捕获。

python -B tests/compat/bcl_audit/test_priority_span_history.py
python -B tests/compat/bcl_audit/priority_span_history.py --verify COMPACT

完整重放需要 PRIOR 中的 Priority.dll、trace.tsv、cases.tsv，以及每批原件
audit.tsv、managed.tsv、audit.log、plain.log、audit.err、plain.err。LED18 是
第十八批完整目录，含 declarations.csv、by-task.csv、changes.csv 和 outputs.sha256。
从第 18 批依次重放原始迁移并交叉复核，替换各目录参数后在同一行执行

python -B tests/compat/bcl_audit/priority_span_history.py --input PRIOR --captures CAP18 CAP19 CAP20 CAP21 CAP22 CAP23 CAP24 CAP25 CAP26 --ledgers LED18 --replay --out NEW

如已有全部原始完整账本，给 --ledgers 依次提供 LED18 到 LED26，可省去
--replay。此模式仍校验全部原始账本、主组日志、调用位置和两条轨迹流。
--replay 额外调用每一批原脚本的 replay、project 和 verify。外部 .NET 进程
只读取冻结 DLL 的元数据。SDK、历史脚本、摘要或输入不匹配时保留首错，
不将错配批次合并，不改写原件。

更正表 v1
按 UTF-8、LF、带标题的 CSV 读取。实际列序由 priority_span_history.py 的
REPORTS 给出。类型名保留调用方签名书写。令牌为未带 0x 的十六进制文本，
保留前导零。哈希一律为 SHA-256。分派行号从 1 起。数字列为十进制。
本表没有独立的新运行时事件格式。输入和输出仍使用原始批次账本契约。

sources.csv 列出第 18 至 26 批原件的摘要，包含历史声明、来源变更、任务表、
固定调用清单、Priority 输入、审计流、托管流和两宿主共同的结果日志。
corrections.csv 按批次及目标 MethodDef 列出十个声明的原始与更正来源、签名、
处理器和直接访问统计。member_refs 按调用方 MemberRef 去重。physical_sites
按调用方 MethodDef 和 IL 偏移去重。entry_sites 同时区分实际入口。
instances.csv 每个 MemberRef 对应一条闭合类型及直接来源统计。
nested.csv 单列托管子帧进入，保留调用方映像、位置、操作数和目标。
totals.csv 按批次对照 TASK-031 与 TOTAL，NATIVE、ORIGINAL、
NATIVE+ORIGINAL、UNKNOWN 是互斥分类，四列之和等于 declared。
ledgers.csv 存放每批三张更正表的摘要。outputs.sha256 绑定全部诊断表。
完整输出另有 sites.csv 和 19 至 26 的子目录。sites.csv 的 token 是目标
CoreLib MethodDef，member_ref 是 Priority 原调用操作数，method 是调用方
MethodDef，first_dispatch_line 指向 audit.tsv 的第一条对应分派。
每批目录的 declarations.csv、changes.csv、by-task.csv、outputs.sha256
是单独的更正结果。它们不得覆盖旧表，也不得充当旧脚本的基线。
精简归档仅省略 sites.csv 和八个子目录，可从同一输入完整重建。
