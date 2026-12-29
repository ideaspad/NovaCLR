TASK-054 第三十七批　Decimal 的对象比较和小数位数

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y36 和 Y37c 两份采集，共核对 2,912,342 条分派。

Decimal.Scale、Equals(object) 和 CompareTo(object) 共 9 处直接调用位置、45 次执行，40 次返回和 5 次展开。新增 215 条托管事件。另行检查的 constrained. Object.Equals 仍走原生路径，不能把所有装箱和约束调用计为原版。

捕获当批的账本中，54,602 个声明分为仅原生 19742、仅原版 335、混合 5、未知 34520。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_decimal_object.py --input "$r/a32/tmp/prior" --index "$r/y28/tmp/item/tmp/ledgerY36/declarations.csv" --before "$r/Y36-capture" --after "$r/Y37c-capture" --out "$env:TEMP\batch37-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_decimal_object.py --verify docs/evidence/bcl-decimal-object
python -B tests/compat/bcl_audit/test_priority_decimal_object.py
