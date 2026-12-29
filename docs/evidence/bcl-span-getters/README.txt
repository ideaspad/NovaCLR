TASK-054 第三十三批　Span 取长与判空

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y32 和 Y33 两份采集，共核对 2,912,342 条分派。

四个 Length 和 IsEmpty 方法各增加 2,241、95、1,719、50 次原版返回，共 4,105 次。只读 Length 已有的 200 次嵌套保持不变。纠正前期只覆盖 Byte 便视为整项完成的统计口径。

捕获当批的账本中，54,602 个声明分为仅原生 19755、仅原版 322、混合 5、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_span_getters.py --input "$r/a32/tmp/prior" --index "$r/y27/tmp/ledgerY32/declarations.csv" --before "$r/Y32-capture" --after "$r/Y33-capture" --out "$env:TEMP\batch33-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_span_getters.py --verify docs/evidence/bcl-span-getters
python -B tests/compat/bcl_audit/test_priority_span_getters.py
