TASK-054 第十五批　Int32.BigMul 和 UInt32.BigMul

环境为 Windows x64、MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App
10.0.14。普通与审计宿主各执行 7,114 个入口、35,570 行。对照使用相同的
Priority.dll、cases.tsv、trace.tsv 和三项实现依赖。构建区为 F:\nclr-build\cx32a。
原始输出分别在 o32、P15-capture。P15 的版本为 acceptedO 加 p27 的代码。

在 2,912,342 次分派中，06001363 的两个调用位置各变化五次。
IL_0003 的 0A0037D6 进入 06001658，再由 IL_0002 调 0600063B。
IL_000C 的 0A0037D7 进入 060027DE，再由 IL_0002 调 0600063A。
这两条路径均在 System.Private.CoreLib 内执行包装方法和 Math 原版方法。
离线核对逐一检查 10 个根、10 个子方法的进入和返回、其他分派和既有托管流。
链接层撤销了两个包装方法的手写绑定。Math 两个声明在此前已有原版证据。

新增两个 TASK-034 声明。54,602 项中仅原生 19,910、仅原版 165、混合 4、
未知 34,523。专项用例不计入优先集。仓库只存变化表、按任务汇总和三表摘要。
--verify 核对小表及固定摘要。重放原始轨迹还需要旧声明表和两轮完整的原始输入。

在仓库根的 PowerShell 执行

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_product.py --input "$r/a32/tmp/prior" --index "$r/ledgerO3/declarations.csv" --before "$r/o32" --after "$r/P15-capture" --out "$env:TEMP\batch15-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_product.py --verify docs/evidence/bcl-product
python -B tests/compat/bcl_audit/test_priority_product.py
