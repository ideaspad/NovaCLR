TASK-025 和 TASK-026 跨程序集静态方法的局部变量签名

从仓库根使用 x64 Developer PowerShell 和 .NET 10 SDK、10.0.14 运行时。
在已启用 NOVACLR_COMPAT_TESTS 的构建目录执行

    cmake --build "$b" --target linked_signature_test
    ctest --test-dir "$b" -R "^(linked_signature_test|managed_linked_locals)$" --no-tests=error -V

若要保留两份 DLL 及原始对照行，可给脚本一个尚不存在的输出目录。
下例采用单配置 Ninja。多配置生成器的 exe 还要包含配置子目录。

    python -B tests/compat/type_spec/linked_locals/verify.py --native "$b/linked_signature_test.exe" --output "$b/local-probe"

第一项直接使用有界的 CLI 签名字节，检查参数、返回值、void、独立的 !n 和
!!n、窄整数、参数数量限制与非法签名。失败不应替换先前成功的槽描述。

第二项使用同一份 C# 14 输入分别编译优化与调试程序集。每套都包含调用方
LinkedLocals.dll 和依赖 Narrow.dll。微软进程用反射读取四组已闭合的
Projection<T,U>.Select<V,W>。前四行依次为 Select、Empty 和
WithReference 的 MethodDef Token，两个类型实参、两个方法实参、返回类型、
四个参数、局部变量个数及各局部变量的 ECMA-335 元素标记。局部变量顺序
来自 GetMethodBody().LocalVariables，允许编译器保留额外的返回局部。

原生进程按真实 Token 和所属映像读取签名，把 !n 与 !!n 分开替换，核对
每个实参、返回值和局部槽。覆盖 14 种标量。即使求值栈均为 Int32，Boolean、
Char、SByte、Byte、Int16、UInt16、UInt32 的局部槽仍须保留原始存储标记。
无局部变量的方法也必须检查未使用的泛型参数。拒绝引用局部、错误实参数量
以及不属于当前映像的定义副本后，正确输入仍应成功。脚本另把参照行中的一项
SByte 替换成 Byte，要求原生核对报告差异。只跑到无参数自检不会通过该项。

Directions.cs 另提供静态方法的 BYREF I4 签名样本。MemberRef 只说明参数
为 int 的托管引用，不能区分 ref、out、in 和 ref readonly。原生检查从实际
MethodDef 所属的 Param 行读取序号和方向，核对混合参数及 32 个参数的最高位。
in 和 ref readonly 分别须带有 System.Runtime 中的 IsReadOnlyAttribute 和
RequiresLocationAttribute。WithReturn 的返回特性产生单独的序号 0 行，
只读参数和 out 参数仍分别对应位 0 和位 1。单独的 [In] ref、
组合标志、可选参数、引用返回、本机整数和泛型不进入这个专用入口。
Unsigned 的 ref uint 单独投影为带 U4 元素标记的引用，不能与 ref int 等同。
无参自检另核对同一签名中的 I8、U8 和 U4 引用标记，跨程序集执行见 linked_byref。
测试分别改动参数序号、方向、特性载荷、构造函数和程序集版本，重新加载各份
DLL 确认拒绝且保留此前的槽描述。此处只检查签名，不执行 Directions 方法。

其余十六行以 CALL 开头，记录输入和独立 CLR 执行 NarrowCalls.Run 的结果。
同一入口多次调用 Narrow<T>.Owner<U> 和 Narrow<T>.Method<U>，分别在循环中
写回声明类型局部 !0 和方法局部 !!0，再更新原参数。输入覆盖 8 位和 16 位
符号边界及 Int32 两端。参照进程另检查四个闭合方法均保留预期的窄类型局部，
避免优化消除目标操作。NovaCLR 先仅加载调用方，批量调用必须返回 5 且不修改
输出。显式补载 Narrow.dll 后，同一方法句柄的十六次单独调用和十六行批量
结果都必须与参照一致。

投影用的 Keep(ref ...) 仅用于固定局部变量，不由 NovaCLR 执行。跨库异常
传播与其他多层调用见 tests/compat/linked_frames。
