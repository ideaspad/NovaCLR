TASK-054 第四十三批　Decimal 整数隐式转换

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 Y42 和 Y43 两份采集，共核对 2,912,342 条分派。

Decimal.op_Implicit(Int32) 进入原版 630 次，内部 Decimal(Int32) 构造函数进入原版 630 次。两层均完整返回，新增 2,520 条托管事件。原有 428 次直接构造仍由原生处理，所以构造函数保留混合分类。回调的多次访问按调用点分别核对。

捕获当批的账本中，54,602 个声明分为仅原生 19721、仅原版 354、混合 5、未知 34522。
以上口径只适用于固定输入和依赖。服务不计原版方法。
历史分类的补充核对和更正见 docs/evidence/runtime-joint.md。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_decimal_integer.py --input "$r/a32/tmp/prior" --index "$r/y02/tmp/ext/tmp/compare42/tmp/ledgerY42/declarations.csv" --before "$r/Y42-capture" --after "$r/Y43-capture" --out "$env:TEMP\batch43-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_decimal_integer.py --verify docs/evidence/bcl-decimal-integer
python -B tests/compat/bcl_audit/test_priority_decimal_integer.py
