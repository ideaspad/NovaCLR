TASK-034  Decimal 静态只读字段直读

在仓库根目录运行，$build 为带双宿主的 CMake 构建目录，$out 须不存在。

    $p = "$build/tests/compat/priority"
    python -B tests/compat/priority/decimal_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

Oracle 用 System.Reflection.Metadata 生成 DecimalRefs.dll。每个入口的
IL_0000 通过 ldsfld 读取一个字段，IL_0005 调用 Decimal.GetBits 提取
低、中、高 32 位和标志位，依次与输入合成 Int32 结果。生成器核对
字段实际声明类型、字段类型、名称、静态和只读标志，分别以 0、1、
-1、Int32.MinValue 和 Int32.MaxValue 在微软 .NET 10.0.14 执行。

两个宿主必须与全部参考结果一致。sites.tsv 按 Zero、One、MinusOne、
MaxValue、MinValue 排列五个站点。raw.tsv 的 50 条轨迹含辅助调用，
target.tsv 仅保留 25 条真实字段访问。未去重的站点数量不能直接计为
新增覆盖声明，需与主测试组按完整声明键合并。

Windows x64 Release 作者复验，5 个入口、25 组输入在双宿主全部通过。
DecimalRefs.dll SHA-256
2b8904cbd22ed49a12225c428ecb4736f9fb225f94dc32d3235c96e570f4ff66
