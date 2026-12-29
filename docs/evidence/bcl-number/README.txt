TASK-054 第二十一批　浮点 MinNumber 与 MaxNumber

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 R20 和 R21 两份采集，共核对 2,912,342 条分派。

Single、Double 的四个入口各 5 次进入和返回。NaN 路径的 20 次 IsNaN 子调用同样执行微软 IL，子方法已有原版记录。合计新增 80 条事件，保留 30 个原有对照。联合整库 K1 与 R21 的分派和方法事件两份文件逐字节一致。

54,602 个声明中仅原生 19881、仅原版 196、混合 4、未知 34521。
以上口径只适用于固定输入和依赖。服务记录不计原版方法。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_number.py --input "$r/a32/tmp/prior" --index "$r/r34/tmp/ledgerR20/declarations.csv" --before "$r/R20-capture" --after "$r/R21-capture" --out "$env:TEMP\batch21-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_number.py --verify docs/evidence/bcl-number
python -B tests/compat/bcl_audit/test_priority_number.py
