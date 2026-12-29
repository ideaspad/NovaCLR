# 第七批原版 BCL · 17 个混合声明的直接调用

2026-12-26，Windows x64，MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。基线为 3b234c8 加工作区变更。[上一批](bcl-scale.md)的 21 个混合声明在应用程序集和 CoreLib 内部使用了不同的执行路径。本批把其中 17 个声明的直接调用转到已能执行的原版方法体。

## 本批删除了什么

| 目标 | 直接签名数 | 原生转为原版的主组调用次数 |
| --- | ---: | ---: |
| System.Single 和 System.Double 的 IsNaN | 2 | 1,335 |
| BitConverter 的浮点与同宽无符号整数双向位转换 | 4 | 20 |
| Math、MathF、Single、Double 的常规浮点 Min、Max | 10 | 60 |
| Math.BigMul(UInt32, UInt32) 返回 UInt64 | 1 | 5 |
| 合计 | 17 | 1,420 |

[选择器](../../src/vm/typed/linked_scalar.cpp)校验外部静态方法的完整类型、名称、参数和结果投影。与普通框架调用相同，实际定义还需核对程序集身份和真实签名。[数值绑定](../../src/vm/typed/math_scalar.cpp)和[位转换表](../../src/vm/typed/bit_converter.cpp)撤销精确匹配。原操作号仍可能被其他签名占用。同号的 Int32BitsToSingle、Int64BitsToDouble 与 UInt32.BigMul 共 105 次原生调用，分别为 55、45、5 次，均原样保留。Half、NFloat、泛型和带 out 参数的宽乘法另行判断。

保留旧绑定的隔离优先版先跑通原版路径，随后才移除绑定。两个版本都使用同一 Priority.dll、同一 35,570 行输入、相同次序的 VB、System.Runtime 和 CoreLib。按同一宿主比较，两个版本的普通与审计标准输出、审计分派及托管事件逐字节相同。

## 执行台账

[逐声明变化](bcl-mixed/changes.csv)记录 17 项由混合变为仅原版，4 项从仅原生变为混合。正负零相等时 Math.Min 会进入 Single 或 Double 的 IsNegative，随后调用对应的有符号位转换。这四个公开方法由此得到新的原版嵌套证据。它们的直接原生入口依旧存在。

| 主组执行证据 | [第六批](bcl-scale/summary.json) | [第七批](bcl-mixed/summary.json) |
| --- | ---: | ---: |
| 仅原版 | 64 | 81 |
| 仅原生 | 19,993 | 19,989 |
| 两种均有 | 21 | 8 |
| 未知 | 34,524 | 34,524 |
| 合计 | 54,602 | 54,602 |

第七批含交集的原版数为 89，原生数为 19,997。17 项已在上一批出现过原版子帧，不能再给原版覆盖总数增加 17。静态映射另有 317 个未解析项。分组和处理位置见[按任务统计](bcl-mixed/by-task.csv)与[原生候选](bcl-mixed/handlers.txt)。13,211 个普通托管候选中，[10,880 个非泛型入口](bcl-mixed/candidate-instances.txt)可展开至 31,513 个唯一实例，另有 2,331 个入口尚缺实参。6,786 个边界项仍需按原版方法、运行时约定和真实执行路径复核。

- 主组 7,114 个入口中有 57 个涉及本批，分布在 40 个物理调用位置。2,912,342 行分派恰好改变 1,420 行。保留旧批 2,523 行托管记录的相对次序，新增 1,535 对进入与返回，以及 30 次 Unsafe.BitCast 服务，共 [5,623 行](bcl-mixed/priority-managed.tsv)。
- [调用帧汇总](bcl-mixed/linked.json)的带类型根方法正常返回 1,753 次，异常展开 12 次。所有层级合计 2,593 次正常返回、26 次异常展开、12 次原始抛出和 318 次服务。旧标量返回 55 次另列。
- [剩余 8 个混合声明](bcl-mixed/mixed-sites.csv)合计 11,074 次直接调用、250 次指定见证和 54 次嵌套进入，覆盖 328 个物理位置和 289 个入口。除本次新增的四项，还包含 Decimal 两个比较、带 out 的 Math.BigMul 和[只读索引器](bcl-mixed/item-sites.csv)。直接调用统计涉及的闭合类型、引用语义和已加载依赖仍须逐项核实。

## 专项

每个宿主单独计数。观测浮点原始位时，一个 Double 结果可由两行 Int32 观测组成。拒绝输入不计为成功支持。

| 组别 | 每台宿主行数 | 结果 |
| --- | ---: | --- |
| [Min/Max](../../tests/compat/bcl_audit/minmax_cases.py) | 2,980 | 740 行对齐参考，含原先经两层应用库被拒的 280 行。另 2,240 行缺件拒绝 |
| [IsNaN 与位转换](../../tests/compat/bcl_audit/float_cases.py) | 930 | 240 行原版，90 行保留的有符号转换对照，600 行缺件拒绝 |
| [BigMul](../../tests/compat/bcl_audit/bigmul_cases.py) | 510 | 250 行与参考一致，260 行缺件拒绝。旧版应用库转发的 20 行此前均拒绝 |
| [CopyTo](../../tests/compat/bcl_audit/copy_to_cases.py) | 45 | 参数、消息、索引和恢复对照共 30 行，另有 15 行未处理异常 |
| 合计 | 4,465 | 受控拒绝、未捕获异常与正常行为各按相应断言核对 |

[签名矩阵](../../tests/compat/bcl_audit/core_signature.cpp)在 599,760 个类型、名称、结果及一元或二元参数组合中只新增 17 个预期精确签名。实例调用、尾随字节和额外参数另测。运行时路由不依赖测试固定的 MethodDef 编号。

CopyTo 是一项独立的行为修复。[共享复制逻辑](../../src/vm/typed/bit_collections.inc)对 Queue、Stack 和 BitArray 的空目标数组复用现有带参数异常构造。此前 15 行丢失参数名 array 及相应消息。现核对 ParamName、Message、HResult、原始 IL 和恢复。该路径仍为原生分派。

## 依赖与首错

将 57 个主组入口单独取出时，正确加载 System.Runtime 和 CoreLib 后正序、反序均通过。移除任一件、全部缺件或重复加载任一件时，每组 285 行均在业务执行前返回状态 5，输出哨兵不变。95 行直接定位到本批调用，25 行先遇既有 Abs 依赖，其余 165 行由[宿主](../../src/host/invoke.cpp)保留较早的标量拒绝。后者不能作为确定缺少哪一个方法的直接证据。

独立常量组中的 13 个 Double 常量经 DoubleToUInt64Bits 观察。旧驱动未提供两个框架实现，移除绑定后有 65 行失败。[驱动](../../tests/compat/priority/literals/verify.py)现在校验 10.0.14 的两个实现文件并显式传给宿主。保留历史摘要，内联值不新增字段直接读取证据。

## 本次联合验证

保留绑定和删除后的隔离版本按[四项原始摘要](bcl-mixed/prefer-removed.sha256)对照。再次从合入后的源码新建 Release 目录，完整扫描与离线回放的五张表及事件汇总逐文件同源。验证 [2,912,342 条分派](bcl-mixed/delta.log.txt)时，17 个目标恢复到旧原生分派、误删三条共用操作及九种事件篡改均按预期拒绝。[历史批次](bcl-mixed/historical-replay.csv)从初次审计到本批共七份摘要、39 份关联文件都可回放，另有[七类错误输入](bcl-mixed/historical-refusals.log.txt)被拒绝。

[逐组核验](bcl-mixed/focused-runs.tsv)使用同一批普通和审计宿主，Windows x64 的 PE 栈保留为 1 MiB。共用的 102 组标准输出相同。另有 5 组只在普通宿主上运行。没有测量栈峰值。以下计数按每台宿主分别列出，状态定义见[错误码](../contracts/error-codes.md)。

| 专项 | 总行数 | 状态 0 | 状态 5 | 状态 6 | 状态 7 |
| --- | ---: | ---: | ---: | ---: | ---: |
| [第三阶段九组](bcl-phase3.md) | 1,410 | 1,366 | 0 | 8 | 36 |
| [Decimal](bcl-scale.md) | 3,430 | 2,289 | 1,135 | 6 | 0 |
| 第七批四组 | 4,465 | 1,350 | 3,100 | 15 | 0 |
| 额外服务约束 | 15 | 10 | 5 | 0 | 0 |
| 两台各自合计 | 9,320 | 5,015 | 4,240 | 29 | 36 |
| 普通宿主另测 | 2,740 | 0 | 2,740 | 0 | 0 |

状态 0 包括调用者捕获异常后返回和恢复读取。九组内含 [Math 的 910 行](bcl-phase3/math-summary.json)，其中 719 次正常返回，191 次异常捕获。普通宿主另测的缺件 2,730 行和等宽签名错配 10 行全部按预期拒绝。[专项日志](bcl-mixed/focused.log.txt)和[依赖拒绝分类](bcl-mixed/dependencies.json)按场景保留。原 VB 目标实测 15 次外部返回，错误映像、初始化与服务篡改回归通过。

### AOT 归属

[普通 AOT 套件](bcl-mixed/aot.log.txt)中 39 个单映像方法执行 11,439 行，另有 11 个 CoreLib 调用走解释器，执行 10,695 行。新增[直接编译实验](../../tests/compat/bcl_audit/core_aot.py)把锁定的 System.Private.CoreLib.dll 交给 NovaCLR 的 AOT 编译器，使用[内部桥](../../tests/compat/bcl_audit/core_aot.cpp)按进入的实际方法与后端计数。独立 .NET 进程提供[身份、签名、调用位置](bcl-mixed/core-aot-methods.txt)和期望值。

- [实测 357 行](bcl-mixed/core-aot-summary.tsv)中，八个原版入口的 116 例分别以全 AOT 和全解释执行，各 171 帧。另有 55 例让父帧解释、子帧 AOT，再反转两者，每个方向实测 55 次 AOT。八个[方法编号](bcl-mixed/core-aot-coverage.tsv)全在原有 89 个声明内，不扩计主组。
- [同值反例](bcl-mixed/core-aot-classification.tsv)区分了原版、原生、仅索引与缺轨迹。应用包装 IntPopCount 的五次 AOT 仅发生在包装调用者，仍调用原生整数服务。MathSign 包装跨映像调用原版 Math.Sign 的五例实际走解释，AOT 命中为零。
- [七项编译拒绝](bcl-mixed/core-aot-rejections.log.txt)包括四个不支持的入口及三个不支持的调用点。其中原版 Math.Abs(Int32) 编译到 IL_000C 时不支持抛出辅助方法签名。此处验证内部单映像 AOT，未验证对外 SDK 或跨映像编译执行。

### 交付面与预检

- [联合 Release](bcl-mixed/ctest-all.log.txt) 185/185，用时 931.58 秒。另从主仓运行[独立安装检查](bcl-mixed/installed.log.txt)，Debug 和 Release 各 29/29，每个配置四个外部 C11 用例通过。
- [本地开发包](../../tests/compat/typed_sdk/README.txt) dev.20261226.bcl3r7 独立安装与 ZIP 解压使用各自的库摘要。十项 ZIP 文件均核对清单、CRC 和字节。[两种安装来源](bcl-mixed/sdk-checksums.txt)各过 17 个语言入口、3 组扩展、4 组值消费者和 23 组实时差分。Stock 各过 16 个标量、11 项批调用与 5 项批拒绝。[外部消费者](bcl-mixed/sdk-clients.log.txt)每版核对 7,114 个入口、35,570 行，[公共接口错误与恢复](bcl-mixed/abi-errors.log.txt)每版 179 项断言。
- [发布预检](bcl-mixed/preflight-summary.json)返回 3。独立重建的 26 个文件逐字节相同。缺索引的公开声明 22,223 个、受保护声明 1,945 个。[常量复核](bcl-mixed/literal-links.json)保留 5,577 个内联常量和其中 46 个优先项。该组 27,885 行输入通过，新增直接字段加载证据为零。来源与阻塞详见[分组审计](bcl-blockers.md)。

### 中断和恢复

[实际中断](bcl-mixed/recovery.log.txt)在临时目录已写入部分 edges.csv 时只终止本次回放子进程，未发布新目录。错误补丁、引用包、其他目标、冲突摘要、托管来源和目标错换以及跨批拼表均提前拒绝。再次使用相同输出路径，先前报告、恢复报告及冻结摘要对应的七个文件逐一相同。此项未模拟断电或并发写入。另在[隔离副本](bcl-mixed/schema.log.txt)验证遗漏、改写或给早期批次误加事件摘要均会失败。

## 从仓库根复验

按[前批构建步骤](bcl-phase3.md)设置 MSVC x64、Ninja、Python 3.11+、SDK 10.0.403 与 10.0.14 的引用及运行时包。以下命令使用全新的构建目录。若已有同一版本的构建，使用尚不存在的结果目录。除单独的发布预检外，各命令预期退出 0。

```powershell
$b = Join-Path $env:TEMP ("nova-mixed-" + [guid]::NewGuid())
$p = "$b/tests/compat/priority"
$fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
$a = "tests/compat/bcl_audit"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON
cmake --build $b --parallel 4
cmake --build $b --parallel 4 --target bcl_audit_host bcl_core_signature bcl_decimal_mutations bcl_scale_mutations bcl_linked_span bcl_core_field_data bcl_limits bcl_scalar_limits bcl_linked_services bcl_linked_mutations
python -B "$a/mixed_roots.py" --hosts $p --runtime $fx --out "$b/mixed"
python -B "$a/value_cases.py" --hosts $p --runtime $fx --out "$b/values"
python -B "$a/phase3.py" --hosts $p --runtime $fx --out "$b/suite"
python -B "$a/test_mixed_returns.py"
python -B "$a/core_aot.py" --build $b --runtime $fx --out "$b/core-aot"
python -B "$a/verify.py" --hosts $p --runtime $fx --out "$b/audit"
python -B "$a/verify.py" --replay "$b/audit/capture" --ref "$b/audit/ref" --out "$b/replay"
python -B tools/compat/bcl_audit/mixed_counts.py --capture "$b/audit/capture" --ledger "$b/audit/report/ledger.csv" --out "$b/mixed-sites.csv" --items "$b/item-sites.csv"
ctest --test-dir $b --parallel 4 --output-on-failure --no-tests=error
```

[两批差异校验](../../tests/compat/bcl_audit/test_mixed_delta.py)需要第六批的原始 capture 和本批完整报告。恢复测试还需不同补丁、引用包及另一目标的目录，仅取摘要，不在 NovaCLR 中加载这些负控文件。以下命令中的 `$previous` 指第六批的审计输出目录，须含对应的 capture 子目录。若另用 `--ref` 传入清单目录，后续回放均使用同一目录。

```powershell
$d = "$env:ProgramFiles/dotnet"
$badPatch = "$d/shared/Microsoft.NETCore.App/10.0.10"
$refDlls = "$d/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$badTarget = "$d/packs/Microsoft.NETCore.App.Runtime.Mono.browser-wasm/10.0.14/runtimes/browser-wasm/native"
python -B "$a/test_mixed_delta.py" --previous "$previous/capture" --capture "$b/audit/capture" --report "$b/audit/report"
python -B "$a/test_replay_recovery.py" --capture "$b/audit/capture" --ref "$b/audit/ref" --runtime $fx --wrong-patch $badPatch --reference-pack $refDlls --wrong-target $badTarget --prior "$b/replay" --out "$b/recovery"
```

[统一专项入口](../../tests/compat/bcl_audit/mixed_roots.py)默认检查移除后的工作区。各分项的 --phase 只选择历史断言，不能切换 VM 路径。比较不同历史版本时分别传入对应的真实宿主。失败应先查看同目录的分组日志、调用者令牌和原始 IL，保留不一致的原始记录。

本批限 Windows x64。通用按引用传递、泛型约束、跨程序集 AOT、Wasm32 托管执行及性能仍需独立验证。未授予正式发布资格。
