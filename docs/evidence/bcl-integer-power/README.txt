TASK-054 第三十九批　指针宽度整数与 BitOperations

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y38c 和 Y39 两份采集，共核对 2,912,342 条分派。

IntPtr、UIntPtr 和 BitOperations 的 9 个声明，涉及 IsPow2 与有符号指针的幅值选择。改动 45 次分派，新增 118 条托管事件，包含 14 次嵌套调用。此前的 40 次 IsPow2 嵌套调用仍保留。仅核验 Windows x64 的本机整数。

捕获当批的账本中，54,602 个声明分为仅原生 19730、仅原版 350、混合 2、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_integer_power.py --input "$r/a32/tmp/prior" --index "$r/y25/tmp/next/ledgerY38/declarations.csv" --before "$r/Y38c-capture" --after "$r/Y39-capture" --out "$env:TEMP\batch39-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_integer_power.py --verify docs/evidence/bcl-integer-power
python -B tests/compat/bcl_audit/test_priority_integer_power.py
