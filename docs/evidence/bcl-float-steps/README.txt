TASK-054 第二十七批　浮点步进、角度和偶数判定

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 U26 和 W27 两份采集，共核对 2,912,342 条分派。

13 个声明、17 个调用位置。覆盖 BitIncrement、BitDecrement、角度转换和 Single.IsEvenInteger，保留 Double.IsEvenInteger 原有对照。

捕获当批的账本中，54,602 个声明分为仅原生 19837、仅原版 241、混合 3、未知 34521。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_float_steps.py --input "$r/a32/tmp/prior" --index "$r/w18/tmp/ledgerU26/declarations.csv" --before "$r/U26-capture" --after "$r/W27-capture" --out "$env:TEMP\batch27-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_float_steps.py --verify docs/evidence/bcl-float-steps
python -B tests/compat/bcl_audit/test_priority_float_steps.py
