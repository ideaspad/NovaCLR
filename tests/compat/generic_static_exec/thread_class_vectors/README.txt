TASK-027 / TASK-035 · 泛型静态字段中的用户类数组

本例从新映像开始，在同一线程上依次调用 i32(i32) 方法。工作线程用
Thread.Join 和 std::thread::join 逐层移交执行权。共享对象的所有权、
字段和构造器计数按顺序检查，不涉及同一映像的并行写入。

从仓库根运行
    python -B tests/compat/generic_static_exec/thread_class_vectors/verify.py --reference-only
    python -B tests/compat/generic_static_exec/thread_class_vectors/verify.py --native <checks.exe> --output <新目录>

脚本从 SDK 10.0.403 所在目录定位 Roslyn 和 Microsoft.NETCore.App.Ref
10.0.14。先以 C# 14 编译 cases/Probe.cs，再单独编译 cases/Oracle.cs。
微软 .NET 10.0.14 核对显式期望值，并按阶段、入口、参数、结果和 ABI 状态
生成 65 行。引用对象只在托管代码中使用。NovaCLR 内部宿主对同一个
ThreadClasses.dll 的已验证计划使用两份全新 StaticState，各重放一次。
变异拒绝、错误线程和内部资源断言由 NovaCLR 侧单独检查。

阶段与断言
  0   Slot<int>.Items 是 Node<int>[]。首次访问写入两个相同的节点引用，
      Mirror<int> 在初始化期间回调 Slot<int>.Read，强制 GC 并读到部分
      初始化值。首次快照为 102，完成后的读数为 1111。另写入 T[] 和
      Token[] 两种声明。条件 ref 的右侧会在真正存储前触发 GC。
  1–3  外层工作线程首次访问 Slot<string>，得到快照 204 和读数 1212。
      该线程的 Slot<int>.Items 应为空。内层线程两处均为空，经普通
      Shelf<Node<int>>.Shared 改写同一节点。退出后外层应读到 2222。
  4–5  外层退出后，共享数组仍可转移到声明为 !0 的线程静态 Raw，再清空
      Shared。清空全部根后，强制回收的活字节回到初始值。
  6–7  工作线程首次触发 Failure<int>，写入线程静态数组后除零。修正分母
      并换线程重试，仍然观察到同一闭合的失败。Failure<string> 结果保持
      12。总尝试次数为 2，3 次失败均须返回类型初始化异常。
  8–9  工作线程触发 Slot<Node<int>>，把 Node<Node<int>>[] 转移到另一个
      闭合的 !0[] 后清空原槽。退出后所有者线程仍见空槽，构造次数不增加。

原生宿主按同一映像实测的数组与节点图大小，检查各阶段强制回收后的
存活字节和内层退出后的槽数。比较的是 NovaCLR 的托管活字节。微软进程
内存、系统驻留集和性能均不在本例范围内。另通过 ABI v1 建立两次独立
上下文，各重放第 0 阶段，检查错误线程返回 8、未支持的交错数组单次及
批量调用返回 5、哨兵与构造次数不变。变异副本把三种声明的字段替换为
等布局的 Node<string>[]，或把条件引用的一侧改成 readonly，均须拒绝为 3。

本例限当前映像可解析的引用类型数组，不覆盖外部映像的用户类数组、
任意值类型数组、并发初始化或完整 GC 验收。
