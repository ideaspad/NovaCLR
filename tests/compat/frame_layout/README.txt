TASK-026 共享帧布局与局部赋值

测试目标

1. 对同一 C# 14 DLL，分别由 .NET 10.0.14 的反射与执行、NovaCLR 的加载与
   IR、解释器、可选标量 AOT 和公开 ABI 观察。Route 关闭 InitLocals，但
   两个分支都赋值后才读。Quotient 采用默认初始化并保留一个跨运算的局部。
   对照 MethodDef、参数数、局部数、MaxStack、初始化位、结果和异常。
2. 对 ECMA-335 合成控制流，从两个前驱读取一个局部。验证单边缺少赋值、
   延迟抵达的未赋值前驱和未执行循环体的路径，保留首个 ldloc 的 IL 偏移。
   分别使用无优化、复制传播和冗余常量消除。
3. 覆盖完整槽序与求值活跃前缀、对象与结构根、内部引用的访问权限和寿命。
   合流后不可读的局部仍须保留其 GC 槽位。拒绝悬挂的内部引用和不兼容的边。
4. 从已验证的入口和子方法各复制一份测试用 IR，逐项改变布局描述，再交给
   两个消费者。解释器应在选择入口及任何可观察动作前报告帧不匹配。AOT
   绑定器须拒绝不匹配的槽。正常计划仍可用。该组只检查内部一致性。
   尤其要同时缩小 register_count 和 stack_capacity，防止两个字段互相印证。
   另取字节相同的映像副本，保留原来的 MethodDef，检查所属映像不匹配。
   两个方法各有 11 项内部拒绝用例。另测单映像计划换入完整的另一映像
   子帧，以及两种计划中目标行不对和目标越界的初始化器索引。用合成的
   类型和模块 .cctor 验证零寄存器的 void 帧只在首次运行时执行。给初始化器
   自身增加隐式初始化边时应在写入状态前拒绝。共 7 项图拒绝用例。
5. 保留已验证图，分别减少两个 AOT 包方法记录中的参数数或寄存器数。
   每个错误槽在进入前退回解释，其余槽继续按实测调用事件确认 AOT 进入。
   对全解释、两个混调方向和全 AOT 重放八行输入，从零到完整步数前一条
   逐级设置预算，并只给一层深度。按解释器记录比对失败方法、所属映像、
   原始 IL 位置、已用步数和原因。达到深度上限时不允许进入子帧。

复验步骤

在仓库根目录的 x64 Developer PowerShell 中使用 .NET SDK 10 和
Microsoft.NETCore.App 10.0.14，$b 指向源码树外的新目录。以下命令只构建
目标测试及其依赖，不覆盖其他测试组的构建输出。

    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON
    cmake --build $b --target typed_frame_layout_test
    ctest --test-dir $b -R '^typed_frame_layout_test$' --no-tests=error --output-on-failure -V

对照记录在 $b/tests/compat/frame_layout/expected.txt，由单独的微软进程生成。
构建生成的 frame_aot.cpp 将使用同一 DLL，对应原有 v2 标量格式。测试对
MethodDef、入口签名与加载身份做独立校验。将 NOVACLR_AOT_TESTS 改为 OFF
另行配置后，只验证解释执行及公开 i32 主机，不产生 AOT 命中结论。
