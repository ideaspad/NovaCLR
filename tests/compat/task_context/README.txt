TASK-037、TASK-038　托管任务现场与嵌入线程

范围

本目录使用 SDK 10.0.403 编译 net10.0、C# 14 Release DLL。独立微软进程在
10.0.14 上运行 Reference.Main，记录 28 个标量入口各自的 5 个结果，并从
AsyncStateMachineAttribute 读取每个 MoveNext 的完整类型名和 MethodDef。
NovaCLR 端只读取同一个 DLL，通过公开 C ABI 调用 ContextCases 的 i32(i32)
入口。插桩宿主另记录托管调用及字段访问。嵌入测试只将标量、名称和映像字节
交给另一个所有者，不将托管对象、栈地址或仍有效的调用资格转移给其他线程。

代码归属

src/vm/typed/async_machine.cpp 对私有提升字段核对原始签名和类型身份。已有
三个临时槽可以保存 Int32、AsyncLocal<int>、ExecutionContext 或
SynchronizationContext。只有本次调用内的受检状态机允许保存这些上下文标识。
没有放宽普通类字段、静态字段、状态机公共输入或字段取址规则。

src/vm/typed/ambient_state.inc 只保留本次调用已有的不可变逻辑快照编号和当前
同步上下文、调度器与任务编号。task_work.inc 在登记时捕获逻辑上下文，内联时
沿用执行位置的同步上下文，普通队列和基类 Post 开始干净的同步现场。没有捕获
的内联回调直接使用完成线程的现场。task_pair.inc、task_wait.inc 将每个绑定
到基类同步上下文的调度器与调度器对分开，只有当前上下文匹配时才选择内联。
task_value.cpp 与 async_bind.cpp 在原有精确签名绑定内区分等待器 OnCompleted
与 UnsafeOnCompleted。task_observer.inc 将逻辑值流动与调度器选择分别处理。

src/vm/typed/execute.cpp 执行实际用户 MoveNext。启动、恢复和异常退出都恢复
调用者的现场。每次挂起分别保留逻辑快照和调度目标。迭代分发嵌套完成事件时
另存该次完成的现场，避免错用已经恢复的调用者现场。ConfigureAwait(false)
只控制调度目标。AsyncLocal<int> 仍随已捕获的逻辑上下文流动。

这些任务、同步上下文和调度器服务仍走既有原生绑定。这里的托管轨迹证明用户
DLL 的回调与真实状态机确实执行，不计为微软 BCL 原版 IL 的新增命中。协作队列
由单次 ABI 调用的阻塞等待及退出排空驱动。没有开放多线程共享堆、派生的自定义
同步上下文、跨调用挂起、任意泛型状态机或通用托管线程池。

复验

在启用了 compat_priority、priority_plain 和 task_context_test 的 Windows x64
Release 构建树中，可用以下命令。$b 为该构建树。

    cmake --build $b --target compat_priority priority_plain task_context_test --parallel 1
    ctest --test-dir $b -R "^task_context_differential$" --no-tests=error --output-on-failure

也可直接指定已经构建的三个程序并保留完整证据。$output 应为尚不存在的目录。

    $priority = Join-Path $b 'tests/compat/priority'
    $embedded = Join-Path $b 'tests/compat/task_context/task_context_test.exe'
    python -B tests/compat/task_context/verify.py --plain "$priority/priority_plain.exe" --native "$priority/compat_priority.exe" --embedded $embedded --repeat 3 --output $output

脚本在隔离目录离线编译，输出 .NET 和各宿主的标准输出、错误、原始轨迹与
DLL 摘要。未显式传入 --output 时，成功后清理临时目录，失败时保留并报告。
程序退出 0 才能认定本组成功，缺方法、状态机身份变化、抢跑或重复回调、
返回值不符、异常越界或输入摘要变化都会失败。

观察与失败边界

* 每轮 140 个值在普通宿主、插桩宿主、真实工作线程和泵送继续的所有者上分别
  核对。输入依次为 0、1、-1、Int32.MinValue、Int32.MaxValue。
* 插桩记录按入口和实际 MethodDef 区分 MoveNext。对每个 Release 方法，以首次
  读取状态字段为一次进入，校验每种入口的准确次数。共 140 次状态机进入。
  另有 60 次 Inspect、Observe 及 Write 回调进入，预取消的延续必须为零次。
* 覆盖同步完成、两次先后挂起、先完成后登记、嵌套完成、GC、异常、取消、
  ValueTask<int>、显式延迟继续、Task.Yield、ForceYielding、调度器对、
  同步上下文身份、缺失上下文、切换后排队、内联及等待器登记的流动差异。
* embedding.cpp 使用 TaskExecutor 的专用 OS 工作线程。以 promise 控制开始，
  无固定休眠。先在初始上下文验证重复创建和错线程访问返回 8，所有者关闭后
  工作线程才能创建自己的上下文。工作线程执行整批方法并关闭。宿主显式泵送
  一次继续，重新创建上下文，复跑同一批并比对。受检方法返回的线程编号须与
  所在物理线程一致。每个批次使用独立的 Coordinator 登记、取得执行权和排空。
* 过期方法返回 2。批量的第三项抛出后返回 6，整批哨兵必须保留。ThreadLocal<int>
  和 AsyncLocal<long> 提升字段仍返回 5，后续有效调用必须成功。预取消工作、
  回调归属、恰好执行一次、上下文恢复和销毁均独立断言。

相邻复验

    ctest --test-dir $b -R "^(tasks_differential|thread_identity_differential)$" --no-tests=error --output-on-failure
    python -B tests/compat/priority/async_cases/verify_async.py --plain "$priority/priority_plain.exe" --native "$priority/compat_priority.exe"
    python -B tests/compat/priority/async_depth/verify.py --plain "$priority/priority_plain.exe" --native "$priority/compat_priority.exe"
    python -B tests/compat/priority/async_depth/verify_join.py --plain "$priority/priority_plain.exe" --native "$priority/compat_priority.exe"

撤回时成组恢复调度器、状态机、等待器绑定及执行器，并移除本目录的测试登记。
保留首差输入、.NET 观察与两宿主轨迹。该测试不能替代整组 TEST-037、TEST-038，
也不对 Wasm32、未覆盖的调度器或其他运行库补丁作结论。
