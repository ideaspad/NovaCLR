# 原版 BCL 第三阶段增量 · Decimal.Clamp 与 Math.Clamp(decimal)

2026-12-26，Windows x64，MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，基线 3b234c8 加工作区变更。上批[按值调用](bcl-values.md)已覆盖三个绝对值与复制符号入口。本批增加两个范围限制入口，撤销共享的手写比较分支及签名匹配。历史分派编号 0x2B 留空。两次增量合计五个直接静态重载，连同[基础标量](bcl-phase3.md)共 53 个，按声明签名去重。

## 从调用者到原版方法体

调用方显式装载 System.Runtime 和 System.Private.CoreLib，跨应用 DLL 测试另装载独立依赖。由 NovaCLR 自行解析、验证和解释 IL。.NET 进程负责独立预期、原始方法体与元数据核对。

1. Decimal.Clamp 转调 Math.Clamp。上界小于下界时，Math.Clamp 进入闭合的 Math.ThrowMinMaxException&lt;Decimal&gt;，在 IL_001B 抛出 ArgumentException。其余情况由原方法逐次比较并返回值、下限或上限。数值相等时保留原始编码。
2. 比较运算符将两个值的只读引用传入 DecCalc。符号、零和缩放差的判断仍在原版 VarDecCmp 和 VarDecCmpSub 中。实例 getter 与受检的嵌套类型访问读取十进制字段。独立数据槽和显式引用活性检查见[执行设计](../design/014-bcl-execution.md)。
3. 缩放差需要查表时，由 RuntimeHelpers.CreateSpan&lt;uint&gt; 读取实际静态数据。当前实现包的 FieldRVA 载体为 40 字节。ReadOnlySpan&lt;uint&gt;.get_Item 通过闭合声明的 MemberRef 选中，索引和分支由其实际方法体检查。Unsafe.Add&lt;uint&gt; 在当前只读存储内计算元素位置。
4. 解释器不提供 BMI2 硬件实现。核对单入口能力分支后执行 Math.BigMul 的原版软件路径。低位经 out UInt64 写回仍存活的祖先局部槽。禁止把临时槽引用返回给已退出的调用者。
5. [验证器](../../src/vm/typed/verify.cpp)和[执行器](../../src/vm/typed/linked_execute.inc)对接收者、参数类型、权限、帧寿命和原始方法位置分别检查。应用库与框架同名时仍按完整身份选择。两处初版误拒已加入[同名应用库回归](../../tests/compat/bcl_audit/scalar_identity.py)，覆盖两个未签名版本同时加载、正逆顺序和带泛型名称后缀的普通类型。

[元数据对照](../../tools/compat/bcl_audit/scale_meta.py)给出该补丁的静态闭包。能力分支内有一条不会在本后端执行的硬件调用。其余 33 处调用对应 17 个 IL 方法与 7 个服务定义。服务为静态数据视图、只读元素地址、BMI2 能力查询、两种资源操作、ArgumentException(string) 和 IndexOutOfRangeException() 构造。正常及反序样本命中六种服务。合法缩放输入没有触发索引越界，该构造器仅有静态校验和内部检查。服务与计划内方法的检查分别记录，不能把静态闭包大小当作动态覆盖。

## 逐项验收

| 组别 | 每台宿主输入数 | 断言 |
| --- | ---: | --- |
| 符号 | 420 | 直调和跨库的四字结果，缺一项依赖后不得回到原生处理器 |
| 类型身份 | 55 | 20 行成功含恢复，35 行错误身份或不支持签名受控拒绝 |
| 同名应用库 | 100 | 真实框架与两个用户 DLL 共存，核对 240 条进入和退出事件 |
| Clamp 基本调用 | 800 | 200 行原版直接调用，另三组各 200 行缺件拒绝 |
| 跨 DLL 异常 | 570 | 直调、跨库、控制组、缺件、catch、finally、重抛、未处理、恢复及输出哨兵 |
| 缩放、消息和对照 | 1,485 | 1,160 行原始位、320 行反序、5 行独立 Int32 对照 |

每台宿主共 3,430 次输入，包含有意构造的拒绝和外逸异常。多行可以是同一输入的不同观测字或字符。所有数量均按同一台宿主计算，普通与审计宿主不能相加。

- 旧版缩放与符号的 1,160 行原始位一致，反序组出现 172 行字符和 20 行长度不一致。HResult 和 ParamName 匹配。新版本逐个核对消息的 UTF-16 字符与长度、异常来源和调用者的副作用，以上 192 行差异清零。
- [逐输入核验](../../tests/compat/bcl_audit/scale_proof.py)从[独立 PE 读取器](../../tests/compat/bcl_audit/DecimalSites.cs)取得调用点，按输入的符号、缩放与幅值推算经过的调用，和实际轨迹逐帧对照。缩放与反序两组实测 VarDecCmp 3,568 次，VarDecCmpSub 1,280 次，取幂表和索引器各 736 次，软件乘法回退 1,760 次，反序辅助方法 320 次真实抛出。未把相同调用序列中的纯算术分支算成已取证。
- [跨库异常](../../tests/compat/bcl_audit/decimal_exceptions.py)中 180 行经外部 DLL 的观测包含 170 次根方法调用、4 次预期状态 6 和副作用读取。旧版的 170 次直接被拒绝。未处理的异常须保留根调用位置和原版抛出位置。
- [值类型变异](../../tests/compat/bcl_audit/decimal_mutations.cpp)和[缩放图变异](../../tests/compat/bcl_audit/scale_mutations.cpp)分别核对 68 和 284 处错误。受检计划必须在执行前报告原始方法及 IL 位置。[跨程序集反例](../../tests/compat/bcl_audit/test_exception_mutations.py)在旧实现、保留绑定和移除后三个阶段分别拒绝 9、15、15 项，覆盖错误的静态字段、重抛位置、比较分支和伪造服务。另有 23 项[真实事件变异](../../tests/compat/bcl_audit/test_scale_mutations.py)，覆盖错误的服务替换、丢失软件分支、泛型实参、抛出位置和跨输入调换。

## 主组与剩余能力

主组使用固定 7,114 个入口和 35,570 行输入。首先保留旧绑定确认原版优先，再移除两个入口和共享处理器。两次的审计分派、托管轨迹、普通和审计宿主标准输出各自逐字节相同。相较上一批，2,912,342 行分派中恰好 10 行切换来源，两个重载各五次。原有 2,041 条托管记录保留原顺序，共增加 235 次正常帧返回和 12 次服务调用。此组没有反序 Decimal 输入，异常统计另见专项。

[逐声明变化](bcl-scale/changes.csv)含两个退出原生分派的声明和五个新增混合声明。混合项为两个 Decimal 比较运算符、两个 Math.BigMul 重载及只读跨度索引器。它们在部分原有入口仍走原生，不能据嵌套执行证据一并移除。

[21 个混合声明](bcl-scale/mixed-sites.csv)在主组中共发生 5,843 次直接原生调用，涉及 234 个物理位置和 173 个测试入口，台账选中的直接见证只占 105 次。另有 328 次嵌套进入原版方法。物理位置按调用方法令牌和 IL 偏移去重，不能把不同入口重复经过的同一位置多算。

[只读索引器](bcl-scale/item-sites.csv)在 10 种直接闭合类型上执行 4,408 次。UInt32 的 4 次仅在 CoreLib 内经 VarDecCmpSub 的 IL_0060 进入。直接调用的 MemberRef 取自 Priority.dll，内部调用取自 CoreLib。两处同名方法可以落在不同的运行路径上。

[汇总](bcl-scale/summary.json)中的 54,602 个声明可拆为 64 个仅原版、19,993 个仅原生、21 个混合和 34,524 个未知。含交集的原版总数为 85，原生为 20,014。另有 317 个声明的实现映射未解析。按任务见[分组表](bcl-scale/by-task.csv)，执行事件见[帧汇总](bcl-scale/linked.json)与[调用片段](bcl-scale/priority-managed.tsv)。[原生候选](bcl-scale/handlers.txt)中 13,214 个需复核托管方法体，6,800 个需核查运行时边界。前者已有 [10,883 个非泛型根、31,513 个唯一静态实例](bcl-scale/candidate-instances.txt)，另有 2,331 个泛型根需真实实参。未据此判定全部可删除。

[静态筛选与四个调用方](bcl-candidates.md)另列真实首错及隔离去除绑定的对照。静态表和实际执行轨迹必须分开统计。

## Windows x64 复验记录

- [普通与审计宿主的专项](bcl-scale/focused.log.txt)按调用点逐项检查。[缩放路径](bcl-scale/scale-proof.json)对应 [1,160 行位结果](bcl-scale/scale-bits.tsv)、[逐边证据](bcl-scale/scale-checked-edges.tsv)和[异常](bcl-scale/scale-exceptions.tsv)。[旧版差异](bcl-scale/before-mismatches.tsv)与[新版空差异表](bcl-scale/scale-mismatches.tsv)使用各自的真实输出。三次 Release 采集分别复核输入清单的每个文件，再对目录前缀做归一化，结果相同。Debug 另在默认栈执行双宿主各 3,430 行。
- 移除前后[63 组文件](bcl-scale/prefer-removed.sha256)逐字节相同。[控制组](bcl-scale/controls.log.txt)覆盖三阶段共 39 次异常事件拒绝、24 次分派顺序拒绝，另有[62 项路径反例](bcl-scale/negative.log.txt)。[六批冻结复验](bcl-scale/frozen.log.txt)使用各自的输入和静态图。
- [Release 全量](bcl-scale/ctest-all.log.txt)通过 185/185。[独立安装](bcl-scale/installed.log.txt)在 Debug、Release 各通过 29 项 CTest 和四个外部 C11 消费者。[AOT 回归](bcl-scale/aot.log.txt)覆盖 39 个编译方法与 11 个 CoreLib 解释方法。没有据此认定 Decimal 或一般跨程序集 AOT 已通过。
- 本地开发版 dev.20261226.bcl3r6 的普通安装和解压副本各通过 17 个 C# 14 入口、3 组扩展、4 组值消费者及 23 组实时差分。[两份外部消费者](bcl-scale/sdk-clients.log.txt)各运行 35,570 行主组输入。[异常 ABI](bcl-scale/abi-errors.log.txt)各有 179 项检查。相应 [SDK 摘要](bcl-scale/sdk-checksums.txt)、[十组差分](bcl-scale/replay.csv)和[输入清单](bcl-scale/inputs.sha256)限定本次版本。运行命令见 [SDK 复验](../../tests/compat/typed_sdk/README.txt)。
- [发布预检](bcl-scale/preflight-summary.json)退出 3。24,168 个声明缺直接索引，其中 5,577 个已另证编译内联常量，18,591 个为其他缺项。未发布或签署本地开发包。

## 从仓库根复验

按[基础标量复验](bcl-phase3.md)准备 MSVC x64 开发环境、实施包和 CMake 配置，沿用其 `$b`、`$p`、`$a`、`$fx`。若已运行该页主组，不重复使用同一个输出目录。所有命令应退出 0。普通运行不得启用隐藏回退，脚本失败时检查首个对应的 .log。

```powershell
cmake --build $b --parallel 3 --target priority_plain bcl_audit_host compat_priority priority_verify bcl_decimal_mutations bcl_scale_mutations bcl_linked_span bcl_core_signature bcl_core_field_data
python -B "$a/value_cases.py" --hosts $p --runtime $fx --out "$b/values"
ctest --test-dir $b --parallel 3 --output-on-failure --no-tests=error
python -B tests/host/verify_install.py --toolchain msvc
python -B "$a/verify.py" --hosts $p --runtime $fx --out "$b/scale-audit"
python -B "$a/verify.py" --replay "$b/scale-audit/capture" --ref "$b/scale-audit/ref" --out "$b/scale-replay"
python -B tools/compat/bcl_audit/by_task.py "$b/scale-audit/report/ledger.csv" --output "$b/scale-tasks.csv"
python -B tools/compat/bcl_audit/mixed_counts.py --capture "$b/scale-audit/capture" --ledger "$b/scale-audit/report/ledger.csv" --out "$b/mixed-sites.csv" --items "$b/item-sites.csv"
```

[混合路径复算](../../tools/compat/bcl_audit/mixed_counts.py)校验当前采集目录和对应台账。可加 `--reader` 和通过 [Calls.cs](../../tools/compat/coverage/Calls.cs) 构建的 Surface.dll 独立复核索引器的所有调用点。若改用前两批归档，省略 `--items` 和 `--reader` 并使用各批对应的采集目录与台账。

[统一入口](../../tests/compat/bcl_audit/value_cases.py)固定使用撤销后的断言。单独运行 decimal_scale.py 要带 --strict，默认模式仅采集差异。历史对照用旧版宿主分别运行 --phase baseline 和 --phase prefer，禁止把两个测试参数解释成 VM 的执行开关。

适用范围为本批 Windows x64 解释器。外部任意结构体与 byref、用户自定义十进制操作、任意静态初始化、约束泛型的所有分派以及其他平台和后端仍需分别验收。TASK-054 保持 ACTIVE。
