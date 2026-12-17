# Benchmark 操作手册

[性能规程](benchmarks.md) · [负载清单](benchmark-cases.md) · [证据契约](../contracts/benchmark.md) · [首次实测](../evidence/benchmark-20261217/report.md) · [设计](../design/011-benchmark.md)

**现在能回答的问题**　微软 .NET 10 在固定配置下完成五组确定性计算需要多长时间，两次相同构建的采样有没有明显漂移。本阶段只有微软参考执行器。NovaCLR、LeanCLR、Web 和 Android 在各自适配验收完成前保持 NOT_RUN。

## 1. 执行路径

从根目录运行 PowerShell，使用 Python 3.11、[现有开发依赖](requirements.txt)和 .NET 10 SDK。无需安装 BenchmarkDotNet。复核归档与执行单元测试无需 .NET SDK。

```powershell
$sample = 'docs/evidence/benchmark-20261217'
python scripts/benchmark.py verify "$sample/reference-a.json"
python scripts/benchmark.py compare "$sample/reference-a.json" "$sample/reference-b.json"
python -B tests/test_benchmark.py
```

本机采样时先关闭无关高负载任务，记录供电、温度、后台程序、CPU、OS 与实际限制。`--host` 使用稳定匿名标签，机器或功耗策略变化就改名，不写主机名或用户信息。输出不覆盖已存在文件。通过 UUID 为本次实验分配独立目录。

```powershell
$out = Join-Path $env:TEMP ("novaclr-bench-" + [guid]::NewGuid().ToString('N'))
$machine = 'lab01-ac-default'
python scripts/benchmark.py smoke --host $machine --out "$out/smoke.json"
python scripts/benchmark.py reference --host $machine --out "$out/a.json"
python scripts/benchmark.py reference --host $machine --out "$out/b.json"
python scripts/benchmark.py compare "$out/a.json" "$out/b.json"
```

每条命令完成后检查退出码。0 表示该操作通过，1 表示执行或证据验证失败，2 表示命令行参数错误，3 表示比较需要复核或复测。失败时保留标准错误。缺工具、错误校验和或不完整样本不得生成可用成绩。原始文件写入中断时可能留下不完整文件，复跑选新目录。

| 模式 | 每项独立进程 | 每进程预热 / 测量批次 | 可用场景 |
| --- | ---: | ---: | --- |
| smoke | 1 | 2 / 3 | 验证启动和校验和，拒绝进入 compare |
| reference | 7 | 5 / 11 | 5 项共 35 个进程，385 个正式批次，建立同配置参照 |
| verify | 0 | 读取原始记录 | 校验结构、顺序、样本数、环境和每批结果，重新计算指标 |
| compare | 0 | 两组 reference | 检查同环境、同工具、同 DLL 的重复性，识别漂移 |

## 2. 计时边界

- [管理脚本](../../scripts/benchmark.py)在临时目录用 Release 编译[参考工程](../../benchmarks/reference/Reference.csproj)。清除子进程继承的 DOTNET_、COMPlus_ 和 CORECLR_ 配置，固定关闭分层编译和服务器 GC。只影响本次子进程。此配置用于降低短测中升层干扰，不能代表默认动态 PGO 表现。
- 以 37 初始化随机序列，逐轮打乱用例顺序，每项单独启动新进程，串行执行，避免共享预热状态。子进程计时器为 Stopwatch，频率随记录保存。每批一次委托进入内核，计入内核内部循环、重置和结果归并。排除构建、进程创建、参数解析、输出序列化与校验。预热也记录并校验。
- 通过 [Program.cs](../../benchmarks/reference/Program.cs) 的当前托管线程字节增量测量分配。计数围绕计时区间读取，预先建立样本数组，输出放在最后。不测原生堆、其他线程、峰值、回收次数和暂停。样本不扣空循环成本，不删除长批次。
- Python 通过周期求和、仿射变换和下一次可用步数独立算预期。逐批比对包含预热。校验失败整组拒收。校验和不能代替单独的逐项差分测试，尤其当解释器或 AOT 新接入时。

## 3. 统计与判定

批次耗时 `ticks × 10⁹ / frequency` 得到 ns。除以 ops 后得到批内平均 ns/op。先取每进程 11 个正式批次的中位数，再取 7 个进程中位数的中位数 M。以 `median(abs(xᵢ − M)) / M` 报相对 MAD。分配列取全部正式批次中最大的 `bytes / ops`。保留原始值，展示时才舍入。一个批次只有一个耗时，不能从批均值推出单次延迟、游戏帧率或 GC 分位数。

| 判定顺序 | 条件 | 处理 |
| --- | --- | --- |
| 拒绝 | 两份文件相同、复用运行 ID、校验失败、配置或证据不一致、smoke | 退出 1，不计算排名 |
| REMEASURE | 任一轮组的相对 MAD > 5%，或有正式批次短于 1 ms | 排查频率、系统负载与批量，重跑并保留原报告 |
| REVIEW | B/A 耗时比 > 1.05，或 B 的最大批均分配增加 | 检查原始样本，重新交错运行，定位异常 |
| NO_ALERT | 以上均未触发 | 仅说明该项本次没有报警 |

5% 和 1 ms 是试行的噪声筛查值，不能代替统计显著性检验或产品门槛。比较器刻意拒绝不同程序集、工具修订和框架版本，不用于跨 CLR 排名。原始精度下阈值判断，任一项 REVIEW 或 REMEASURE 返回 3。相对 MAD 无法检测所有偶发尖峰，应同时查看逐批记录。

## 4. NovaCLR 落地后的正式回归

1. **分开两条实验线。** 同一后端的新旧 NovaCLR 比较只允许运行时修订和对应制品哈希变化，输入、操作定义、测量宿主与目标固定。跨实现比较另建组，明确 CoreCLR、LeanCLR 或 NovaCLR、BCL 补丁、解释 / 编译 / 混合和回退。当前 v1 工具不接受这两类输入，须先扩展契约与适配器。
2. **同一工作量。** 共享内核程序集，计时壳留在宿主。无法加载同一 DLL 时只记录兼容缺口或另列等价实现，禁止拿原生逐次调用与托管批内循环直接作比。仅支持 C01 时先做 BM-101。
3. **对照与候选成对。** 每对执行顺序交替或按种子随机，至少 7 对独立进程。报告每对比值、比值中位数、相对 MAD、原始耗时和绝对差。新策略先用同构 A/A 多日漂移确定设备噪声与最小关心差异，再冻结门槛。高噪声先查环境。不能单凭一次越线阻止发布或宣布优化。
4. **分流诊断。** 耗时回退先查实际后端、JIT 预热、GC、分配与调用次数，再开详细跟踪复现。诊断数据与无跟踪数据分开。只有相同输入和配置的独立复测再次超出预设相对与绝对界限，才登记回归并附首个差异。错误结果、崩溃和活根丢失直接判功能失败。
5. **保留历史。** 每次报告关联原始样本、已知偏差和对应任务。替换基线时保留旧报告及理由。不同版本不要取平均。语言覆盖率、CPU 吞吐、内存成本和引擎长帧分别评审。
