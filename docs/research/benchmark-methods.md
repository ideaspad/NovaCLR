# CLR 基准方法复核与取舍

2026-12-17 · [LeanCLR 版本研究](leanclr.md) · [工作量设计](../development/benchmark-cases.md) · [基准规程](../development/benchmarks.md)

## 可借鉴的实现

| 来源 | 核对的做法 | 在 NovaCLR 中的选择 |
| --- | --- | --- |
| [dotnet/performance 微基准设计指南](https://github.com/dotnet/performance/blob/main/docs/microbenchmark-design-guidelines.md) | 保持可比较的输入，聚焦指定路径，消费结果，维护可追踪的用例名 | 固定 ID 与种子，明确操作分母，把校验结果带出计时区。改工作量要换版本 |
| [BenchmarkDotNet 执行过程](https://benchmarkdotnet.org/articles/guides/how-it-works.html)与[作业配置](https://benchmarkdotnet.org/articles/configs/jobs.html) | 分离进程、预热和实际测量，区分调用与操作。可校准批量及估算框架开销 | v1 采用固定批量，按独立进程汇总。保留循环和入口开销，拒绝把短批次当作稳定数字。没有复刻其自动校准、开销扣除和统计模型 |
| [LeanCLR .NET 10 托管基准源码](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/tests/managed-net10/ManagedNet10.Benchmarks/Program.cs) | 13 个负载覆盖算术、分支、数组、分派、委托、分配、字符串、集合和泛型等，使用预热及结果校验 | 优先算术、分支、委托、分配。添加固定规则步，从另一种算法推导预期值。数组、类型系统与库接口按能力接入 |
| [LeanCLR 资源测试源码](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/tests/net10-contracts/resources.cpp) | 用根数组保留对象、局部替换，记录增量回收与全量回收、存活检查、峰值和暂停分布 | 将分配吞吐与真正的 GC 实验分离。BM-201 固定对象图，BM-501 对照相同工作量下的切片、超支和回退 |
| [HybridCLR 9.x 性能测试](https://www.hybridclr.cn/docs/9.x/basic/performance) | 在特定设备和执行配置下按操作拆分成本 | 分开报告解释、AOT、混调和原生边界。既有设备的比值不移植为我们的准入线 |

## 为什么先用独立采集器

完整的托管测试框架需要能运行框架本身。M1 只计划在 C 宿主里调用一个标量方法。采用进程外采集器，先在微软 .NET 固定内核、预期和报告格式，后续原生宿主可独立计时。托管运行能力足够后可另跑 BenchmarkDotNet 复核特定内核，单列其作业配置和结果。当前工程没有引入这些上游代码和包。

## 对标时先回答三个问题

1. **任务是否一致？** 比较程序集身份、输入、操作数、预热状态、边界次数和输出。原生逐次调用与托管内部循环混在一起会掩盖真正的开销来源。
2. **实际走了哪条路径？** 对照 [L1 与 L2](../development/benchmarks.md) 时保存提交和预设，记录解释、编译及回退计数。分支同时改变线程、GC 和库配置时，增加同一修订只改一个因素的对照。
3. **节省了什么，又增加了什么？** 例如 AOT 同时报启动、稳态、命中率、编译成本和包增量。GC 同时报最大暂停、总 CPU、存活量和临时峰值。禁用功能带来的体积变化单列。

本页来源用于设计方法。LeanCLR 的核对限于固定修订源码，未执行其二进制。上游公开数字没有写入本地基线。
