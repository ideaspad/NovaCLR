# 验收用例目录

[测试规范](TESTING.md) · [追踪矩阵](../tasks/TRACEABILITY.md)

首批用例按 Given / When / Then 编写。每条包含正向与失败断言，下方为目标行为。实际覆盖以单次证据为准，不能将目标行为计为已通过。TEST-001 的六个正向输出对应微软环境。TEST-002 起均为计划。

## TEST-001 参考语料与差分

[REQ-001](../product/PRD.md) · [DESIGN-001](../design/001-reference.md) · P0

- **Given**　在 .NET 10 SDK 下准备 Probe。
- **When**　按 Release 编译并执行。
- **Then**　六行依次为 0、4、10、10、0、7，主体为微软 .NET。
- **负例**　更改一个预期值，比较必须失败。移除 SDK 时不能记为 PASS。

## TEST-002 上下文和 C 宿主

[REQ-002](../product/PRD.md) · [DESIGN-002](../design/002-host.md) · P1

- **Given**　已有上下文和普通输出哨兵。
- **When**　从错误线程调用并在所有者线程销毁后重试旧句柄。
- **Then**　前者返回 8，后者返回 2，结果未修改。
- **负例**　重复创建、ABI 错误、容量少一字节、执行中销毁、代次复用分别验证。

## TEST-003 PE 与 CLI 解析

[REQ-003](../product/PRD.md) · [DESIGN-003](../design/003-loader.md) · P1

- **Given**　输入包含重载和未使用的类库方法。
- **When**　加载、释放输入并解析 Probe.Clamp 的完整签名。
- **Then**　成功取得正确句柄且无需执行 Main。
- **负例**　截断映像返回 3，错误签名返回 4，不出现新可用句柄。

## TEST-004 标量校验与解释

[REQ-004](../product/PRD.md) · [DESIGN-004](../design/004-interpreter.md) · P1

- **Given**　标准 DLL 和更换 token 的同构方法已加载。
- **When**　传入边界、负值和固定种子的随机 i32。
- **Then**　C01 得到 0、4、10 且变体与参考一致，后续 C02 得到 10。
- **负例**　非法目标或合流返回 3，合法但不支持的指令返回 5，预算耗尽返回 7。

## TEST-005 CoreLib 引导与对象布局

[REQ-005](../product/PRD.md) · [DESIGN-005](../design/005-corelib.md) · P2

- **Given**　候选 CoreLib 与已知布局描述。
- **When**　分别加载正确包及字段或位宽错误的包。
- **Then**　正确包激活后 C03 返回 0，错误包在写入前拒绝。
- **负例**　用引用程序集、错配架构和缺失内部调用验证无其他 BCL 回退。

## TEST-006 精确根与回收

[REQ-006](../product/PRD.md) · [DESIGN-006](../design/006-gc.md) · P2 / P5

- **Given**　仅剩帧根的对象、强句柄与不可达环。
- **When**　每次分配强制回收，随后释放最后一个强根。
- **Then**　存活对象内容正确，无根环释放，后续增量存活集与全量一致。
- **负例**　临时预算极小时记录回退。数组和内部引用的唯一根不可丢失。

## TEST-007 泛型、内部引用与异常

[REQ-007](../product/PRD.md) · [DESIGN-007](../design/007-semantics.md) · P3

- **Given**　相同输入的 Span、泛型和嵌套 finally 样例。
- **When**　分别传入两元素与空数组，并让内部调用抛错。
- **Then**　C04 返回 7，异常类型与参考相同，finally 计数为 1。
- **负例**　不同类型实参不得共用错误布局。托管内部引用跨回收仍可读。

## TEST-008 选择性 AOT 与混调

[REQ-008](../product/PRD.md) · [DESIGN-008](../design/008-aot.md) · P4

- **Given**　同一方法可分别经解释、编译与混合调用。
- **When**　写计数后触发受控异常。
- **Then**　三条路径一致，计数一次，实际后端与清单相符。
- **负例**　删除一个可选方法入口，解释回退不能计为 AOT 命中。

## TEST-009 线程协作和执行权

[REQ-009](../product/PRD.md) · [DESIGN-009](../design/009-threads.md) · P5

- **Given**　工作线程保留唯一强根并进入宿主等待。
- **When**　所有者发起回收和关闭，再让工作线程重新进入。
- **Then**　对象仍有效，未排空不销毁，分离后可关闭。
- **负例**　未附着访问、让出后访问、重复分离和共享写入冲突都有确定结果。

## TEST-010 独立分发与证据

[REQ-010](../product/PRD.md) · [DESIGN-010](../design/010-sdk.md) · P6

- **Given**　同一目标的新旧 SDK 和最小 C 宿主。
- **When**　独立链接并用新包调用，再替换一项为旧版。
- **Then**　完整包通过，混装被拒，恢复旧完整包后可重放。
- **负例**　缺少库、依赖版本不符、运行时偷偷访问开发目录均阻止发布。

## TEST-011 性能基准与回放

[REQ-011](../product/PRD.md) · [DESIGN-011](../design/011-benchmark.md) · [TASK-011](../tasks/TASKS.md) · [命令与阈值](benchmark-suite.md)

| 给定 | 执行 | 应观察到 |
| --- | --- | --- |
| .NET 10 SDK 和新输出路径 | smoke 后独立采集两组 reference | 各组分别有 5、35、35 个进程，所有预热与正式批次结果正确，输出路径不能复用 |
| 两组[历史证据](../evidence/benchmark-20261217/report.md) | 逐组 verify，再 compare | 重建 5 个结果及其相对 MAD、最短批长、分配和比值 |
| 仅放大预热耗时，再单独破坏预热返回值 | 分别回放 | 前者统计不变，后者拒绝 |
| 少进程、非法时钟、执行器冒名、机器或哈希错配、同一组重复比较 | 校验或比较 | 对应检查失败，不产生可用排名 |
| 正式耗时翻倍或分配增加 | 其余条件保持一致 | 对应项 REVIEW |
| 离散度超限或短批次 | 同时保留回退信号 | REMEASURE 优先，保留全部样本 |

自动化入口为 `python -B tests/test_benchmark.py`，使用内存副本构造异常。后续 BM-101 需独立 C 宿主逐项核对 C01 及调用数，不能用微软参考报告替代。
