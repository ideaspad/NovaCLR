TASK-037 · Monitor 的 lockTaken 引用、跨帧 GC 和失败恢复

在 Windows x64 Developer PowerShell 里使用 MSVC、Python 3.11 或更新、
.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。$b 为已启用
BUILD_TESTING 与 NOVACLR_COMPAT_TESTS 的 CMake 构建目录。集成时应在
tests/compat/monitor_retention 旁加入 tests/compat/monitor_taken 子目录。

    cmake --build $b --target monitor_taken_test -j 1
    ctest --test-dir $b -R "^monitor_taken_differential$" --no-tests=error --output-on-failure

要保存每轮的原始输出，给出一个不存在的目录。

    python -B tests/compat/monitor_taken/verify.py --native "$b/tests/compat/monitor_taken/monitor_taken_test.exe" --repeat 5 --output ./monitor-taken-evidence

执行方式
    verify.py 在临时目录以空 NuGet 源构建一次 C# 14 的 TakenProbe.dll。
    每轮用 .NET 10.0.14 运行两次，分别输出线程观察和标量表，再由独立
    NovaCLR 静态库宿主解析同一份 DLL。默认三轮，任一输出、拒绝状态、
    哨兵或重试检查不符即失败。每个执行进程限时 120 秒。未指定 --output
    时成功清理，失败打印并保留临时目录。

前八行
    按 start、probe、probe、release、probe、release、probe、recover
    顺序比较。start 取得同一 Monitor 两次。probe 分别执行无超时参数
    和 0 毫秒的 TryEnter(ref bool)，成功后立即退出一层。前两列 0 表示
    未取得，1 表示释放后无锁，2 表示外层仍持有。第三列为 State，
    第 0 位表示当前线程持锁，第 1 位为最后一次的字段值 lockTaken。
    首个 probe 在原线程，后三次各在独立工作线程，分别位于原线程持有
    两层、一层和零层时。两次 release 输出原线程退出一层后的 State。
    recover 记录传入 true 失败后的 State、重试结果和再次读取的 State。
    每个 State 都先进行 GC。参考线程的 join 有 20 秒超时。

    这八行的 NovaCLR 路径通过受检的内部 typed::compile 和 execute
    在同一映像复用 StaticState，各次交接均在上一执行已返回后进行。
    宿主工作线程还在有外部持有者时验证 Enter 被拒绝并返回 5，lockTaken
    仍为 false 且原所有者仍持锁。此项只检查 NovaCLR 的非阻塞边界。
    传入 true 的未捕获 ArgumentException 应上报 6。

后五十行
    公开 ABI 在创建线程按 Local、Handoff、Field、Owner、Invalid、Null、
    Integer、Interior、Bound、Interval 顺序，每个入口分别使用 0、1、-1、
    Int32 最小值及最大值。依次覆盖递归本地槽、跨帧转递、实例字段、
    同一对象兼作锁和布尔字段所有者、已为 true 时的优先异常、空对象、
    整数超时、只有内点引用保活的临时对象、混合 ref/in/out 参数和
    TimeSpan 超时。所有可能有竞争的 TryEnter 都使用零等待。
    宿主在公开 ABI 上额外检查外部线程操作返回 8，失败不发布结果，
    原线程调用失败返回 6 后保留真实持锁状态和原有递归数。

拒绝检查
    在内存中的 DLL 副本上只改 Redirect 开头的 ldarg.1，改为
    ldarg.2 选中只读 in 地址，改为 ldarg.3 选中尚未赋值的 out 地址。
    两者必须分别在验证期返回 3 并指出各自的原因。同一映像随后正常
    执行 Local。若 SDK 改变开头的指令，测试先报告夹具偏离。

范围
    这是已有 Monitor 运行时同步服务的参数和生命周期测试，未宣称执行
    CoreLib 中普通 Monitor 包装方法的 IL。没有公开跨线程共享上下文、
    并行堆访问、阻塞等待或调度器能力。
