TASK-054 第四十批　Span 单元素构造

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y39 和 Y40 两份采集，共核对 2,912,342 条分派。

Span<T>(ref T) 和 ReadOnlySpan<T>(in T) 的 Byte、Int32 闭合共 12 个入口调用位置、60 次进入和 60 次返回。30 次只读路径的 Unsafe.AsRef 单列为服务。旧 1,479,578 条托管事件逐条保持，新增 150 条。未验证任意指针或跨帧逃逸。

捕获当批的账本中，54,602 个声明分为仅原生 19728、仅原版 352、混合 2、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_span_elements.py --input "$r/a32/tmp/prior" --index "$r/y27/tmp/next/tmp/ledgerY39/declarations.csv" --before "$r/Y39-capture" --after "$r/Y40-capture" --out "$env:TEMP\batch40-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_span_elements.py --verify docs/evidence/bcl-span-elements
python -B tests/compat/bcl_audit/test_priority_span_elements.py
