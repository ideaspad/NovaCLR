TASK-054 第三十批　Decimal 的绝对值极值

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 W29 和 Y30 两份采集，共核对 2,912,342 条分派。

MaxMagnitude、MinMagnitude 两个入口各执行 5 次。新增 272 次进入、272 次返回和 36 次服务。七个公开子调用已有原版证据，服务未计为原版。

捕获当批的账本中，54,602 个声明分为仅原生 19781、仅原版 295、混合 6、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_decimal_magnitude.py --input "$r/a32/tmp/prior" --index "$r/y04/tmp/ledgerW29/declarations.csv" --before "$r/W29-capture" --after "$r/Y30-capture" --out "$env:TEMP\batch30-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_decimal_magnitude.py --verify docs/evidence/bcl-decimal-magnitude
python -B tests/compat/bcl_audit/test_priority_decimal_magnitude.py
