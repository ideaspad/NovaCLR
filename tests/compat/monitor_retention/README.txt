TASK-037 · 跨调用保留的 Monitor 所有权

适用环境
    Windows x64 Developer PowerShell，MSVC，Python 3.11 或更新，
    SDK 10.0.403，Microsoft.NETCore.App 10.0.14。项目目录给 $b
    赋值，使用已打开 BUILD_TESTING 和 NOVACLR_COMPAT_TESTS 的构建。

    cmake --build $b --target monitor_retention_test -j 1
    ctest --test-dir $b -R "^monitor_retention_differential$" --no-tests=error --output-on-failure

    增加轮次或保留制品时改用以下命令。--output 接受不存在的目录。

    python -B tests/compat/monitor_retention/verify.py --native "$b/tests/compat/monitor_retention/monitor_retention_test.exe" --repeat 5 --output ./monitor-evidence

输入与对照
    从 Gate.cs 和 Program.cs 在空 NuGet 源构建确定性的 C# 14 组件。
    .NET 10.0.14 独立运行 Main，NovaCLR 通过标量入口运行同一 DLL 里的
    Gate 与 LocalGate 用户方法。外部原生线程执行相同的事件握手。两个线程
    同时存活，但每次只有一方访问映像和堆。每个方法调用有新的受检计划，
    保留同一 typed::StaticState。锁的身份、所有者和深度不应因更换计划而改变。
    该测试覆盖挂起前后不同所有者顺序使用同一映像，没有并行解释共享堆。

    每轮 16 行。start 记录主线程递归获得两层。worker-foreign、host-foreign
    尝试对方的锁。host-nested 和 host-release 各退出一层。worker-own
    确认工作线程持有的另一把锁，worker-free 和 host-free 观察对方释放后
    的对象。abandon 令一位真实工作线程带着锁退出，host-ended 只做即时
    尝试，不执行无期限等待。host-fault 检查未被用户 finally 释放的锁能否
    在托管异常后由原所有者继续处理。current 和 literal 分别使用当前线程
    对象和驻留字符串，相关方法没有静态引用字段。

    标准观察行的五个整数依次为进入状态、四种 TryEnter 的成功位、Pulse、
    PulseAll 和 Wait(0) 的成功位、退出是否成功、退出后进入状态。各组
    成功位按 1、2、4、8 累加，尝试进入得到的额外层数会及时释放。
    两行 lazy 另验 LazyInitializer 的工厂回调能观察同一把锁，正常返回及
    异常都恢复原有所有权和深度。当前持有者之外的线程不会提前运行工厂。

边界与判定
    同一公开 ABI 上下文加载两份相同 DLL，分别检查锁隔离、错误输出哨兵、
    失败前的静态副作用和后续恢复。公开上下文仍仅限创建它的线程。
    需要其他线程取得执行权才可能完成的非零超时竞争或阻塞进入，NovaCLR
    当前返回状态 5，不让宿主线程阻塞。这三处拒绝仅是当前实现的边界检查，
    不作为 .NET 阻塞或超时语义通过的证据。超时、非零退出、观察标签缺失、
    任何差分或 ABI 不符均失败。失败时保留临时工作目录与原始日志。

    本组沿用已绑定的 VM Monitor 服务和 LazyInitializer 路径，不新增
    普通 BCL 入口或原版 BCL IL 计数。仅同一映像中有稳定身份的目标可跨
    入口保留。临时描述符仍限原调用。尚未覆盖一般阻塞、排队、公平性、
    跨映像对象、并行堆、操作系统线程中断或全栈收集协作。相关条件仍按
    TEST-037 以及 tests/compat/monitor 的独立原生组件验证。
