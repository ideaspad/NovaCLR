TASK-054 第十六批　Char.CompareTo(Char) 和 Char.Equals(Char)

环境为 Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App
10.0.14。普通与审计宿主各执行 7,114 个入口、35,570 行。沿用第十五批
Priority.dll、cases.tsv、trace.tsv 和三项实现依赖。原始输出在构建区
F:\nclr-build\cx32a 的 P15-capture 与 P16-capture，P16 在 P15 上增加 p25。

在 2,912,342 次分派中，仅 06000359 的两个调用位置各变化五次。
IL_001B 的 0A000983 进入 06000E1F，IL_002D 的 0A000985 进入 06000E1D。
撤销旧 CharInstance 处理编号 0x23、0x25 对应的 Char 形参绑定。两种 Char
重载各执行五次原版 IL，四个 Object 重载对照共二十次保持原路径。
审计同时核对既有托管调用树和剔除新增事件后的原始字节。专项组独立验证
缺少外观库、缺少实现库、两者缺少与同句柄补载恢复，不并入声明数。

新增两个 TASK-032 声明。54,602 项中仅原生 19,908、仅原版 167、混合 4、
未知 34,523。小表及固定摘要可离线核验。运行原始差分还需保留前一批完整
声明表、输入和两轮完整捕获。增加 --previous 可从第十四批起复查分派。

在仓库根的 PowerShell 执行

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_char_compare.py --input "$r/a32/tmp/prior" --index "$r/ledgerP15/declarations.csv" --before "$r/P15-capture" --after "$r/P16-capture" --out "$env:TEMP\batch16-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_char_compare.py --verify docs/evidence/bcl-char-compare
python -B tests/compat/bcl_audit/test_priority_char_compare.py
