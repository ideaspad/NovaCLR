TASK-054 第二十九批　浮点 IsPow2 及内部 PopCount

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 W28b 和 W29 两份采集，共核对 2,912,342 条分派。

Single 与 Double 两个直接入口和四个内部 PopCount 均按真实映像与令牌计数。四个内部声明各 5 次进入并返回，其中三个仍有原生直调而转为混合，另一个从未知转为仅原版。

捕获当批的账本中，54,602 个声明分为仅原生 19783、仅原版 293、混合 6、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。取长在 Byte 之外仍有原生分派。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_float_powers.py --input "$r/a32/tmp/prior" --index "$r/y02/tmp/ledgerW28/declarations.csv" --before "$r/W28b-capture" --after "$r/W29-capture" --out "$env:TEMP\batch29-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_float_powers.py --verify docs/evidence/bcl-float-powers
python -B tests/compat/bcl_audit/test_priority_float_powers.py
