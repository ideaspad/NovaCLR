TASK-029  跨应用映像的泛型虚方法

在本目录用 python -B verify.py --reference-only 构建夹具并读取 SDK 10.0.403、
.NET 10.0.14 的两种分层编译结果。正式差分由以下命令执行，参数都用真实宿主路径。

python -B verify.py --plan generic_virtual_plan.exe --plain priority_plain.exe --native compat_priority.exe --audit bcl_audit_host.exe

--plan、--plain、--native、--audit 可以独立提供。--cached 可复用已经构建的
bin/RouterApp/release，--output 指定尚未创建的留证目录。构建在临时目录或指定目录
进行，场景仅以解析后的原始 DLL 和一般宿主 ABI 输入。变体从未被 .NET 执行。

RouterLib 和 RouterTwin 从相同的类型顺序生成两个独立程序集，计算结果不同。
RouterApp 在原始 IL 上同时调用类的虚方法、逆变接口与直接基类实现。普通 Route 与
泛型 Route<U> 的参数可相同。Apply<U>(U) 与 Apply<U>(int) 即使在 U 为 int 时
也代表不同的开放声明。IRoute<int>.Apply<int> 应选择前者，类上的 Apply<int> 由
C# 绑定后者。SameArity 和 DifferentSlot 分别从调用和委托结果检测混用。
另有 newslot、抽象类、同一 MethodSpec 的 call/ldftn/callvirt/ldvirtftn、嵌套
回调、受限引用实参、逆变接收者、跨入口持有以及显式 GC。

Sites.cs 从原始 .NET 反射和元数据读取调用点、MethodSpec、GenericParam 位置。
cases.py 检查每个变异前的实际字节和类型身份。仅操作副本。19 种变体与 2 种缺库
情形在同一进程继续执行对照入口。每个输入都检查状态、输出哨兵和诊断方法，且
拒绝图不得产生执行轨迹。跟踪使用原始操作数。审计按 DLL 摘要、原 MethodDef 和
跨映像边检查实际目标。plan_test.cpp 在两种加载顺序核对每个可执行帧的原映像与
闭合实参，验证接口与抽象声明没有可执行帧，并验证同一 MethodDef 的异实参映射不能
互换。

范围为单一 int 或 string 方法实参、非泛型普通类，以及声明参数为简单标量的
受检闭合应用接口。没有覆盖泛型声明类、任意约束、开放泛型委托、显式泛型
MethodImpl、调用方定义的泛型重写、任意嵌套泛型签名或通用 BCL。
