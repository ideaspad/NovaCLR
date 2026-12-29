TASK-024 / TASK-027 / TASK-035 跨程序集闭合泛型静态结构体

从仓库根执行
    python -B tests/compat/generic_static_exec/imported_value_slots/verify.py --native <compat_imported_value_slots.exe>
单独建立对照时使用 --reference-only，可加 --output <新目录> 保留 DLL 和 trace.txt。

脚本用 SDK 10.0.403 的 C# 14 编译器及 10.0.14 引用包生成 Store.dll、
Client.dll、Oracle.dll，禁止滚动到其他补丁。NovaCLR 只加载前两份 DLL。
微软对照逐行记录阶段、调用库标志、方法、输入、状态、输出哨兵或实际结果。
独立内部状态按主线程、工作线程、主线程顺序移交执行权，分别校验 56、10、26 行。
两个公开上下文交换程序集装载顺序，各自只在创建线程执行主线程的 82 行。
两次空引用和两次除零均须返回状态 6，输出保留 111111。异常前写入在定义库继续可见。

同一 Box<T> 的 int 和 long 闭合键分别初始化。Packet 存储数字、字符串与
含自环的 Node，Backup 按值复制，Alias 共用对象。Bootstrap<T> 初始化器
读写已被调用库触及的值。Cell<Packet>.Value 使用声明为 !0 的字段。
Shelf<T> 经 Envelope、Layer 和两个同类型的 Packet 保存独立的 Node。
NestedRestore 先取得内部整数地址，整值覆盖后通过原地址修改新内容。
NestedMove 把完整对象图转入 Cell<Envelope>.Value 后立即回收。
ThreadStatic 随执行线程选槽，工作线程退出后两种线程槽都不得留下唯一强根。

另在独立映像中比较八次强制回收的存活字节，空图、单图、根转移及清空分别
为 B、R、R、B，要求 R 大于 B。嵌套布局中的两份自环对象、整图转移、清除
首个子值和清空后的期望依次为 B+2(R-B)、B+2(R-B)、R、B。这个断言只描述
NovaCLR 自身的存储回收。

十次拒绝检查包括 stsfld 指向只读或同布局异型槽、嵌套 stfld 指向只读或异型
子值、过期代、调用与定义映像共用状态、同 MVID 的另一次加载代替定义映像、
成员只读标志、对象边和嵌套值边的投影篡改。均须在初始化前以状态 3 拒绝，
恢复后第一个 Read 返回 1007 且构造一次。公开端另校验含未限定 object 的
结构体状态 5 和未改写输出。

范围限同一定义程序集中的公开非泛型结构体。跨库字段可以是受支持的数字、
字符串、可解析的同库结构体或已有完整导入图的公开密封类。需要调用库对
每个嵌套值和引用类都有同一 AssemblyRef 下的 TypeRef。未覆盖并发共享写入、
任意嵌套泛型结构体或托管引用跨库返回。
