TASK-054 第三十二批　整数位计数和旋转

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y31 和 Y32 两份采集，共核对 2,912,342 条分派。

21 个声明中，18 个首次命中，3 个由混合转为仅原版。115 次直接进入、185 次嵌套进入，另有 65 次服务，新增 665 条事件。

捕获当批的账本中，54,602 个声明分为仅原生 19758、仅原版 319、混合 5、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_integer_bits.py --input "$r/a32/tmp/prior" --index "$r/y25/tmp/ledgerY31/declarations.csv" --before "$r/Y31-capture" --after "$r/Y32-capture" --out "$env:TEMP\batch32-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_integer_bits.py --verify docs/evidence/bcl-integer-bits
python -B tests/compat/bcl_audit/test_priority_integer_bits.py
