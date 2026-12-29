TASK-054 第十九批　只读跨度与联合构建

2026-12-27，Windows x64、MSVC 19.44、SDK 10.0.403、Microsoft.NETCore.App
10.0.14。延续第十八批的主组输入和三项外部依赖。联合构建来自 stageQ，使用
relQ 的 Release 主库、普通宿主与审计宿主。两台宿主各执行 7,114 个入口、
35,570 行。前后结果日志相同。

按物理顺序核对 2,912,342 条分派，只有 3,775 处处理改变。ReadOnlySpan<T>
的 get_Length 进入 06001CDA 共 1,930 次，get_Item 进入 06001CD9 共
1,845 次，含 23 次越界。新增 9,464 条事件覆盖取长、正常取址、越界帮助方法、
异常构造及展开。Unsafe.Add 和异常构造只列为服务。保留可写跨度的 2,954 次
原生对照，保留既有 Char 和 Int32 的 2,338 次进入。声明表按真实来源去重，
同一 get_Item 还有 225 次原生记录，该声明仍为混合。58 个入口计 101 个物理位置。

54,602 个声明中仅原生 19,887、仅原版 188、混合 6、来源未知 34,521。
TASK-031 的 681 项依次是 587、2、1、91。此组未提供 System.Linq 和
System.Collections 的完整依赖，独立的 Sum 与 List.Add 对照未并入统计。

仓库保留两张小表和三张表的字节摘要。--verify 不重跑原始捕获。完整重放需要
上一版声明表及主组原件。开发机的根目录 PowerShell 复跑命令如下。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_readonly.py --input "$r/a32/tmp/prior" --index "$r/ledgerQ18/declarations.csv" --before "$r/Q18-capture" --after "$r/J1-capture" --out "$env:TEMP\batch19-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_readonly.py --verify docs/evidence/bcl-readonly
python -B tests/compat/bcl_audit/test_priority_readonly.py


口径校正（2026-12-27）
上面的声明计数是原采集脚本的冻结输出。get_Length 的原版访问仅覆盖 Byte，
其他闭合类型仍有原生分派。该项应为混合。校正后仅原版 187、混合 7，
曾进入原版的 194 个声明总数不变。详见 docs/evidence/runtime-joint.md。
