TASK-033 委托通知、目标保活和开放虚调用

环境为 Windows x64、C# 14、.NET SDK 10.0.403 与运行时 10.0.14。
从仓库根调用现有的两个 C ABI 宿主，使用各自构建目录中真正的 exe 路径。

python -B tests/compat/priority/delegate_notifications/verify.py --plain <priority_plain.exe> --native <compat_priority.exe> --output <新目录>

省略 --output 时脚本创建临时目录，成功后删除，失败保留。两个宿主必须为不同文件。
脚本在新目录编译 Notifications.dll，先用微软 .NET 10.0.14 生成 cases.tsv 和 boundary.tsv。
每个宿主用同一份程序集和输入独立执行。同一文件按行复用上下文，SaveOpen 必须先于 CallSaved。
各入口 x 依次为 0、1、-1、Int32.MinValue 和 Int32.MaxValue。脚本成功退出 0，差异退出非零。
可用 CTest 的 compat_delegate_notifications 复验。

正常和异常路径
1. Dispatcher 首先移除整段 UnhandledException 订阅，清除唯一字段并强制收集。后续处理器仍按原顺序执行，
   含同一对象的重复订阅。首项抛错时通知继续，嵌套通知返回后也应继续执行外层列表。
   返回后强制收集并通过 WeakReference 检查接收者已释放。第二次空通知不能再次调用处理器。
2. Delegate.CreateDelegate 从本地类 MethodInfo 构造开放实例委托，调用时按首参实际类型选择虚槽。
   核对不同接收者、重写和隐藏、空引用、静态字段跨入口保留、反向类型不兼容与错误参数。
   普通多播遇异常即停止，DynamicInvoke 保留 TargetInvocationException 包装及内部异常。
3. 跟踪宿主生成 dispatch.tsv。按处理器及实际写入字段的指令检查调用顺序和次数。
   检查器另外核对抛错处理器中的异常构造。若编译器改变 IL 形状，先核实对应方法的指令和操作数。

边界
FirstChanceException 回调的外层异常搜索仍未开放收集。HiddenCaller 内层的 DynamicInvoke 必须保留
外层拒绝，宿主报告状态 5 和 Collect 的 IL_0000，普通输出哨兵保持原值。同一上下文随后可执行 Recover。
此处微软参照能正常收集。脚本将受控拒绝与 50 组行为对照分开统计。外层根登记独立验证通过后再迁移此断言。
只覆盖已验证的本地类方法图。未涵盖开放虚方法的原始 ldftn 构造、完整方差、泛型接口和跨程序集分派。
