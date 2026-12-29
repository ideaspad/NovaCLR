DefaultEventAttribute 直接调用差分

从仓库根目录运行 python tests/compat/priority/attribute_refs/verify.py --native <compat_priority.exe> --plain <priority_plain.exe>。
使用 --output <新目录> 可保留程序集、参考输入、执行位置和轨迹。

C# 通常引用 Object 的虚方法槽。此处生成显式指向 System.ComponentModel.TypeConverter 中
DefaultEventAttribute 的 Equals(Object) 和 GetHashCode() 两个 callvirt。前者比较内容相同或不同的
两个独立属性实例。后者在各自进程内比较属性与名称的序数哈希，避免跨进程比较带盐的值。
.NET 10.0.14 检查实际声明类型并各运行五个输入。两种 NovaCLR 宿主执行同一程序集，
带轨迹宿主额外检查两个目标的十次命中。范围限于上述两个重写方法。
