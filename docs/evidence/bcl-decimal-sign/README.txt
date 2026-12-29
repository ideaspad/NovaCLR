TASK-054 第二十六批　Decimal 和 Math 的符号与极值

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 U25 和 U26 两份采集，共核对 2,912,342 条分派。

十个声明共 50 次调用迁移。349 次进入、349 次返回及 42 次服务共新增 740 个事件。Math 向 Decimal 转发 15 次，按声明去重。NU1 的两份结果及两种轨迹均与本批字节一致。

捕获当批的账本中，54,602 个声明分为仅原生 19850、仅原版 228、混合 3、未知 34521。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_decimal_sign.py --input "$r/a32/tmp/prior" --index "$r/w25/tmp/ledgerU25/declarations.csv" --before "$r/U25-capture" --after "$r/U26-capture" --out "$env:TEMP\batch26-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_decimal_sign.py --verify docs/evidence/bcl-decimal-sign
python -B tests/compat/bcl_audit/test_priority_decimal_sign.py
