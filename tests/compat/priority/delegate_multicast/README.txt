多播委托跨映像回归（TASK-033）

从仓库根目录运行，替换为当前同一版本的两个 priority 消费者路径。

python -B tests/compat/priority/delegate_multicast/verify.py --plain <priority_plain.exe> --native <compat_priority.exe>

若已单独构建 bcl_audit_host，在上述命令后追加 --audit <bcl_audit_host.exe>。
审计模式要求完整的委托异常事件，使用 tools/compat/bcl_audit/linked_events.py 校验栈。
私有分阶段联验时可用 --audit-tools <目录> 指向同一基线的解析器。
--output <新目录> 保留组装输入、负例、日志和轨迹，默认使用临时目录。
--cache <目录> 可在本机复用可信的托管输入，按源文件、SDK 和运行时版本分目录。
使用缓存时校验每个 DLL 和表格的摘要。请勿将其他人提供的缓存当作独立构建证据。

使用 SDK 10.0.403 的 Release C# 14 构建三个程序集及独立的 Oracle。
Microsoft.NETCore.App 10.0.14 运行两遍 Oracle 生成一致的比较值和原始 IL 明细。
NovaCLR 两种加载顺序均执行 Client.dll，输入依次为 0、1、-1、int.MinValue、int.MaxValue。
East 与 West 中类型名和关键 MethodDef 行号相同，实例状态与计算系数不同。
22 个入口逐项比较最终值、目标引用、方法身份、有序组合和移除、重入时的列表快照、
闭包和接收者跨 GC 的保活、静态保存再恢复、异常后的监听者短路，以及调用方捕获和 finally。
Publish 后必须在同一上下文继续 Restore，调换顺序会改变语义。
普通模式应无轨迹，追踪和审计模式比较原始 IL 操作数与两种加载顺序下的轨迹。
审计模式另按程序集摘要和 MethodDef 检查 Invoke 目标、调用顺序、异常来源和展开。

反例在独立目录更换 MemberRef、委托转换类型、内层转发调用或返回签名，另有缺库用例。
变更后的映像只在 NovaCLR 运行。按原始映像、方法、IL 位置和状态核验拒绝，
并核验结果哨兵、无失败入口的执行记录以及同上下文后续合法结果。
三种外库变更还在失败前保存合法委托，失败后触发 GC 再恢复调用。

本组验证普通跨库方法对既有 Func 和 Action 参数的组合、调用、转交和返回。
没有覆盖任意委托类型、跨库虚回调工厂或任意闭合泛型签名。
测试使用现有委托运行时服务，不能据此计入对应 BCL 方法的原版 IL 执行覆盖。
