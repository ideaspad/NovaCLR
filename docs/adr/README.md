# 架构决策索引

Accepted 为项目确定方向，Proposed 是等待实验证据的方案。Rejected 表示未采纳，Deprecated 表示停止推荐，Superseded 需要链接替代记录。决策状态不能代替实现状态。涉及核心依赖、ABI、类库路线、对象布局、内存模型或跨模块职责时使用[模板](../templates/adr-template.md)。变更已采纳决策时新建编号并双向链接，保留旧理由。

| 决策 | 状态 |
| --- | --- |
| [ADR-0001 独立开发与宿主隔离](0001-independence.md) | Accepted |
| [ADR-0002 唯一兼容路线](0002-net10.md) | Accepted |
| [ADR-0003 判定语义与对标对象](0003-baseline.md) | Accepted |
| [ADR-0004 C++ 内核和版本化 C 接口](0004-native-abi.md) | Proposed |
| [ADR-0005 验证后的寄存器 IR 和选择性 AOT](0005-execution.md) | Proposed |
| [ADR-0006 精确根与回收扩展顺序](0006-gc.md) | Proposed |
