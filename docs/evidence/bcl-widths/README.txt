TASK-054　Priority 主组第九批后的 CoreLib 对照

Windows x64，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。冻结第九批撤销版为 before，含字符串跨度修复的集成版为 after。两版使用同一份 Priority.dll、微软参考 cases.tsv 及 7,114 个入口，每入口 5 个输入。普通与审计宿主各自逐行比对 35,570 个返回值。显式装载 Microsoft.VisualBasic.Core、System.Runtime、System.Private.CoreLib。未加入 System.Collections，未合入后续新增的 Priority 入口。本证据不覆盖未供给依赖时的回退、所有闭合类型、完整平台兼容性或实际移除绑定情况。

审计共 2,912,342 行分派。44 个声明中有 285,957 次原生直调转入原版 IL，分布于 1,156 个物理位置、1,859 个入口。按 Priority 的 MethodDef 和 IL 偏移去重物理位置。整数 24 个声明 120 次、Decimal 6 个 70 次、Char 12 个 553 次、String.Length 283,371 次、ReadOnlySpan<Char>.Item 1,843 次。逐位置检查原始调用、接收者、操作数、目标映像和 MethodDef、进入和返回、调用子树。所有先前托管子树保持不变，其他分派逐行相同。新增 1169 次嵌套进入。服务不计入原版进入。

changes.csv 列出声明的直接迁移次数 direct、原版嵌套次数 nested_before 与 nested_after、转出处理器 prior_handler、其他接收者仍有的原生直调 retained。ReadOnlySpan<T>.Item 仍有 2,070 次其他闭合类型的原生直调。Int32 在第九批已转入，Char 本次转入。by-task.csv 四个分类互斥，按声明一次计数。该表的 NATIVE 与 ORIGINAL 分别只含单一路径，NATIVE+ORIGINAL 独列。与 bcl-transitions 的含交集列对照时须先扣除 overlap。54,602 项中仅原生 19,930、仅原版 147、两种路径 1、未知 34,524。未知由上轮保留。

首次集成版在 MemoryMoreCases.StringViews IL_00D1 和 WhiteSpace IL_00DB 拒绝合法跨度，普通与审计宿主各失败 10 行。复核脚本拒绝该捕获。修复只读字符内存投影后重跑，以下证据仅采用修复版。

从仓库根执行小表核对，与第九批逐任务对账，并拒绝漏项、遗失其他闭合接收者、空调用和任务统计漂移。它不能代替完整重放。

python -B tests/compat/bcl_audit/test_priority_widths.py

完整离线重放需要 inputs.sha256 对应的大文件和第九批 declarations.csv，后者可按 bcl-transitions/README.txt 重建。before 和 after 是宿主，-output 是捕获，input 和 runtime 是共用程序集及参考输入。raw TSV 与完整声明表留在构建区。以下使用本机保留路径，输出目录应为新目录。按 outputs.sha256 核对三张重建表，仓库只保留两张小表。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_widths.py --index "$r/b32/tmp/run2/declarations.csv" --before "$r/a32/tmp/removed" --after "$r/c32/tmp/fixed" --out "$env:TEMP/nova-priority-widths"

重采样时以 inputs.sha256 的程序集、宿主和参考输入为准。审计宿主多接收两个 TSV 输出路径，标准输出需分别保留为 plain.log 与 audit.log。检查两个进程均成功退出，使用新目录保留原始捕获。

$runtime = 'C:\Program Files\dotnet\shared\Microsoft.NETCore.App\10.0.14'
$inputDir = "$r/a32/tmp/prior"
$load = @('--load', "$runtime/Microsoft.VisualBasic.Core.dll", '--load', "$runtime/System.Runtime.dll", '--load', "$runtime/System.Private.CoreLib.dll")
$files = @("$inputDir/Priority.dll", "$inputDir/cases.tsv")
$dest = New-Item -ItemType Directory "$env:TEMP/nova-widths-hosts" -ErrorAction Stop
& "$r/frozen3/priority_plain.exe" @load @files > "$dest/plain.log"
if ($LASTEXITCODE) { throw 'plain failed' }
& "$r/frozen3/bcl_audit_host.exe" @load @files "$dest/audit.tsv" "$dest/managed.tsv" > "$dest/audit.log"
if ($LASTEXITCODE) { throw 'audit failed' }

用 PowerShell 7.4 或更高版本执行上述原生标准输出重定向，保持日志原始字节。替换重放命令的 --after 为 $dest，输出目录另选新路径。
