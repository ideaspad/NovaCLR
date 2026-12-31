TEST-049、TEST-054 的 Windows x64 研究样本

在仓库根的 MSVC x64 开发终端使用 Python 3.11+。PATH 上的 dotnet 指向带 SDK
10.0.403、Microsoft.NETCore.App.Ref 10.0.14、Windows x64 runtime 10.0.14 的同一目录。
先按 tests/kernel/inventory/README.txt 生成完整 inventory。$inventory 指向其输出根，
$source 指向被测源码根，$release 和 $debug 指向各自同源安装前缀，须有 lib/novaclr.lib
与 include/novaclr/api.h。$out 是本次全新输出父目录。示例用 PowerShell。

    $fx = Join-Path (Split-Path (Get-Command dotnet.exe).Source) 'shared/Microsoft.NETCore.App/10.0.14'
    $suite = 'tests/kernel/surface'
    foreach ($config in 'Release','Debug') {
        $sdk = if ($config -eq 'Release') { $release } else { $debug }
        python -B "$suite/run.py" --root . --inventory $inventory --runtime $fx --source $source --install $sdk --config $config --out "$out/$config" --extra
        if ($LASTEXITCODE -ne 3) { throw "Check $out/$config" }
        python -B tests/kernel/release/review.py --inventory $inventory --audit "$out/$config" --out "$out/check-$config.json"
        if ($LASTEXITCODE -ne 3) { throw "Audit $config" }
    }
    python -B "$suite/recheck.py" "$out/Release" "$out/Debug"
    if ($LASTEXITCODE -ne 0) { throw 'Replay check' }

run.py 和 review.py 的 3 表示只有研究观察，验收未完成。前者遇到成功结果与基准值
不符会保留 DIFFER 并返回 1，指令或证据链异常会提前失败。后者核对已有审计格式，
不得把它当作样本生成器或实际入口的独立证明。recheck.py 从已有两端原始日志重算，
检查行序、结果、失败快照、每个直接来源及 12 项内存变异负控，0 表示未发现差异。
它没有重跑程序。独立复跑请用新输出目录运行上述整组命令并记录安装库摘要。
如源树只含构建文件，--root 仍指向包含 tests/kernel/inventory 和 tools/compat 的仓库。
可追加 --physical 指向同版 Scan.cs 生成的 physical.jsonl，复用前核对固定 SHA-256。
--jobs 默认 4，--batch-size 默认 128，按请求顺序固定分片。每片一个进程对，
遇到终止故障关闭旧上下文、下一行重新建域。跨配置比较使用相同分片。
不带 --extra 时只生成基础 586 个声明、742 个包装、1516 次调用。加上 --extra
还包括字符串、数组、日历、元组、可空值等 313 个声明和 626 次调用。增加表达式须
检查无外部副作用、输入固定且两端可重放。额外样本里部分调用只比较结果对象的某个
可见属性或数组元素，不代表整个对象、未选分支、其他泛型实例或异常语义一致。

第二批独立运行

将上方 run.py 命令中的 --extra 替换成 --numeric，使用另一全新目录和同一组安装前缀。
--numeric 按原始 case_id 排除 --extra 已有的 899 个声明。新批含 880 个声明，其中
零、一、二参数分别为 54、558、268，按参考包签名 required 计数，接收者不计入。
共 827 个方法、16 个构造函数、37 个属性。包括 System.Enum 的 26 个声明，以及
Half、Decimal、Int128、UInt128、基础数值、转换和字符处理等。枚举使用预先确定的
DayOfWeek、FileAccess 和整数输入。枚举名和数组长度、Rune.Value 等属于结果投影。
直接用 C# 取静态属性时只有一个无依赖输入。编译器消除调用或改用另一声明的情况
不会取得该目标的证明。当前两批在调用前都要求每个包装 IL 中恰有一个指定目标。
1624 个新包装产生 3180 次请求。Decimal 使用 GetBits 分四字，Int128 和 UInt128
分四个 32 位字，Half 比较 Int16 位模式，共 196 个四字声明和 156 个双字声明。
辅助构造、移位或投影也可能先遭拒绝。按原始诊断确定实际阻断点，不能把每次拒绝
一律归为目标方法失败。

合并同一安装库的两批观察时保留原始目录，传入不同根下的同一构型。合并程序逐批
重新核对输入、输出和入口证据，拒绝交叠声明、混用库、构型或清单。可用以下命令
验证。$first 指 --extra，$second 指 --numeric，$report 指全新的 JSON 文件。

    python -B "$suite/combine.py" $first $second --out $report
    if ($LASTEXITCODE -ne 0) { throw 'Batch check' }

合并后应有 1779 个选中声明、5322 次调用，其余 52823 个未选。两个输入都传同一批
应以 overlapping declarations 失败。不能把不带 --extra 的基础组与 --extra 相加。
既有基线和另一修订可分别合并，再比较两份摘要。成功计数随库修订变化。

证据分层

1. 脚本核对 54602 个声明与 172 个实现模块，C# 14 包装库只引用框架参考包中的
   System.Runtime。Oracle.cs 由同一 SDK 编译，在独立 .NET 10.0.14 进程逐次调用。
   oracle/ 下保留代码、命令、输入 requests.tsv、结果 expected.tsv、包装 IL 与解析
   目标 calls.jsonl。signatures.json 按原始 case_id 和完整签名经转发图解析，关联
   调用点、元数据操作数、物理程序集、MVID 和 MethodDef。静态绑定不授予执行证据。
2. 两个独立宿主使用同一安装库，输入同一 Surface.dll、请求及原版 CoreLib、
   System.Runtime、System.Collections。仅这三个框架 DLL 进入执行目录。公开 C11
   客户端仅依赖安装头，C++ 观察器另用同源私有头回放，不向库提供基准答案。clients/
   含工具、依赖和二进制摘要、独立进程原始日志、每片计时与上下文序号。观察器
   必须与 C11 在请求、状态、成功值及分片内会话序号一致。计时受并发影响。
3. Surface/runs.json 保留逐请求基准、结果、拒绝快照及入口判定。rejections.json
   按状态、阶段、映像下标、实际 token、IL、诊断分组，rows 为从零起算的请求序号。
   behavior.csv 仅列选中声明。一次拒绝不代表该成员在其他输入或调用路径也会失败。
   有符号 i32 传递位模式，基础组的 Single/Double 比较浮点位，64 位结果对同一输入
   独立检查低高两半。只有所有输入和所有半部都成功相等时该声明才计为样本 MATCH。
4. Surface/events.csv 和 blobs 只记录可由唯一静态调用点及紧邻的真实解释器入口
   确认的目标 IL。必须匹配包装 token、IL、操作数、物理映像与方法、闭合身份、
   方法编号、入口标记、PC 和计数递增。服务、投影、间接帮助方法、未成功的轨迹
   均不充当该声明的直接方法体证据。declarations.csv 保持原有观察器口径，
   REVIEW_REQUIRED 表示存在直接入口，NOT_RUN 表示未取得此类入口，包含已拒绝项。
   summary.json 的 selected、unselected、behavior、mapped 和 direct_all_match
   分别回答选了多少、未选多少、逐声明结果、实际事件数以及全输入与来源都对上
   的声明数。原始日志含本机路径，归档时须区分内部复查资料和可分发摘要。
   这组研究不能代替全量行为验证、完整来源审计、产品发布门禁或其他目标平台复验。

确定性值类型实例样本

把上述 run.py 的 --extra 换成 --values，两个配置各取一个新目录。该组在构造
候选前排除基础、extra 和 numeric 声明。按程序集身份、类型、成员种类、名称及
完整签名选定 82 个公有声明。142 个包装各用输入 0 和 1。60 项返回值或选定观察
值为 64 位，分开观察高低两半。日历、时刻采用固定构造参数，涉及文件时间时
接收者显式为 UTC。Guid 字节数组只取一个字节，日期时间结果主要取 Ticks。
这些投影不证明其他字节、时区或全部对象状态。零元 ValueTuple 的行为与入参无关。

Nullable<T> 的五个直接成员已归入 extra，未再次计数。部分值类型覆盖方法在
C# 包装里用 constrained. 后的 Object 虚槽调用，该类调用不满足唯一直接声明
引用检查。本组不将它们或依赖中的间接调用计入目标方法实际进入数。

    python -B "$suite/values_replay.py" --release "$out/Release" --debug "$out/Debug" --previous "$prior/extra" --previous "$prior/numeric" --portable "$out/replay"
    python -B "$out/replay/values_replay.py"

--previous 可重复指定，仅按各目录 behavior.csv 的 case_id 查重，不能跨构建汇总
覆盖率。合并结果另用 combine.py 并提供同一库、配置与清单的样本。
--portable 创建全新独立目录。按原样复制生成的 Surface.dll、包装源、观察日志、
事件、重放脚本及摘要，保留输入记录中的原构建路径。目录可移动，重放不使用这些
绝对路径，不需要安装 SDK，不执行 DLL。只运行 Python 3.11+ 的重放命令可重复
验证配对结果、完整成员键、唯一直接目标、逐条轨迹与失败快照。独立目录未带
--previous 数据，重放不会重做外部查重。files.json 为本地一致性检查，不能替代
可信归档签名、原库执行或独立复验。

第三批核心 BCL 扩展样本（--core）

把上方 run.py 命令中的 --extra 替换成 --core，使用独立新目录和同一组安装前缀。
--core 按原始 case_id 严格排除 --extra（899）、--numeric（880）和 --values（82）
全部既有声明，无交叠。新批覆盖 41 个核心类型、1267 个公有声明、1454 个包装与
2848 次请求（其中 16 个 Int128/UInt128/Decimal 声明按四字 bits0..bits3 全位观察），
横跨 System.Threading（Interlocked、Volatile）、System.Memory
（BinaryPrimitives、MemoryExtensions）、System.Runtime（Span/ReadOnlySpan、
Memory/ReadOnlyMemory、MemoryMarshal、BitConverter、Buffer、Type、RuntimeHelpers、
非指针安全 Unsafe、TupleExtensions、TimeSpan、Guid、DateOnly、TimeOnly、
DateTimeOffset、Version、Index、ValueTuple、Math/MathF 余项、Ascii、Array、
ArraySegment、StringBuilder）、System.Collections（Comparer、EqualityComparer、
List、Queue、Stack）及定宽 System.Numerics（Vector2/3/4、Matrix3x2/4x4、
Quaternion、Plane）。明确排除时钟、本地时区、进程随机哈希、裸指针重载及硬件宽度
相关的 Vector<T>。

--core 编译包装库时除 System.Runtime.dll 外额外引用 System.Collections.dll、
System.Threading.dll、System.Memory.dll、System.Numerics.Vectors.dll，并在宿主与
观察器命令行追加三个转发门面（System.Threading.dll、System.Memory.dll、
System.Numerics.Vectors.dll），实际目标仍指向原版 CoreLib 与 System.Collections。
--extra、--numeric、--values 保持原三件套加载与日志格式不变。

    python -B "$suite/combine.py" $first $second --out $report_base
    python -B "$suite/combine.py" $first $second $third --out $report_all

双批基线仍单独保留 1779 个声明、5322 次调用；三批合并为 3046 个声明、8170 次调用，
如同时加入 --values 则为 3128 个声明，全部互不交叠。
