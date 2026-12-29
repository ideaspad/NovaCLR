TASK-054 第二十三批　浮点绝对值极值

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 U22 和 U23 两份采集，共核对 2,912,342 条分派。

Single、Double、Math、MathF 共十二个声明迁移。16 个位置的 80 次分派改变，旧 1,402,173 行事件逐字保留，新增 850 次进入、850 次返回和 360 次位转换服务。二十次向 MathF 和 Math 的子调用按实际声明去重。

捕获当批的账本中，54,602 个声明分为仅原生 19861、仅原版 216、混合 4、未知 34521。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_magnitude.py --input "$r/a32/tmp/prior" --index "$r/u02/tmp/ledgerU22/declarations.csv" --before "$r/U22-capture" --after "$r/U23-capture" --out "$env:TEMP\batch23-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_magnitude.py --verify docs/evidence/bcl-magnitude
python -B tests/compat/bcl_audit/test_priority_magnitude.py
