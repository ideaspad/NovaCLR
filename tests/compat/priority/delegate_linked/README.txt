TASK-029、TASK-033  跨程序集委托、方法身份及回调

从仓库根目录运行，替换本机构建目录。普通测试用前一条命令。后一条还需要单独构建 bcl_audit_host。

python -B tests/compat/priority/delegate_linked/verify.py --plain build/tests/compat/priority/priority_plain.exe --native build/tests/compat/priority/compat_priority.exe
python -B tests/compat/priority/delegate_linked/verify.py --plain build/tests/compat/priority/priority_plain.exe --native build/tests/compat/priority/compat_priority.exe --audit build/tests/compat/priority/bcl_audit_host.exe --output new-evidence

要求 .NET 10 SDK、C# 14 和 Microsoft.NETCore.App 10.0.14。--output 指向尚未创建的目录。
未指定时使用临时目录。脚本在独立输出树中构建四个项目，分别执行两次参考程序，
按字节核对输入结果、方法定义、调用点。NovaCLR 只装载 Client、East、West 三个 DLL。
参考程序和 C# 编译器不参与 NovaCLR 执行。每个宿主分别先加载 East 和先加载 West，
每种顺序在同一上下文中按原顺序调用 24 个入口，每入口 5 个输入。Save/Load 及 Keep/Recall
必须相邻，后一个入口遍历前一入口的静态委托，核对 GC 之后的真实目标与状态。

覆盖
  East 与 West 有同名类型、方法及相同 MethodDef 行号。用 extern alias 显式分开，
  以不同字段值和计算检查真实目标。区分静态、闭合首参数、普通实例和同库虚覆盖，
  检查重新绑定、组合及移除、DynamicInvoke、Target、Method、诊断程序集和异常 TargetSite。
  回调作为普通 Func 或 Action 参数传入另一个程序集，调用者还可成为中间订阅者并触发 GC。
  DivideByZeroException 和空引用异常须按托管语义传播和恢复，不得执行故障后的订阅者。
  普通宿主无跟踪事件。两种加载顺序的跟踪必须逐行相同。可选审计按真实映像摘要、
  方法令牌、原始调用位置和操作数核对进入、返回、展开及目标，另与跟踪宿主逐行比较。

失败断言
  只改副本上唯一定位的原始 IL。其它库同号方法、错误形参数量、Func 与 Action 混用、
  虚方法实际接收者与构造接收者不一致应返回状态 3。缺少 West 应返回状态 5。
  前三种错误和缺少依赖须在入口执行前拒绝，双接收者反例可执行构造器但不能运行回调。
  每个反例重复五个输入，结果哨兵保持，再在同一上下文执行五个有效 Reference 调用。
  不在参考运行时执行变体。退出非零、输入不完整、状态或轨迹偏离均报告失败。

保留委托的补充复验使用上一条命令的 new-evidence，不重新编译。

python -B tests/compat/priority/delegate_linked/verify_retained.py --input new-evidence --plain build/tests/compat/priority/priority_plain.exe --native build/tests/compat/priority/compat_priority.exe --audit build/tests/compat/priority/bcl_audit_host.exe

  也可以省略 --audit。分别在 Save 与 Load、Keep 与 Recall 之间插入无效方法绑定
  或对象不匹配。两种依赖加载顺序下，每个宿主核对 80 次有效结果及 40 次拒绝，
  原先发布的多播委托、虚覆盖和对象字段必须仍可使用。

边界
  仅含已加载、直接引用的普通应用程序集，定义方法在原始映像内解码及验证。
  导入回调形参为已识别的 Func 或 Action，其通用实参限定于 Int32、String、Object。
  不覆盖开放跨库实例、任意自定义委托形参、泛型声明类型、跨库接口分派或本地派生类覆盖。
  不将这些样本用作完整反射、程序集卸载、所有委托或 BCL 支持的结论。
