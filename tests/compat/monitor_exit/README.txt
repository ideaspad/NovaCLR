TASK-037 · 线程退出、递归 Monitor 与对象回收

环境和命令
    使用 Windows x64 Developer PowerShell、MSVC、Python 3.11 或更新、
    .NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。将 $b 赋值为
    已开启 BUILD_TESTING 与 NOVACLR_COMPAT_TESTS 的构建目录。

    cmake --build $b --target monitor_exit_test -j 1
    ctest --test-dir $b -R "^monitor_exit_differential$" --no-tests=error --output-on-failure

    保留输入和逐轮原始输出，使用不存在的目录。

    python -B tests/compat/monitor_exit/verify.py --native "$b/tests/compat/monitor_exit/monitor_exit_test.exe" --repeat 5 --output ./monitor-exit-evidence

验证主体
    从本目录源文件和空 NuGet 源生成 C# 14 的 ExitProbe.dll。
    .NET 10.0.14 运行其中的 Program.Main。NovaCLR 通过内部受检标量
    入口执行同一 DLL 的 ExitGate 和终结器。每次调用重新验证计划，
    在同一映像中保留 typed::StaticState。主线程、工作线程和替换线程
    由各自宿主创建。事件交接和 join 保证同一时刻至多一个线程访问堆。
    等待交接上限 20 秒，单个对照进程上限 120 秒。公开 ABI 的创建
    线程限制不变。测试不要求通过公开上下文跨线程调用。

输入顺序
    每轮 11 组，每组七行，依次为 take、live、resume、ended、next、
    forgot、cleared。默认三轮。任一轮标签、行数、列值、拒绝状态不符，
    参照不稳定，构建失败、超时或进程异常退出，都判为失败。省略
    --output 时成功后清理临时目录，失败时保留并打印路径。

    1 至 5 组为普通对象的不加锁、进入一层、进入三层、进入三层退出
    两层和进入三层退出三层。第 6 组把三层锁的最后强引用在原线程
    存活时撤销。第 7 组给 int[] 加两层并释放一层。
    第 8、9 组分别在原线程退出后和仍存活时撤销带终结器对象的最后
    强引用。终结器将对象发布到 Saved。第 9 组由原线程恢复并尝试
    最多五次退出，核实递归层数。第 10、11 组的最后强引用分别来自
    精确类型的线程静态类字段和 int[] 字段。工作线程退出后，应释放
    该线程的静态槽并允许后续收集。

观察格式
    take 记录初始 IsEntered、各次 Enter 和 Exit 后的 IsEntered 位图、
    原线程身份、一次立即尝试。第 i 步的进入状态对应 1 << i。
    resume 记录原线程身份、一次立即尝试及复活对象实际释放的层数。
    未尝试耗尽时层数为 -1，达到五次仍未抛出时为 -2。

    其余行记录原线程身份、收集结果、一次立即尝试、错误所有者退出
    的结果。live 在原线程暂停期间采集，ended 在 join 后采集，next 在
    替换线程中采集。forgot 和 cleared 分别撤销一次强引用后采集，
    第二次可移除终结器新发布的对象。每次观察都运行两次完全收集和
    待终结队列排空。显式的方法边界避免保留前一次调用的局部对象。

    身份位 1、2、4、8 分别是 IsAlive、Join(0)、与当前 Thread 相同、
    与当前托管线程号相同。只在各自运行时内比较身份。收集结果中，
    1、2、4 分别表示跟踪复活的弱引用仍可见、Saved 非空、初始静态
    强引用非空，另加终结次数乘 8。立即尝试的四位依次代表进入前
    IsEntered、TryEnter(0, ref taken) 成功、成功后处于锁内、归还这次
    获取后仍在锁内。对象已不可见时立即尝试和错误退出均返回 -1。
    错误退出被 SynchronizationLockException 拒绝记 0，成功记 1。

边界
    线程结束不自动转移可达对象的锁。只要递归深度还大于零，其他线程
    不应持有或取得它。Monitor 本身不永久保活普通对象和数组，已进入
    终结队列或复活的同一对象仍应保留所有权。运行时在实际清扫之后
    移除对应记录。该测试不覆盖所有原生描述符的生命周期。

    另在 NovaCLR 上检查 [ThreadStatic] object、争用时的阻塞 Enter 和
    正超时 TryEnter 继续返回状态 5 和对应诊断。后两项只在存在失去原所有者的锁时
    验证，未在 .NET 上发起阻塞调用。未验证一般排队、并行解释共享堆、
    线程中断、线程池、AOT 或其他平台。普通 BCL 入口与原版 IL 命中数
    均未扩展。线程重入及公开上下文边界另见 thread_lifetime，跨入口
    锁状态和异常工厂另见 monitor_retention。
