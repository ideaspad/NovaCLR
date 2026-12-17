# NovaCLR 变更记录

维护已交付资料与已发布版本。任务的进行状态见[任务表](docs/tasks/TASKS.md)。

## Unreleased

### 2026-12-17 · 文档质量验收

- 将[脱离聊天历史仍然可以独立开发](docs/development/documentation-quality.md)写入长期验收标准，补充任务分级复核、复杂模块审查、抽验与缺口修复方法。
- 更新开发、审查和交接入口。DONE 任务补齐复验证据链接，检查器核对证据入口与未完成项。

### 2026-12-17 · 完善编码与审查规范

- 扩充[编码规范](docs/development/coding-style.md)，补充 C11 / C++17、托管样例、脚本、构建和运行时专项规则。增加数值窄化、表范围检查示例及评审清单。
- 在开发与审查入口、Agent 指令和 TASK-002 实施单中直接引用统一规范，未变更构建或格式化配置。

### 2026-12-17 · 无历史会话的开发接手

- 新增[开发入口](docs/development/START_HERE.md)、[TASK-002 实施单](docs/tasks/002-context.md)与四符号 C 消费样例。分开当前声明检查、未来独立链接和 M1 端到端验收。
- 补充错误输出、诊断容量和旧句柄预期。检查器核对 READY / ACTIVE 任务的实施单结构与编号，更新任务和交接模板。


### 2026-12-17 · 采纳运行时研发基线

- ADR-0004 至 ADR-0007 由 Proposed 转为 Accepted。采用 C++17、版本化 C ABI、共享寄存器 IR、选择性 AOT、精确 GC 和分阶段方法版本管理。
- 新增[方法契约](docs/contracts/method-routing.md)与[差分验收手册](docs/development/dhe-validation.md)，将身份、依赖、根图、最终链接优化以及恢复验证分配到 P1–P6。
- P4 纳入单基线启动实验与 BM-402 评审。没有启用产品差分能力或新增运行时接口。

### 2026-12-17 · 方法版本与差分执行调研

- 增加[八项目对照](docs/research/dhe-review.md)和[可复现的 .NET 与 Wasm 实验](docs/research/dhe-experiments.md)。验证 Token 重排、方法改绑和直接调用绕过函数表。
- 新建 ADR-0007 与 DESIGN-012 提案，将单基线启动选路及 BM-402 放入 P4 选做。未改 ABI，尚无自研差分执行或运行中替换。

### 2026-12-17 · 独立性能基准

- 新增[参考执行器与操作手册](docs/development/benchmark-suite.md)、五项确定性负载、证据 Schema、离线回放和告警测试。
- 归档[微软 .NET 10 同机复测](docs/evidence/benchmark-20261217/report.md)。按研发阶段安排后续 13 项负载，尚未采集自研运行时和 LeanCLR 数据。
- `check_docs.py --contracts` 和 `--all` 增加历史样本复核，不启动实时性能测试。

### 2026-12-17 · 文档体系重整

- 建立产品、领域、架构、ADR、功能设计、契约、开发、运维、任务与模板目录。原六个编号页面转为迁移入口，引擎适配与调研保留。
- 单独保存 .NET 10 / C# 14 参考工程、C ABI 声明草案、验证记录契约与复核工具。它们不构成 SDK 发布。
- 明确单一技术路线，撤回早期对 Git 分支数量的限制。LeanCLR 的四条上游分支仅供研究。
- 将宿主帧预算和引擎回滚从独立运行时验收中分离。

### 历史起点

同日早期以通用游戏 CLR 方案开展调研，后定名 NovaCLR，并确定自主开发、独立交付和 .NET 10 兼容方向。没有已发布的二进制版本或数据库迁移。
