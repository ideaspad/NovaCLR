TASK-054 第十七批　整数旋转

Windows x64、MSVC 19.44、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
构建区 F:\nclr-build\cx32a。P16-capture 和 Q-capture 的普通及审计宿主
各通过 7,114 个入口、35,570 行，分派和托管两份输出摘要分别相同。Q17 在
冻结的 Q 库和同次构建的宿主对象上重新编译 linked_scalar.cpp、math_scalar.cpp
并链接。声明与聚合统计根据 Q17-capture 完整输出计算。

SByte、Byte、Int16、UInt16、UInt32、Int64、UInt64 的 RotateLeft 与 RotateRight
各五次，七十个根均从 MathScalar 改走 CoreLib 原版方法。三十次嵌套调用另有
六十条进入及返回事件。逐行核对 2,912,342 次分派，其余不变。保留八十次
原生对照，包括 Int32。剔除新增的二百条托管事件，之前的字节流保持不变。

14 个直接声明从仅原生转为仅原版。两个 UInt32 BitOperations 声明从未知
变为仅原版，证据来自 UInt32 包装方法中的真实调用。两个 UInt64 BitOperations
声明在公开入口各有五次原生调用，在 Int64 和 UInt64 包装方法中各有十次原版
调用，因此属于混合。此项需要核对调用点与原始签名，只对比处理编号会误判。
54,602 项中仅原生 19,892、仅原版 183、混合 6、未知 34,521。

仓库保留 by-task.csv、changes.csv、outputs.sha256。小表核验不重放原始轨迹。
完整重放需保留第十六批声明表、主组输入和两轮采集。仓库根 PowerShell 命令如下。

$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_rotate.py --input "$r/a32/tmp/prior" --index "$r/ledgerP16/declarations.csv" --before "$r/P16-capture" --after "$r/Q17-capture" --out "$env:TEMP\batch17-$([guid]::NewGuid())"
python -B tests/compat/bcl_audit/priority_rotate.py --verify docs/evidence/bcl-rotate
python -B tests/compat/bcl_audit/test_priority_rotate.py
