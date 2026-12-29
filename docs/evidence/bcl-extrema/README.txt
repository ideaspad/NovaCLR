TASK-054 第十八批　浮点极值

Windows x64、MSVC 19.44、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
构建区 F:\nclr-build\cx32a。Q18 延续第十七批的局部重链接方式，同时包含整数
旋转和本批的四个声明。普通与审计宿主各执行 7,114 个入口、35,570 行。
Q17-capture 与 Q18-capture 使用相同输入、装载次序及依赖版本。

Double 的 MaxNative 和 MinNative 分别进入 0600128B、0600128E，Single
分别进入 06001E13、06001E16。方法名中的 Native 和元数据的 Intrinsic
特性不能作为判定依据。四个声明各有五次真实原版 IL 进入和返回。
在 2,912,342 次分派中仅这二十次变化。三十次原生对照和既有托管字节保留。
每次调用的成员引用、偏移、原处理器和签名见 changes.csv。
54,602 项中仅原生 19,888、仅原版 187、混合 6、未知 34,521。
独立的集合、Sum、类型或硬件专项均未增加该口径的原版声明数。

仓库保留两张小表和三张表的字节摘要。--verify 检查小表和固定摘要。
完整重放还需第十七批声明表、主组输入及两轮实采。仓库根 PowerShell 命令如下。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_extrema.py --input "$r/a32/tmp/prior" --index "$r/ledgerQ17/declarations.csv" --before "$r/Q17-capture" --after "$r/Q18-capture" --out "$env:TEMP\batch18-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_extrema.py --verify docs/evidence/bcl-extrema
python -B tests/compat/bcl_audit/test_priority_extrema.py
