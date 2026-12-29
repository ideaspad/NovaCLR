TASK-028  元组重写方法的直接调用

目的

C# 通常通过 Object 的虚方法槽调用 Equals、GetHashCode 和 ToString。
Program.cs 用 System.Reflection.Metadata 生成单独的 TupleRefs.dll，
使每个测试方法都包含一条声明在具体元组类型上的 call 指令。
生成程序集只引用 System.Runtime 10.0.0.0。元组元素均为 Int32。
引用元组覆盖 1 至 8 元，值元组覆盖 0 至 8 元，第八项使用嵌套 Rest。
每种类型有三个不同的 MemberRef，共 51 个。Oracle 解码目标令牌，用
微软运行时核实声明类型、方法名、虚方法属性及唯一性，然后在
.NET 10.0.14 上执行相同程序集，生成五个输入的 cases.tsv。

复验

使用启用兼容测试的 Windows x64 Release 构建。在仓库根目录运行，
将 $build 设为 CMake 构建目录，$out 设为尚不存在的目录。

    $p = "$build/tests/compat/priority"
    python -B tests/compat/priority/tuple_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

普通和插桩宿主分别通过 C ABI 运行该 DLL，必须逐行匹配 .NET 结果。
sites.tsv 按 MethodDef 顺序列出直接调用位置。raw.tsv 是插桩宿主
写入的完整轨迹，包含辅助构造、字符串长度和约束调用。
target.tsv 根据目标令牌从 raw.tsv 原序筛选，要求每一行的调用者、
IL 偏移、操作码、目标令牌、入口和 MethodDef 都与 sites.tsv 相同，
且每条连续出现五次。筛选不改动原始轨迹，不把辅助调用重复计入。

本次 Windows x64 作者复验

普通宿主和插桩宿主各通过 51 个入口、255 行，原始 735 行，目标 255 行。
以下摘要均使用 SHA-256。

    TupleRefs.dll  2fb93f237200fee263e17f68efc6338f2ff75e33dcb1bac21f81dcb48281829a
    cases.tsv      384a36bf187b6908bfc0adc112ef5b5e0952ae9cdffc184b67c7f7eebcc62da7
    sites.tsv      0ef08c1aa85325b9c09c48106dc6a0c2653f5f6cc661592774602891d6f148f8
    raw.tsv        be4ac243ce5bc1aaefbd85c204e96b5b89143e56e82b6d9bf84b24b8643ef0de
    target.tsv     2530514c8f8733e29147cfb7137b2e8a80650cdfe2cef629d1dd9a5d48d0228c

判定边界

Equals 覆盖相等和不等，空值元组仅比较相等实例。ToString 取返回
字符串的 UTF-16 长度。引用元组及 0、1 元值元组比较哈希整数。
2 至 8 元值元组的微软哈希受进程随机种子影响，因此在各自运行时内
比较直接调用与约束虚调用的哈希是否一致。该项不能证明跨进程
哈希逐位相同。此套件不覆盖任意泛型实参、所有区域格式或异常路径。
