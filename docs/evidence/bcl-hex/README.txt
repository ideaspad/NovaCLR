TASK-054　第十三批 Char 十六进制判断

Windows x64，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。使用 bcl-indexing 第十二批宿主作 before，第十三批集成双宿主作 after。两组以相同顺序装载 Microsoft.VisualBasic.Core、System.Runtime、System.Private.CoreLib，以同一份 Priority.dll 和微软参考 cases.tsv 运行。普通与审计宿主各通过 7,114 个入口、35,570 行。

2,912,342 条分派中仅 CharCases.Ascii（0600034C）的三个位置发生变化。下列目标在 CoreLib 原版 IL 中都在 IL_0001 调用各自的 System.HexConverter 辅助方法，每处 50 次。全部进入并返回，辅助方法无下层调用或服务。原有托管调用树和其他分派逐项不变。

调用位置   MemberRef   包装方法                 MethodDef   辅助方法        MethodDef
IL_002F    0A000951    IsAsciiHexDigit           06000E31    IsHexChar       06002B4B
IL_003C    0A000952    IsAsciiHexDigitLower      06000E33    IsHexLowerChar  06002B4D
IL_0049    0A000953    IsAsciiHexDigitUpper      06000E32    IsHexUpperChar  06002B4C

changes.csv 的 direct 和 helper_entries 分别统计直调与辅助方法进入。三个 HexConverter 方法不在固定公开声明表内。按原始声明账本的任务分配，三个 Char 方法归 TASK-032。54,602 项互斥类别为仅原生 19,913、仅原版 162、混合 4、未知 34,523。未计入新增入口、未提供依赖时的调用、其他平台或缺件恢复专项。

重采样沿用 bcl-receivers/README.txt 三程序集主组命令、次序和二进制日志要求。inputs.sha256 给出对应角色的摘要。仓库只保留小表，原始大文件和完整声明账本保留在构建区。仓库根的小表核对检查摘要、逐任务总计、方法与辅助目标、错配反例。

python -B tests/compat/bcl_audit/test_priority_hex.py

完整离线重放需要两版原始日志以及第十二批声明表。第十二批 declarations.csv 的重建见 bcl-indexing/README.txt。以下使用本机留存路径。输出目录应为新目录，按 outputs.sha256 核对三个文件。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_hex.py --index "$r/f32/tmp/project/declarations.csv" --before "$r/f32/tmp/fixed" --after "$r/g32/tmp/fixed" --out "$env:TEMP/nova-hex"
