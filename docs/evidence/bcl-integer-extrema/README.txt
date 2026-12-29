TASK-054 第二十八批　整数最值和符号

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 W27 和 W28b 两份采集，共核对 2,912,342 条分派。

49 个声明共 54 个位置，直接调用 270 次，嵌套 135 次，新增 810 条进入和返回。W28 曾使泛型适配器触发 unknown integral Math operation。W28b 保留原有受约束整数转接，实测 GenericPositive 和 GenericRange 的分派及事件保持不变。

捕获当批的账本中，54,602 个声明分为仅原生 19788、仅原版 290、混合 3、未知 34521。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_integer_extrema.py --input "$r/a32/tmp/prior" --index "$r/w06/tmp/ledgerW27/declarations.csv" --before "$r/W27-capture" --after "$r/W28b-capture" --out "$env:TEMP\batch28-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_integer_extrema.py --verify docs/evidence/bcl-integer-extrema
python -B tests/compat/bcl_audit/test_priority_integer_extrema.py
