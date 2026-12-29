TASK-054 第二十二批　有符号整数的绝对值极值

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 R21 和 U22 两份采集，共核对 2,912,342 条分派。

SByte、Int16、Int32、Int64 的 MinMagnitude 和 MaxMagnitude 八个声明改走原版。12 处 60 次直接调用及 10 次 IsNegative 子调用共新增 140 个事件，另保留 10 个 IntPtr 对照。

捕获当批的账本中，54,602 个声明分为仅原生 19873、仅原版 204、混合 4、未知 34521。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_int_magnitude.py --input "$r/a32/tmp/prior" --index "$r/r35/tmp/ledgerR21/declarations.csv" --before "$r/R21-capture" --after "$r/U22-capture" --out "$env:TEMP\batch22-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_int_magnitude.py --verify docs/evidence/bcl-int-magnitude
python -B tests/compat/bcl_audit/test_priority_int_magnitude.py
