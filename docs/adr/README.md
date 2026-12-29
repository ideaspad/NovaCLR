# 架构决策索引

Accepted 为项目确定方向，Proposed 是等待实验证据的方案。Rejected 表示未采纳，Deprecated 表示停止推荐，Superseded 需要链接替代记录。决策状态不能代替实现状态。涉及核心依赖、ABI、类库路线、对象布局、内存模型或跨模块职责时使用[模板](../templates/adr-template.md)。变更已采纳决策时新建编号并双向链接，保留旧理由。

| 决策 | 状态 |
| --- | --- |
| [ADR-0001 独立开发与宿主隔离](0001-independence.md) | Accepted |
| [ADR-0002 唯一兼容路线](0002-net10.md) | Accepted |
| [ADR-0003 判定语义与对标对象](0003-baseline.md) | Accepted |
| [ADR-0004 C++ 内核和版本化 C 接口](0004-native-abi.md) | Accepted |
| [ADR-0005 验证后的寄存器 IR 和选择性 AOT](0005-execution.md) | Accepted |
| [ADR-0006 精确根与回收扩展顺序](0006-gc.md) | Accepted |
| [ADR-0007 方法版本与启动时差分选路](0007-method-versions.md) | Accepted |
| [ADR-0008 优先执行微软 .NET 10 BCL 原版托管 IL](0008-bcl-il.md) | Accepted |

## 采纳范围

2026-12-17 将 ADR-0004 至 ADR-0007 从 Proposed 转为 Accepted。研发采用 C++17、版本化 C 接口、共享寄存器 IR、选择性 AOT、精确根及分阶段方法版本设计。详见[阶段交付表](../product/ROADMAP.md)。

[静态库与独立宿主](../tasks/010-sdk.md)已有 Windows x64 标量包复验记录。[非移动 GC](../tasks/006-gc.md)、[选择性 AOT](../tasks/008-aot.md) 与[启动时差分选路](../tasks/012-dhe.md)各有自研子集的作者自检，具体输入与未测项见相应实施单。旧版 Wasm32 标量桥已在 Node、Chrome 和 Edge 验证，新增 IR v2 的跨目标验证范围见[复验记录](../tasks/verification.md)。ADR-0007 采纳方法身份规则和 P4 启动实验，产品启用仍需逐目标评审。
