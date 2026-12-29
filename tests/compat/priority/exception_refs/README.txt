TASK-030 密封异常重写测试

C# 常把虚调用编码为 System.Exception 的基类引用。本目录使用
System.Reflection.Metadata 生成 ExceptionRefs.dll，使四条 callvirt 分别
引用 TypeInitializationException、RuntimeWrappedException、
SwitchExpressionException 的 GetObjectData 和最后一个类型的 get_Message。
Oracle 在 .NET 10.0.14 解析实际目标，验证声明类型、密封性、虚方法及
唯一性，执行同一 DLL 并写入 cases.tsv 和 sites.tsv。

在仓库根目录运行
python tests/compat/priority/exception_refs/verify.py --native <compat_priority.exe> --plain <priority_plain.exe> --output <新目录>

两种宿主分别对照 4 个方法的 20 行结果。序列化测试读取 MemberCount 和
HResult，消息测试读取不同未匹配值生成的字符串长度。检查器从 raw.tsv
筛出四个已验证令牌，要求每个输入都执行同一条指令，再写入 target.tsv。
其他构造、字段读取和字符串辅助调用不计入这四项。
