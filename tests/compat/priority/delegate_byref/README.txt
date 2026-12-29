TASK-029、TASK-033 本地值类型的开放实例委托

在已启用 NOVACLR_COMPAT_TESTS 的仓库根，使用 Python 3.11+、.NET SDK 10.0.403 和运行时 10.0.14。
$b 指向本次构建目录。普通与跟踪版要由同一源码和配置生成。

cmake --build $b --target priority_plain compat_priority
$p = "$b/tests/compat/priority"
python -B tests/compat/priority/delegate_byref/verify.py --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe"

可选 --audit "$p/bcl_audit_host.exe" 交叉核对审计宿主，--output 指定新的空路径留存 DLL、
调用点表、参照 TSV、各宿主日志和原始轨迹。失败退出非零并保留工作目录。无需更改 delegate_refs 归档。

fixture/RefSlots.cs 由 C# 14 编译。Forward 保存静态转发，Instance 只把六处 ldftn
操作数改为本映像 Counter 的实例方法，保留 ldnull、newobj 和 Invoke 签名。
两个版本分别在独立 AssemblyLoadContext 中执行，核对 0、1、-1 和 Int32 两端。
每个入口的五行参照须相同，再由各 NovaCLR 宿主直接执行同一 DLL 比较。

Single 在两个独立值之间切换，检查写回与空 Target。Multicast 组合和移除监听器，
Reuse 在下一入口回收后用新局部量重新调用保存列表。StopAndRecover 的第二个监听器
写入后抛错，第三个不得执行，catch 中须保留先前修改且同一委托仍可调用。
ByRefRelay 把无显式形参的 void 实例方法与接收者地址跨帧转交，另有独立副本。
ArrayElement 传入结构体数组的受检可写元素。ByValue 与 Healthy 分别保留按值复制和普通实例调用。
跟踪验证逐次检查回调体中 stsfld 的顺序，以及 Instance 中对应转发调用已消失。

WrongOwner 替换为布局相同的另一结构体声明，WrongArgument 和 WrongResult 分别将参数或
返回值换成同求值栈类型的 Boolean，Copy 将接收者改为按值，InReceiver 和 OutReceiver
在委托 Invoke 首参数分别设置 In、Out 标记。六份变体只交给 NovaCLR，在 newobj 时应报
状态 3。ReadOnlyElement 把第一个用作数组下标的 ldc.i4 256 原位换成 ldc.i4.0、两个 nop
和 readonly. 前缀，让 ldelema 产生只读的合法元素地址。传给可写 Invoke 时应报状态 5。
各次拒绝均要求输出哨兵未动、没有该入口执行轨迹、同一宿主同一程序集的 Healthy 可继续执行。

每个宿主应通过 80 项结果比较、35 次拒绝和 35 次恢复。使用以上 SDK 时，主入口的对应
ldftn 在 IL_0001，newobj 在 IL_0007，只读地址的 Invoke 在 IL_0037。脚本从原始方法体
计算位置。编译器改变指令形状时，先复核 sites.tsv 和 readonly.txt，再核对实际 IL。

当前范围是本映像非泛型结构体的非虚实例 MethodDef，接收者来自委托 Invoke 的第一个
普通 ref 参数，必须指向精确的值类型。委托只保存方法，不持有创建帧的地址。
不覆盖装箱闭合、结构体虚方法、跨映像值接收者、反射创建或通用泛型接口分派。
