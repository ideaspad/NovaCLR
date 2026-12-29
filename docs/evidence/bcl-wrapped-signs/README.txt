TASK-054 第四十一批　Half 与 NFloat 的符号判定

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y40 和 Y41 两份采集，共核对 2,912,342 条分派。

固定依赖下 Half.Sign 共 10 次调用转入原版，新增 83 条托管事件，含 5 次抛出。两项 Half 谓词保留原生直达和嵌套原版，分类为混合。NFloat.Sign 在另加转发库后才观察到原版，不把该附加结果写入本表。

捕获当批的账本中，54,602 个声明分为仅原生 19725、仅原版 353、混合 4、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_wrapped_signs.py --input "$r/a32/tmp/prior" --index "$r/y06/tmp/next/tmp/ledgerY40/declarations.csv" --before "$r/Y40-capture" --after "$r/Y41-capture" --out "$env:TEMP\batch41-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_wrapped_signs.py --verify docs/evidence/bcl-wrapped-signs
python -B tests/compat/bcl_audit/test_priority_wrapped_signs.py
