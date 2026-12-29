TASK-054 第二十五批　Char.IsWhiteSpace(Char)

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 U24 和 U25 两份采集，共核对 2,912,342 条分派。

50 次字符重载改走原版，50 次字符串重载保持原路径。新增 1,182 条方法及服务事件。第 31 批另核对了嵌套进入的 MemoryMarshal.GetReference，旧记录的分类只反映直接分派。

捕获当批的账本中，54,602 个声明分为仅原生 19860、仅原版 218、混合 3、未知 34521。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_whitespace.py --input "$r/a32/tmp/prior" --index "$r/u33/tmp/ledgerU24/declarations.csv" --before "$r/U24-capture" --after "$r/U25-capture" --out "$env:TEMP\batch25-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_whitespace.py --verify docs/evidence/bcl-whitespace
python -B tests/compat/bcl_audit/test_priority_whitespace.py
