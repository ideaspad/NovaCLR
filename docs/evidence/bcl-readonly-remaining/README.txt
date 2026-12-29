TASK-054 第二十四批　只读跨度索引的其余七种闭合实例

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 U23 和 U24 两份采集，共核对 2,912,342 条分派。

get_Item 剩余 225 次分派改走原版。180 次正常返回、45 次越界，共增加 810 个事件，原有只读索引与可写对照保持不变。账本仅切换一个声明的分类。

捕获当批的账本中，54,602 个声明分为仅原生 19861、仅原版 217、混合 3、未知 34521。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_readonly_remaining.py --input "$r/a32/tmp/prior" --index "$r/u06/tmp/ledgerU23/declarations.csv" --before "$r/U23-capture" --after "$r/U24-capture" --out "$env:TEMP\batch24-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_readonly_remaining.py --verify docs/evidence/bcl-readonly-remaining
python -B tests/compat/bcl_audit/test_priority_readonly_remaining.py
