任务和异步状态机中的逻辑上下文

Windows x64、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
使用同次 Release 构建的两个宿主，$b 指向构建目录。
在源码根目录运行下列命令。--output 指定一个尚未创建的目录。

    $p = Join-Path $b 'tests/compat/priority'
    python -B tests/compat/task_flow/verify.py --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe" --repeat 3 --output $output

脚本离线编译 TaskFlow.dll。每轮先用 .NET 10.0.14 产生独立观察，再将
同一 DLL 和输入交给普通宿主、插桩宿主。后两轮轮换方法次序。若不传
--output，成功后删除临时目录，失败时保留并打印路径。

Program.cs 通过 25 个 i32(i32) 入口核对 125 个结果。检查冷任务构造时快照、
任务嵌套和错误退出、Action 回调与继续、ExecutionContext.Run、显式恢复、
安全及不安全的等待器登记、流动抑制、取消回调、捕获字段和嵌套真实异步调用。
入参为 0、1、-1、Int32.MinValue 和 Int32.MaxValue。
参考端在每次观察结束时恢复初始上下文，避免污染下一个独立调用。

异步启动恢复调用者的现场。有捕获或需要排队的继续也有独立现场。
无捕获的内联继续沿用完成线程的逻辑值，写入对完成线程可见。嵌套完成时，
若内层捕获的作用域已经退出，外层无捕获的继续仍使用内层完成时的现场，
不会把写入带回最外面的调用者。比较执行上下文时，恢复流动后保留非空值，
新捕获与旧捕获的对象身份可以不同。每轮由实际 MethodDef 和状态字段首次读取
点核实六个用户异步方法的 120 次 MoveNext 进入，另核实 Worker.Read 的 65 次进入。

Boundary.cs 在一次宿主进程中依次调用多个入口。普通托管对象可以被静态字段
保留，内部的 AsyncLocal<int> 和 ExecutionContext 身份只能在所属调用内解析。
Publish 与 Rewrite 共 10 次读写应通过。OldKey 与 OldSnapshot 各 5 次读旧身份，
即使下一次调用新建了相同序号的键或快照，也必须以状态 5 拒绝，诊断必须指向
另一调用。ThreadLocal<int>、AsyncLocal<long>、直接静态字段、按引用传递和
方法返回通道各拒绝 5 次。两个宿主必须给出相同错误且保护输出哨兵。

这些断言只覆盖用户 DLL、已支持的 Task 和上下文绑定。没有为普通 BCL 方法
增加绑定。任务仍由单次调用内的协作队列驱动。没有跨调用延续、跨映像上下文
传递或托管线程池保证。复核时还应运行 task_context_differential、原有任务和
线程测试、async_cases 与 async_depth，任一失败保留输入、轨迹和首差。
撤回时按组恢复验证器、字段存储、状态机、上下文和执行器，移除本目录。
