TASK-027、TASK-035　嵌套值类型的 object[] 引用字段

在 Windows x64、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14 下从仓库根运行。
$build 是已构建 priority_plain 和 compat_priority 的目录。$out 须为全新目录。

    $case = "tests/compat/priority/nested_object_fields/verify.py"
    python -B $case --reference-only
    $hosts = "$build/tests/compat/priority"
    python -B $case --plain "$hosts/priority_plain.exe" --native "$hosts/compat_priority.exe" --output $out

脚本使用 Roslyn C# 14 优化编译 Cases.cs 和 Program.cs，固定微软运行时补丁。
微软进程开关分层编译各执行一次。独立的两个 NovaCLR 进程随后消费相同的 DLL
和期望表。每个入口输入 0、1、-1 与 Int32 两端，共 35 行。trace.tsv 对照
实际程序集的 FieldDef 和调用令牌，按入口核对读、写、取址和 GC.Collect()。

Returned 和 Copy 在三层结构体之间传递字符串、int[] 与 object[]。替换字段时
两个值副本各自独立，写同一数组的元素时其他副本可见。Borrow 先取得字段地址，
整个结构体清零后经 ref object[] 重写该字段。Release 用独立方法返回，排除
创建方临时引用。第一次收集要求弱目标仍存活，清除最后一个数组字段后再收集
要求弱目标消失。Covariant 让 object[] 字段持有 Item[]，错误写入必须抛出
ArrayTypeMismatchException，随后可正常写入并跨第 0 代收集读取。
NullThenWrite 检查默认空字段、异常捕获与恢复。

TwoSlots 分别传递 ref object[] 与 ref int[]。在两个仅由 NovaCLR 消费的副本中，
把前一调用目标换为 ref int[] 或 ref object 方法。每个宿主应在调用点拒绝
10 次，状态为 3，输出哨兵不变，随后同一上下文内的 10 次 Returned 均成功。
编译、普通宿主、插桩宿主及拒绝用例分别留日志。失败保留现场。

范围限本地非泛型普通值类型的实例字段。沿用 ValuePool 对托管引用的扫描和
堆上数组元素检查。本用例不验证静态持久化、跨程序集借用或任意数组类型。
