同模块闭合泛型静态数组与线程根

在仓库根目录用 .NET 10 SDK、Microsoft.NETCore.App 10.0.14 运行参考端。
  python -B tests/compat/generic_static_exec/vectors/verify.py --reference-only

已启用测试并配置好 CMake 的构建可执行下面两步。将 build 换成实际构建目录。
  cmake --build build --config Release --target compat_generic_thread_vectors
  ctest --test-dir build -C Release -R "^compat_generic_thread_vectors$" --output-on-failure

也可直接向 verify.py 传入 --native 和已编译的兼容性测试程序路径。
加 --output 及新的目录名可保留输入 DLL 与 vectors.txt。每行依次为阶段、
映像编号、方法、整数输入、预期输出和状态。发生除零时用 0 占位并记录状态 6。
只运行参考端不产生 NovaCLR 结论。

独立参照和边界
  1. Oracle 在两个独立的 .NET AssemblyLoadContext 中装入相同的 C# 14 DLL。
     核对 ThreadStaticAttribute、闭合类型和原始 FieldDef 签名。061D1301
     对应 !1[]，061301 对应 !1，061D1C 对应 object[]。每次根据独立公式和
     顺序检查微软实际值，产生 25 阶段共 342 行，其中一次为预期除零。
  2. 公开 C11 调用在同一线程顺序创建、销毁两个上下文。每次同时装入两份
     同字节 DLL，重放首阶段 30 行，第二次交换映像顺序。复核两个闭合所有者
     的读值。!1[] 的 !1 为 int[] 或 uint 时，单次与批量均预期状态 5，
     输出哨兵和普通共享字段 Total 不变。此拒绝是本实现的支持边界。
  3. 内部 C++17 执行将同一份计划交给两份独立 StaticState，真实工作线程
     依次获得执行权。轨迹中一条线程暂停时，另一条进入并退出，随后恢复。
     另有 16 条工作线程逐次进入、退出。没有并发执行同一状态，没有跨线程
     调用公开 ABI，也没有用参考运行时执行 NovaCLR 代码。

验收判据
  1. Slot<int, object> 与 Slot<string, object> 的 !1[] 闭合为 object[]。
     条件 ref 先选择线程静态目标，再在右侧分配并收集。数组持有双节点环、
     int[] 和字符串。跨方法收集后每项仍须正确。还要用普通共享 object[]
     转交对象图给线程静态 !1，后者闭合为 object[]。Slot<int, int> 的
     !1[] 独立保存 int[]。裸 System.Object 静态字段不在本夹具范围。
  2. 内部执行另外调用 LiveBytes，强制收集并读 NovaCLR 逻辑堆存活字节。
     不对比两个 VM 的对象布局或进程内存。令 B 为初始单图加独立 int[]
     的存活量，G 为再加一份图的增量，须满足 0 < G < B。阶段 3 两份映像
     各有 B+2G。写完后除零的工作线程退出，阶段 4 第一份退到 B+G，另一份
     因共享引用仍有 B+2G。阶段 5 两份为 B+G 与 B，清除最后别名后均为 B。
  3. 阶段 7 至 22 每轮工作线程存活时两份均为 2B。线程退出后，先调用
     只读写普通整数字段的入口，检查共享计数、闭合键数、整数和宽标量槽数。
     接着独立强制收集，两份均须恢复 B。最后按映像清空，依次为 0 与 B，
     再全部归零。线程退出后的回收点是该映像下次执行入口。
  4. 对四份已绑定计划的副本分别篡改 !1[] 投影、整型实参标签、
     object[] 直接声明投影和裸 !1 投影。重新验证应逐一拒绝并返回状态 3。
     这些错误计划不会交给执行器。
