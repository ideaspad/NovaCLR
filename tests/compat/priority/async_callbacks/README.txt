TASK-038 与 TASK-033  状态机捕获的回调

在源码根目录使用同一版本的普通和追踪宿主运行。
python -B tests/compat/priority/async_callbacks/verify.py --plain <priority_plain.exe> --native <compat_priority.exe>

可用 --output <新目录> 留存 DLL、原始 IL 表、差分结果与变体。
第二次运行可传 --cached <先前输出目录> 复用本地可信输入。脚本核对源码和每份产物的摘要，
不接受已变更的输入。独立重建时省略 --cached。
如果另行构建了 bcl_audit_host，可传 --audit <bcl_audit_host.exe> 比较同一套 priority 轨迹。
这组用例在本程序集内执行，未覆盖外部程序集事件账本，也不新增 BCL 原版 IL 计数。

SDK 10.0.403 编译 Release C# 14 的可执行程序集。独立 Microsoft.NETCore.App 10.0.14
在两种分层编译设置下生成相同的标量参考值、字段与方法签名、方法体和调用位置。
NovaCLR 只执行该程序集的标量测试入口和它们到达的托管代码，未调用参考记录器。

20 个入口各有 0、1、-1、Int32.MinValue、Int32.MaxValue 五个输入。
12 个实际状态机覆盖 Task<int>、ValueTask<int>、立即与延后完成、ConfigureAwait(false)、
捕获顺序与参数顺序不同的 Action 和 Func、私有暂存、捕获闭包、交错挂起及 AsyncLocal。
回调正常返回、取消、输入故障、空引用和监听者中止通过状态与副作用区分。
在状态机内部及调用方分别捕获，去掉失败的回调继续执行，并检查 finally 路径。
追踪验证每条记录对应原方法和指令，逐输入检查第一次进入 MoveNext、挂起、宿主调用方
设置输入、恢复、实际回调写入及输出任务完成或失败的次序。嵌套等待另核对两次登记。

八种变体只在 NovaCLR 运行。更换不同字段种类、同型异主字段、同主异型委托、Invoke
接收者、字段取址、私有暂存写入，或单独改入口与字段的闭合泛型返回类型。
逐一核对状态、位置、诊断和原始输出哨兵，且不应执行错误入口。
另两个合法 C# 入口主动放弃未完成任务。参考端可直接回到宿主，当前嵌入契约只支持
同一次调用中的继续，要求 NovaCLR 返回状态 5 且不能执行尚未就绪的监听者。
每次拒绝后在同一上下文继续合法调用。未检验跨宿主调用调度、后台执行或通用异步状态机。
