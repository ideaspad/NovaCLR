TASK-023 · Guid 值语义与 .NET 10 差分

设计与边界

在 src/bcl/net10/guid.h 以 16 个按最高有效字节在前排列的字节表示值。该表示仅供原生适配层
使用，不能据此解释、写入或覆盖托管对象。默认字节序只反转第 1、2、3 个字段，显式大端序
保持不变。CompareTo 按字段的无符号值依次比较，等价于按此内部序列比较。

按三个步骤验证。先用 C# 14 构建真实 net10.0 参照，提取合法和非法输入及其结果。再用 C++17
独立实现值、字节读写、UTF-16 文本解析和格式化。最后对照两端的输出、失败类别、短缓冲区
哨兵、相等与比较次序。目标格式为 D、N、B、P、X，含大小写和外围空白。Parse 失败保留调用者
原值，用状态表达异常类型。TryParse 失败写入空值。格式错误和目标容量不足均不得部分写入。

本项只验证内部算法，不添加 ABI 或 VM，不改变 CoreLib 的身份、绑定表或布局。托管 Guid 的
值类型传递、方法派发、异常构造和生成逻辑由 TASK-042 的 priority/Guid21.cs 单独验证。

复验步骤

从仓库根打开 x64 MSVC Developer PowerShell，使用 Python 3.11+、.NET SDK 10 和所选的
Microsoft.NETCore.App 运行时。每条命令只要求其指定的补丁版本。省略 --runtime 则按
net10.0 项目的默认选择运行，观察标准错误中的实际版本和 CoreLib MVID。

python -B tests/compat/guid/run.py --runtime 10.0.10
python -B tests/compat/guid/run.py --runtime 10.0.14

run.py 在临时目录复制 guid.h、guid_test.cpp、Program.cs 和 Reference.csproj，按此顺序
在每个文件的原始字节后添加一个零字节计算 sources SHA-256。保留 Git 起点并单独记录实际快照。
先运行 Microsoft .NET 的 C# 14 Release 参照，写出 ASCII 文件 oracle.txt，再通过
cl /std:c++17 /W4 /WX /EHsc 分别以 /Od /MDd、/O2 /DNDEBUG /MD 编译原生自研测试。
原生进程只以参照文件为测试输入，不加载 .NET VM。

成功退出 0，执行或差分失败退出 1，命令行或开发环境错误退出 2。失败时保留临时副本与
oracle.txt（若已生成），按报错中的 1 起算行号检查该输入。若需撤回，先隔离该副本，
再撤回本目录和对应头文件的本轮修改。验证托管链路时，另按 priority 的流程核对目标 CoreLib
中 Guid 的类型、字段和各重载签名，并按目标字节序验证封送及异常路径。

参照文件每行一项，字段用空格分开。P 是 Parse 与 TryParse，E 是带格式的 Exact 版本；
其输入及格式逐个 UTF-16 码元写成四位十六进制，null 代表空引用，短横线代表空串。
F 是格式化，V 包含大小端字节、比较及相等，L 是数组构造长度。C# 端先校验 Try 与
完整写入行为，原生端再按每条记录检查相同结果及失败哨兵。数据来自零值、全一值、
单字节边界、固定种子 37 的 96 个向量、每个格式的逐位置截断与替换和遗留数值语法。
其中 X 会忽略内部空白，前 3 个字段按 32 位解析后第二、三字段保留低 16 位；
后 8 个字段各自必须在 0 到 255 之间。D、B、P 的前五段数值兼容加号和 0x 前缀，
末尾八位及 N 使用严格十六进制。上述观察限于本次样本，未证明所有组合等价。

历史快照 · 作者在独立临时副本自检，2026-12-18

REQ-023、BR-023、DESIGN-013、TEST-023。Windows x64，MSVC 工具集 14.44.35207，
.NET SDK 10.0.403。Git 起点 3b234c8a32865b00aeed15e7933c849a217d358e 加未提交文件。
sources  df006d3050f38ab75ab8349fd1b10d579129c9cc851c002ac9db11196b58cb32
两版参照文件 SHA-256 均为 e3b7ade5796f47b3d213f32114d8a758bc061c0823a79bc667b56a3e2448a123。

运行时     CoreLib MVID                            Debug 差异      Release 差异
10.0.10    6f2a68df-033f-46e3-8d3a-5043489dbfb7    0 / 9235        0 / 9235
10.0.14    47f87616-cc44-40db-91db-a39140060003    0 / 9235        0 / 9235

两条命令均退出 0。每组包含 V 163、F 2282、P 4924、E 1847、L 19。V 另将全部 163 项
按原生 compare_to 排序并逐项对照 .NET Order。前期用隔离副本反转首条相等性预期，
原生测试定位第 1 行，报告 1 个差异并退出 1。复验脚本最初误用 dotnet --fx-version，随后
发现 VS 的 Platform=x64 会改变默认输出路径，改为显式输出目录和 dotnet exec --fx-version
后复跑通过。未验证 Wasm32、其他平台或独立接手，托管链路由 TASK-042 继续。

候选 .21 · 作者在独立临时副本复验，2026-12-18

本次调整区分 X 格式中超出 UInt32 范围的分量。Guid(string) 构造函数报告
OverflowException，Parse 仍报告格式错误，TryParse 返回 false 并写入空值。构造函数与
解析入口的差异由 priority/Guid21.cs 中 HexOverflow 验证，未计入下表的原生算法样本。

从候选源码快照分别执行上文的 10.0.10 和 10.0.14 两条复验命令，均退出 0。
Windows x64，MSVC 工具集 14.44.35207，.NET SDK 10.0.403，base=snapshot。
guid.h SHA-256  80fa028169eb99fc9fa6a9f39968d5fea1645aabc0c6e1e3e80919d7514a63ab
sources  867d409014ef6556f46c25dbf5ee5d12bb4d3dccabfe420510b414bef7347c23
oracle.txt SHA-256  e3b7ade5796f47b3d213f32114d8a758bc061c0823a79bc667b56a3e2448a123

运行时     CoreLib MVID                            Debug 差异      Release 差异
10.0.10    6f2a68df-033f-46e3-8d3a-5043489dbfb7    0 / 9235        0 / 9235
10.0.14    47f87616-cc44-40db-91db-a39140060003    0 / 9235        0 / 9235

每组包含 V 163、F 2282、P 4924、E 1847、L 19。本次记录限于上述 Windows x64 原生测试。
