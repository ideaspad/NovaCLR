TASK-038  持久对象图中的任务完成源

在仓库根目录执行下列命令。输出目录须尚未创建，省略该选项会使用临时目录。

python tests/compat/priority/taskexec_rejection/verify.py --native <compat_priority.exe> --plain <priority_plain.exe> --output <新目录>

dotnet 仅编译 TaskSourceGuard。该负例验证 NovaCLR 的调用生命周期边界，
不进入 .NET 参考结果或兼容性覆盖统计。普通与追踪宿主各自创建单个上下文，
依次对 Seed、Direct、Recover、Nested、Recover 各执行五次，输入为 0、1、
-1、Int32.MinValue 和 Int32.MaxValue。

Seed 通过静态字段和外层对象分别保留含有两种 TaskCompletionSource 的
对象。Direct 和 Nested 每次都先创建同形的新对象及完成源，再触发收集并
读取上一次调用留下的字段。旧字段应在读取时返回状态 5，输出哨兵必须保持
原值。若错误地复用本次调用中同号任务的结果，检查即失败。Recover 重新写入
两个字段，并在收集后核对别名和结果。追踪宿主还核对各次调用的分配顺序。

这一边界允许对象图继续存活，拒绝跨调用复用完成源。它没有证明用户自定义
调度器、跨线程回调或跨调用任务恢复可用。
