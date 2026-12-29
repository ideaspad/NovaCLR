TASK-054 第十四批　System.Math.BigMul(Int32,Int32)

Windows x64，MSVC 19.44，SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
第十三批复验 L 与本批 O 使用相同的三程序集装载次序和输入。两宿主均通过
7,114 个入口、35,570 行。完整宿主日志和跟踪保存在构建区 l32、o32。

2,912,342 条分派中仅 Decimal20Cases::WidenedProduct 的 060006F3 IL_0004
发生变化。0A00162C 的 5 次 100E5/00000508 均改为 20000/0600063B，
进入并返回 System.Private.CoreLib 的 System.Math::BigMul，无子调用。
原有托管树与其他分派逐项相同。Numeric23Cases::Products 的 06001363
IL_0003 0A0037D6 是 System.Int32::BigMul，物理方法 06001658，仍为原生。
两者共用旧处理编号，不能合并统计。最初的离线脚本把后者误判为迁移目标，
在第 2041291 条拒绝。用 Numeric23.cs、固定 trace.tsv 和上期声明表核实后
改为五次不变对照。新增改派和缺失对照的拒绝测试。没有改动原始输入和轨迹。

本批新增一个 TASK-034 原版声明。54,602 项中仅原生 19,912、仅原版 163、
混合 4、未知 34,523。专项组不计入。outputs.sha256 含完整声明表的摘要。
仓库中的小表只能复核变化和总量。重放须保留两次采集和第十三批声明表。

在仓库根 PowerShell 执行
$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_signed.py --input "$r/a32/tmp/prior" --index "$r/g32/tmp/project/declarations.csv" --before "$r/l32" --after "$r/o32" --out "$env:TEMP\batch14-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_signed.py --verify docs/evidence/bcl-signed-bigmul
python -B tests/compat/bcl_audit/test_priority_signed.py

SHA256
c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0  Priority.dll
62dcd7023bce5af677fa2656d897c8df0d4ac5e100d90758207b2d043eafe69d  cases.tsv
38f07b40a7d471e860d337e82adb15e1a68db1e722997a3e7563f609a716e6c5  trace.tsv
9488cf17b59aa23f8d06082c41147c92e4dd9dee41b55a0af135f10efec17464  frozenO/priority_plain.exe
df685273680d2461a137b93f990bb9fc43b6bc9a669c4d9bc5e9f22a5ddb08c8  frozenO/bcl_audit_host.exe
59cbbdb3290b03723c8d1934604056d23be1c665ed8b3eb06939828f9816a3eb  frozenO/novaclr.lib
92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d  o32/audit.log
3eb0a60840387e6a698c722d52ebe3957f0a6585146bf7d28500c5f183951d8f  o32/audit.tsv
8ec9e8adf3993c802bd3e504cee17f4eca133694c1eace9f05ee4e54b781816a  o32/managed.tsv
