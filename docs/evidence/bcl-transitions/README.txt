第九批 Priority 执行来源增量

2026-12-27 Windows x64，MSVC 19.44 Release，.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。主组使用同一 Priority.dll 的 7,114 个入口，每个入口 5 行。基线、原版优先、撤销旧绑定三版的审计结果一致，撤销版普通宿主也逐行通过。优先与撤销的 audit.tsv、managed.tsv 逐字节相同。历史第八批另有独立输入，不能用本批分派文件替换。

totals.csv 和 by-task.csv 按声明统计。NATIVE 与 ORIGINAL 均含交集。54,602 项分为仅原版 104、混合 1、仅原生 19,973、未知 34,524。13190 个待复核普通托管声明与 6784 个边界候选只描述原生记录的静态类别，不是已批准的原生实现。第一批 ledger.csv 仅供定位固定声明、静态映射、索引和候选类别。两组来源分别从优先组实测分派与托管轨迹重算，按映像和 MethodDef 去重。未重跑全部实现包的装载、依赖闭包或其他平台。

changes.csv 记录 20 个精确声明。direct 为转入原版的直调数，nested_before 与 nested_after 为定义在 CoreLib 内被其他方法调用的进入次数。retained 为仍由原生处理的同声明其他闭合实参调用。16 个浮点分类共 2907 次，Decimal 两比较各 5 次，UInt64 带 out 的 Math.BigMul 5 次，ReadOnlySpan<Int32>.get_Item 495 次。其他闭合接收者仍有 3913 次原生调用。该属性继续计为混合。共 3417 次变化，分布于 87 个物理位置、72 个根。40517 条托管记录中有 15732 次进入、15706 次返回、26 次展开、12 次抛出、8986 次服务和 55 条历史格式记录。

inputs.sha256 的路径为角色标签。prior 是基线，prefer 是原版优先，removed 是撤销版。对应的 -output 是各版捕获文件。input 是三版共用的入口程序集、微软参考输入与追踪清单。runtime 是显式装载的三个实现程序集。first-report 是首次审计的静态底表。replay、tests、audit 是本次复核脚本。outputs.sha256 包含下列重建输出的四个摘要，约 19 MB 的 declarations.csv 在复跑目录保留。

从仓库根执行小表自检，无需宿主或原始捕获。它只验证变更明细、任务合计和反例。

python -B tests/compat/bcl_audit/test_priority_ledger.py

完整离线重建需要 inputs.sha256 对应的原始大文件。以下为本机保留路径，重建时选择不存在的输出目录。prior 目录需同时包含 input 与 prior-output。逐文件核对 outputs.sha256。若只持有仓库小表，不能宣称完整重放。

$p = 'F:\nclr-build\cx32a\a32\tmp'
python -B tests/compat/bcl_audit/priority_ledger.py --index out/task054-verified/report/ledger.csv --previous "$p/prior" --prefer "$p/prefer" --probe "$p/removed" --out "$env:TEMP/nova-ledger-09"

首次比对漏选 span-i4，在第 20962 行 Array29Cases::AliasedMemorySort IL_00AE 拒绝。核对实际 MemberRef、实参与 CoreLib 目标后补齐第四组。第八批和工作树基线的 60 条 AppDomain / AssemblyContext 原生子号变化只出现在 11 个位置，托管轨迹未变，不计入本批迁移。此目录独立于历史 report.py 账本和发布审计。
