TASK-054 第三十六批　Span 可写下标返回

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y35 和 Y36 两份采集，共核对 2,912,342 条分派。

四种闭合元素类型，332 个入口调用位置、328 个物理位置。12,707 次进入中有 12,672 次返回和 35 次展开，新增 38,226 条托管事件。普通和只读视图保持原有写权限，外部别名通过原来的存储写回。

捕获当批的账本中，54,602 个声明分为仅原生 19745、仅原版 332、混合 5、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_writable_span.py --input "$r/a32/tmp/prior" --index "$r/y32/tmp/ledgerY35/declarations.csv" --before "$r/Y35-capture" --after "$r/Y36-capture" --out "$env:TEMP\batch36-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_writable_span.py --verify docs/evidence/bcl-writable-span
python -B tests/compat/bcl_audit/test_priority_writable_span.py
