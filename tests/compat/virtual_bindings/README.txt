跨映像虚调用和委托重绑定

在已构建的 Windows x64 测试目录执行
ctest -R "^imported_virtual_bindings$" --output-on-failure

单独复验可从仓库根运行下列命令。按本机构建路径填入对应的宿主。
python -B tests/compat/virtual_bindings/verify.py --plain <priority_plain.exe> --native <compat_priority.exe> --audit <bcl_audit_host.exe> --output <新目录>
python -B tests/compat/virtual_bindings/verify.py --reference-only --output <新目录>

CTest 运行普通和跟踪宿主。独立参数 --audit 另核对 BCL 审计宿主输出。
--reference-only 只准备和比对托管参照，不能验证 NovaCLR。
--cached 可复用相同版本夹具已构建的 bin/DispatchOrder/release 目录。
输出目录保留每项结果、程序集摘要、指令位置、跟踪及拒绝诊断。

SDK 10.0.403 以 C# 14、Release 编译应用及相邻 virtual_images 中的
SlotBase 和 SlotTwin。应用库无强名，两个同名类型的同名方法拥有相同
MethodDef 行号。元数据身份、抽象槽、隐藏槽以及六种调用排列均由
Shapes 在 .NET 10.0.14 下读取。每组输入为 0、1、-1、Int32.MinValue、
Int32.MaxValue。完整原件在分层编译开关两种设置下生成相同的 30 行参照。

NovaCLR 宿主直接加载这些应用 DLL，分别交换依赖次序、只加载 SlotBase，
并以八对独立保存和恢复调用检查先前入口持有的委托。每次恢复均隔离进程，
防止无关的保留方法触发额外编译而隐藏遗漏。另有三份有效 IL 副本在
Local.StartVirtual 中直接引用 Local.Score 的 MethodDef，其余代码不变。
这些副本先由 .NET 独立运行，结果须与原件一致。

七份错误副本只改变真实指令边界上的接收者声明或抽象调用形式，另有两项
缺件测试。错误副本只交给 NovaCLR。验证拒绝状态、结果哨兵、诊断归属、
未执行被拒绝指令以及相同上下文内后续调用的恢复。跟踪记录没有 ldvirtftn
事件，测试将原始指令位置、实际调用链、回调结果和可选的映像审计交叉核对。
每个宿主共比对 600 个成功结果和 45 次拒绝，包含重复调用与恢复，
不作为独立 API 数或 BCL 覆盖率。

范围限于当前已支持的普通实例类、可跨映像比较的签名和显式加载边界。
此专项未验收任意多程序集继承链、泛型虚槽、MethodImpl 或接口默认实现。
