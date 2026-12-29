TASK-054 第三十五批　可写与只读 Span 切片

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y34 和 Y35 两份采集，共核对 2,912,342 条分派。

四个 Slice 重载，覆盖 371 个调用位置及 25 种闭合签名，共 1,933 次进入。1,908 次调用切片构造器，25 次抛出并展开，新增 9,690 条托管事件。未推广至任意泛型元素或 GC 快照视图。

捕获当批的账本中，54,602 个声明分为仅原生 19746、仅原版 331、混合 5、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_span_slices.py --input "$r/a32/tmp/prior" --index "$r/y04/tmp/ledgerY34/declarations.csv" --before "$r/Y34-capture" --after "$r/Y35-capture" --out "$env:TEMP\batch35-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_span_slices.py --verify docs/evidence/bcl-span-slices
python -B tests/compat/bcl_audit/test_priority_span_slices.py
