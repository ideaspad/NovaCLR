TASK-054 第三十四批　浮点符号判定

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y33 和 Y34 两份采集，共核对 2,912,342 条分派。

五个声明，30 次直接调用和 20 次转发，两个 NaN 异常。原有 1,423,266 条托管记录均保留，新增 110 条。Half 与 NFloat 及既有整数泛型转接未计入本批。

捕获当批的账本中，54,602 个声明分为仅原生 19750、仅原版 327、混合 5、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_float_signs.py --input "$r/a32/tmp/prior" --index "$r/y32/tmp/ledgerY33/declarations.csv" --before "$r/Y33-capture" --after "$r/Y34-capture" --out "$env:TEMP\batch34-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_float_signs.py --verify docs/evidence/bcl-float-signs
python -B tests/compat/bcl_audit/test_priority_float_signs.py
