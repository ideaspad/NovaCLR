Memory 和 Span 的直接调用对照

按上级 README.txt 准备两个宿主。以新目录 $work 运行下列命令。

    python -B tests/compat/priority/memory_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $work

Program.cs 生成指向 Memory<int>、ReadOnlyMemory<int>、Span<int> 和
ReadOnlySpan<int> 的 MemberRef，每个类型直接调用 Equals(object)、
GetHashCode() 和 ToString()。用 call 直接核对声明，避免把 Object 的虚槽
当成重写。sites.tsv 保留完整成员调用位置，target.tsv 只保留匹配的
目标调用。先由 .NET 10.0.14 生成参照和 cases.tsv，然后让两端独立执行。
逐项检查调用方、IL 偏移、方法令牌、操作码、被调令牌和每个目标的五次命中。

开发构建 .13 的两个宿主对这 12 个目标全部拒绝。.14 的 Windows x64
复跑各 60 行通过，210 个调用中 60 个是目标调用。Span 的 Equals 和
GetHashCode 核对 NotSupportedException 及英文消息。Memory 的 Equals
只验证参数为 null，哈希只比较进程内一致性，ToString 检查长度和尾数。
未验证非空装箱参数或通用元素类型。复验文件 SHA-256 如下。

    MemoryRefs.dll  4ac50b8a3c063790c118a1903cb0a3f1c00326861b4a6d988458dd02d9cc8c9c
    cases.tsv  3912ecd908f002d74882228ededc517da77e36016dc07e3d8b6b2f2d7de238ec
    raw.tsv  78f9e38304dbeb63eeb249ea0df2bad0e8e0231125a304d086ce215d2750ba7b
    sites.tsv  581f43468693a42178e11b42e7e7f1c00dc7d1417edfadf493443f709491c5c5
    target.tsv  afd1c74b7b35590f56c9393fc6a7c7c441db8354ce6ee406104386c4b7d0df5c
