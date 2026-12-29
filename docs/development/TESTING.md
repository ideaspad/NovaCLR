# 测试规范

[验收用例](acceptance.md) · [性能规程](benchmarks.md) · [兼容样例](../product/compatibility.md) · [数据契约](../contracts/DATABASE.md)

## 现在可以执行

| 根目录命令 | 证明的事实 | 未覆盖 |
| --- | --- | --- |
| `python scripts/check_docs.py` | 本地链接、索引、表格、编号、设计章节、追踪链、任务状态、实施单结构、DONE 证据入口与未勾选项 | 网络链接、图形渲染、语义正确性 |
| `python scripts/check_docs.py --contracts` | JSON Schema、正反例、OpenAPI 类型引用与基准归档回放 | HTTP 服务、完整 OpenAPI 规范认证 |
| `python scripts/check_docs.py --native` | C11、C++17 下上下文和完整消费样例的编译期声明和调用参数一致 | 符号导出、链接、执行 |
| `python scripts/check_docs.py --probe` | 临时目录编译微软样例并比较六个输出 | NovaCLR 或 LeanCLR 执行 |
| `python scripts/check_docs.py --vectors` | Python 引擎协议四步向量和哈希 | 游戏接入、帧率或恢复 |
| `python -B tests/test_task_docs.py` | 在临时目录测试任务状态、实施单及证据要求，成功退出 0，断言失败退出非零 | 不验证证据内容或独立开发能力 |
| `python scripts/check_docs.py --all` | 上述全部，任一失败返回非零 | 原生运行、平台和压力测试 |
| `python tests/host/verify_install.py --toolchain msvc` | Windows x64 上下文、加载、标量 C01/C02 和批量调用，Debug 与 Release 独立 C11 链接 | CoreLib、AOT、启动差分和 SDK 发布 |

先跑基础检查，再选择变更相关的项。变更参考工程或 SDK 后，在相同环境两次运行 --probe，对比六个输出和 DLL 哈希。改变 C#、Python 或 C 示例前检查其行为，完整模式会在本机运行参考代码。缺失工具是阻塞，不能改为静默跳过。

## 接手验证

按[文档质量验收标准](documentation-quality.md)区分作者自检、隔离复跑和独立接手。上表的 `--all` 包含[任务交接回归测试](../../tests/test_task_docs.py)，只使用合成任务和仓库模板。实际抽验另行执行，按[交接模板](../templates/handoff-template.md)记录。

按[接手指南](START_HERE.md)从干净副本运行检查。`--native` 同时检查[上下文](../examples/context_consumer.c)和[完整调用](../examples/consumer.c)两个样例。前者的链接对象只应引用四个 NovaCLR 符号，后者需要八项基础声明中的装载、单次及批量执行能力。MSVC 环境给 `--native` 或 `--all` 加 `--toolchain msvc`。另按 [H01–H08](../tasks/002-context.md) 留存 CTest 和目录外链接结果。检查器通过不会自动修改任务状态。

## 运行时测试层次

| 层 | 条件 | 预期和证据 |
| --- | --- | --- |
| 单元 | 解析、签名、边界、状态转换 | 每个业务规则至少一条成功和一条拒绝路径 |
| 集成 | 纯 C 消费者、真实 DLL、完整调用与销毁 | 返回值、哨兵、资源释放、首错位置 |
| 差分 | 相同输入和版本，微软参考与自研后端分别运行 | 值、异常类型、状态、执行次数。首差异保留输入和 IR |
| 生命周期 | 分配点回收、旧句柄、关闭竞态 | 活根可用、无误回收，超时附阶段和线程状态 |
| 目标端 | 原生、Wasm、移动分别取证 | 构建、Node、浏览器、设备分别报告 |
| 回归 | 冻结语料、环境和版本 | 声明支持项全部通过，新增缺口逐项说明 |

测试按模块存放，命名与行为对应。随机样例保存种子与最小重现。修复先提供失败样例，确认本次变更能让其通过，再运行同层负例。非确定失败保留原结果，单次重试通过不能覆盖原始失败。性能测量使用独立构建与采集配置。

## 质量与交付

文档检查、参考结果、运行时验收和发布许可分别判定。只有实际执行并满足断言才可记录 PASS。合入前复核静态检查、适用测试与兼容变更。未来 CI 应先运行资料检查，再构建运行时并按平台留证。目前本地脚本未配置远端 CI。

## 基准专项

`python -B tests/test_benchmark.py` 单独执行 [TEST-011](acceptance.md) 的归档与异常测试。`--contracts` 和 `--all` 包含它，日常检查无需实时跑分。变更工作量、计时边界或执行器时另按[操作手册](benchmark-suite.md)跑 smoke 和两次 reference。保留样本和失败记录，复测前不得只删异常批次。

## 方法版本参考实验

`python docs/examples/DheStudy/run.py` 验证真实 DLL 的 Token 与方法体关系。`node docs/examples/DheStudy/table.mjs` 验证可写函数表、直接调用与签名陷阱。两项均为独立可选研究命令，不在 `--all` 内。结果见[实验记录](../research/dhe-experiments.md)，自研路径验收见 [TEST-012](acceptance.md) 及[分阶段手册](dhe-validation.md)。
