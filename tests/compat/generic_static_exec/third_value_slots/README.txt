TASK-024、TASK-027、TASK-035 三程序集泛型静态嵌套值

从仓库根执行
    python -B tests/compat/generic_static_exec/third_value_slots/verify.py --native <compat_third_value_slots.exe>
可用 --reference-only 单独采集微软结果，另加 --output <新目录> 保留 DLL 和 trace.txt。
CMake 目标 compat_third_value_slots 需要 novaclr、Threads::Threads 和 Python3::Interpreter。

脚本直接调用 SDK 10.0.403 的 C# 14 编译器，使用 Microsoft.NETCore.App.Ref
10.0.14 并禁止执行时滚动到其他版本。对照程序 Oracle.dll 只在 .NET 运行。
NovaCLR 的正常用例只加载 Parts.dll、Store.dll 和 Guest.dll。存储与类型归属如下。

    Guest → Store.Shelf<int>.Value   → Parts.Envelope.First → Parts.Packet.Root → Parts.Node
    Guest → Store.Shelf<int>.Local   → Store.Layer.Item     → Parts.Packet.Root → Parts.Node
    Guest → Store.Shelf<long>.Local  → Store.Layer.Item
    Guest → Parts.Crate<int>.Value   → Parts.Envelope.First

图中的 Store 是程序集名，Shelf、Layer 的命名空间为 Shared。两个 Shelf 闭合类型
分别初始化。Store 本地方法与 Guest 能读取和更新相同的值槽。复制后标量各自独立，
字符串与自环对象仍共享身份。覆盖 Item 后通过原内部地址写入新值，除零前的写入
在异常后可见。Transfer 把同一个 Envelope 从 Store 转入 Parts，修改 Store 保留的
副本中的共享对象后，Parts 应读到更改后的值。

对照每行依次记录阶段、映像编号、方法、输入、状态和输出。编号 0、1、2 分别代表
Parts、Store、Guest。内部执行在主线程、工作线程、主线程依次回放 39、10、18 行，
中间只串行移交执行权。线程静态 Current 和 Private 分别保存 Envelope 和 Layer，
工作线程初值为零，退出后不得留下其独有的对象根。三个独立 ABI 上下文使用不同
加载顺序，每个只在创建线程回放两个主线程阶段，共 171 行。一次除零和三次空引用
应返回状态 6，公开端输出哨兵 111111 不得改变。

另用干净映像做 11 次 GC.Collect 与 GetTotalMemory 检查。Store 从空图开始，两个同型
子值各有一个自环对象。释放第一个后只剩一个对象，全部清空后返回初始值。两个字段
指向同一对象只计一个。转入 Parts 后，Store 和 Parts 的同步视图各保留一个对象。
最后一个根释放后两者均回到初始值，Guest 不得保留对象。这些字节数关系仅用于
NovaCLR 的内部回收检查。

九个状态 3 拒绝项覆盖只读及异型子值写入、过期代、状态别名、同 MVID 的替代映像、
嵌套类型、只读位、对象边和静态字段声明篡改。在状态变更前拒绝后，本地首次读写
仍应构造一次。另将同一份 Parts.cs 编译成 Other.dll，重新构造只引用 Other 的 Store，
与原来的 Guest 和 Parts 一起加载。两种结构体路径都必须因程序集不同以状态 5 拒绝。

边界为无强名、直接 AssemblyRef 可解析的公开值类型。各视图需要能绑定相关类型，
第三库的值布局允许其内部继续嵌入本库值。未覆盖连续跨越多个外部值布局、第三库
模块初始化器、外部类型实参填充的 !0 槽、第三库类中的向量字段或并发共享执行。
