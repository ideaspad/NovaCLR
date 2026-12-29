TASK-037 与 TASK-027 的执行线程身份

运行条件
    Windows x64 Developer PowerShell，MSVC C++17，Python 3.11 或更高版本，
    .NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。
    在启用 BUILD_TESTING 与 NOVACLR_COMPAT_TESTS 的构建目录中执行

    cmake --build $b --target thread_identity_test -j 1
    ctest --test-dir $b -R "^thread_identity_differential$" --no-tests=error --output-on-failure

    也可以从源码根目录直接验证现有程序

    python -B tests/compat/thread_identity/verify.py --native "$b/tests/compat/thread_identity/thread_identity_test.exe" --repeat 3

验证方法
    在临时目录内构建同一份 Probe.dll。先由独立的 .NET 进程在固定工作线程上
    执行，再由 C++ 程序通过标量 C ABI 运行该 DLL。每个进程只使用一个工作
    线程和先入先出队列。主线程只在投递前和排空后访问其观察表与宿主。
    每次观察建立新加载上下文或新 ABI 上下文。同一时刻最多一个 ABI 上下文。
    不借用其他线程的宿主执行权。

    Visit 在递归与回收前后比较 Thread.CurrentThread.ManagedThreadId、
    Environment.CurrentManagedThreadId 和 AppDomain.GetCurrentThreadId。
    单次调用深度为 0，批次深度为 2 和 5。任何调用失败、返回非正数、跨批变化
    或与调度方身份不一致都立即拒绝。数值由各运行时分配，不跨进程比较绝对编号。

    每轮输出九行。各列为阶段、是否主线程、当前线程累计访问次数、逻辑局部值、
    当前映像普通静态字段先加 2 再加 3 后的两个读数。异常退出的嵌套上下文恢复
    调用方逻辑值。工作线程复用不应让抑制流动的任务继承上一次的局部值，也不应
    因切换逻辑上下文而重置线程计数。最后一行检查主线程的继续使用。

    同一 DLL 的 ThreadWitness.Add 调用 Advance 更新 [ThreadStatic] Int32。
    Advance 写入后抛出 InvalidOperationException，Add 捕获并显式回收后再读回。
    .NET 侧保留默认加载上下文中的映像。NovaCLR 侧通过 typed::execute 保留单个
    StaticState，并由主线程和工作线程依次访问。该映像独立于每次观察重新创建的
    ABI 上下文。普通静态读写及嵌套 Visit 使用公开 ABI。固定线程、逻辑上下文、
    任务投递和流抑制由 C++ 原生组件驱动。未验证托管线程池、并行解释、跨线程
    公开上下文或同步上下文绑定。

边界和失败
    单独检查末两个可分配身份、耗尽后重复拒绝、四组各八个竞争线程的身份唯一性、
    重新附着不复用旧票据、暂停回调不能递归收集或恢复执行、错误线程不能撤销流抑制
    或取得执行权。错误线程调用单次、批次与销毁要求返回 8，输出保持原值。
    工作线程不得等待自身。上述检查独立于九行差分。
    验证脚本检查 SDK、打印三份制品摘要，对构建及进程设时限。非零退出表示失败，
    保留最早的诊断、轮次或差异行。--repeat 必须为正。
