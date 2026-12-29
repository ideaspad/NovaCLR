TASK-054 第四十五批　Decimal 泛型整数转换

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y44 和 Y45 两份采集，共核对 2,912,342 条分派。

15 次根调用转入 Decimal 的原版泛型转换，包含内部调用共 380 次进入、380 次返回，10,397 次对照保持。两项整数构造和两个 Create 声明改列混合，两个整数隐式转换从未知改为仅原版。联合版本的 UnsafeOnCompleted 处理器变化不计原版调用。

捕获当批的账本中，54,602 个声明分为仅原生 19676、仅原版 392、混合 11、未知 34523。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_decimal_create.py --input "$r/a32/tmp/prior" --index "$r/z54/tmp/ledgerY44/declarations.csv" --before "$r/Y44-capture" --after "$r/Y45-capture" --out "$env:TEMP\batch45-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_decimal_create.py --verify docs/evidence/bcl-decimal-create
python -B tests/compat/bcl_audit/test_priority_decimal_create.py
