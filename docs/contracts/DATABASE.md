# 数据设计与迁移

NovaCLR 当前无业务数据库、SQL 表或迁移服务。持久化边界是输入程序集、构建产物和可重放测试证据。上下文、托管对象和句柄只在进程内有效，严禁序列化后作为下一次运行的访问资格。游戏世界数据归宿主管理。

## 存储关系

```mermaid
erDiagram
    RUN ||--o{ CASE_RECORD : contains
    RUN ||--o{ SAMPLE : measures
    RUN ||--o{ GC_EVENT : observes
    CASE_RECORD ||--o{ FAILURE : explains
```

| 文件 | 键与约束 | 保存内容 |
| --- | --- | --- |
| manifest.json | run_id，每次启动独立 | 运行时修订、平台、位宽、SDK、BCL 哈希、构建命令、种子、时钟和配置 |
| cases.jsonl | run_id + case_id 唯一，重试新建 run | 每行一个 [CaseRecord](case.schema.json)，见[未运行样例](case.example.json) |
| samples.csv | run_id + case_id + 序号 | 批量次数、有效操作数、单调时钟计时 ns、是否预热 |
| gc.csv | run_id + 事件序号 | 起止 ns、阶段、存活字节、暂停及回退原因 |
| size.json | run_id 与目标制品 | 单项和整体字节、压缩算法、符号剥离、输入清单 |
| failures/ | run_id 与 case_id | 首次失败的最小可重放输入、预期、实际、偏移和脱敏日志 |

除 CaseRecord 以外的文件是未来采集设计。实际落盘前先补 Schema 和正反例。不能从样本行推断单独的 API 兼容率。

## 写入与查询

建议按 `目标/运行时/修订/run_id` 隔离目录，UTF-8，无区域化数值格式。临时目录写完后验证必填、外键、重复键、哈希和状态，最后再发布完整目录。缺件与中断记录保留为未完成。只从完整目录按运行时、目标、配置和版本筛选，不合并不同计时单位或不同输入。

## 版本、保留与恢复

schema_version=1 采用封闭字段集合。增加字段或改变语义时新增版本，保留原始记录和转换清单，新旧版本并排校验。迁移失败切回原目录。正式发布证据随对应制品保留。临时样本在确认不影响回归复现后再清理。限制写权限，保留失败原因，避免写入秘密、完整用户路径和未授权程序集。

[OpenAPI 类型索引](openapi.yaml) 只引用数据结构，当前没有网络服务。C API 以[头文件](novaclr.h)为准。

## 已实现的性能参考归档

P0 采用[性能证据 v1](benchmark.md)，每组独立 JSON，直接包含计划、环境和样本。主键 series_id，进程按 run_id 区分，批次按数组顺序标识。与未来分文件记录分开验证。示例见[微软参考报告](../evidence/benchmark-20261217/report.md)。
