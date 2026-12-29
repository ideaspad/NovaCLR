TASK-037 托管线程对象在不同调用间的身份和存活

目标和前置
    在 Windows x64 Developer PowerShell 运行。需要 MSVC C++17、
    Python 3.11 或更高版本、SDK 10.0.403 和 Microsoft.NETCore.App
    10.0.14。构建目录应已启用 BUILD_TESTING 和 NOVACLR_COMPAT_TESTS。
    在项目根目录给 $b 赋值后运行

    cmake --build $b --target thread_lifetime_test priority_plain compat_priority -j 1
    ctest --test-dir $b -R "^thread_lifetime_differential$" --no-tests=error --output-on-failure

    另验真实解释器回调时，显式编译插桩宿主。该可选目标多编译一次 execute.cpp。

    cmake --build $b --target thread_callback_test -j 1
    python -B tests/compat/thread_lifetime/verify.py --native "$b/tests/compat/thread_lifetime/thread_lifetime_test.exe" --callback "$b/tests/compat/thread_lifetime/thread_callback_test.exe" --plain "$b/tests/compat/priority/priority_plain.exe" --trace "$b/tests/compat/priority/compat_priority.exe" --repeat 5

    默认三轮。--output 接收一个不存在的工作目录并保留制品和日志。省略时
    成功后清理临时目录，失败时在输出中查找 Thread lifetime replay in。
    验证脚本使用空 NuGet 源，逐轮独立运行 .NET 参照并打印制品 SHA-256。
    脚本非零、进程超时、行数变化、输出与参照任何一列不同均视为失败。

如何验证
    C# 14 的 Probe.dll 同时交给微软 .NET 10.0.14 和 NovaCLR。线程调度
    在独立的 .NET 驱动程序和 C++ 宿主中完成。由事件控制观察点并独占同一
    映像，工作线程与主线程不会同时进入堆。NovaCLR 端每次重新验证入口，
    使用同一 typed::StaticState，测的是跨执行计划保留的状态。25 行中

    publish、alive、ended 先建立没有任何 ThreadStatic 字段访问的工作线程。
    主线程在工作线程存活时查询一次，在其真正退出后再次查询并清空字段。
    host 初始化自己的线程静态和全局对象。其后四轮 worker、waiting、
    resumed、retired、joined 分别捕获工作线程、观察等待中的对象、交还
    工作线程、查询已结束的线程和对已结束线程做正数与无限时限 Join。
    clear 验证清空。工作线程退出后还会检查其两个线程静态键已被释放，
    主线程的两个键保持有效。普通字段中保留的旧对象仍能报告原有编号。

    Inspect 的低六位依次表示递归并 GC 后保持对象身份、线程存活、
    Join(0) 成功、与当前对象相同、编号与首次记录一致、编号等于当前
    Environment.CurrentManagedThreadId。分别观察当前线程 59、其他活跃
    线程 19、已退出线程 21、空值 0。编号只在各自运行时内比较。
    Synchronized 在同一对象的别名上递归进入 Monitor，Wait(0) 后检查
    所有权并通过正常和异常分支退出。Independent 检查两线程对象的锁身份
    不互相覆盖。另有九个公开标量入口，各以五个 Int32 输入单独复放。
    插桩消费者须给出与实际入口匹配的六列 IL 调用或字段轨迹。

边界
    同一进程依次由主线程、其他线程、主线程分别创建和关闭独占的 ABI v1
    上下文。普通宿主显式建立 ExecutionScope。可选插桩宿主在真实托管调用
    指令中触发检查。两者都核验同线程重入和外线程访问的六类拒绝，要求状态
    8、输出不变、错误文本按线程隔离。活线程正超时 Join、线程字段地址、
    其他同步对象参数均应状态 5。批次中第二项抛出异常应状态 6，不提交
    任何输出，保留首项静态写入且不执行第三项。还会在独立的计划副本中
    检查字段与方法声明不匹配等七种拒绝，随后重新验证原件，不执行坏计划。

    只扩展现有线程对象的 VM 身份、状态和存储。Thread 和 Monitor 仍使用
    已有原生服务，用户 DLL 的托管执行记录不计为微软 BCL 原版 IL 命中。
    未开放由 C# 创建线程、同时访问共享堆、跨映像 Thread 参数、任意对象
    转换、公开 ABI 调度、非零时限阻塞等待，或跨入口持续持有 Monitor。
    这项验证不代替线程池、全栈 GC 协作、内存序和其他操作系统验收。
