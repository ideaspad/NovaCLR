# BCL 迁移候选与实际阻塞

2026-12-26，TASK-054。使用 Windows x64、MSVC 19.44、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。[第八批审计](bcl-signed.md)记录全量执行来源。静态筛选使用第八批，四组最初的双宿主记录来自[第六批](bcl-scale.md)，[后续复验和阻塞顺序](bcl-blockers.md)分批注明。所有动态次数均按一台宿主计。测试用的系统 .NET 进程提供期望输出、签名和方法体。NovaCLR 的执行结果来自单独的 C11 程序。

## 哪些依赖值得优先复现

[静态分析](../../tools/compat/bcl_audit/potential.py)从 13,209 个带托管方法体且有原生分派的声明中选出 10,878 个非泛型入口。2,331 个入口尚缺具体的类型或方法实参。已确定的 122,873 个直接调用位置连到 31,513 个闭合实例。还有 30,749 个位置因虚分派、取址、未知实参等原因未展开。

按模块、MVID、MethodDef、类型实参和方法实参区分实例。全部边界和带 Intrinsic 标记的实例共有 4,130 个，去重后涉及 7,750 个入口。一个声明可能沿多条路径遇到同一实例，汇总只计一次。7,573 个入口既遇到标记也有未展开位置，2,440 个两者皆无。后者仍需验证指令、签名、对象布局、异常和真实行为。

| CoreLib 依赖 | MethodDef | 直接调用的入口 | 路径上首次出现标记的入口 | 全部静态可达入口 |
| --- | --- | ---: | ---: | ---: |
| ArgumentNullException.ThrowIfNull(Object, String) | 06000C99 | 716 | 6,737 | 7,507 |
| MemoryExtensions.AsSpan(String) | 0600194D | 215 | 6,403 | 7,507 |
| Type.GetTypeFromHandle | 06000A81 | 117 | 6,439 | 7,535 |
| String.FastAllocateString | 06000965 | 0 | 6,408 | 7,515 |
| RuntimeHelpers.RunClassConstructor | 060080FC | 1 | 6,398 | 7,507 |
| Buffer.MemmoveInternal | 0600035F | 0 | 0 | 7,507 |

“首次出现”要求至少有一条静态路径在该目标前没有其他标记。MemmoveInternal 的调用路径先经过带 Intrinsic 标记的 SpanHelpers.Memmove。把 7,507 当作这个 QCall 的实测阻塞数会误导排期。详见[32 个候选](bcl-signed/potential-shortlist.csv)、[八张表的输入与摘要](bcl-signed/potential-manifest.json)和[数据契约](../contracts/DATABASE.md)。表内 measured_failure 保留 UNMEASURED，以下专项不回填成整张静态表的动态结论。

## 四个实际调用

### `List<int>.Add(int)` 扩容

[调用方](../../tests/compat/bcl_audit/list_add.py)先在容量 1 的列表中用 Insert 填满唯一位置，再调用一次 Add。Resize 应观察到 Count 和 Capacity 均为 2，Before 与 After 分别读取原项和新项。对照使用已有容量和原版 Math.Abs。

[前后对照](bcl-scale/list-add.log.txt)每台宿主基线 25 行通过。只在隔离对象文件中移除 List 表的一项后，15 行返回状态 5，10 个对照继续通过。Resize 在方法 06000002 的 IL_0012 遇到 callvirt，目标为 CoreLib 0600A450，报告 unsupported constructed receiver。拒绝时没有执行该入口，输出保留哨兵。恢复原宿主后 25 行再次通过，输出和两类轨迹与基线相同。

因此当前不能删除这条绑定。TASK-039 与 025、027、028、029 应先对闭合 List<Int32> 的接收者、类型实参、实例调用和字段取址建立跨程序集语义，再验证扩容、内容复制与恢复。该拒绝发生在尝试删除后的调用方，不能说旧版 Add 已进入原版方法并在扩容内部失败。

### `Enumerable.Sum(IEnumerable<int>)` 接收数组

[差分脚本](../../tests/compat/bcl_audit/sum_cases.py)分别启动常规 .NET 10、关闭硬件内建的 .NET 10 和两个 NovaCLR 宿主，核对方法结果和向量能力。System.Linq 0600010D 接收闭合接口实例，当前外部静态签名不接受该 GENERICINST 投影。显式载入 System.Linq 及依赖后，60 次仍全部是 LinqArray/00000006，原版 Sum 帧为零。

[对照结果](bcl-scale/sum.json)中 NovaCLR 与软件参照均报告未启用加速、每向量 4 个 Int32。60 行求和全部一致。本机默认 .NET 启用加速、每向量 8 个 Int32，51 行一致，另 9 行在求和顺序影响溢出的情况下不同。[逐行结果](bcl-scale/sum.tsv)另列 10 行能力探测。最小复现之一是长度 32 的数组，元素 0、1、9 分别为 Int32.MaxValue、1、−1，其他为零。默认 .NET 返回最大值，软件参照及 NovaCLR 均捕获溢出。

[软件 ISA 契约](../design/013-compatibility.md)要求同条件比较。脚本默认严格比较两种参照，本机预期退出 1。显式传入 `--gate portable` 后以软件参照验收，仍输出全部默认差异。TASK-040 与 025、031、034 需按调用方逐步打通接口签名、数组或跨度投影、受约束算术与受检溢出。不同机器上的硬件路径须重新测量。

### Object.GetType()

[历史捕获](bcl-scale/gettype-replay.json)在 24 个调用方法的 46 个位置实测 228 次原生分派。其中 call 25 次，callvirt 203 次。实现 060006EB 有 18 字节 IL，并带 Intrinsic。IL_0001 进入 RuntimeHelpers.GetMethodTable，目标 0600811B 的 IL 为自调用占位。运行时必须提供动态类型身份。单凭外层有方法体不能删除底层能力。

[实时探针](../../tests/compat/bcl_audit/gettype_cases.py)分别在显式载入框架和只加载调用方的上下文中核对派生实例、装箱、数组和 null。[每种模式](bcl-scale/gettype.json)的 105 行中，75 行匹配，30 行在接收者类型或类型句柄处受控拒绝。另有 5 行是 System.Type.GetType 的独立拒绝对照。TASK-025、027、036 应先完成数组与对象类型的统一投影，保留 null 异常和真实派生身份。不能全局放宽 Object 赋值规则。

### ArgumentNullException.ThrowIfNull(Object, String)

[基线探针](../../tests/compat/bcl_audit/argument_null.py)分别在有、无框架时跑 40 行直调输入，两组各有 50 次原生分派，保留 void* 重载作对照。[跨库组](bcl-scale/throw-if-null.tsv)中 15 行按原始位置分别报告未绑定方法、外部字面量不支持和嵌套调用不支持。另有 5 行外逸检查，其中 2 行状态 6，输出未覆盖。

原版对象重载 06000C99 在 IL_0004 调用 06000C9D，后者在 IL_0001 构造 06000C95，再于 IL_0006 抛出。ArgumentNullException 的单字符串参数表示参数名。TASK-025、030 应支持 void、Object 和 String 的受检跨库签名，验证参数名、默认消息、HResult、异常展开和指针重载隔离。原生 Queue.CopyTo 的调用不能证明实际执行过内部 ThrowIfNull。

## 从仓库根复验

在 x64 MSVC 开发环境中按[第八批验收](bcl-signed.md)准备同一批次的 Release Ninja 构建 `$b`、框架 `$fx`、宿主 `$p` 和测试目录 `$a`。以下命令针对第八批对应的源码与捕获。历史静态复核须提供相符的 scan、ledger 和 migration 文件。使用尚不存在的输出路径，拒绝报告覆盖。重跑已生成的静态表只需执行 verify_potential.py。

```powershell
$r = "$b/audit"
dotnet exec --fx-version 10.0.14 "$r/capture/artifacts/bin/Scan/release/Scan.dll" $fx "$b/instances.jsonl" --instances
python -B "$a/verify_instances.py" "$r/capture/scan.jsonl" "$b/instances.jsonl" "$r/report/migration.csv"
python -B "$a/test_potential.py"
python -B tools/compat/bcl_audit/potential.py --scan "$r/capture/scan.jsonl" --shapes "$b/instances.jsonl" --report "$r/report" --out "$b/potential"
python -B "$a/verify_potential.py" "$b/potential" --sheet "$b/shortlist.csv"
python -B "$a/list_add.py" --build $b --runtime $fx --out "$b/list"
python -B "$a/sum_cases.py" --hosts $p --runtime $fx --gate portable --out "$b/sum"
python -B "$a/gettype_cases.py" --hosts $p --runtime $fx --capture "$r/capture" --out "$b/gettype"
python -B "$a/argument_null.py" --hosts $p --runtime $fx --out "$b/argument-null"
```

以上命令预期退出 0。基线脚本要求匹配既有拒绝和恢复，成功仅表明复现指定状态。修改相应执行能力后要另立新的验收结果。尚未逐一执行全部动态目标，实测受阻声明的全量并集未知。跨后端与其他平台需要各自的执行记录。
