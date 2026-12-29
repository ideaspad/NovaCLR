TASK-037 · Monitor 的原版托管包装与运行时同步边界

在 Windows x64 开发环境使用 MSVC、Python 3.11 或更新、.NET SDK
10.0.403、Microsoft.NETCore.App 10.0.14。$b 为已启用 BUILD_TESTING 和
NOVACLR_COMPAT_TESTS 的 CMake 构建目录。此目标依赖前序 monitor_taken
目录的 Taken.cs 及 priority 目录的 priority_plain。

    cmake --build $b --target monitor_il_test -j 1
    ctest --test-dir $b -R "^monitor_il_differential$" --no-tests=error --output-on-failure

要另外复核原版 MethodDef 调用证据，构建独立审计宿主。下列参数适用单配置
Ninja。多配置生成器使用实际产物路径，--output 要求目录尚不存在。

    cmake --build $b --target bcl_audit_host -j 1
    python -B tests/compat/monitor_il/verify.py --native "$b/tests/compat/monitor_il/monitor_il_test.exe" --ordinary "$b/tests/compat/priority/priority_plain.exe" --audit "$b/tests/compat/priority/bcl_audit_host.exe" --output ./monitor-il-evidence

比较方式

    verify.py 以空 NuGet 源构建一次 C# 14 程序集。参考运行在 .NET 10.0.14，
    目标在 NovaCLR。宿主显式加载 System.Threading、System.Runtime 和
    System.Private.CoreLib。线程交接用内部 typed::execute 在同一 StaticState
    上串行调用，每次执行返回后才交接。普通 ABI 宿主始终在创建线程上调用。

    前七行输出包含两层递归、工作线程在两层、一层、零层时的两种立即尝试，
    原持有者两次退出，以及 lockTaken 为 true 触发 ArgumentException 后重试。
    State 在强制 GC 后返回持锁位 1 和 lockTaken 位 2 的组合。工作线程还
    验证 Enter 竞争在 NovaCLR 返回状态 5，随后状态和重试均正常。此额外
    检查不在 .NET 上运行阻塞调用。

    后十四行按 0、1、-1、Int32.MinValue、Int32.MaxValue 对比各 5 个输入。
    前四项覆盖普通递归、空引用参数名、当前线程对象与数组对象，其余十项
    复用 monitor_taken 的局部、跨帧、字段、内嵌引用和异常优先级等场景。
    此夹具也覆盖 TryEnter(object, int, ref bool) 的原版入口。显式
    TimeSpan 重载也应进入原版托管方法。

    内部宿主直接断言五个实际入口来自传入的 CoreLib、签名参数数目正确、
    存在 IL 且解码指令非空。逐一从预算 1 增加至首次成功，在有无外层锁
    两种情况下检查 Enter 和 TryEnter 的 ref bool。预算中断返回状态 7，
    此后的锁归属、引用值及完整释放层数必须一致。只读地址和未赋值的 out
    地址各返回状态 3。缺 CoreLib、篡改 InternalCall 标志、把普通包装标成
    InternalCall 或把获取替换成同签名的所有权查询均应返回状态 5。
    负例只修改临时映像副本，后续再用原注册表获取并释放锁。

审计断言

    managed.tsv 每条 Monitor 边核对实际调用方和目标程序集摘要、原始
    MemberRef 或私有 MethodDef、被调标记、返回或展开与进入配对。
    由调用程序集直接进入八个公开方法共 286 次，其中 Enter(object) 7、Enter(object,
    ref bool) 17、TryEnter(object) 7、TryEnter(object, ref bool) 39、
    TryEnter(object, int, ref bool) 9、TryEnter(object, TimeSpan,
    ref bool) 5、IsEntered(object) 134、Exit(object) 68。共正常返回
    269 次，异常展开 17 次。
    TimeSpan 重载向整数重载的 4 次转调不计入直接入口。
    三个私有托管辅助方法另进入 50 次。只有 TryEnter_FastPath、
    TryEnter_FastPath_WithTimeout、IsEnteredNative 和 Exit_FastPath 四个
    无方法体 InternalCall 在本夹具中使用服务标记，分别 20、48、133、68 次。
    异常构造和资源服务不计入这些入口。整数超时慢路径完成校验后，若需
    阻塞等待，在转换原生对象句柄前仍会被拒绝。本夹具未覆盖并行堆、
    实际阻塞、任意超时、Wait 或 Pulse 的新增实现。
