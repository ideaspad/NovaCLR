TASK-054 第四十二批　INumber<Int32> 的静态接口分派

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y41 和 Y42 两份采集，共核对 2,912,342 条分派。

Max、Min、Sign 分别有 5、5、4 次受约束调用选择 Int32 的原版实现，新增 28 条托管事件。这些具体实现已有原版证据。三个接口默认体均无执行，Max 和 Sign 两个声明从仅原生改为未知，Min 仍有其他闭合类型的 10 次原生分派。不能把具体实现的返回计为默认体执行。observed-calls.csv 逐项保留入口、接口槽、实际目标和下层调用，observations.sha256 另封存旁证。

捕获当批的账本中，54,602 个声明分为仅原生 19723、仅原版 353、混合 4、未知 34522。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_constrained_order.py --input "$r/a32/tmp/prior" --index "$r/y04/tmp/next/tmp/review40/tmp/ledgerY41/declarations.csv" --before "$r/Y41-capture" --after "$r/Y42-capture" --out "$env:TEMP\batch42-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_constrained_order.py --verify docs/evidence/bcl-constrained-order
python -B tests/compat/bcl_audit/test_priority_constrained_order.py
