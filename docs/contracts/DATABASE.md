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

## BCL 执行来源审计 v1

[摘要 Schema](bcl-audit.schema.json)与[冻结样本](../evidence/bcl-054/summary.json)仅用于 10.0.14 win-x64。每次在新目录生成 UTF-8 报告。format=1 的 summary.json 按原始字节摘要绑定 ledger、migration、methods、edges、boundaries 五份 CSV。初次审计、第一和第二阶段仅有这五项。从[第三阶段](../evidence/bcl-phase3/summary.json)起另有且必须有 linked.json，记录实际事件汇总。Schema 限制键名和摘要格式，运行 `python scripts/check_docs.py --contracts` 按冻结批次核对是否应有该文件及其原始字节。五张全表另按对应捕获回放验证。不得跨批替换或给历史摘要补事件。旧索引和组件测例可重建声明分母，无法推导历史执行路径。无 v0 路径数据迁移，改变分母、口径或字段须另立版本并保留本批。

| 表 | 主键及用途 |
| --- | --- |
| ledger.csv | 程序集身份、类型、成员种类、名称和签名。按声明记录执行来源集合，NATIVE+ORIGINAL 同时计入两组与交集。witness 保留一个调用点，entries 是该证据关联的主组入口数 |
| migration.csv | ledger 中的普通方法体候选，增加 IL 字节数和显式调用点有无。按模块可加载、无调用和短方法优先排序 |
| methods.csv | 模块 MVID 与 MethodDef，含签名、原生导入、静态性、Intrinsic 标志及 IL 长度 |
| edges.csv | 模块、调用方法 Token 和 IL 偏移。记录原始操作数、泛型参数及解析状态。模块名只在本次锁定的唯一文件集中使用。v1 的 direct 表示 call 或 newobj 已定位到非 MethodSpec 的定义，其中仍可能有接口分派 |
| boundaries.csv | 对应 methods 中的边界候选与直接静态可达声明数。未识别或未实测不能当成缺失绑定 |

原始审计 TSV 仅供内部诊断。沿用[主组宿主](../../tests/compat/priority/consumer.c)的六列。操作码列为十六进制。大于 10000 且小于 20000 时减去 10000 得到该修订 Builtin 枚举值，操作数列是操作编号。按前一条原始指令、入口、调用方和偏移校验，不能把分派事件当作完成返回。第一阶段新增 20000，表示外部标量解释成功返回。第一列为目标类型及方法，第四列为目标 MethodDef，第二、五、六列保留调用偏移、入口和调用者 MethodDef。须与前一条 call、冻结依赖映像和目标签名共同核对。原生操作编号可能因删除绑定而调整，不可跨批匹配。旧表保留原摘要，采集和回放均要求所有输入属于同一批。见[首次审计](../evidence/bcl-054.md)与[第一阶段复验](../evidence/bcl-phase1.md)。

[第二阶段](../evidence/bcl-phase2.md)增加独立的内部诊断流 `priority/managed.tsv`。UTF-8，无标题，制表符分隔。每行按成功返回顺序记录入口名、源映像 SHA-256、调用者 MethodDef、IL 偏移、原始调用操作数、目标映像 SHA-256、目标 MethodDef、目标类型与方法名。摘要是小写十六进制，Token 为八位大写十六进制，偏移保留 IL_ 前缀。重复输入逐次记录，不能用静态边补齐缺失事件。

本批主组的外部返回与六列流中的 20000 逐次核对。嵌套 MethodDef 返回逐条核对父返回、映像、原始 IL 位置与方法定义。只验本批线性调用链。独立标量宿主另按入口、顺序、完整映像和目标核对。新增流不改五张报表的列定义。回放使用整批摘要选代，早期批次不要求此流，禁止混用。

### 第三阶段的异常与调用事件

[第三阶段](../evidence/bcl-phase3.md)沿用六列 `audit.tsv`，操作码 20001 表示外部调用经异常展开。20000 仍表示外部调用正常返回。两者按目标 MethodDef、入口、调用者及原始 IL 位置与 call 对账，各次调用只能消费一次。保留重复行和顺序，移除审计事件后须与同一批原始轨迹一致。

`managed.tsv` 的八列旧记录继续表示成功返回。带类型的帧在八列之后增加一个事件名。普通调用记录的操作数是非零 MethodDef、MemberRef 或 MethodSpec。MethodDef 须指向本映像内对应方法。序列中的入口、源与目标身份须匹配冻结映像和真实调用点。

| 第九列 | 校验与计数 |
| --- | --- |
| enter、return、unwind | 进入、正常退出或异常退出。退出记录的前八列须与栈顶 enter 完全相同。子帧从父帧的实际目标发起。展开须有本帧抛出或子帧异常退出依据 |
| service | 当前托管帧调用已识别的 VM 服务。单独计数，不增加原版方法返回数 |
| throw、rethrow | 源和目标均为当前方法，操作数为 00000000。重抛须有先前的异常来源 |
| suspend、resume | 在同一抛出或重抛位置暂存与恢复待搜索的调用栈。两行身份和位置须相同，重入根属于原调用者映像或本次挂起栈中的活动外部映像和方法定义，恢复前必须完成重入调用 |

[事件解析器](../../tools/compat/bcl_audit/linked_events.py)拒绝未知事件、错序、无依据展开、伪造挂起、重入来源不符、截断及未配对的恢复。根退出另与六列记录逐次核对。五张 CSV 保留原有列定义，ledger.observed 对同一声明的两类真实路径记 `NATIVE+ORIGINAL`，合计唯一声明时减去一次重叠。[linked.json](../evidence/bcl-phase3/linked.json)逐组汇总根、帧、抛出、服务及泛型实例。按整批摘要选择格式，历史证据不改写。

### 第三阶段值类型增量

[按值调用](../evidence/bcl-values/linked.json)和[缩放调用](../evidence/bcl-scale/linked.json)沿用原始事件列。私有值类型构造器记录为 newobj 调用点下独立的 enter 和 return。运行时异常构造保留 service 事件。通过闭合的类型引用解析索引器时，调用操作数保留 MemberRef，目标列记录实际 MethodDef。闭合函数与定义按所属映像区分，不能仅凭标签或行号关联。

八批[冻结报告](../../tools/compat/bcl_audit/frozen.py)按完整摘要选取，各批保留独立的声明数和路径交集。另存[第九批增量](../evidence/bcl-transitions/README.txt)，沿用静态声明键，按本批次实际分派与托管事件重算来源交集。专项观测使用独立输出目录，缺件或故意替换的记录不能合入主组。[调用位置](../evidence/bcl-phase3/mixed-sites.csv)区分直接调用次数、指定入口见证次数、内部原版进入次数、物理位置数和根入口数。位置按映像、方法和 IL 位置去重，多个声明的根入口可能相同。

[第七批](../evidence/bcl-mixed/summary.json)沿用原格式和逐项候选键。通过已审核的[方法体及调用位置](../../tools/compat/bcl_audit/mixed_returns.py)核对被迁移的 17 个根和新增的四项仅限内部调用的原版证据。前六批仍按各自摘要校验。各批交集用集合计算。一个声明具有多种来源时只计入一个混合项。

[第八批](../evidence/bcl-signed/summary.json)按同样的键和[有符号转换调用树](../../tools/compat/bcl_audit/signed_returns.py)核对四个直接入口。核验冻结表时比较文件摘要和相邻 summary.json 的完整字节。共享静态表可能属于多个批次，缺少消除歧义的摘要时拒绝选择。唯一命中的表若与相邻摘要冲突也须拒绝。表内同时保留闭合实例的直接调用与子调用，汇总按声明及来源分别取并集。

### 静态影响表与动态证据

[potential.py](../../tools/compat/bcl_audit/potential.py)按整批摘要选择已审核的 bcl-scale、bcl-mixed 或 bcl-signed。三批共用相同的扫描和实例实参，声明账、候选表、样本及摘要分别校验。[清单格式 v1](../../tools/compat/bcl_audit/potential.schema.json)规定八张 UTF-8 CSV 的字段顺序、主键与摘要，见[第六批](../evidence/bcl-scale/potential-manifest.json)、[第七批](../evidence/bcl-mixed/potential-manifest.json)、[第八批](../evidence/bcl-signed/potential-manifest.json)及[32 项复核表](../evidence/bcl-signed/potential-shortlist.csv)。根声明编号和局部实例编号仅在同一清单有效。跨表关联要保持程序集、MVID、MethodDef、类型和方法实参的顺序。边按调用实例和 IL 位置区分，影响数按根声明去重。直接数、首标记数和传递可达数不得相加。

所有静态行标记 STATIC_POTENTIAL_ONLY。actual_runtime_failures 为 null，measured_failure 为 UNMEASURED。未展开位置保留原因和能确定的操作数。后续采集实测结果要独立保留入口、调用点、程序集、签名、实际返回或首错、恢复及输出摘要。不得用静态可达性替换缺失的实测值。

[独立读取器](../../tests/compat/bcl_audit/verify_potential.py)拒绝未知版本、摘要不符、前驱断裂、反向集合或计数不平。输出在新目录中一次发布，失败不得覆盖历史清单。版本变化时保留旧版读取器，按新版本另建样本和复验表，禁止直接改写旧摘要。

## 已实现的性能参考归档

P0 采用[性能证据 v1](benchmark.md)，每组独立 JSON，直接包含计划、环境和样本。主键 series_id，进程按 run_id 区分，批次按数组顺序标识。与未来分文件记录分开验证。示例见[微软参考报告](../evidence/benchmark-20261217/report.md)。

### 后续来源表

[第十一批](../evidence/bcl-receivers/README.txt)的 profiles.csv 区分 main 与 list，附加依赖子组不参与主组声明账。[第十二批](../evidence/bcl-indexing/README.txt)的 changes.csv 将 direct、nested、retained 和 unwinds 分开。声明是否混合按同一身份下的实际分派核对。服务调用不算托管进入。两批均按固定的 54,602 个声明对账，完整表摘要见各目录 outputs.sha256。
