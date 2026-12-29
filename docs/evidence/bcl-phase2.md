# 原版 BCL 第二阶段 · 标量方法选择与跨程序集调用

2026-12-26，Windows x64。按 [ADR-0008](../adr/0008-bcl-il.md)、[DESIGN-014](../design/014-bcl-execution.md) 和 [TEST-054](../development/acceptance.md) 复验。基准提交 3b234c8 加本次工作区，生产源码摘要见[安装复验](../../tests/compat/typed_sdk/README.txt)。使用 MSVC 14.44、C++17、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。微软运行时负责独立生成预期值。实际被测主体是 NovaCLR 静态库和本机 C ABI v1 宿主，外部托管方法由 NovaCLR 的受检 IR 解释器执行。本记录包含作者自检及同作者隔离复跑，未做独立接手。

## 改变了哪些路径

标量调用者和带类型调用者共用[方法选择器](../../src/vm/managed_calls.cpp)。宿主在同一上下文用 novaclr_load 提供 System.Runtime.dll、System.Private.CoreLib.dll 及业务依赖。程序集按完整身份唯一匹配，沿转发链定位公开顶层类型，按名称、公开静态标志和原始签名核验方法。程序集身份仅用于解析，制品来源和摘要由宿主核验。公开 ABI 不变，无隐式文件搜索。

| 原调用入口 | System.Private.CoreLib 中的目标 | MethodDef | 主组成功返回 |
| --- | --- | --- | ---: |
| Numeric23Cases.CompareInt32 | Int32.Sign(Int32) → Math.Sign(Int32) | 060016AB → 0600068C | 5 + 5 |
| 同上 | Int32.Min(Int32, Int32) → Math.Min(Int32, Int32) | 060016A9 → 06000675 | 5 + 5 |
| 同上 | Int32.Max(Int32, Int32) → Math.Max(Int32, Int32) | 060016A7 → 06000667 | 5 + 5 |
| ArrayCases.Shape | Array.get_MaxLength() | 060002EC | 5 |
| Convert17Cases.ToInt32 | Convert.ToInt32(Int32) | 06000F76 | 5 |

[逐声明变化](bcl-phase2/changes.csv)列出上述八个目标及旧处理器。[原版返回记录](bcl-phase2/priority-managed.tsv)另含[第一阶段](bcl-phase1.md)的三个 VB 目标各 5 次。主组共 40 次直接返回、15 次内层返回。Math 的三个直接调用另由独立样例核对。审计在成功返回后记录源和目标映像 SHA256、方法 Token、原始调用位置和操作数。按[事件契约](../contracts/DATABASE.md)与原始调用成对核对，内层返回还要对上调用者的方法体与随后返回的父帧。静态可达和输出一致都不能单独计为原版命中。

- [整数绑定](../../src/ir/intrinsic.h)撤销六个重载，[共享实现](../../src/bcl/net10/integer.h)删除三个操作，编号 2、3、4 留空。[带类型重载](../../src/vm/typed/math_scalar.cpp)不能重新接管这些调用。原有 28 个整数差分入口继续保留。
- [数组绑定](../../src/vm/typed/array_bind.cpp)撤销 MaxLength 常量返回。[转换绑定](../../src/vm/typed/convert_value.cpp)只撤销参数和返回均为 Int32 的 ToInt32。其他数值宽度和转换共享代码继续使用。
- [布局查询](../../src/bcl/net10/layout_queries.h)对精确的 CoreLib 身份、类型及签名保留 VM 服务。初次采集发现目标包中的指针尺寸与字符串偏移可编码成常量。把这类常量用于其他目标会绕过 VM 布局。保留服务后，主组 90,922 条外部调用点记录及常规轨迹与前批逐字节相同。
- 约束泛型 INumber&lt;int&gt; 的分派仍使用既有通用整数比较，不计入本批直接调用。Math.Abs、Clamp、CopySign 等有抛出路径的重载保留原处理器。未迁移操作只有在执行前确定不属于可接管的受检图时才允许查旧绑定。提供了冲突身份、无目标的转发或错误签名时拒绝。删掉绑定的八个签名缺少依赖时返回状态 5。

## 选择、执行和拒绝证据

同一份 Client.dll、Middle.dll、Tail.dll 及同一份[参照输入](bcl-phase2/cases.tsv)用于三次对照。每个入口覆盖 0、1、−1、Int32.MinValue、Int32.MaxValue。各批次的宿主和输入见[摘要](bcl-phase2/inputs.sha256)。其中 evidence 指向本页的配套目录，report 和 capture 指向审计输出目录。comparison 记录同一组调用者及三份中间宿主，hosts 记录最终构建，runtime 和 sdk 分别对应运行时包与两个安装来源。

| 时点 | 直接入口 16 个 | 链式入口 2 个 | 可观察到的执行 |
| --- | --- | --- | --- |
| 选择器接入前 | 80 行通过 | [10 行状态 5](bcl-phase2/rejected.log.txt) | [旧带类型轨迹](bcl-phase2/legacy.tsv)有 50 次原生分派，旧标量内建无该事件 |
| 启用原版优先，旧绑定仍在 | 80 行通过 | 10 行通过 | [分派](bcl-phase2/with-bindings.tsv)和[返回](bcl-phase2/with-bindings-managed.tsv)已进入原版 |
| 删除旧绑定 | 80 行通过 | 10 行通过 | [分派](bcl-phase2/after.tsv)、[返回](bcl-phase2/managed.tsv)与上一行逐字节一致，普通宿主与审计宿主输出一致 |

[实际对照](bcl-phase2/comparisons.log.txt)核对 45 对带类型调用及返回和全部 150 次托管返回。后者含业务程序集，不能与主组的 55 次相加作为覆盖率。五层调用为 Client.Entry → Middle 的 Second.Calc.Map → Tail 的 Third.Calc.Map → Int32.Sign → Math.Sign。两个 Map 都是 06000001，按映像准确区分。独立重编调用者时按新映像重新核验。历史中间构建的宿主没有作为可执行文件归档。

[预算测试](../../tests/compat/bcl_audit/scalar_limits.cpp)的[执行结果](bcl-phase2/limits.log.txt)验证深度 5、标量 23 步、带类型 30 步的精确边界。各减一触发状态 7。递归依赖按定义去重。批量第二行失败时结果缓冲全部保持原值，诊断含 row=1 和 Tail.dll 内失败方法。补载及重复加载会使旧程序失效。已发生的静态写入保留，失败不重放。普通和带类型调用者都验证了缺件、重复、错版本、私有方法、错签名、内部显式类型初始化和模块初始化拒绝。另核对仍有旧绑定的 Abs，已装载转发器却缺少 CoreLib 时禁止回退。

[选择器](../../src/vm/managed_calls.cpp)仅接入普通静态 Int32 方法，0 至 32 个 Int32 参数，单个外部方法 IL 至多 4,096 字节，单个外部图至多 128 个函数。[带类型计划](../../src/vm/typed/plan.cpp)另限 128 个外部入口及累计 1 MiB 外部 IL。可达方法先验证再执行，不混入原生算法或字段访问。显式初始化、跨解释器异常、实例调用、泛型实例化尚未接入。无需访问静态字段的 BeforeFieldInit 类型允许延后初始化。

## 审计与复验

| 54,602 个公开及受保护声明 | [第一阶段](bcl-phase1/summary.json) | [第二阶段](bcl-phase2/summary.json) |
| --- | ---: | ---: |
| 原版命中 | 3 | 11 |
| 原生分派命中 | 20,070 | 20,065 |
| 执行来源未知 | 34,529 | 34,526 |
| 原版与原生均命中 | 0 | 0 |
| 原生分派中的普通托管候选 | 13,264 | 13,260 |
| 原生分派中的边界复核项 | 6,806 | 6,805 |

五个声明从原生分派转为原版。Array.MaxLength 此前在边界复核项中，其余四个在普通托管候选中。三个 Math 方法从未知转为原版。静态映射 54,285 个，另有 317 个未解析。172 个实现程序集分别通过装载。13,260 个普通候选中有 842 个没有显式调用点。按[实例复验](bcl-phase2/candidate-instances.txt)展开 10,929 个非泛型根，共 31,560 个唯一静态实例。2,331 个泛型候选仍需真实实参。按[分派位置](bcl-phase2/handlers.txt)继续复核，不从可达数推断缺失绑定或删除数量。

[Release 完整回归](bcl-phase2/ctest-all.log.txt)通过本配置的全部 181 项，含[先行专项](bcl-phase2/ctest.log.txt)的 19 项。主组在原有 7,114 个入口、35,570 组输入上与参照一致。单独的验证器复查 7,120 个入口，拒绝 166 类内建变异、5 个句柄替换和 2 个同参数数量的外部目标替换。单独的[整数回放](bcl-phase2/numeric.txt)覆盖 78,336 行，含原版 Int32 → Math 13,824 行和仍走原生操作的 64,512 行。[28 个包装方法](bcl-phase2/intrinsics.log.txt)另测 1,792 行、97 个预期异常及两份伪造引用。独立安装和本地 ZIP 解压副本分别通过 17 个 C# 14 入口、3 组扩展、4 组值消费者和 23 组实时差分。另用两套头库分别编译[独立 C11 宿主](bcl-phase2/sdk-clients.log.txt)，各自的 35,570 行结果与审计宿主输出完全一致。MSVC Debug 的浮点估算模板改为互斥编译分支，带类型执行器仅在 MSVC Debug 使用 /bigobj。两种配置的基础安装各通过 29 项测试和四个外部 C 消费者。

从 MSVC x64 Developer PowerShell 在仓库根执行，逐条要求退出 0。新目录中重建参照后，使用 --replay 回放同一批原始证据。回放本身不执行 VM。

```powershell
$b = Join-Path $env:TEMP ("nova-phase2-" + [guid]::NewGuid())
$p = "$b/tests/compat/priority"
$fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
python -B tests/compat/il/verify.py --patch 10.0.14
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build $b --parallel 5
cmake --build $b --parallel 4 --target bcl_audit_host bcl_limits bcl_scalar_limits
python -B tests/compat/bcl_audit/scalar_cases.py --hosts $p --runtime $fx --out "$b/scalar"
python -B tests/compat/bcl_audit/verify.py --hosts $p --out "$b/fresh"
python -B tests/compat/bcl_audit/verify.py --replay "$b/fresh/capture" --ref "$b/fresh/ref" --out "$b/replay"
python -B tests/compat/bcl_audit/migration.py --hosts $p --priority "$b/fresh/capture/priority" --out "$b/vb"
python -B tests/compat/bcl_audit/external_cases.py --host "$p/priority_plain.exe" --out "$b/external"
& "$p/bcl_limits.exe" "$b/external/caller/bin/Release/net10.0/App.dll" "$b/external/valid/bin/Release/net10.0/Numbers.dll"
python -B tests/compat/bcl_audit/effects.py --hosts $p --out "$b/effects"
dotnet exec --fx-version 10.0.14 "$b/fresh/capture/artifacts/bin/Scan/release/Scan.dll" $fx "$b/instances.jsonl" --instances
python -B tests/compat/bcl_audit/verify_instances.py "$b/fresh/capture/scan.jsonl" "$b/instances.jsonl" "$b/fresh/report/migration.csv"
python -B tools/compat/coverage/replay.py --build $b --out "$b/coverage"
ctest --test-dir $b --parallel 3 --output-on-failure --no-tests=error
```

本次复用经锁定的 reference 和 protected 输入，分步采集后在另一构建目录用 --hosts 重采。对照[负例记录](bcl-phase2/negative.log.txt)，错误目标、改写内层返回或缺整份返回文件均拒绝，前一批五张表保持原样。历史两批继续按各自摘要回放。[三批回放记录](bcl-phase2/frozen.log.txt)列出各自的摘要和实例检查。[发布预检](bcl-phase2/preflight-summary.json)的预期退出码为 3，详细命令见[预检说明](../../tools/compat/coverage/README.txt)。公开和受保护声明仍有 24,168 个缺直接托管用例索引。TASK-054 继续 ACTIVE。未验证 AOT、Wasm32、性能及完整兼容发布。
