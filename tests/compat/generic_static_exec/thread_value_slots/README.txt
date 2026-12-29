TASK-027 / TASK-035 · 闭合泛型类型的静态结构体

在仓库根运行以下任一命令。verify.py 直接使用本机 SDK 10.0.403 中的
Roslyn 与 .NET 10.0.14 引用包，不还原包。--output 的参数须为新目录。

    python -B tests/compat/generic_static_exec/thread_value_slots/verify.py --reference-only
    python -B tests/compat/generic_static_exec/thread_value_slots/verify.py --native <checks.exe> --output <新目录>

cases/Probe.cs 是同一份用户 DLL 的源码。cases/Oracle.cs 在微软运行时
核对手写期望并输出 88 行方法名、输入、结果与状态。checks.cpp 在两份
独立 StaticState 上各回放一轮。工作线程逐层启动，父线程等待子线程结束，
每次只有一个线程持有执行权。公开 ABI 只在各自的创建线程运行成功路径。

第 0 阶段先令纯数值 Tally 跨方法调用，再触发 Frame<int> 构造器。构造器
为线程槽写入 Packet，再调用 Inspect 并改写内部计数。普通静态字段 First
应一直保持 11112。构造线程读取 Direct 得 15112，其余线程应得到 -1。

第 1 至 4 阶段由外层工作线程首次初始化 Frame<string>，并发布普通静态
Packet。内层线程可以更改共享字段，两个工作线程都读不到主线程私有的
值。内层执行 Fault 存储后抛出除零异常，下一次读取须得到 99992。退出
时先回收内层的槽，再回收外层的槽。主线程的 Tally、Packet、Tagged<int>
以及共享对象的变更都要保留。

第 5 至 8 阶段验证共享字段转移、整值与嵌套清零、已取得的标量和引用
字段地址在整值覆盖后的有效性。Cell 包含自环，Cell[]、int[]、字符串
与 Cell 嵌在 Part 中。结构体复制后标量独立，引用仍指向同一批对象。
由 NovaCLR 对单份对象图实测存活字节，再逐阶段检查 4、7、10、7、5、3、
0、2、0 份对象图。这里不比较微软进程的内存大小，也不作性能结论。

另建两个 ABI v1 上下文，各回放 17 个首阶段调用。单次和批量调用均须
在不修改输出哨兵或 Starts 的情况下拒绝包含 object 的 Erased 结构体，
错误线程调用须返回 8。三组负例分别调换静态值类型、去掉持久映像标志、
把可写字段元数据改成只读，验证器均须以状态 3 拒绝。
本例不覆盖跨映像结构体、任意装箱引用或同一映像的并发写入。
