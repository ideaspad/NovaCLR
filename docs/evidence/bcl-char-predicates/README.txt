TASK-054 第三十八批　Char 的六项分类谓词

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y37c 和 Y38c 两份采集，共核对 2,912,342 条分派。

IsLetter、IsLetterOrDigit、IsNumber、IsPunctuation、IsSeparator 和 IsSymbol 的单字符重载共 300 次原版调用，新增 7,953 条托管事件。带字符串和索引的 305 次调用单独作为对照，保留先前路径。

捕获当批的账本中，54,602 个声明分为仅原生 19736、仅原版 341、混合 5、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_char_predicates.py --input "$r/a32/tmp/prior" --index "$r/y18/tmp/next/ledgerY37/declarations.csv" --before "$r/Y37c-capture" --after "$r/Y38c-capture" --out "$env:TEMP\batch38-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_char_predicates.py --verify docs/evidence/bcl-char-predicates
python -B tests/compat/bcl_audit/test_priority_char_predicates.py
