TASK-032  文本重写方法的直接调用

Program.cs 用 System.Reflection.Metadata 生成仅引用 System.Runtime 10.0.0.0 的
TextRefs.dll。每个入口核对一个具体类型声明的公开目标。
String.ToString() 使用 callvirt，MemberRef 的父类型明确为 System.String。
其余八项使用 call，包含七个重写方法和一个静态转换。
Oracle 解码 MemberRef，核对声明类型、名称、签名和唯一性，在 .NET 10.0.14 上
执行同一份 DLL，生成 cases.tsv。普通和插桩宿主必须分别通过所有参考结果。

覆盖范围

    System.Text.Rune.GetHashCode()        比较整数结果
    System.Text.Rune.ToString()           比较 UTF-16 长度
    System.String.Equals(object)          比较相等与不等
    System.String.GetHashCode()           与进程内 StringComparison.Ordinal 哈希比较
    System.Text.StringBuilder.ToString()  比较 UTF-16 长度
    System.Runtime.CompilerServices.DefaultInterpolatedStringHandler.ToString()
                                          比较 AppendLiteral 后的非空 UTF-16 长度
    System.String.ToString()              比较返回字符串长度
    System.String.op_Implicit(string)      比较返回 ReadOnlySpan<char> 的长度
    System.Text.Rune.Equals(object)        与装箱的 U+0000 比较相等与不等

输入为 0、1、-1、Int32.MinValue 和 Int32.MaxValue。Rune 取低 17 位，
涵盖 U+0000、U+0001 和 U+1FFFF。字符串和 StringBuilder 使用空串和 "z"。
插值字符串处理器追加 "az" 或 "z"。字符串哈希受进程随机种子影响，这项测试只检查同一进程内两个重载的一致性。
长度检查不能证明返回字符串的每个码元都相同。此组不验证异常路径。

复验

在仓库根目录运行。$build 为启用兼容测试的 Windows x64 Release 构建目录，
$out 为尚不存在的输出目录。

    $p = "$build/tests/compat/priority"
    python -B tests/compat/priority/text_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

sites.tsv 列出 9 处显式调用。raw.tsv 保留完整轨迹，包括构造、截取字符串、
追加字面量、按序号计算哈希和读取长度的 95 行辅助调用。target.tsv 仅保留
目标调用，按原始顺序与 sites.tsv 逐列比较。每处目标须连续出现 5 次，共 45 行。

Windows x64 作者复验使用 b14 普通与插桩宿主，各 9 个入口、45 行、0 个异常。
完整轨迹 140 行。SHA-256 摘要如下。

    TextRefs.dll  436ebf9646da7278b96f07a55b3b43e1061feee01fc5bbf791a22480b02a81d7
    cases.tsv     f17ea8782c4ebb5a77e8e6b222b841cf6ed944d7d515a5ffa297f820eb523e41
    sites.tsv     6365f120eebcf1d700bd7bef641bcb76fab492208c8df861049d99fbbcd96700
    raw.tsv       6225b167c1c91571ed92ca517c3a7182afa1d292938300b048b9287075c58a50
    target.tsv    bb63da9ad82dc6f26fc157112b3988d26cb7c3cc3fdd9fed2c964b90621f90e3
