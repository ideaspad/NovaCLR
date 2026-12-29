TASK-054 第二十批　整数旋转的位运算入口

Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用相同 Priority.dll 与三项框架依赖，普通宿主和审计宿主各 7,114 个入口、
35,570 行。对照 J1 和 R20 两份采集，共核对 2,912,342 条分派。

BitOperations 的 UInt64、UIntPtr 左旋和右旋共四个声明改走原版。20 次直接调用、10 次嵌套共新增 60 条进入与返回记录。UInt64 两项此前为混合，UIntPtr 两项首次出现原版。UInt32 Intrinsic 和已迁移的包装入口仍按各自身份判断。

54,602 个声明中仅原生 19885、仅原版 192、混合 4、未知 34521。
以上口径只适用于固定输入和依赖。服务记录不计原版方法。

完整重放需上批声明表、Priority 输入及前后两次捕获。--verify 只检查精简归档。
在仓库根目录的 PowerShell 中运行以下命令，每项须退出 0。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_bit_operations.py --input "$r/a32/tmp/prior" --index "$r/r33/tmp/ledgerJ1/declarations.csv" --before "$r/J1-capture" --after "$r/R20-capture" --out "$env:TEMP\batch20-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_bit_operations.py --verify docs/evidence/bcl-bit-operations
python -B tests/compat/bcl_audit/test_priority_bit_operations.py
