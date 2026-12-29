TASK-054　第十一批实例方法与集合属性的分组实测

Windows x64，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。沿用 bcl-widths 的 Priority.dll 和微软参考 cases.tsv，以第十批双宿主为 before，修正集合有效范围的集成版为 after。普通与审计宿主都逐行比对结果。inputs.sha256 给出宿主、输入、实现库、日志与重放脚本摘要。

主组 main 依次显式装载 Microsoft.VisualBasic.Core、System.Runtime、System.Private.CoreLib，7,114 个入口各 5 个输入，共 35,570 行。2,912,342 条分派中只有 Decimal16Cases.Compare 的两个实例调用变化。IL_0037 处 Equals(Decimal) 进入 060003A2，IL_0057 处 CompareTo(Decimal) 进入 0600039F，各 5 次，共新增 149 次嵌套进入。逐次检查 IL_0003 的 06000473 VarDecCmp 调用树、服务及返回。Object 重载各 15 次仍在原路径，静态 Equals 的 5 次原版调用也不变。Math.BigMul(UInt64,UInt64,out UInt64) 5 次使用局部槽，数组情形另由专项覆盖。

changes.csv 与 by-task.csv 只按主组计数。第十批的 54,602 项声明按互斥类别对账，原生独有 19,928、原版独有 149、混合 1、未知 34,524。UNKNOWN 沿用上批，完整 declarations.csv 保留在构建区。profiles.csv 逐个列出两组的部分 MemberRef 及前后分派对，previous 与 current 对应分派标识和操作数。

子组 list 额外装载 System.Collections，复用固定入口程序集，选取对 List<Int32>.Count 或 Capacity 的所有 getter 直接调用入口。11 个入口、55 行、2,450 条分派。7 个入口内的 17 个物理位置合计 85 次读取 Capacity 转入 0600A443，全部进入并返回。90 次 Count 读取仍为原版。5 次 Capacity 写入与 50 次 Add 仍为原生。主组未加载此依赖，85 次 Capacity 读取与 90 次 Count 读取都继续由原生处理。两组数字不可相加，不能把整个 Capacity 属性、任意 T 或完整集合路径列作已迁移。

初次集成中，Collections26Cases.CollectionErrors、CollectionItems 和 CrossSequence 分别有 5、5、4 行失败，两个宿主一致。CollectionItems 在 06000398 IL_0030 抛出 ArgumentException，共少执行 95 条分派。保留原生 getter 的旧版捕获和这份主组失败日志均触发拒绝。修复后重跑两组，表中只采用修复后的结果。未覆盖后加的 Priority 入口、其他依赖组合或其他平台。

从仓库根执行小表检查，核对摘要、逐任务变动和反例。完整重放另需 inputs.sha256 对应的原始文件。

python -B tests/compat/bcl_audit/test_priority_receivers.py

本机完整离线重放路径如下。选择新输出目录，用 outputs.sha256 核对四张表。第十批 declarations.csv 可依 bcl-widths/README.txt 重建。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_receivers.py --index "$r/c32/tmp/delta2/declarations.csv" --before "$r/c32/tmp/fixed" --after "$r/d32/tmp/fixed" --list-before "$r/d32/tmp/before4" --list-after "$r/d32/tmp/fixed4" --out "$env:TEMP/nova-receiver-replay"

重采样时用 before 及 after 对应宿主运行同一份固定输入。普通宿主参数为各组依次装载的 --load 路径对，后接 Priority.dll 和 cases.tsv。审计宿主在相同参数之后追加 audit.tsv、managed.tsv 两个输出路径。分别以二进制模式记录 plain.log、plain.err、audit.log、audit.err，任一宿主退出码非零即拒绝结果。主组使用完整输入。子组的 cases.tsv 逐行保留原始字节、行序和换行，前两列只选下列 11 个入口。

CallbackRoots21Cases.ListPredicate
Linq20Cases.Capacity
Linq20Cases.LiveList
Linq20Cases.Materialize
List17Cases.Capacity
List17Cases.Editing
List17Cases.Ranges
List18Cases.Transform
ListSpan23Cases.Append
ListSpan23Cases.Changed
ListSpan23Cases.Insert

