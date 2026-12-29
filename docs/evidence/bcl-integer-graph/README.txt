TASK-054 第四十四批　整数 Create 与内部转换

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y43 和 Y44 两份采集，共核对 2,912,342 条分派。

36 个转换入口从仅原生改为仅原版。2 个 Type 辅助方法改为混合。另有 3 个接口槽不再有原生见证，也没有进入默认体，改列未知。新增 320 次根调用、6,935 次内部调用，含 30 次抛出和 60 次展开。总共新增 14,540 条事件，旧有 288,168 次服务保持不变。这里复现的是 Y43 到 Y44 的顺序变化，不重复累计 Y39 到 NY2 的相同调用。旁证见 observed-calls.csv 和 joint 目录。

捕获当批的账本中，54,602 个声明分为仅原生 19680、仅原版 390、混合 7、未知 34525。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_integer_graph.py --input "$r/a32/tmp/prior" --index "$r/z09/tmp/ledgerY43/declarations.csv" --before "$r/Y43-capture" --after "$r/Y44-capture" --before-hosts "$r/frozenY43" --after-hosts "$r/frozenY44" --runtime "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14" --out "$env:TEMP\batch44-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_integer_graph.py --verify docs/evidence/bcl-integer-graph
python -B tests/compat/bcl_audit/test_priority_integer_graph.py
