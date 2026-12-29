公开常量的字段操作

这是 Windows x64 侧的独立复验。使用 .NET SDK 10.0.403、运行时及引用包 10.0.14、
Python 3.11 或更新版本和同次构建的两个 NovaCLR 宿主。先按上级 Priority 的构建说明
生成 compat_priority.exe 和 priority_plain.exe。在仓库根目录用 PowerShell 执行。

    $bin = "build/tests/compat/priority"
    $out = Join-Path $env:TEMP ("novaclr-fields-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/literal_fields/verify.py --native "$bin/compat_priority.exe" --plain "$bin/priority_plain.exe" --output $out --jobs 2

$bin 应指向本机实际的双宿主目录。可传 --pack 指向 Microsoft.NETCore.App.Ref/10.0.14。
缺省时按 dotnet 可执行文件定位。输出目录必须是新目录。省略 --output 会自动保留新的
临时目录。--jobs 控制同时执行的批次数，默认 1，可选 1 到 8。抽查时可重复传入
--batch 0 至 --batch 58，指定每种操作要交给宿主的批次。抽查仍完整生成参照程序集。
只有 mode 为 full 才代表全部批次已通过。校验器自身可在本目录运行 python -B test_probe.py。

生成与核验

1. 复用同仓 all_literals/Inventory.cs、Generator.csproj、verify.py 及
   tools/compat/surface/run.py 的包核验和受控构建逻辑。只在输出目录离线编译。
   从引用程序集读取 public static literal 声明。与 .NET 10.0.14 的字段身份、类型、
   标志及常量值逐一核对。清单 inventory.tsv 的列及 LF 归一摘要与 all_literals 相同。
2. 每批最多 96 个字段，每种操作各 59 个独立 DLL。第 i 行从 0 开始，批号为 i 整除
   96，入口为 F 加上 i 除 96 的余数，均补成三位十进制数。Load 使用 ldsfld，Addr
   使用 ldsflda，Handle 使用 ldtoken field。操作数是精确程序集、所有者、名称和
   FIELD 签名组成的 MemberRef，枚举签名保留实际枚举类型，含跨所有者的 91 项。
   将 177 个 DLL 按文件名升序排列，各自 SHA-256 的 32 个原始字节顺序拼接后再做
   SHA-256，核对 verify.py 中的 IMAGES，覆盖元数据、方法体、控制及异常区间。
3. 所有 ReadNNN 都执行字段操作、pop、ldarg.0、ret。生成器逐个核验 .NET 在直接
   调用 ReadNNN 时抛出 System.MissingFieldException。异常可能在编译被调方法时发生，
   因此 FNNN 在调用方捕获，正常路径返回输入 x，捕获时返回 x xor 1。输入为
   0、1、-1、Int32.MinValue、Int32.MaxValue。每个程序集的最后一个控制方法
   用真正的 ldsfld System.String::Empty 检查非空静态存储。两个 NovaCLR 宿主各执行
   FNNN 和控制入口，要求退出码为 0、错误输出为空、每行 PASS 和汇总均符合预期。
4. *.oracle.tsv 留下 Read 方法标记、IL 原文、直接结果及调用方结果。*.raw.tsv 是
   插桩宿主的实际轨迹。逐项检查调用和字段操作的 IL 偏移、操作码、标记及调用者。
   追踪协议不记录 D0 本身，Handle 以方法体、调用轨迹、捕获结果联合校验。
   summary.json 记录包、宿主、生成器、每批输入输出和轨迹的摘要。

全量成功时，每个宿主应有 5,577 × 3 × 5 = 83,655 次预期异常捕获及 885 次
String.Empty 读取，插桩宿主有 140,310 行轨迹。此处验证公开字面量无法按实际静态
字段解析。声明的编译内联值及反射值另由 literals、all_literals 验证。这里没有验证
写入、实际地址解引用、任意字段句柄使用或缺失成员的所有形状。direct_credits_added
保持为 0，不调整正式门禁、历史用例或已有成员索引。

