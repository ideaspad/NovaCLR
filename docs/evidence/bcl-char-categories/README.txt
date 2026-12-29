TASK-054 第三十一批　Char 数字和大小写分类

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y30 和 Y31 两份采集，共核对 2,912,342 条分派。

IsDigit、IsLower、IsUpper 三个入口共 150 次直接调用。补记两个存在原版子调用且仍有原生直调的声明。只读 GetReference 从第 25 批起已有 96 次嵌套进入，表中单列以免重复累计。对全部 65,536 个 UTF-16 码元的额外复验不计入主组。

捕获当批的账本中，54,602 个声明分为仅原生 19776、仅原版 298、混合 8、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_char_categories.py --input "$r/a32/tmp/prior" --index "$r/y18/tmp/ledgerY30/declarations.csv" --before "$r/Y30-capture" --after "$r/Y31-capture" --out "$env:TEMP\batch31-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_char_categories.py --verify docs/evidence/bcl-char-categories
python -B tests/compat/bcl_audit/test_priority_char_categories.py
