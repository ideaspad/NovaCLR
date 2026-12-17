# 文档整改验证记录

2026-12-17 · Windows x64 · [检查器](../../scripts/check_docs.py) · [测试规程](../development/TESTING.md)

## 正向检查

在项目根目录运行 `python scripts/check_docs.py --all`。工具为 Python 3.11.0、jsonschema 4.26.0、PyYAML 6.0.3、GCC/G++ 15.1.0、.NET SDK 10.0.302 和 Microsoft.NETCore.App 10.0.10。

| 检查 | 本轮观察 | 结论 |
| --- | --- | --- |
| 本地资料 | Markdown 入口、链接、表格、设计 12 节、ADR 状态、10 条需求追踪和反向引用 | PASS |
| 数据契约 | JSON Schema 定义、OpenAPI 类型引用、2 个有效样本与 6 个预期拒绝 | PASS |
| C 头与调用方 | 7 项声明和说明表一致，C11 与 C++17 在警告视作错误下通过编译期检查 | PASS |
| 微软参考 | 临时目录编译 `net10.0`，六行依次为 0、4、10、10、0、7 | PASS |
| 游戏协议 | 四步均为 64 B 输入、128 B 输出，重新计算完整 SHA-256 并与表格前缀比对 | PASS |

## 参考制品复现

首次多次隔离构建的输出值一致，DLL 内容哈希却随临时目录变化。为 Probe 启用确定性编译并将源目录映射到 `/_/Probe` 后，在两个不同临时目录分别执行 `python scripts/check_docs.py --probe`，输出与 DLL SHA-256 均相同。

`623b210fa1e343065ec77921d530849d398e3bf6e51aff3db7f9dd2d6c014639`

该哈希只适用于本次源码与工具链组合。换平台、SDK 或输入后重新记录，不将它设为跨版本常量。

## 检查器负例

在临时副本逐项改变一处输入，每次恢复后再测下一项。以下 7 个负例均得到非零退出及对应诊断。没有改变工作区原件。

| 注入差异 | 被捕获的信号 |
| --- | --- |
| 项目入口指向不存在的文件 | 缺失的文件名 |
| 追踪行换成另一条 BR | 设计与矩阵不匹配 |
| 任务正文指向错误 DESIGN | 反向引用不一致 |
| 契约表更改 create 名称 | 声明和表不匹配 |
| 第一步哈希换为全零前缀 | 向量不匹配 |
| 参考输出首项预期改为 1 | 六行比较失败 |
| 子进程不提供 dotnet 搜索路径 | 失败退出，不会将缺失工具记为通过 |

## 边界

未运行 NovaCLR、LeanCLR、原生库链接、真实引擎、浏览器、设备或远端 CI。未批量验证外网可用性、渲染 Mermaid 图或做完整 OpenAPI 认证。此次没有任何 SDK 发布。后续进度按[任务表](TASKS.md)更新。

## 同日追加 · TASK-011 基准验证

新增[参考基准归档](../evidence/benchmark-20261217/report.md)后，再次执行 `python scripts/check_docs.py --all`。本地页面与链接、11 条追踪、功能及性能证据契约、C/C++ 声明、微软参考和协议向量全部通过。`python -B tests/test_benchmark.py` 通过 12 项。归档内的采集脚本和参考项目源码摘要与工作区原始字节一致。

分别执行 verify 和 compare，重建五项测量，未触发漂移告警。在临时 JSON 副本增加 BM-002 首批校验和，verify 以 1 拒收。恢复校验和后将该进程最后一个正式批改为 1 个时钟刻度，compare 对该项返回 REMEASURE 并退出 3。向已有路径执行 reference 被拒绝，退出 1，原内容不变。异常注入未修改归档。

本次实时采样仅使用微软 .NET。后续自研执行器和外部对照仍需按[阶段用例](../development/benchmark-cases.md)单独完成。

## 同日追加 · 方法版本研究

[独立实验记录](../research/dhe-experiments.md)保留命令、版本、原始指令字节和预期。独立构建四份同名程序集，逐份验证 1,001 个输入。Node 下验证直接、间接调用及签名陷阱。两项通过。此次 `python scripts/check_docs.py --all` 也通过，包括新增的第 12 条追踪。参考实验与文档检查分开执行，不提供自研后端与真实浏览器验收证据。

## 同日追加 · 研发基线采纳与交叉核对

已复跑 `python scripts/check_docs.py --all`，89 页和 12 条追踪通过，基准归档、契约正反例、C11 / C++17 声明、微软 Probe 六值和四个协议向量通过。另核对 7 份 ADR 的 Accepted 状态、19 个不重复的 BM 编号以及 V01–V11 的完整性。`git diff --check` 通过。

另行执行 `python docs/examples/DheStudy/run.py` 和 `node docs/examples/DheStudy/table.mjs`，微软 .NET 10.0.10 四个构建分别通过 1,001 个输入，Node v26.8.1 间接路径依次为 18、28、18，直接路径均为 18，签名陷阱与恢复通过。这些是参考实验。未执行 NovaCLR 链接、最终 AOT/Wasm 产物、浏览器、真机或 BM-402，未评审产品启用。

## 同日追加 · 无聊天历史的接手复核

按[首次接手指南](../development/START_HERE.md)和[TASK-002 实施单](002-context.md)在本机建立独立临时目录。复制工作区受版本管理的文件及未被忽略的新文件，不复制 Git 元数据、编译制品和聊天记录。沿用本机工具链与已安装的依赖，未验证全新操作系统安装或另一名开发者实际完成任务。

| 动作 | 观察与范围 |
| --- | --- |
| `python scripts/check_docs.py --all` | 独立副本退出 0，91 页、12 条追踪、任务结构、两份 C 消费样例以及既有参考验证通过 |
| 单独编译 `context_consumer.c` 并用 nm 核对 | GCC 15.1.0、x86_64-w64-mingw32，C11 编译退出 0。仅引用四个 novaclr_ 符号 |
| 不提供运行库，直接链接该对象 | 链接退出 1，按预期缺少上下文符号。验证了起点，H08 仍未通过 |
| 在副本中逐一删除文件与契约章节、改错任务号、填非法状态、把未配实施单的 TASK-003 改为 ACTIVE | 四次均退出 1 且指向对应问题。恢复原件后基础检查退出 0 |

结论只覆盖文档、样例与现有工具。首项建库尚未实现，H01–H08 的运行时行为、CTest 和目录外真实链接均待验证。

## 同日追加 · 编码规范示例

在独立临时目录把[编码规范](../development/coding-style.md)中的两个 C++17 示例与测试入口一起编译。使用 Windows x64、G++ 15.1.0，参数 `-std=c++17 -Wall -Wextra -Werror -pedantic`，分别采用 `-O0` 和 `-O2`。两次编译和运行均退出 0。每次核对 3 个窄化输入和 5 个表范围向量，包括失败后输出保持 17。此项独立于文档检查器，未验证 32 位目标或实际 VM。

## 同日追加 · 文档质量验收

**范围与方式**　TASK-000 文档治理和 TASK-002 开工路径。参与本次改动的作者在 Windows x64 自检后进行隔离复跑。以 d96a817 加本轮未提交工作区为输入，按 `git ls-files -co --exclude-standard` 列出的现存文件复制到含空格的临时目录，无 .git 和已有构建目录。沿用本机工具，未使用外部引擎。该提交本身不含全部输入。

| 实际操作 | 结果 |
| --- | --- |
| `python -B tests/test_task_docs.py` | 退出 0，6 项测试通过。检查 DONE 的有效、缺失、示例、无效证据及未勾选项，核对 READY、ACTIVE 与 TODO 的区别 |
| 在副本运行 `python scripts/check_docs.py --native` 和 `python scripts/check_docs.py --all` | 均退出 0。92 页、12 条追踪，任务交接回归、基准回放、契约、原生声明、微软参考六值和 4 个协议向量通过 |
| 在副本执行 `gcc -std=c11 -Wall -Wextra -Werror -I docs/contracts -c docs/examples/context_consumer.c -o context.o`，再执行 `nm -u context.o` | 均退出 0。四个待链接的 NovaCLR 符号与 TASK-002 完全一致，未引入加载和执行接口 |
| 执行 `g++ context.o -o context_test.exe`，刻意不提供运行库 | 退出 1，出现 `undefined reference` 和 `novaclr_create` 等符号。符合未建库时的负例预期，不计为 H08 |

**拒绝与恢复**　在副本每次只改一处，运行 `python scripts/check_docs.py`，确认退出 1 且诊断对应任务，再还原该文件。首次编写规范时，正文里的示例占位路径也被识别为断链，已改为明确说明相对链接写法，保留原链接检查。

| 注入的错误 | 实际诊断 |
| --- | --- |
| TASK-000 将“复验证据”链接改名 | TASK-000 缺少复验证据入口 |
| TASK-001 取消勾选固定 SDK | TASK-001 仍有未完成项 |
| TASK-011 证据指向任务表本身 | TASK-011 证据文件无效 |
| TASK-002 改掉“文件与契约”标题 | TASK-002 缺少对应章节 |
| TASK-002 实施单首行写为 TASK-003 | TASK-002 实施单归属错误 |
| TASK-002 填入 WRONG 状态 | TASK-002 状态无效 |
| TASK-003 未补实施单就标为 ACTIVE | TASK-003 缺少“目标与边界” |

恢复原文件后基础检查退出 0。以上七次变更属于单独的隔离实验，`--all` 内置的是合成任务回归测试。**作者复跑通过，独立接手尚未验证。** TASK-002 的首个交付仍需建立库和测试目标，实际验证 H01–H08。尚无陌生接手者完成改动或第二轮迭代的证据，不据此授予文档 L4 或 L5。
