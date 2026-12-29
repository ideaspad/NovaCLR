TASK-038  跨入口等待显式完成源

在源码根目录选择同一版本的宿主。常规回归命令为

python -B tests/compat/priority/async_deferred/verify.py --plain <priority_plain.exe> --native <compat_priority.exe> --output <新目录>

不传 --output 时使用临时目录。可传 --audit <bcl_audit_host.exe> 比较原始追踪及审计注释。
传 --cached <已完成的输出目录> 时复用受信本地输入，核对源码和五份产物的 SHA256。
首次执行和独立复验不要传 --cached。

用 .NET SDK 10.0.403 Release 构建 C# 14 程序集。Microsoft.NETCore.App 10.0.14
在两种分层编译设置下分别生成有序参考值、方法体、字段和调用点。每个方法依次收到
0、1、-1、Int32.MinValue、Int32.MaxValue。普通和追踪宿主在单一上下文内顺序执行
53 组共 265 次标量调用。执行入口及其到达的托管代码在 NovaCLR 内运行。

Begin 分别创建两个 TaskCompletionSource<int>，启动 Task<int> 与 ValueTask<int>
状态机。第一次挂起后调用者返回，后续入口显式完成源。中间的收集和查询不能使任务
完成。独立的输入可以先后成功、取消或失败。实例委托只有在输入正常时执行，
finally、副作用和完成状态一起核对。使用两个独立源，避免把多个等待者的线程调度
先后顺序用作固定预期。Chain 再次挂起，Twice 等待其结果。Advance 检查重映射后
的 Task.Id。Direct 检查只读 ValueTask<int> 静态字段接收者。每条追踪匹配原始
MethodDef、IL 偏移、操作码与操作数，确认 MoveNext、登记、委托目标及完成顺序。

七个额外入口仅由 NovaCLR 执行，每个五次。未完成的结果不能阻塞，缺少静态完成源
的挂起、非空逻辑上下文和线程静态字段仍拒绝。CompleteAndBlock 先调用 FinishOnly
再读取未完成的第二个源。参考端只执行 FinishOnly，随后比较实际状态和恢复结果。
五类等长元数据及 IL 变体覆盖泛型实参、值类型标签、字段写入与取址错误。对所有
60 次拒绝逐行核对诊断、位置和输出哨兵，共比较 150 个拒绝之后的同上下文结果。

额外的 context.cpp 只依赖版本 1 公共头和同版静态库。在 x64 开发环境可单独构建

cl.exe /std:c++17 /EHsc /utf-8 /W4 /WX /MD /O2 /DNDEBUG /I docs/contracts tests/compat/priority/async_deferred/context.cpp <同版的 novaclr.lib> /Fe:deferred_context.exe

给上述脚本加 --embedded <deferred_context.exe>。三轮各自销毁一个仍有两个待恢复
状态机的上下文，在新上下文重放全部 265 个批量结果。非所有者线程的创建、单次调用、
批量调用与销毁必须拒绝。批量失败不得发布部分输出，替换上下文必须拒绝旧方法句柄。

只验证当前映像内、相同宿主上下文的显式完成。未使用后台线程推进托管任务，未覆盖
普通对象字段内跨次完成源、任意异步迭代器、复杂异常图、自定义调度器或多等待者
的并行次序。审计模式核验相同托管样本，不增加微软 BCL 原版 IL 覆盖计数。
