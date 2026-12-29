# 任务验证记录

2026-12-28 · [NY18–NY19 实测](../evidence/runtime-joint.md)覆盖 28 目标 MSVC Release 联编、22/22 定向 CTest（含修复后的浮点数组借用、索引器重载、参数常量、可空枚举数组、只读字符串与私有上下文初始化）、9 组 BCL/查找/泛型向量/双宿主冒烟，以及 Windows x64 与 Node Wasm32 受检转换 AOT 调用图。

## 早期联编快照

2026-12-28 · [NY17 实测](../evidence/runtime-joint.md)含 17 项 CTest、15 组专项、六组补测与分平台 switch 调用计数。

2026-12-28 · [NY16 证据](../evidence/runtime-joint.md)列出字段首轮失败和复跑、三宿主泛型反射、15 组专项及 x64 和 Wasm32 布尔图三档结果。

2026-12-28 · [NY15 实测](../evidence/runtime-joint.md)分列初次 12 项 CTest、修正后 7 项复查、15 组专项以及五程序集 x64 和 Wasm32 的四档结果。

2026-12-28 · [NY14 实测](../evidence/runtime-joint.md)含 7 项定向 CTest、固定组双宿主各 230 行、11 组专项及 x64 和 Node Wasm32 的四档调用链、三档多依赖组。首次 Wasm32 编译失败及复跑分别保留。

2026-12-28 · [NY13 实测](../evidence/runtime-joint.md)记录 9 项定向 CTest、10 组专项检查、固定组双宿主各 230 行、四个直接调用样本及额外 List 回归。候选统计单列，未刷新全库审计。

2026-12-28 · [NY12 实测](../evidence/runtime-joint.md)含七项定向 CTest、泛型失败链 102,760 个事件、230 行固定组和十组专项。Windows x64 与 Node Wasm32 的三映像混调分别通过 800 次生成入口、172 次恢复与 30,900 个预算边界。

2026-12-28 · [NY11 实测](../evidence/runtime-joint.md)包含数值转换的 1,449 组拒绝与 621 组原句柄恢复、18 项定向 CTest、固定组双宿主 230 行和七份直接调用输入。原版事件、服务和生成方法命中分列。

2026-12-28 · [NY10 结果](../evidence/runtime-joint.md)记录 144 个数值转换重载、两宿主各 1,035 组输入、八项定向 CTest、双映像混调与 195 行直接调用。接入映像来源后的框架事件与应用调用分开核对。

2026-12-28 · [NY9](../evidence/runtime-joint.md)修正后双宿主重放 230 行，派生类 65 次对照、40 次拒绝和 40 次恢复通过。组合夹具按 Rune 是否已登记区分预期。

2026-12-28 · [NY8 联合开发样本](../evidence/runtime-joint.md)通过 230 行与原版数值专项 45 行、80 行，另核对反射委托虚分派。阶段间输入可能重复，不累加为总覆盖。

2026-12-28 · [NY7 联编记录](../evidence/runtime-joint.md)包含同一批 230 行双宿主恢复、65 次虚分派核对、锁超时和装载上下文小样。139 条候选输入证据对应 29 个键，不更改正式直接引用分母或分子。

2026-12-28 · [NY6 联编与实测](../evidence/runtime-joint.md)覆盖 230 行双宿主结果、11,054 条审计记录和 13 项离线检查。NY5r 复采的主组位置与 NY2 完全相同。上一版全库回归的 11 项失败仍需在同一版总验收时逐项核对。

2026-12-28 · NY2 在更新 NativeOps 错误位置断言后重采七份报告，重新执行 native_ops 与 index 两项均通过。覆盖、边界、预检、SDK 报告、ISA 及 Wasm 输入测试共 57 项通过。Windows [真实 SDK](../evidence/runtime-ny2-sdk.json)和离线报告核对均通过。完整[交付预检](../evidence/runtime-joint-preflight.json)退出 3。命令见[联合回放](../evidence/runtime-joint.md)。

2026-12-27 · [NY2 逐项结果](../evidence/runtime-ny2-ctest.txt)首轮 295/296。第 131 项按两条规划路径分别断言，增加两个反例并单独复跑 1/1。两个优先宿主各通过 35,570 行。第 39 批至 NY2 的[双流对照](../evidence/bcl-joint-integer/summary.json)核实 320 次原版根调用、6,935 次内部调用。20 项离线回归及新目录完整复放通过。

2026-12-27 · U Release 整库[278 项全部通过](../evidence/runtime-u-ctest.txt)。R 和 U 各自从普通安装、独立制包及解压 SDK 重跑全部消费套件。[原始报告比对](../evidence/runtime-ru-sdk.json)通过。每版六项预检测试通过，U 另过九项 SDK 报告测试。完整交付预检仍因缺少直接索引返回 3。

2026-12-27 · NU1 与第 26 批顺序迁移使用同一批 Priority 输入。两份标准输出、完整分派流及方法事件流逐字节匹配。真实重放覆盖第 22 至 26 批。第 19 至 26 批每批复查 25,083 次跨度直接调用和十项声明，原始账本不变。详见[闭合实例](../evidence/bcl-span-history/README.txt)和[联合验证](../evidence/runtime-joint.md)。

2026-12-27 · R 首次 CTest 270/273。compat_priority_index 报 delegate input drift，另两项是 Q 已复现的签名断言。以同一对宿主重新采集委托输入并保留历史归档，重编后 6/6 通过。两项历史报告隔离测试、字符字节表、110 对受检整数转换的 330 个物理目标与 220 个 MethodSpec 验证通过。后者只核对元数据，双宿主的真实执行见[联合证据](../evidence/runtime-joint.md)。

2026-12-27 · Q 的 `python -B tests/host/verify_install.py --toolchain msvc` 在 Debug、Release 各通过 29 项及外部 C11、C++17 调用。Q 联合 J2 通过 268/270，失败为 compat_typed_verify 和 compat_typed_shapes。R 的[联合专项](../evidence/runtime-joint.md)实跑 11 组，包括嵌套 Sum、跨映像异常和弱句柄。受检转换在两个宿主上各通过 110 个闭合实例、30,010 个值和 4,970 次预期溢出。固定组复验新增原版声明六个，合计 200 个，见[第二十批](../evidence/bcl-bit-operations/README.txt)与[第二十一批](../evidence/bcl-number/README.txt)。

2026-12-27 · Q 首次联合 CTest 268/270，两项旧断言修正后相关子集 5/5 通过。Debug 与 Release 独立安装各通过 29 项。普通安装和解压 SDK 的 23 个消费套件分别通过，原来的 14 处摘要不一致均已排除。六项离线测试通过，[后续 U 版预检](../evidence/runtime-u-preflight.json)仍因声明缺项退出 3。

2026-12-27 · [联合构建](../evidence/runtime-joint.md)中 P 批 Release 244 项通过。Q 主组两个宿主各 35,570 行。仅只读跨度相对第十八批改变 3,775 条分派。九包专项另验 28 个入口、140 行，核对 Sum、List.Add 和保留原生的 Builder。加载 System.Linq 后 AVX2 的 60 行与 660 行两组对照均与微软默认行为一致，缺依赖分别仍差 9 与 6 行。

2026-12-27 · [第十五批](../evidence/bcl-product/README.txt)和[第十六批](../evidence/bcl-char-compare/README.txt)使用相同的 7,114 个入口与 35,570 行输入，每批普通和审计宿主均通过。每批对比 2,912,342 次分派，变化均为两个位置各五次。两批依次新增两个 BigMul 包装方法和两个 Char 原版声明。审核完整事件流时需保留原始捕获及前一版声明表，仓库检查只重验固定摘要、小表和校验器用例。

2026-12-27 · O 按[执行清单](../evidence/runtime-2431-ctest.txt)通过 98/98，含 L 全部 92 项。Debug、Release 安装各 29/29 及四个 C11 消费者通过。隔离枚举分支另测 948 组，582 正常，366 溢出，均清理一次。L、O 两版 Sum 轨迹分别通过，混合版本被拒。详见[复验命令和局限](../evidence/runtime-2431.md)。

2026-12-27 · O 的普通及审计宿主各通过 7,114 个入口、35,570 行。第十四批[重放和摘要](../evidence/bcl-signed-bigmul/README.txt)逐项保留旧调用树，五次 Math.BigMul 进入和返回，五次 Int32.BigMul 保持原生。两台宿主各通过数组回收 25 行和先前失败的克隆 5 行。受检算术 x64、Node Wasm32 各通过 680 行，含 337 次溢出。公开 Sum 默认组仍有 9/60、6/660 的差异。详见[集成记录](../evidence/runtime-2431.md)。

2026-12-27 · L 同一次 CTest 通过所选 92/92。K 的完整 92 项选择未缩减。签名工具另测 12 个注册辅助方法、19 个变异。固定主组逐文件与第十三批相同，受检算术与向量实验均复验。默认公开 Sum 的两组差异分别为 9/60、6/660。见[版本和命令](../evidence/runtime-2431.md)。

2026-12-27 · L 在 K 的基础上修复 TASK-028 窄整数，在原始 Narrow.dll 上重放 305 行，扩展后另测 355 行，两宿主分别匹配。新旧窄整数结果和固定组复跑见[实施证据](../evidence/runtime-2431.md)，下方 K 的 280 行拒绝为修正前记录。

2026-12-27 · [K 联合复验](../evidence/runtime-2431.md)使用 Windows x64 MSVC、SDK 10.0.403、微软实现包 10.0.14。J 初次 66/67，修正 uint? 旧拒绝断言后 K 三组为 70/70、3/3、29/29，去重 92 项。固定主组双宿主结果和轨迹未变。Debug、Release 安装各 29/29 及四个 C11 消费者通过。单映像受检算术 x64 和 Node Wasm32 各 176 项。单独的公开 Sum 默认两组失败，可空窄整数差分也退出 1，详见[技术债](TECH_DEBT.md)。均未从验收中去掉。

2026-12-27 的[增量验证记录](../evidence/runtime-2431.md)单列首次失败、模块级差分与联合验证。第九至十一批固定 7,114 个入口，委托快照独立验证。第十一批初次两宿主各有 14 行集合回归。修正列表有效长度后两宿主各通过 35,570 行。见[分类变化](../evidence/bcl-receivers/changes.csv)及[分组](../evidence/bcl-receivers/profiles.csv)。安装复跑和 Wasm32 的证据独立列示。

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

恢复原文件后基础检查退出 0。以上七次变更属于单独的隔离实验，`--all` 内置的是合成任务回归测试。**作者复跑通过，独立接手尚未验证。** 当时 TASK-002 的首个交付仍需建立库和测试目标，实际验证 H01–H08。尚无陌生接手者完成改动或第二轮迭代的证据，不据此授予文档 L4 或 L5。

## TASK-002 · Windows x64 上下文静态库 · 2026-12-18

起点 `3b234c8a32865b00aeed15e7933c849a217d358e` 加未提交的 [CMake 工程](../../CMakeLists.txt)、src/host 的 context 和 diagnostic、tests/host、[公开头](../contracts/novaclr.h)说明与[检查器](../../scripts/check_docs.py)工具链选项。MSVC 19.44.35229、CMake/CTest 4.5.1、Ninja 1.13.2、Python 3.14，宿主为自研静态库，无托管后端。

### 作者自检与首次失败

- 起点文档基础检查通过。默认原生检查缺 GCC，完整检查还缺 PyYAML。按[开发指南](../development/DEVELOPMENT.md)安装隔离依赖，显式选择 MSVC。MinGW-w64 下载超时，本次未验证 GCC 路径。
- [C11 程序](../examples/context_consumer.c)可单独编译。省略库链接时报 LNK2019，LNK1120 共 4 个未解析符号。安装后用 `dumpbin /linkermember:1` 查 Debug 静态库，C 名称为 novaclr_abi_version、novaclr_create、novaclr_diagnostic、novaclr_destroy。
- H08 初版把 .lib 传给 /TC 触发 C2059。将库移至 /link 后，在全新目录用相同 C 源重跑。两个配置均成功。
- `python scripts/check_docs.py --all --toolchain msvc` 退出 0，含声明、任务回归、契约、基准回放、微软 SDK 10.0.403 六值与四条协议向量。隔离头文件副本追加 `#error negative test` 后原生检查报 C1189，恢复原始输入后通过。

### H01–H08 复验

在 VS 2022 x64 Developer PowerShell 从仓库根运行 `python tests/host/verify_install.py --toolchain msvc` 退出 0。命令和预期见[实施单](002-context.md)。以下为 CTest 和目录外消费日志摘要。

| 目标 | Debug | Release | 关键断言 |
| --- | --- | --- | --- |
| [diagnostic_test](../../tests/host/diagnostic_test.c) | PASS | PASS | H01–H02 初值、版本、N−1 不写、N 含零、无效查询、成功后保留与新错误替换 |
| [context_test](../../tests/host/context_test.cpp) | PASS | PASS | H03–H05 参数优先、重复创建、零及旧句柄、重建、两代后永久退役 |
| [concurrency_test](../../tests/host/concurrency_test.cpp) | PASS | PASS | H06–H07 错线程返回 8、诊断隔离、内部重入与销毁拒绝、同时创建只有一个成功 |
| context_consumer | PASS | PASS | 树内公开头和库，复验失败后正常创建与关闭 |
| 独立 C11 消费者 | PASS | PASS | H08 仅复制样例并使用安装头与静态库，退出 0 |

```text
Debug    100% tests passed out of 4
Debug H08: TASK-002 context smoke OK
Release  100% tests passed out of 4
Release H08: TASK-002 context smoke OK
```

另在 Debug 构建目录执行 `ctest -R '^concurrency_test$' --repeat until-fail:20 --output-on-failure --no-tests=error`，20 次均通过。仅验证上述同步场景。

### 独立复核和限制

未参与实现的审查 Agent 从完整临时副本只读复验，临时虚拟环境安装仓库依赖后 `--all --toolchain msvc` 退出 0，dumpbin 核对 C 对象的四个外部引用。Debug、Release 各 4/4，目录外 H08 均成功。未据此评定后续迭代能力。未验证动态导出、多份运行库、跨平台、托管调用栈、程序集装载或性能。旧版完整调用样例仍仅检查声明。

## 2026-12-18 · TASK-003 至 TASK-012 原生集成

工作树基于 `3b234c8`，包含此前未提交的 TASK-002 与本轮新增文件。环境为 Windows x64、MSVC 19.44.35229、CMake、Ninja、Python 3.14、.NET SDK 10.0.403。标量对照使用 .NET 10.0.14，CoreLib 联验固定 10.0.10。SDK 编译输入和运行独立对照，NovaCLR 从内存读入标准 DLL 并在本机执行。以下为作者自检与隔离构建复跑，未作独立接手评定。

在 x64 Developer PowerShell 先按[开发指南](../development/DEVELOPMENT.md)准备依赖。用下面的命令检查资料、重新生成标准输入、安装和消费，再按指南开启全部实验的独立 Release 构建。各命令须分别返回 0。回放只检查已有数据，不重新计时。

```powershell
python -B scripts/check_docs.py --all --toolchain msvc
python -B tests/host/verify_install.py --toolchain msvc
python -B tests/replay_native.py
```

### 从标准 DLL 到标量调用

1. [TASK-003](003-loader.md) 的首个 C 消费程序对旧库链接时出现两个 LNK2019，缺少 load 和 resolve，最终 LNK1120。接入后加载 Probe.dll，SHA-256 为 `e54e82e91e92b82bd44d361655c24d67360954b2e771307cb942cdb5e97f41d2`，覆盖调用方覆写和释放输入、错误上下文和销毁后句柄。DOS、节、字符串、签名、方法体五类破坏样本在偏移 0、396、1252、1254、704 两次得到状态 3，随后合法输入成功。合成测试另覆盖 1024 个截断位置与索引宽度转换。
2. [独立读取器](../../tests/metadata/fixtures.py)与原生测试比较四份同名程序集的六个方法，共核对 20 项字段，包括 SHA、MVID、签名、方法体和 IL。重排样本目标从 0x06000002 移到 0x06000001，RVA 从 0x2053 变到 0x2050，IL 文件偏移从 596 变到 593。Token 只在所属模块内有效。
3. [TASK-004](004-interpreter.md) 的 C01 得到 0、4、10，C02 得到 10。四组 DLL 各比较 49 项边界和 256 对固定种子输入。非法 IL、拒绝重入及执行期间拒绝销毁后均验证恢复。真实 ViaExtension → get_Capped → Clamp 栈检查两个调用点。BASE、MOVE、MULTIPLY、REBIND 经原始 IR、复制传播和冗余常量消除共 12,012 次输入，对照真实绑定、结果与逐步预算。曾复现零寄存器短跳转环导致常量优化越界，修复后加入回归。
4. 接入线程根后，默认 Debug 和 Release 各通过 26/26。两套配置的独立 C11 宿主均输出 TASK-002 context smoke OK、TASK-003 loader consumer OK 和 `TASK-004 NovaCLR Clamp C01=0,4,10 C02=10 edges=49 seed=0x4e434c52 pairs=256 OK`。公开库为静态链接的七个 C 符号。目录外 C11 程序仅使用安装头文件和库，运行环境无需 CLR。构建测试输入仍需要 .NET SDK。未验证动态导出或多份运行库共存。

### 内部执行与集成

| 实施单 | 实测和限制 |
| --- | --- |
| [TASK-005](005-corelib.md) | 实现程序集哈希、架构、布局和内部调用校验通过。错误包在使用前拒绝。C03 的 −2、4、11 得 0、4、10，改写上限后得到 6。压力回收覆盖构造期间根。 |
| [TASK-006](006-gc.md) | 非移动精确回收、弱根清空、图遍历与切片对比通过。线程等待根逐片借入，错堆和缺失快照拒绝，1 字节预算回退全量。最后重扫与清扫仍可能超时。 |
| [TASK-007](007-semantics.md) | C04 的结果为 7、−19、8，越界为状态 6、IL_0003。嵌套处理正常轨迹 12，捕获轨迹 123，替换 finally 后轨迹 423。泛型与分派分别使用受限内部入口。 |
| [TASK-008](008-aot.md) | Windows x64 标量混调八种组合，缺入口回退、受控失败不重试。独立 Node 验证两版 Wasm32 的四个函数槽。数组引用生成器另测 23 次强制回收，不能推出浏览器或通用 BCL 支持。 |
| [TASK-009](009-threads.md) | 等待线程保有唯一强根，暂停后内容仍为 719。错误线程、让出后访问、写冲突、重复分离与关闭排空有明确断言。thread_dhe 在执行后拒绝重复准备，内部混调 Tick(10) 为 28。 |
| [TASK-010](010-sdk.md) | 两个本地标量包独立链接、混装等 11 个反例及 local.2 → local.1 恢复通过。格式 2 两包附带 MIT 与第三方说明，20 项拒绝、线程文件审计和整包恢复通过。未发布正式 SDK。 |
| [TASK-012](012-dhe.md) | 基线、候选、恢复的 Tick(10) 为 18、28、18，真实 AOT/解释进入数为 3/0、2/1、3/0。REBIND(0) 得到 8。仅覆盖内部启动会话。 |

联合 Release 构建先通过 37 项，接入泛型、引用生成与拒绝用例后通过 40 项。45 项联调时泛型输入刚扩展为五行，旧驱动仍期望三行，已同步双版本 DLL 断言。增量构建曾因中文 Windows 上的 MSVC 头依赖漏记而混用不同布局的对象文件，导致 coordinator_test 失败。后续切换代码页时复现了错误依赖，旧对象与新 Options 布局混用导致 dhe_routing 访问异常，bm401_routes 超时。改用实际 /showIncludes 字节检测，非 UTF-8 时再调用系统转换。干净重建后用 `ninja -C $joint -t deps` 核对 coordinator.cpp 与测试均含 coordinator.h，分别记录 80、115 条依赖。在代码页 936 和 65001 下单独编译 invoke.cpp，均记录 70 项并包含 interp/execute.h。并行期间编译器输出编码仍可能改变，因而 MSVC/Ninja 还将仓库头文件写入显式构建依赖。旧目录须干净重建一次。

新建 Release 构建目录，开启开发指南列出的所有实验后 46/46 通过。覆盖双模块泛型、实际集合包装器、初始化失败缓存、旧包直接调用、强制内联和常量折叠。使用 `ctest --test-dir $joint -V` 查看实际输入与首错，`ninja -C $joint -t query CMakeFiles/novaclr.dir/src/host/invoke.cpp.obj` 应列出 interp/execute.h。单独调用验证程序不能证明头依赖完整。

加入显式依赖后，分别核对 invoke.cpp、coordinator_test.cpp 和 DHE session.cpp 的 Ninja 输入，第二轮联合 Release 仍通过 46/46。另复制 CMakeLists.txt、src 及公开头到项目外的空目录。用代码页 65001 配置，切至 936 编译 invoke.cpp，随后只在副本的 src/interp/execute.h 末尾添加注释。`ninja -d explain` 报告对象文件早于该头，重新生成 invoke.cpp.obj，时间戳递增。最终在两个新的独立目录复跑 verify_install.py，Debug 和 Release 各 26/26，三套 C11 外部消费均通过。

### 2026-12-18 · TASK-008 和 TASK-010 联合复验

同一 Git 基线加本轮工作区。按[开发指南](../development/DEVELOPMENT.md)开启跨目标和 SDK 扩展，Windows x64 MSVC 19.44.35229、CMake 4.5.1、Ninja、SDK 10.0.403。两次联合 Release 各 53/53 通过。安装后独立复跑 Debug 和 Release 各 29/29，四套 C11 示例均通过，包含新增 TASK-010 batch consumer OK。修复开发环境 Platform=x64 导致托管解决方案选错配置和测试程序集输出偏移的问题，保留原 Probe 摘要。最后一轮联合测试显式设置 Platform=x64。

- [TASK-008](008-aot.md) 的实际输入为 NativeAOT LLVM browser-wasm 10.0.0-rc.1.26357.1。主机与目标分别拒绝错误实现。NovaCLR 在 Node 的引用解释器、无内联与优化版引用 AOT 均已运行，验证四字节引用槽、临时值、内部引用、异常和预算位置。浏览器另测 Chrome、Edge 的两版标量桥、缺失、空输入与恢复。不能以该实验包声明 .NET 正式版、完整 BCL 或浏览器引用执行兼容。
- [TASK-010](010-sdk.md) 通过基础批量、独立 C11 消费、组合包回滚、符号配对、[BM-601](../../tests/sdk/size/windows-x64.json) 与 [BM-602](../../tests/sdk/metrics/batch.json)。批量组每轮同为 65,536 行，实际跨 ABI 分别 65,536、1,024、64 次。三套开发包的外部实现与私有 PDB 均单列。只对声明的本机开发配置验收。没有正式发布、推送、DHE 产品启用或跨设备结论。

本地 Windows x64 开发包 dev.3.2 在独立构建目录生成，未开启 /Z7。按[导出与消费步骤](010-sdk.md)复验三份 ZIP，每份均能独立解压、链接 C11 宿主并通过三项拒绝测试。扩展包另通过 19 项拒绝测试和 BCL → BCL+AOT → BCL 整包回滚。检查压缩成员及解压内容，未发现 Windows 用户目录、私有 PDB 或外部 CoreLib。下表为本次 ZIP 传输摘要，包内清单使用独立摘要。

| ZIP | 字节 | SHA-256 |
| --- | --- | --- |
| NovaCLR-win-x64-base.zip | 959208 | `eb6bac243085d2c040c634e5824b34cdbc28bcaf4aa2a154e5db7387149e6688` |
| NovaCLR-win-x64-bcl.zip | 992539 | `ef5af74360a558babbf09815241c8ad2d7c5fa17d9adb5beb7395f5ab330171d` |
| NovaCLR-win-x64-bcl-aot.zip | 1056502 | `e223883c56076b9026ec7be20d591c49f792ffad7d1a58bba8d57d13ec69c8a7` |

### 诊断数据与启用决定

| 归档 | 本机观察 |
| --- | --- |
| [BM-101 至 BM-103](../evidence/scalar-20261218.json) | 38 个进程，空循环、C 函数、解释调用分别为 0.348、1.457、26.164 ns/次。10 个进程的加载中位数 0.05315 ms，第二次调用接近时钟粒度。两类各 128 个方法的缓存计量为 15,872 和 176,640 字节。26 项篡改拒绝。 |
| [BM-201、202、501](../../tests/gc/diagnostic-20261218.jsonl) | 65,536 个活根、1 ms 目标下 245 片中有 243 片超出目标，最长 11.740 ms。主动请求，早于等待线程根扩展。 |
| [BM-301](../../tests/dispatch/bm301.json) | 七进程、每批 262,144 次。直接、虚方法、接口、委托、装箱分别为 29.29、17.74、17.68、17.52、198.17 ns/次。直接组多执行一次转发，装箱组包含全量回收。不能按该数值排名。 |
| [BM-302、303](../../tests/semantics/metrics/diagnostic-20261218.json) | 每组 65,536 次调用，三组抛错次数为 0、64、4096。覆盖子集见实施单。 |
| [BM-401](../../tests/aot/metrics/README.txt) | 两轮纯解释 41.548、41.747 ns/链，纯 AOT 50.142、50.252 ns/链。代码段增加 2816 字节，可执行文件增加 3072 字节。 |
| [BM-402](../../tests/dhe/metrics/README.txt) | 百方法实验的未改、冷改、热改三组，纯解释每百万次约 17 ms，旧 AOT 配合差分约 25 至 26 ms。没有启用性能依据。 |
| [BM-502](../../tests/threading/bm502.csv) | 四工作线程相对单线程的私有、读、写、分配吞吐比依次约 0.560、0.536、0.287、0.839。保留单执行权。 |
| [BM-601、602](../../tests/sdk/metrics/local-scalar.json) | 空宿主、链接 VM、含 Probe 分别 9728、131584、143360 字节。每组均有 65,536 次公开调用，1、64、1024 仅为宿主分组宽度。 |

格式 2 另见 [SDK 复采](../../tests/sdk/metrics/mit-scalar.json)。集合、泛型和真实 Nested 处理器的诊断与限制见 [TASK-007](007-semantics.md)。[离线回放](../../tests/replay_native.py)共 22 项通过，包含三版 SDK 以及组合体积的只读数据校验与拒绝测试。原始样本来自不同开发快照，部分存在并行负载、短批次或计时粒度限制。保留解释执行为默认路径，不据此推断设备帧率、暂停上界、正式发行体积或跨运行时排名。

## 2026-12-18 · .NET 10 与 C# 14 第一批兼容性验证

基线为 3b234c8 加本地未提交源、测试与构建文件。Windows x64，MSVC 19.44、Ninja、SDK 10.0.403。作者自检和目录外宿主复验分开记录。下表的每个结论只适用于本行输入和指定后端，未完项见[任务清单](TASKS.md)。复跑见[开发指南](../development/DEVELOPMENT.md)。实际应用、全量继承成员、受保护成员、平台限制与跨补丁兼容仍待核对。

| 项目 | 观察和边界 |
| --- | --- |
| TASK-013 / TEST-013 | [引用包清点](../../tests/compat/surface/summary.json)锁定 10.0.14。167 个 DLL、3,960 个公开类型、52,442 个直接声明的公开成员。访问器、枚举存储和 7,032 项转发或导出另列。两轮 JSONL 摘要同为 e8a786b9add916963a72f2b0f0d3c169633fec4fb810aa5e4d65f17d64c88071，损坏、缺件和输出冲突均拒绝。 |
| TASK-014 / TEST-014 | [微软参照](../../tests/compat/csharp14/reference.json)与[初版 C11 严格模式](../../tests/compat/language_host/strict-before-typed.json)使用同一份 DLL。C# 14 的 17 个入口在微软侧各运行两次，9 组降级诊断通过，文件式应用由 SDK 验证。NovaCLR 正确返回 ExtensionProperty 18、ExtensionMethod 13、ExtensionStatic 42、UnboundNameof 14，其余 13 项在 invoke 返回 5。严格模式退出 1。此任务只验收能识别失败的矩阵，语言执行仍归 TASK-050。 |
| TASK-015 / TEST-015 | [整数差分](../../tests/compat/integer/README.txt)在扩展前首例 Dispatch 拒绝，扩展后原始 DLL 的 12,382 行和修订恒等转换的 82 行匹配 10.0.14。含 4,342 次原始溢出并核对精确 IL 位置。三种优化模式另测[非法目标、合流、回边和预算](../../tests/compat/ir/README.txt)。 |
| TASK-016 / TEST-016 | [绑定](../../tests/metadata/member_ref.txt)保留完整作用域和签名。[整数内建](../../tests/compat/numeric/verify.py)共 17 个运算、78,336 行，MSVC 调试、优化和 Node Wasm32 均匹配。另用[真实 DLL](../../tests/compat/intrinsics/README.txt)检验 28 个重载的 1,792 行及两个改写公钥标记的拒绝样本。 |
| TASK-017 / TEST-017 | [程序集目录](../../tests/compat/assemblies/README.txt)与 10.0.14 的 9 组直接、嵌套及多跳查找结果一致。Debug 和 Release 均拒绝环、歧义、缺件、身份或标志错误。跨上下文行为单独归 TASK-024。 |
| TASK-018 / TEST-018 | [用户字符串堆](../../tests/compat/user_strings/README.txt)在真实 DLL 的 13 个方法、12 个不同 Token 上对照 8,292 个码元。13 次尾标记篡改均在正确文件位置拒绝。 |
| TASK-019 / TEST-019 | [字符串值](../../src/vm/text/README.txt)的 8,233 行与 10.0.10 匹配，含 3,666 个异常。只验证精确根上的 UTF-16 值操作，ldstr、驻留和托管调用留给 TASK-032。 |
| TASK-020 / TEST-020 | [10.0.10 静态 IL 清点](../../tests/compat/il/win-x64-10.0.10.json)含 172 个托管 DLL、13 个本机 DLL，131,771 个有 IL 方法。203 种编码中 99 种超出当前标量语法解码范围，涉及 108,533 个方法。7 份损坏 IL、错补丁、缺 DLL 均拒绝。[10.0.14 的同补丁结果](../../tests/compat/il/win-x64-10.0.14.json)共 131,802 个有 IL 方法，108,564 个含标量解码器不支持的编码。两份快照均可重建，静态计数不能推断运行结果或热点。 |
| TASK-021 / TEST-021 | [原子单元](../../tests/compat/atomic/README.txt)在 Windows x64 与 x86 各核对 6,422 行、6 个负例、每种位宽 32,768 次竞争增量及 4,096 次发布握手。尚未绑定托管字段。 |
| TASK-022 / TEST-022 | [宽整数](../../tests/compat/wide/README.txt)与 10.0.10 的 156,318 行一致，含 32,355 次溢出和 172 次除零。MSVC x64 与 Node Wasm32 分别复跑，篡改与截断被拒。仅限值操作。 |
| TASK-023 / TEST-023 | [Guid](../../tests/compat/guid/README.txt)在 10.0.10 和 10.0.14 的 Debug 和 Release 各核验 9,235 行及 163 个值的比较顺序，覆盖 D、N、B、P、X、大小端和短缓冲区。托管绑定归 TASK-042。 |

[标量 AOT 组合测试](../../tests/compat/aot/README.txt)在 MSVC x64 Debug 和 Release 分别生成 50 个方法，运行 22,134 组独立微软参照，其中 5,410 个异常。88,931 次预算截断、412 个清单拒绝、2 个损坏的跳转表符合预期。[扩展 AOT 自检](../../tests/aot/extended.txt)在 x64 和 Node Wasm32 比较 51 个方法、32,883 次解释与 AOT 调用。此对照复用算术层。旧版浏览器结果对应变更前的构建，本次未重测浏览器。

新增跳转表的外层及单表容量已计入宿主程序缓存。覆盖空表、预留槽及达到限额的断言见 [invoke_test](../../tests/host/invoke_test.cpp)。[安装和本地 SDK 样例](../../tests/compat/sdk/README.txt)在隔离目录通过 16 个标量输入、11 行批量成功及 5 个失败批次，验证 row=1 首错、哨兵和恢复。两次构建分别记录在样例说明中，历史 dev.3.2 包不包含本轮扩展。

### 兼容组件的阶段性结果

- TASK-024 的 [LoadContext](../../tests/compat/loading/README.txt) 自检在 Debug 与 Release 各 3/3。显式映像、依赖闭包、同名不同类型、错版本、跨上下文及卸载后重载已验证。仍拒绝全部程序集依赖环，未接入托管加载事件和资源。跨 DLL 标量调用见下方追加复验。
- TASK-025 的 [TypeSpec 与 MethodSpec](../../tests/compat/type_spec/README.txt) 对照 10.0.14。13 个 TypeSpec、6 个 MethodSpec 的树、MVID 和 Token 一致，逐行破坏均报 3，另有 7 个泛型参数数量错误被拒绝。尚缺通用绑定及约束求解。
- TASK-026 的[类型栈](../../tests/compat/stack_types/README.txt)在 MSVC Debug 和 Release 对照合成签名，验证不同来源同号类型、参数与返回、空引用、根分类、合流初始化交集、只读托管地址和生命周期。调用前后比较失败状态。此处尚未让带类型程序进入真实执行帧。
- TASK-049 的[任务分配](../../tests/compat/coverage/tasks.csv)按[程序集与命名空间](../../tests/compat/coverage/groups.csv)汇总 52,442 个直接公开声明。原先 3,512 条经复核后改派 803 条，剩余 2,709 条分属 [33 个专项](../../tests/compat/coverage/specialties.csv)。另有 [2,160 条受保护成员声明](../../tests/compat/coverage/protected.json)单列，未计入原分母。仅[28 个签名](../../tests/compat/coverage/intrinsics.csv)已索引到本批整数差分用例，其他 52,414 个在这套签名索引中没有用例。没有用例不能推断运行一定失败，已有用例也不能推断完整兼容。
- 集成首轮 67 项中，文本和宽整数两项因 MSVC 的 Platform=x64 令参考程序集写入 bin/x64 而找不到文件。测试工程显式指定 AnyCPU 后，在相同环境中分别复跑通过 8,233 行和 156,318 行。未修改原始期望。

在相同 VS x64 环境修复测试路径后，含加载和签名解析的联合 Release 回归为 70/70，增加带类型栈校验用例后为 71/71。另一独立 Release 安装树用安装后的头和库再次验证 Stock.dll，通过 16 个标量输入、11 行成功批次和 5 个异常批次。以上均早于多程序集方法调用扩展。开发回归允许已知拒绝，验收仍采用严格模式。

### 引入类型执行计划前的 13 个 C# 14 拒绝入口

在[真实参照的 IL](../../tests/compat/csharp14/reference.json)中按类型 Language14 和方法名定位，再核对[历史严格回归](../../tests/compat/language_host/strict-before-typed.json)的 Token 与失败阶段。当时下列 13 项均能解析且在 invoke 返回 5。最新结果见本页后文。遇到方法整体检查失败时，IL_0000 表示尚未进入指令校验。下表指向后续实现依赖，不能将它们解释为当前失败已全部归因于某一条操作码。

| 入口 | 真实编译结果及后续验证 | 主任务 |
| --- | --- | --- |
| ExtensionOperator、PartialConstructor | 构造 Digit 和 Sample，再访问实例字段。检查构造链、字段值及运算符调用。 | TASK-027、TASK-029 |
| NullAssignment、NullIndex | 对象和数组局部、void 辅助方法和有副作用的右操作数。空接收者必须跳过右侧和索引求值。 | TASK-026、TASK-027、TASK-031 |
| SpanReadOnly、SpanInference | ldtoken 读取编译器静态数据，再调用 RuntimeHelpers.CreateSpan 和闭合泛型方法。 | TASK-025、TASK-031、TASK-051 |
| SpanWritable、SpanEmpty | newarr 后进行 Span 或 ReadOnlySpan 隐式转换，分别检查写回及零长度。 | TASK-031 |
| LambdaModifiers、PartialEvent | 编译器缓存字段、ldftn、委托组合和 byref 参数。核对添加、调用、移除的副作用。 | TASK-027、TASK-033 |
| FieldProperty、CompoundAssignment、Increment | 属性、实例运算符方法和可变对象状态。检查实例接收者和重复读写的次序。 | TASK-027、TASK-029 |

ExtensionProperty、ExtensionMethod、ExtensionStatic 的通过证据只涉及普通静态调用。UnboundNameof 在目标 DLL 中已折叠为整数常量，不能作为泛型反射的执行证据。

### TASK-024 追加复验 · 多程序集解释执行

[加载上下文](../../tests/compat/loading/README.txt)在 MSVC x64 Debug 和 Release 独立各 3/3。新增方法入口按所有者线程操作，错误线程调用和卸载返回 8，卸载后句柄返回 2。同模块中转至需要类型初始化的方法在执行前返回 5。该次复验早于程序集引用环和卫星资源实现，未覆盖静态构造、托管加载事件和通用 GC 卸载语义，保留 ACTIVE。

[三个真实 DLL 的联合样本](../../tests/compat/linked/README.txt)在 SDK 10.0.403、10.0.14 实现和 MSVC x64 下运行。Root → Middle → Leaf 均以 0x06000001 声明 Evaluate。原始闭包 221 行含 101 个溢出，替换同名同版本 Leaf 后另有 2 行。微软独立进程与 NovaCLR 逐项核对。核对失败所在 MVID、方法 Token、IL 偏移及保留输出。错签名拒绝不影响后续合法方法。公开 C ABI 暂无此调用路径。

NovaCLR 的单调用预算 0 至 13 均在预期位置中断，14 成功。双调用 15 与 23 中断，24 成功。深度 1 和 2 被拒，3 成功。预算和深度来自 NovaCLR 约束，微软参照只提供 IL 和行为结果。联编图由解释器执行，额外回归验证不进入单映像 AOT 选择器。

### 2026-12-18 · 引入类型计划之前的联合复验

使用[开发指南](../development/DEVELOPMENT.md)中的 MSVC x64 Release、Ninja、SDK 扩展与跨目标配置，保留 Platform=x64 并加 NOVACLR_COMPAT_TESTS=ON。执行 `cmake --build $b --parallel 5` 和 `ctest --test-dir $b -j 4 --output-on-failure`。[原始 CTest 输出](../../tests/compat/windows-x64-release.txt)共 72/72 通过，含跨 DLL 调用、类型栈、扩展 AOT 和原有回归。日志中的构建路径只标识本次现场。C# 14 开发模式和严格模式同为 4 项实际正确、13 项已知拒绝，严格模式退出 1。不能据此宣布完整兼容。

用 cmake --install 安装到新目录后，单独运行 `python -B tests/compat/sdk/run.py --install $prefix`，再次核对 16 项标量、11 行成功批量和 5 项失败批次。安装的 novaclr.lib SHA-256 为 71461b332e498ff6f8a4a63c56fa47840371b3d69bdd39b17ca0c70f4ec71eae。本地[逐成员清单重建](../../tools/compat/coverage/README.txt)的 members.csv 长 15,371,909 字节，SHA-256 为 7cb4df98e67f9ab898fa82c95cbb040f2aa892857eee22f99a4851fed60bf420，三份汇总和仓库归档逐字节一致。

## 2026-12-18 · 同模块类型解释与增量差分

基线为 3b234c8 加本地工作区。Windows x64，MSVC 19.44，Ninja Release，.NET SDK 10.0.403。以下是作者联测及各组件作者隔离复跑，未进行独立接手验收。微软运行时单独生成预期行为。NovaCLR 公开入口沿用 i32 方法契约，不加载外部 VM。

| 任务 | 证据与实测范围 |
| --- | --- |
| TASK-024 | [内部加载](../../tests/compat/loading/README.txt)在 Debug、Release 各 4 项通过。循环程序集调用 4 组和显式卫星资源 4 组一致，仍拒绝转发环、外链资源、错误归属和失效句柄。没有托管回调和自动区域性回退。 |
| TASK-025、026 | [模块](../../tests/compat/typed_module/README.txt)、[签名](../../tests/compat/typed_signatures/README.txt)、[解码](../../tests/compat/typed_decode/README.txt)及[验证](../../tests/compat/typed_verify/README.txt)共用独立重建的 DLL。55 个有 IL 的方法均解码，17 个入口共 47 个可达方法，12 个变异拒绝。另有[公开调用负例](../../tests/compat/typed_negative/README.txt)的 8 个变异共 24 次拒绝，核对首错、输出保护及恢复。 |
| TASK-028 | [八种基本类型装拆箱](../../tests/compat/boxing/README.txt)通过 C11 入口执行 30 个方法共 690 行。630 次返回值一致，含 184 次类型测试。54 次 InvalidCastException、6 次 NullReferenceException 均核对失败位置与输出哨兵。原先直接装箱 Char、Boolean 和 UInt32 的状态 5 预期均已改为必须正确执行。 |
| TASK-027、029 | [实例](../../tests/compat/instances/README.txt)共 108 行含 6 个空引用异常。[虚槽](../../tests/compat/typed_dispatch/README.txt)核对 10 组映射和 84 个调用。仅同模块类继承，不涉及接口和泛型虚方法。 |
| TASK-030 | [异常处理](../../tests/compat/typed_handlers/README.txt)对照 .NET 10.0.10 的 22 项行为。两次除零分别捕获的异常引用不同。错误分区与身份等 16 个负例均拒绝。未覆盖 finally、filter、fault 和显式抛出。 |
| TASK-031 | [向量](../../tests/compat/vectors/README.txt)共 420 行含 277 个预期异常，覆盖一维数组、地址和间接读写。[静态数据](../../tests/compat/field_data/README.txt)的 5 组共 19 个整数对照，结合语言入口验证 Span。 |
| TASK-032、033 | [字符串](../../tests/compat/typed_strings/README.txt)共 1,176 次单行和 1,176 次批量，含 288 个预期异常。[委托列表](../../tests/compat/typed_delegates/README.txt)独立对照 66,640 对，实际调用和事件副作用见语言入口。 |
| TASK-049 | [清点工具](../../tools/compat/coverage/README.txt)从独立目录重建公开和受保护清单，三份公开汇总与归档逐字节一致。52,442 个公开声明中 52,414 个仍无该签名索引下的用例。另有 2,160 条受保护成员待分配和验证。 |
| TASK-050 | [原始严格矩阵](../../tests/compat/language_host/strict.json)从 4/17 升至 17/17。保持同一 CSharp14.dll 和参照摘要，确认新结果后再将原 13 项改为必过。[变体矩阵](../../tests/compat/language_variants/strict.json)含 Debug 和 Release 的 8 份 DLL，由 32/136 升至 136/136，另有 68 次旧名查找如期拒绝。未覆盖所有历史语言形式和特性组合。 |

首次联合构建暴露 Windows 将 Platform 复制成大写键、托管解决方案误收 x64 配置的问题。另一次并行编辑使异常参照已有 22 行、旧消费端仍为 21 行。去除托管子进程继承的目标平台并重建消费端后，90 项回归全部通过。原始宿主基线见[旧版严格记录](../../tests/compat/language_host/strict-before-typed.json)。新旧变体逐项核对 MVID、方法 Token 与期望值，保留[首次矩阵](../../tests/compat/language_variants/before-matrix.tsv)。

[外部 C11 验收](../../tests/compat/typed_sdk/strict.json)使用单独的 Release 构建，BUILD_TESTING=OFF。在空目录安装后只以安装头和静态库链接，按[复跑说明](../../tests/compat/typed_sdk/README.txt)逐项比对 17 个入口，严格模式通过。此处仅复验 Windows x64 解释执行。Wasm32、AOT、跨模块宿主及多种返回值仍未闭合，TASK-052 不能据此验收。

同一调用的可达方法受运行步数和深度约束，类型计划逐次创建，不支持托管对象跨越公开调用。尚未支持任意结构体、可空值、完整泛型约束、静态状态跨调用保留、异步和动态调用等语义。TASK-024 至 033、049 和 050 保持 ACTIVE，其余 TASK-034 至 048、051 至 053 仍为 TODO。

最终复验使用[兼容配置](../development/DEVELOPMENT.md)，额外开启 CoreLib、AOT、DHE、SDK 扩展及 Wasm CoreLib 输入。保留 Platform=x64，启用 NOVACLR_CSHARP14_STRICT，重新构建并运行 `ctest --test-dir $b -j 5 --output-on-failure`，[Windows x64 原始日志](../../tests/compat/windows-x64-typed.txt)共 91/91 通过。日志包含构建夹具、参照进程和拒绝测试，91 是测试目标数，不代表语言特性数或 BCL 行为覆盖率。

## 2026-12-18 · TASK-024 至 TASK-033 后续联测

基于 3b234c8 和本轮工作树。Windows x64，VS 2022 MSVC 19.44，C++17 与 C11，Ninja Release，.NET SDK 10.0.403。保持前次联合配置、Platform=x64 和严格模式，参照补丁按各夹具说明区分 10.0.10 与 10.0.14。这里记录作者联测和分组件隔离复跑，尚未做全项目独立接手。原 91 项回归及更早数字是各自阶段的快照。

### 公开宿主

| 范围 | 逐项结果及限制 |
| --- | --- |
| TASK-026、027 | [静态状态](../../tests/compat/statics/README.txt)四次重放共 156 次调用，220 行输入中 12 行按批次首错规则跳过，28 次预期错误。另有四次隔离复读。纯静态入口及中转调用均触发显式初始化。普通 Int32 可跨调用保存，异常后保留已发生写入，失败的类型初始化器不重跑。 |
| TASK-029 | [类虚槽](../../tests/compat/typed_dispatch/README.txt)84 次 ABI 调用与[非泛型接口](../../tests/compat/interfaces/README.txt)80 次调用通过。另查 3 槽、13 个接收者映射、3 个不合法 MethodImpl。没有泛型接口或跨模块虚派发结论。 |
| TASK-030 | [异常区域](../../tests/compat/typed_handlers/README.txt)与 .NET 10.0.10 对照 42 行，28 个反例。覆盖 leave、嵌套 finally、清理时替换原异常、throw null 和跨帧重抛，filter、fault 仍明确拒绝。 |
| TASK-031 | [Span 切片](../../tests/compat/span_slice/README.txt)14 个入口共 864 行。120 次正常返回，696 次 ArgumentOutOfRangeException 和 48 次 IndexOutOfRangeException。含数组构造、空视图、嵌套别名写回与恢复。 |
| TASK-032 | [动态字符串](../../tests/compat/dynamic_strings/README.txt)1,914 行、854 次异常和 1,914 个批次，验证两种 Substring、Concat、相等、判空、IndexOf(char)、空串身份、资源耗尽与恢复。 |
| TASK-033 | [委托](../../tests/compat/virtual_delegates/README.txt)真实 DLL 调用 56 次，含两个未捕获异常。覆盖虚目标、结构化相等、闭包、组合移除和多播异常中断。独立列表组件仍覆盖 66,640 对。 |
| TASK-050 | [严格矩阵](../../tests/compat/language_host/strict.json)17 项和[语义变体](../../tests/compat/language_variants/strict.json)136 项全部通过。[历史语言矩阵](../../tests/compat/language_history/summary.json)用同一 SDK 的 7.3、8、9、10、11、12、13、14 语言开关编译 Debug 与 Release 共 16 份 DLL。220 次调用与参照一致，16 次缺名拒绝、8 次低版本编译拒绝均符合预期。覆盖有限用例，未涵盖每种历史语言行为。 |
| TASK-052 | BUILD_TESTING=OFF 的独立安装树上，以同一静态库重新链接外部 C11 消费者。[17 项严格模式](../../tests/compat/typed_sdk/installed-summary.json)通过。[静态字段、动态字符串和异常的独立回放](../../tests/compat/typed_sdk/extra-summary.json)三组全部通过。所有报告记录安装头和库的 SHA-256，不需要从源码目录解析私有头。 |

### 组件与清单

| 范围 | 单独验证的能力 |
| --- | --- |
| TASK-024 | [内部加载上下文](../../tests/compat/loading/README.txt)独立 Debug 与 Release 均 4 项通过。13 种区域输入与 23 个键的 299 个值对照 ResourceManager.GetObject。资源流和基础值仍需与公开加载事件及更完整的区域性数据衔接。 |
| TASK-025 | [泛型约束](../../tests/compat/constraints/README.txt)实际闭合判断 532 组，124 组接受、408 组拒绝。另验真实 MethodSpec 和 11 个反例。[可赋值性](../../tests/compat/typed_module/README.txt)对照 81 组。当前受检计划的泛型调用实参仍限特定 Int32 形状。 |
| TASK-028 | [布局与复制](../../tests/compat/value_layout/README.txt)Windows x64 对照 11 种类型、30 个实例字段、7 个引用偏移，含嵌套、联合体、枚举和复制后的引用保活。尚未开放任意值类型入参及返回。 |
| TASK-034 | [浮点语义](../../tests/compat/floating/README.txt)MSVC x64 与 Wasm32 Node 各对照 161,621 行、13 个拒绝输入。NaN 只比较分类。尚未接入公开解释器或生成后端。 |
| TASK-035 | [GC 生命周期](../../tests/compat/gc_lifetime/README.txt)全量与增量回收各核对 24 项，含弱引用、终结排队、复活与依赖句柄。终结由测试程序领取，未执行通用托管 Finalize。 |
| TASK-037 | [Monitor](../../tests/compat/monitor/README.txt)优化版隔离复跑 12 轮，每轮 17 项 .NET 对照，另验四线程竞争、阻塞根和递归深度。仍需托管对象与同步 API 绑定。 |
| TASK-049 | [分层用例表](../../tests/compat/coverage/evidence.csv)记录 31 个真实调用和 41 个组件签名，重复 2 个。公开声明中 52,411 条未建立托管调用索引。[2,160 个受保护声明](../../tests/compat/coverage/family-tasks.csv)分派到 24 个任务，16 项派生类调用仅有微软参照。新增动态字符串和切片的宿主证据尚未逐个回填签名索引。 |
| TASK-051 | [解码与访问审查](../../tests/compat/typed_decode/coverage.tsv)两份 IL 清单各 203 种编码，162 种通过解码探针。仅对该 17 入口的独立插桩解释器观察到 446 步、54 种编码。探针数、访问次数均不能代表应用执行覆盖率。 |

### 首次失败与复验

MSVC 将 value_layout 的常量条件报告为 C4127，已换用编译期分支。独立插桩工程曾误作根子目录导致重复创建 novaclr，移除注册后显式恢复 BUILD_TESTING=ON 再配置。历史语言回放曾与重新链接宿主重叠，宿主执行异常退出，随后独立复制并核对摘要后，同一 DLL 和完整重建均通过。静态字段消费端最初尝试并存两个上下文，按 ABI v1 改为销毁后重建。消费端更新后的旧回放夹具因摘要变化正确拒绝，重新 prepare 后独立 replay 通过。

以上证据尚未满足完整框架、全部语言行为或多个目标后端一致性要求。对照[任务表](TASKS.md)继续跟踪各项缺口。

重建后执行 `ctest --test-dir $b -j 5 --output-on-failure`，[Windows x64 Release 全部 106 个测试目标通过](../../tests/compat/windows-x64-state.txt)，耗时 189.38 秒。计数含参照生成、负例、内部组件和公开调用。全部通过只证明本次配置与所列场景。

## Windows x64 实测补充，映像静态状态、值类型与框架增量

作者自检和分目录隔离复跑，基于 3b234c8 加未提交工作区。Windows x64，MSVC 19.44.35229，CMake、Ninja，.NET SDK 10.0.403。不同夹具按其复跑说明分别固定 Microsoft.NETCore.App 10.0.14 或 10.0.10。以下分项用于定位证据，不把多个补丁汇成一个发布基线。手工复验从[增量构建与安装命令](../development/DEVELOPMENT.md)开始。

| 任务 | 实测主体和范围 |
| --- | --- |
| TASK-024 | [内部加载上下文](../../tests/compat/loading/README.txt)真实映像回调及结果 22 行，额外 10 个资源值。显式已加载高版本策略另对照 10 个场景、28 行。跨程序集初始化和活动帧卸载待接通。 |
| TASK-025 | [约束组件](../../tests/compat/constraints/README.txt)闭合资格 9766 组、真实 MethodSpec 两个及 20 个负例。另对照 150 份变体声明，77 份加载，73 份 TypeLoadException。 |
| TASK-026、027 | [跨入口引用](../../tests/compat/static_refs/README.txt)通过同 DLL 双加载与上下文重建，400 次公开调用、448 行提交、12 次预期初始化异常。覆盖字符串、数组、类实例、委托、捕获对象和混合初始化。[模块初始化](../../tests/compat/module_init/README.txt)在两次上下文中各加载四份同名映像。38 次调用、62 行，12 次预期失败均定位于 Bootstrap.Divide 的 IL_0005，首个无字段方法也执行初始化。[volatile.](../../tests/compat/volatile_exec/README.txt)限单线程 27 行，另有 5 个类型身份与签名拒绝。 |
| TASK-028 | [结构体](../../tests/compat/struct_exec/README.txt)21 个方法、252 行、21 个批次。另有 [sizeof](../../tests/compat/sizeof_exec/README.txt)10 个本地布局和 4 个拒绝，[宽字段](../../tests/compat/wide_struct/README.txt)13 个入口、4212 行。内部[值布局组件](../../tests/compat/value_layout/README.txt)比对 22 个类型、62 个字段及 7 个引用槽，托管方法仍不允许引用载荷。 |
| TASK-029 | [接口分派](../../tests/compat/interfaces/README.txt)165 次普通调用和 4 个冲突，受约束调用 14 次直接及 21 次装箱。[盒内回调](../../tests/compat/boxed_dispatch/README.txt)156 行、13 个批次，检查盒子别名及原值独立。 |
| TASK-030 | [异常处理](../../tests/compat/typed_handlers/README.txt)72 行、38 个反例，覆盖跨帧先筛选后展开、辅助函数异常、过滤器改写局部和 fault 仅异常触发。 |
| TASK-031 | [数组操作](../../tests/compat/array_ops/README.txt)23 个入口、3146 行，其中 2888 次预期异常。保留一维 Int32、受检槽位和原有 Span 切片边界。 |
| TASK-032、033 | [字符串](../../tests/compat/dynamic_strings/README.txt)7225 行、3316 次预期异常、7225 个批次，包括序数重载及空串查找顺序。[委托宿主](../../tests/compat/virtual_delegates/README.txt)128 次调用含 18 个未捕获异常。另单测 66640 对调用列表和 RemoveAll。 |
| TASK-034 | [宽数值宿主](../../tests/compat/number_exec/README.txt)31 个方法、11191 行、1201 次异常，ckfinite 另 361 行、19 次异常。静态宽字段三次加载各 18 次调用，含 12 个批次。公开参数和返回值仍为 Int32。 |
| TASK-035 | [GC 组件](../../tests/compat/gc_lifetime/README.txt)显式分代 19 行，多重终结登记和复活组合两种模式各 42 行。原布尔登记只触发一次终结，实测重复登记两次后应触发三次，已修正。未验证托管终结线程。 |
| TASK-036 | [反射目录](../../tests/compat/reflection/README.txt)15605 行含 18 次公开调用，另有 7 个反例。31 个特性挂载、15 个参数结果和 15 个损坏副本，不实例化特性。 |
| TASK-037、038 | 保留 [Monitor](../../tests/compat/monitor/README.txt) 原回归。[任务及令牌](../../tests/compat/tasks/README.txt)每轮 34 行，另查八线程竞争及继续链。仍未执行真实 async 状态机。 |
| TASK-039、040 | [整数容器](../../tests/compat/collections_runtime/README.txt)10605 步。[延迟查询](../../tests/compat/linq/README.txt)8522 条组件轨迹，包括终止、早退、释放时序及索引源。[LINQ 公开调用](../../tests/compat/linq_exec/README.txt)九个无谓词终止方法及捕获入口，120 行、30 个批次。 |
| TASK-041、042 | [UTF-8 组件](../../tests/compat/encoding/README.txt)38434 步，另验全部 1112064 个标量。[日历公开调用](../../tests/compat/calendar_exec/README.txt)遍历 1 至 9999 年，139986 组合法值，另 64 组样本。 |
| TASK-043、044 | [导入许可组件](../../tests/compat/interop/README.txt)15 条元数据及 5 组算术，未加载外部模块。[同步内存流](../../tests/compat/streams/README.txt)133 个序列、3963 行，包含短读、重叠和异常。 |
| TASK-045、046 | [URI 组件](../../tests/compat/uri/README.txt)581 行，无网络传输。[Windows 摘要组件](../../tests/compat/hashing/README.txt)三个 SHA-2 算法、15 组公开输入及 3 条释放对照，不含证书、密钥及托管绑定。 |
| TASK-047、048 | [JSON 令牌读取](../../tests/compat/json/README.txt)2351 份输入、17053 个令牌，1767 份语法错误。[Windows 子进程](../../tests/compat/process/README.txt)每轮 34 项，使用合成环境。均为内部组件。 |
| TASK-049 | [签名索引](../../tests/compat/coverage/evidence.csv)按程序集身份、类型、种类、名称和签名去重。Ref 10.0.14 共 52442 条公开声明，102 条有托管调用用例，87 条有组件用例，重合 29 条，合计 160 条。2160 条受保护声明中有 29 条仅有微软参照，尚无 NovaCLR 托管调用索引。 |
| TASK-050、051 | [17 个语言入口](../../tests/compat/language_host/strict.json)与[136 个语义变体](../../tests/compat/language_variants/strict.json)严格比对。两份静态清单出现的 [203 种编码](../../tests/compat/typed_decode/coverage.tsv)均有解码探针，语言样例实际执行 446 步、54 种编码。额外公开调用包括[托管 calli](../../tests/compat/calli_exec/README.txt)56 次、[帧内存](../../tests/compat/block_exec/README.txt)50 行与 10 批，以及[类型化引用](../../tests/compat/typedref_exec/README.txt)48 行与 12 批。未验证所有指令组合和内部调用。 |
| TASK-052 | 独立 BUILD_TESTING=OFF 静态库的 [17 项公开宿主](../../tests/compat/typed_sdk/installed-summary.json)、[三组回放](../../tests/compat/typed_sdk/extra-summary.json)、[四个 C11 客户端的 14 次独立运行](../../tests/compat/typed_sdk/values-summary.json)均通过。安装库 SHA-256 为 `60d86ea7f2828f3e5f5ab718f23a77640f23144bd9649dbb9b01eb6b5eb974f2`。Wasm32 与 AOT 没有同等覆盖。 |
| TASK-053 | 按[复验命令](../../tools/compat/coverage/README.txt)生成的[预检摘要](../../tests/compat/coverage/preflight-summary.json)和[任务分项](../../tests/compat/coverage/preflight-counts.csv)仍阻断发布，退出 3。52340 条公开声明及 2160 条受保护声明缺少托管调用索引。54500 行 members.csv 的 SHA-256 为 `84e8ed69fde45baf30f42f217552bed31e7e43b5e3eacbc07ae6f49b3d893dca`。缺少用例不能直接判为实现缺失。 |

首次 118 项联测有四项失败。静态引用旧消费者按两列读取新三列行头，值布局报告池耗尽，反射接受损坏输入。统一快照重编后这三项通过，后两项未单独确定根因。原拒绝用例 conv.r4 已成为合法操作，保留其原始 IL 做正例。后续验证 localloc 时发现宿主将类型验证错误覆盖成更早的标量拒绝位置，已改为同方法内采用验证推进后的实际位置。[134 项中间回归](../../tests/compat/windows-x64-images.txt)随后通过。localloc 接入后也转为正例，保留尚未支持的 break 拒绝及输出保持检查。安装回放首次缺少 fault.dll，已将其与原 DLL 一并准备和校验。未执行任何发布或推送。

### Windows x64 联合复验与 SDK 自检

在 141 项联测中，旧 LINQ 消费者的前 7964 行匹配，新增数组用例从第 7965 行起失败。重建后以同一份输入重放，8522 行全部匹配。输入 SHA-256 为 `c82f332356f203cbb108f22bd84a76a909e7ca6951255e0d86892eb6263c6448`。按[开发指南](../development/DEVELOPMENT.md)配置 Release，在带 CoreLib、Wasm CoreLib 样本、标量 AOT、DHE、SDK 扩展和严格语言比较的构建树运行 `cmake --build $b --parallel 6`、`ctest --test-dir $b -j 5 --output-on-failure`，[143 项联合回归](../../tests/compat/windows-x64-execution.txt)全部通过，耗时 279.73 秒。Wasm 数据检查不等于在浏览器内执行。

`python -B tests/host/verify_install.py --toolchain msvc` 的 Debug 和 Release 各通过 29 项，各自另过 4 项外部 C11 检查。`python -B tests/replay_native.py` 通过 22 项记录复验。对预检做反例时，将 statics 的退出码改为 1 而保留 accepted，旧预检误通过。已增加退出码、语言基线与开发包身份一致性检查。`python -B tests/compat/coverage/test_preflight.py` 的四组用例通过，重跑成员预检后摘要和分项相同。上述结果均为工作树作者自检。

单独打包 dev.20261218.1 后解压至新目录。由解压的同一份头库通过[语言基线](../../tests/compat/typed_sdk/zip-check-summary.json)、[扩展回放](../../tests/compat/typed_sdk/zip-extra-summary.json)、[值回放](../../tests/compat/typed_sdk/zip-values-summary.json)及[17 组实时差分](../../tests/compat/typed_sdk/zip-suites-summary.json)。其中受约束接口 14 次直接调用、21 次装箱调用。该组测试与 CTest 共享用例，不累加覆盖率。文件摘要和重跑方法见[开发包自检](../../tests/compat/typed_sdk/README.txt)。仅供本地开发。

### 闭合泛型、跨程序集初始化与 SDK dev.20261218.3

本节为 3b234c8 加未提交工作树的 Windows x64 作者自检，MSVC 19.44、Release、.NET SDK 10.0.403。链接的用例和报告以本次重建为准，前节数字记录历史结果。各专项的微软进程只生成参照。公开宿主在原有 ABI v1 下调用编译出的标准 DLL，内部组件单独列出。

| 任务 | 执行边界与验证 |
| --- | --- |
| TASK-024 | [内部加载组件](../../tests/compat/loading/README.txt)首次回调选版 15 个场景、62 行。显式启用[跨程序集类型初始化](../../tests/compat/linked/README.txt)，三个映像中同号的类型初始化器和字段按模块身份隔离。比较正常路径、首次及缓存失败、预算中止后重试和深度边界。未启用时保持默认拒绝。 |
| TASK-025、029 | [约束组件](../../tests/compat/constraints/README.txt)新增 2352 个闭合样本，601 个通过、1751 个拒绝。[公开泛型执行](../../tests/compat/generic_exec/README.txt)两份 DLL 共 18 个入口、162 次单项及 18 批共 324 行，包含隐式与显式接口方法的相反调用顺序。[受约束槽](../../tests/compat/interfaces/README.txt)另测 15 个歧义和重抽象路径。 |
| TASK-026、051 | [尾调用](../../tests/compat/tail_exec/README.txt)普通递归 63 次成功，64 次触发深度限制。尾递归 90908 次成功，90909 次在 IL_0001 预算耗尽。首次重放有 2 个合法共享 ret 用例被拒绝。复现后保留 ret 的控制流，扩展托管间接尾调用。更新后 26 个微软返回值匹配 24 个，2 个触发资源限制，另核对 3 次目标除零和 5 个非法方法。 |
| TASK-027、028 | [普通类及结构体宽字段](../../tests/compat/wide_struct/README.txt)21 个方法、6804 行，102 次预期异常。4 个取址用例按范围拒绝。[含引用字段的顺序结构体](../../tests/compat/ref_struct_exec/README.txt)12 个方法、1728 行，72 个异常批次。局部副本不承担 GC 压力验证。 |
| TASK-030 | [多段异常表](../../tests/compat/typed_handlers/README.txt)80 行与 .NET 10.0.10 相符，46 个错误输入被拒绝。将 21 条子句分为 2、1、18 时，参照只激活首段 2 条，NovaCLR 同时检查后续段的结构。 |
| TASK-031 | [栈内存](../../tests/compat/block_exec/README.txt)80 个单项和 16 批，覆盖动态长度、非零偏移、子调用切片、只读别名及预算失败恢复。 |
| TASK-032、033 | [字符串](../../tests/compat/dynamic_strings/README.txt)新增 13 个重载，合计 8833 行、4247 个预期异常及 8833 批。[委托](../../tests/compat/virtual_delegates/README.txt)192 次公开调用含 40 次未捕获异常，含独立调用列表、克隆和数组组合。 |
| TASK-035、036 | [GC 组件](../../tests/compat/gc_lifetime/README.txt)可变句柄两种模式各 32 个观测及 8 个拒绝。[反射组件](../../tests/compat/reflection/README.txt)53 条挂载、23 条特性数据、2 种范围拒绝和 29 份变异。未执行特性构造器。 |
| TASK-037、038 | [Monitor 中断](../../tests/compat/monitor/README.txt)和[任务等待与展开](../../tests/compat/tasks/README.txt)各跑 3 轮，每轮分别为 22 和 52 行。均为原生组件。 |
| TASK-039、040 | [延迟集合运算](../../tests/compat/linq/README.txt)11600 条组件轨迹，含连续 Union 和空左侧释放顺序。[数组 LINQ](../../tests/compat/linq_exec/README.txt)通过 17 个重载、18 个入口、360 个单项和 54 批公开调用。 |
| TASK-041、044 | [三种编码](../../tests/compat/encoding/README.txt)共 117836 步，每种另验 1112064 个标量。UTF-16 跨块回退时分开记录消耗和需重放的字节。[内存流](../../tests/compat/streams/README.txt)305 个序列、5700 行，含 1431 次异常。两组均为组件。 |
| TASK-049、053 | [用例索引](../../tests/compat/coverage/evidence.csv)含 126 个托管签名、88 个组件签名、29 个重合。[成员预检](../../tests/compat/coverage/preflight-summary.json)退出 3。52316 个公开及 2160 个受保护声明没有托管调用索引，其中 TASK-024 至 033 共 2535 项。成员清单 SHA-256 为 `3c79a12414b7d3b6dc1eb70a40c47c689b56cb6937c657ad2f88b8f6cdbcd266`。 |
| TASK-052 | [安装树与解压副本](../../tests/compat/typed_sdk/README.txt)分别核对 17 个语言入口、3 个扩展及 4 个值客户端。解压副本另过 [19 组实时差分](../../tests/compat/typed_sdk/zip-suites-summary.json)。每组独立复制安装头库重新编译，和 CTest 的相同输入不重复计算。 |

首次 146 项联测时，泛型、编码、内存流、Monitor 与 LINQ 的测试程序和输入生成器在不同时刻更新，5 项失败。后续使用空的构建目录重新生成所有消费者。SDK 自检曾给 extra.py 传入尚未支持的夹具摘要参数，补齐输入核对后用错误摘要复现拒绝，再以真实摘要回放。

使用[增量兼容验证](../development/DEVELOPMENT.md)的 Release 配置，打开严格语言比较、CoreLib、Wasm CoreLib 样本、标量 AOT、DHE 和 SDK 扩展。执行 `cmake --build $b --parallel 5`、`ctest --test-dir $b --output-on-failure -j 5`。首次新目录 147 项全部通过，227.49 秒。扩展共享返回与受检间接尾调用后重新构建，[最终联合回归](../../tests/compat/windows-x64-closed.txt)147 项全部通过，317.41 秒。两轮构建时还有其他并发作业，用时不能用于性能对比。

最终 [17 个严格语言入口](../../tests/compat/language_host/strict.json)与 [136 个变体](../../tests/compat/language_variants/strict.json)均通过，宿主摘要相同。`python -B tests/host/verify_install.py --toolchain msvc` 的 Debug 和 Release 分别通过 29 项及 4 项外部消费检查。`python -B tests/compat/coverage/test_preflight.py` 通过 4 组，包括对 19 个实时专项的 C11 文件和驱动摘要检查。成员索引缺口未消除。上述检查未授权发布，也未完成跨平台与后端一致性验收。

### 泛型静态状态、跨映像调用与四字节引用槽

2026-12-18 在 3b234c8 加未提交工作树上自检。Windows x64，MSVC 19.44、CMake、Ninja Release、SDK 10.0.403。真实参照分别固定 Microsoft.NETCore.App 10.0.10 或 10.0.14，各夹具记录具体版本。表中的公开调用均从 C ABI v1 进入 NovaCLR 解释器。组件行不计作托管绑定覆盖。

| 任务 | 本次验证 |
| --- | --- |
| TASK-024 | [内部联编](../../tests/compat/linked/README.txt)验证模块优先、BeforeFieldInit、递归及失败缓存。Root 经 Middle<T> 调 Leaf<T>，两套各 65 行及 1 行初始化。检查不同程序集身份、同名错重载、约束、调用方上下文、预算和溢出来源。限定精确身份和单个 Int32 方法实参，未扩展公开加载 ABI。 |
| TASK-025、026 | [泛型声明类型](../../tests/compat/generic_owner_exec/README.txt)最初 0/16，特化后 14/16，修复字符串默认值后 18/18，再保留私有异常工厂的 18/21 失败，分离调用者与 Span 投影条件后 21/21，含单次和批量共 378 行。[交叉投影](../../tests/compat/typed_signatures/README.txt)另过 35 次单次调用和 5 批。[函数指针](../../tests/compat/fnptr_local/README.txt)验证 35 个结果、1 个托管异常、6 个拒绝及恢复。 |
| TASK-027 | [泛型静态字段](../../tests/compat/generic_static_exec/README.txt)19 个入口，35 次单项、2 批共 41 行。包含跨入口共享、不同闭合类型隔离、递归和 3 次初始化失败。只读字段须由同一闭合类型的初始化器写入。 |
| TASK-028、031 | [顺序结构体数组](../../tests/compat/struct_array_exec/README.txt)19 个入口、1900 行，含越界 267、空引用 50、负长度 30 次。[跨调用别名](../../tests/compat/value_layout/README.txt)100 个成功结果，25 次静态持有数组被拒。[Int32 数组](../../tests/compat/array_ops/README.txt)45 个入口、7020 行含 5994 次预期异常。 |
| TASK-029、030 | [受约束接口](../../tests/compat/interfaces/README.txt)新增 58 个返回和 6 个异常，独立静态抽象声明不干扰实例槽。[异常表](../../tests/compat/typed_handlers/README.txt)93 行，另拒绝 48 个负例，包括非异常类型和越界令牌。 |
| TASK-032、033 | [字符串](../../tests/compat/dynamic_strings/README.txt)52 个入口、12082 行含 6090 个异常，带比较选项的新增重载限 Ordinal。[委托](../../tests/compat/virtual_delegates/README.txt)232 个调用含 40 个异常，验证静态首参绑定、局部数组在正常和异常退出时的回收。 |
| TASK-035、036 | [GC](../../tests/compat/gc_lifetime/README.txt)验证 14 种原始数组和 UTF-16 串的固定、空值、换绑及回收。Windows 与 Node Wasm32 组件复跑，后者含 O0、O2，两个指针宽度向量用独立 32 位载荷对照。[反射](../../tests/compat/reflection/README.txt)642 行加 9 个反例，限同模块签名与约束。 |
| TASK-037、038、040 | [任务组件](../../tests/compat/tasks/README.txt)每轮 84 项含固定工作线程、排空、取消和上下文传播。[查询组件](../../tests/compat/linq/README.txt)13284 项事件跟踪。[公开 LINQ](../../tests/compat/linq_exec/README.txt)22 个重载，506 次单项及 69 批，Average 未对照完整双精度位模式。 |
| TASK-049、053 | [成员证据](../../tests/compat/coverage/evidence.csv)150 个托管签名、88 个组件签名，31 个重合。运行[预检](../../tools/compat/coverage/README.txt)退出 3，52292 个公开及 2160 个受保护声明缺少托管调用索引。[分组统计](../../tests/compat/coverage/preflight-counts.csv)中 TASK-024 至 033 共 2516 项。核对全部分表的哈希，按索引拼回 54452 行，与 members.csv 一致，SHA-256 为 `373575971d37434619fd5e088c6cc9947d2d815469917bbb0d39f209d97299c2`。 |

并发开发时首次 152 项复跑有 8 个失败，涉及泛型、结构体数组、LINQ、任务、布局、接口及验证器。代码与夹具在构建过程中发生更新。扩展到 156 项时旧的联编二进制仍失败，重编程序和调用方后单项复跑通过，整套在修复 Wasm32 前通过 156/156。

最终使用[开发指南](../development/DEVELOPMENT.md)的联合 Release 配置重编，开启严格语言、兼容、CoreLib、Wasm CoreLib 夹具、AOT、DHE、SDK 扩展等选项。执行 `cmake --build $b --parallel 5`、`ctest --test-dir $b --output-on-failure -j 5`。[最终日志](../../tests/compat/windows-x64-owners.txt)中 156 项全过，307.82 秒，期间有并行构建，不能据此比较性能。[17 个语言入口](../../tests/compat/language_host/strict.json)和 [136 个变体](../../tests/compat/language_variants/strict.json)全部匹配。独立执行 `python -B tests/host/verify_install.py --toolchain msvc`，Debug 和 Release 各通过 29 项及 4 个外部 C11 消费者。预检自测 6 组通过，重新生成报告后 5 份清单摘要一致。30 项任务仍为 ACTIVE。

#### TASK-052 的安装回放与 Wasm32 实跑

[普通安装](../../tests/compat/typed_sdk/installed-suites-summary.json)与 [dev.20261218.7 解压包](../../tests/compat/typed_sdk/zip-suites-summary.json)各自通过 23 组现场差分。每处另验 17 个严格语言入口、3 个扩展和 4 个值客户端。包的独立摘要与准备步骤见[安装复验](../../tests/compat/typed_sdk/README.txt)。

使用 Emscripten 3.1.56、Node v26.13.0 和 10.0.14 工具包，在 Wasm32 上重编根静态库的 55 个源文件。首轮泛型声明类只有 11/21，Record 等入口触发 64 位布局限制。按目标槽宽布置后泛型调用通过，但用高两位编码池种类会丢失高位已占用的字符串编号。StructArray 的 Zero(1, 1) 首项预期 4877，在 Make 的 IL_0033 得到状态 7。改用值池内的四字节索引后整组通过。扩展宽字段测试时未创建项目父目录导致生成失败，修正后从空目录复跑。

[两端报告](../../tests/compat/typed_sdk/wasm-summary.json)的 11 组分别用同一份 DLL 和输入在 Windows x64 静态库及 Node Wasm32 静态库上执行。包含含引用的结构体 1728 行、宽字段 6804 行、泛型声明类及静态字段、函数指针局部、结构体数组、LINQ、整数数组、动态字符串、异常处理及虚委托。首次受信报告摘要为 `fc8cf1edcdb7b2943275d1cded60abda5159df2f28048a9f0220e3ed193d86bc`。文件复核通过，换错库或全零摘要均被拒绝。此项只验证静态解释器，不含 AOT、浏览器端、托管回调或完整应用。

#### TASK-050 的跨目标语言矩阵

按[安装复验](../../tests/compat/typed_sdk/README.txt)运行 `language_wasm.py`，实际使用前述 Wasm32 静态库、独立 Windows 安装及同一份 language_host/host.c。[双端报告](../../tests/compat/typed_sdk/language-wasm-summary.json)记录所测的 24 份 DLL、参照、宿主及 Wasm 输出摘要。Debug 和 Release 的 8 份 C# 14 变体各 17 个结果一致，另有 68 个旧名被拒。C# 7.3 至 14.0 的历史开关在两种配置下共 16 份 DLL，220 个结果及 16 次缺失名称的拒绝一致。复核输出时逐行比对阶段、状态、值与诊断，只有换行符归一化。以上使用 .NET 10 SDK 的语言版本开关，没有验证历史 SDK 或全部语言特性。

## 2026-12-18 · TASK-024 至 TASK-053 优先调用差分

作者自检，基于 3b234c8 加工作树，Windows x64 MSVC 19.44 Release、Ninja、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。按[复跑说明](../../tests/compat/priority/README.txt)执行验证器、插桩宿主及普通宿主。先复现键值数组重复键排列差异、类型句柄及字符局部量拒绝。修复后 247 个入口通过。加入异常目录、原生整数、对象类型与解构后 343 个通过。本地异常向直接基类转发消息及内部异常曾在 IL_001D 被拒，增加构造链验证后通过。新增比较方式测试在 IL_0000 暴露枚举局部量未投影，修复运行库类型校验后重建。同一份 DLL 在独立重链和 CMake 两种构建下分别通过最终 361 个入口、1805 组输入。另有 34 类内建变异和 5 项句柄替换被拒。

[归档](../../tests/compat/coverage/priority-summary.json)和[执行站点](../../tests/compat/coverage/priority-sites.csv)记录 2834 个入口与外部站点组合，合并为 1502 个 IL 站点、962 个不同声明。与此前 150 个托管声明重叠 36 个，净增 926 个。[原生整数运算符](../../tests/compat/priority/native_ops/README.txt)与[对象引用身份](../../tests/compat/priority/object_refs/README.txt)两份独立映像分别贡献 16 个及 1 个新声明，合计净增 943 个。全局公开声明已有托管索引 1092 个，受保护声明 1 个。[成员预检](../../tests/compat/coverage/preflight-summary.json)仍缺公开 51350 个、受保护 2159 个，共 53509 个。预检退出 3。缺少索引只说明未建立该类证据，已有索引也不能证明全部输入语义符合规范。

| 任务 | 原缺口 | 本次新增索引 | 剩余缺口 | 后续核对 |
| --- | ---: | ---: | ---: | --- |
| TASK-024 | 162 | 15 | 147 | 装载上下文、资源与卸载 |
| TASK-025 | 7 | 6 | 1 | MakeTypedReference 字段链、非 Int32 目标 |
| TASK-026 | 151 | 104 | 47 | 变参、类型及地址传播 |
| TASK-027 | 10 | 9 | 1 | Finalize 与终结调度 |
| TASK-028 | 310 | 61 | 249 | 通用元组、装箱及可空值类型 |
| TASK-029 | 4 | 4 | 0 | 泛型调度及方差的行为验收 |
| TASK-030 | 329 | 173 | 156 | 特殊构造、异常参数与跨后端展开 |
| TASK-031 | 648 | 193 | 455 | 比较器、多维数组及更多元素类型 |
| TASK-032 | 448 | 75 | 373 | 区域性、Rune 与 StringBuilder |
| TASK-033 | 447 | 6 | 441 | 开放委托、泛型委托及动态调用 |

[跨模块联编](../../tests/compat/linked/README.txt)验证同模块与跨模块 MethodSpec 交替、递归与预算。[反射组件](../../tests/compat/reflection/README.txt)验证声明类型和方法双作用域局部量，共 1984 条差分及 15 项拒绝。[堆字段复制](../../tests/compat/gc_lifetime/README.txt)验证 91 对重叠及非重叠区间，在三种回收模式下各有 182 行。[任务与上下文](../../tests/compat/tasks/README.txt)验证每轮 127 项，包含父任务句柄释放后的取消、通知和执行上下文。这些组件测试均未直接计入托管声明。

[本地 SDK](../../tests/compat/typed_sdk/README.txt)使用 dev.20261218.8。第一次候选在 StringComparison 修复前冻结，已停止验证并保留原始现场。重新构建普通安装和独立开发包。两端各通过 17 个严格语言入口、3 个扩展客户端、4 个值客户端和 23 组实时差分。用各自头库单独编译优先组 C11 客户端，两端 1805 次调用一致。ZIP 含 10 个文件，CRC 和解压前后内容通过，SHA-256 为 `277c00542e4f3b90d6f4871bbfafa7ee08dc2d3ac222c5d73025041bd64792d4`。这只核验本地 Windows x64 标量开发包。

另在全新目录执行 `python -B tests/host/verify_install.py --toolchain msvc`，Debug 与 Release 各通过 29 项及 4 个外部 C11 消费者。`python -B scripts/check_docs.py --all --toolchain msvc` 通过资料、契约、原生声明、参考值与协议检查，`python -B tests/replay_native.py` 通过 22 项离线回放。上述结果属于作者自检，未做独立接手或产品性能判定。

[Windows 与 Wasm32](../../tests/compat/typed_sdk/wasm-summary.json)在冻结源树上重编 65 个运行库对象，使用 Emscripten 3.1.56 和 Node v26.13.0，11 组双端结果通过。实际报告 SHA-256 为 `19211c067f9905eab4943d83d8f9d683f7823995478e1ad779dc17c3690bd061`。[优先组跨端复验](../../tests/compat/typed_sdk/priority-wasm.txt)另用原始 Priority.dll，对 Windows 的默认换行参照通过 1800/1805，差异全在 PlatformLines。微软 .NET 10.0.14 显式 LF 参照仅改变这五组期望，Wasm32 对该参照通过 1805/1805。保留 Windows 原始差异，不据此推断浏览器或 AOT 成功。

同批[语言矩阵](../../tests/compat/typed_sdk/language-wasm-summary.json)以 24 份 DLL 复验 Windows x64 和 Node Wasm32。C# 14 变体 136 次、历史语言开关 220 次结果匹配，旧名或缺名各 68、16 次按预期拒绝。报告 SHA-256 为 `0bef215f1ed14de4a0ab94888f82438a05aecfceb9674d06fd05fcfec32db491`。这批测试只覆盖当前 SDK 所构建的用例。

[前后清单核对](../../tools/compat/coverage/compare_runs.py)以 10.0.14 参考包上轮 54452 个缺项为起点，本轮 53509 个，逐条核对全部 943 个新增声明。优先组 2516 条中 646 条补齐了索引，1870 条仍缺，后续各任务共新增 297 条。19 个来源共 1249 条证据，托管 1132 条、组件 88 条、仅参照 29 条。组件和仅参照不抵扣托管缺项。前后对照和优先轨迹的各 7 项测试、6 项预检自测与完整来源重放均通过。

### 同批全量回归

并行修改期间首次运行 159 项，旧宿主读取新异常与任务夹具时两项失败。下一次 162 项中只有 StringComparison 枚举局部量在旧优先组宿主上失败，保留首次拒绝，未将分轮结果相加。修复并加入单独的显式对象调用后，从空目录按[联合配置](../development/DEVELOPMENT.md)使用 MSVC x64 Release、Ninja，开启严格语言、兼容组、CoreLib、Wasm CoreLib 夹具、AOT、DHE 和 SDK 扩展。执行 `cmake --build $b --parallel 6` 再运行 `ctest --test-dir $b --output-on-failure -j 6`。[全量输出](../../tests/compat/windows-x64-priority.txt)记录 163/163 通过，用时 457.45 秒。计时受同时进行的构建和复验影响，不能作性能数据。预检仍有 53509 条缺项，30 个任务均保持 ACTIVE。

## 2026-12-18 · 以 1870 条优先缺项为起点的联合复验

作者自检，基于 3b234c8 加工作树。Windows x64 MSVC 19.44、Ninja、Release、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。按[优先组说明](../../tests/compat/priority/README.txt)构建三个宿主。497 个入口第一次联测有 46 个失败，涉及字符串绑定、字段引用写入、特殊异常类型以及布尔与窄整数局部量。补齐签名、验证器、执行器及附加用例后，使用同一份新映像从头运行。普通及插桩 C11 宿主均通过 507 个入口、2535 组输入。验证器拒绝 55 类内建变异和 5 种句柄替换。另用[无显式转换的 IL](../../tests/compat/priority/narrow/Program.cs)验证 5 种局部量，每个宿主 25 组通过，不计为 BCL 成员。

[执行站点](../../tests/compat/coverage/priority-sites.csv)记录 4102 组入口与外部位置，按 IL 位置去重为 2589 个，按完整声明去重为 1440 个。前批主组的 962 个声明全部保留，本次主组与前批所有托管来源重叠 968 个，净增 472 个。[显式跨度组](../../tools/compat/coverage/span_refs.py)另外贡献 51 个新声明。按[前后对照](../../tools/compat/coverage/compare_runs.py)核对同一清单下的所有缺项及当前托管见证。原有 1093 个托管声明全部保留，新增公开 522 个、受保护 1 个。其中 TASK-035 新增 5 个、TASK-036 新增 1 个。20 个来源的 1778 条记录中托管 1661 条、组件 88 条、仅参照 29 条。仅托管见证抵扣缺索引数量。

| 任务 | 原缺项 | 净增声明 | 剩余缺项 | 现有证据和限制 |
| --- | ---: | ---: | ---: | --- |
| TASK-024 | 147 | 25 | 122 | AppDomain 当前域、数据隔离和部分策略，未验证完整加载上下文 |
| TASK-025 | 1 | 1 | 0 | MakeTypedReference 受检字段路径，终点限 Int32 |
| TASK-026 | 47 | 24 | 23 | 原生整数乘法及解析等，保留指针宽度差异 |
| TASK-027 | 1 | 1 | 0 | Object.Finalize 的真实调用，终结器同步调度 |
| TASK-028 | 249 | 87 | 162 | ValueTuple 构造、字段与访问，未覆盖任意泛型组合 |
| TASK-029 | 0 | 0 | 0 | 声明分组无新增，开放槽和泛型调度另做行为测试 |
| TASK-030 | 156 | 20 | 136 | 参数名、实际值、异常消息和单成员嵌套聚合 |
| TASK-031 | 455 | 177 | 278 | 跨度、区间、数组段及大小端，非空自定义比较器仍有限制 |
| TASK-032 | 373 | 116 | 257 | StringBuilder、Rune 和编码，完整区域行为待验 |
| TASK-033 | 441 | 66 | 375 | 泛型 Action 与 Func，未覆盖开放虚调用和完整方差 |
| 合计 | 1870 | 517 | 1353 | 索引数不代表行为等价 |

[成员预检](../../tests/compat/coverage/preflight-summary.json)记录公开托管 1614 个、受保护 2 个，缺公开 50828 个、受保护 2158 个，合计 52986 个。优先组总数误报、公开与受保护计数对调以及同键见证冲突三项先复现漏检，再修复对照工具，10 项对照自测通过。预检退出 3，全部 30 项仍为 ACTIVE。

### C# 14 组合、存储与编码回归

首批从空目录联合构建，165 项全部通过，耗时 452.05 秒。继续用[组合入口](../../tests/compat/priority/combinations/MixedCases.cs)复验，发现局部整数元组可用但从扩展方法返回时在 IL_0024 报状态 5。保留原始 DLL，替换签名模块单独链接后同一输入通过。加入按值复制和第八项写入时在 IL_0014 报状态 3。限制 Rest 对可写槽末项的写入权限，按完整外层值复制，重建签名、验证和执行模块。最终 Debug、Release 各 10 个入口、50 组输入经[双宿主脚本](../../tests/compat/priority/combinations/verify_mixed.py)核对通过。主组的原始轨迹、去重轨迹、参照和 DLL 与本轮首次成功批次逐字节相同。

[异步边界](../../tests/compat/priority/async_cases/README.txt)分开核对 30 个同步回调结果、5 次异常类型与状态及 45 次受控拒绝。真实挂起、恢复、取消和故障等只在微软端得到行为基准，NovaCLR 的拒绝不抵扣缺项。[堆测试](../../tests/compat/typed_storage/stale.cpp)在 128 批中跟踪 641 个不同对象 ID，1923 次死亡 ID 操作均拒绝。[UTF-8 组件测试](../../tests/compat/rune_roundtrip/README.txt)对照 40 万次解码，并覆盖 1112064 个合法 Unicode 标量的往返和目标缓冲区过短保护。组件结果不抵扣托管缺项。

### 最终宿主与安装核对

在前述联合构建目录更新元组返回、验证器及第八项写入后，按[开发指南](../development/DEVELOPMENT.md)执行 `cmake --build $b --parallel 6` 和 `ctest --test-dir $b --output-on-failure -j 6`。[整轮记录](../../tests/compat/windows-x64-priority-10.txt)为 170/170，用时 459.89 秒，不能用作性能数据。后加入的早期语言用例在独立配置目录单跑，没有拼入本轮总数。`python tests/host/verify_install.py --toolchain msvc` 在 Debug、Release 下各通过 29 项及 4 个外部 C11 消费者。`python -B scripts/check_docs.py --all --toolchain msvc` 与 `python -B tests/replay_native.py` 通过，后者回放 22 项诊断。

[早期语言](../../tests/compat/language_history/README.txt)核对 C# 1、2、3、4、5、6、7、7.1、7.2。两配置各 9 份程序集，每个 Windows 宿主执行 450 组。首次运行与另行执行的 `ctest --test-dir $b -R "^csharp_early_history$" -V` 得到的 18 份 DLL 和参照摘要逐一相同。[降级编译](../../tests/compat/language_history/early/summary.json)的 8 个对照符合预期。单独核对[Node Wasm32 报告](../../tests/compat/typed_sdk/early-wasm-summary.json)的 450 行。方法组转换与 CallerMemberName 在较低开关下仍可编译，改用可空类型和 async 编译对照，没有把它们算作 NovaCLR 执行能力。

[SDK 复验](../../tests/compat/typed_sdk/README.txt)使用 dev.20261218.10。普通安装和解压包分别通过严格语言 17 项、扩展消费者 3 个、值消费者 4 个、实时差分 23 组。每端还核对全部优先组 2535 行，三个独立映像正例 145 行、拒绝 60 行。旧版 .9 在组合用例的 TupleAndRange、ReturnedCopy 和 ReturnedRest 返回状态 5。新版两个宿主用同一份映像通过全部 10 个入口，两种配置各 50 行。两版的声明缺项清单逐字节一致，修复已有声明行为不增加声明计数。安装树与 ZIP 单独构建，核对各自的摘要。

### 同源 Windows x64 和 Node Wasm32 差分

SDK 第十批按[跨目标复验](../../tests/compat/typed_sdk/README.txt)核对 11 组解释器消费者。两端还分别重放组合程序集，Release、Debug 各 10 个方法、50 行。独立执行[优先组](../../tests/compat/typed_sdk/priority-wasm.txt)，保留微软 x64、x86 的原始及显式 LF 参照。Windows x64 匹配 2535 行。Node Wasm32 对原始 Windows x64 参照匹配 2460 行，25 行差异来自原生整数位宽。对 Windows x86 参照匹配 2485 行，剩下 50 行中 10 行涉及字符串换行，40 行涉及异常消息。用独立生成的 x86 显式 LF 参照后，原输入 DLL 的全部 2535 行匹配。没有改写宿主输出或把原始差异计作原平台通过。未验证浏览器和 AOT 的同等行为。

本批开发包 SHA-256 为 `feffd84c4450b911a785c222c70b855b08f35c0b16a54a0debf9e4af7fbd977f`。对照包收录两版缺项、当前见证、主组轨迹和三张差分表，解压后复跑 compare_runs.py，输出三张 CSV 逐字节一致。预检仍有 52986 条待补托管证据，发布未批准。

## 2026-12-18 · 从 1353 条缺项复跑优先组

### 回归与隔离修复

以 dev.20261218.10 的 1616 个有托管入口证据的声明为起点。中间构建 .11 对新优先组 737 个入口全部返回预期值，联合回归仍有三项失败。compat_priority_index 使用了过期摘要，重新采集主组及显式组。compat_generic_static_exec 的 RecText 返回状态 3，闭合字段与投影调用的内部编号重叠，字段处理同时在验证器和执行器按原令牌表区分。compat_priority_combinations 的 TupleAndRange、ReturnedRest 和 ReturnedCopy 各拒绝五行，修复按值元组返回检查，保留不支持形状的拒绝。原先出错的静态字段 DLL 和组合 DLL 在 .12 的普通安装和解压包分别复跑。前者 19 个方法、41 行含 3 个预期异常，后者 10 个入口、50 行，无新拒绝。

### 本批实现边界

- TASK-024 至 029 涉及加载事件、上下文和字节映像、字段投影、Nullable<int>、本地 Int32 枚举、TypedReference、ITuple 及元组重写。字节加载验证身份与事件，未执行任意子映像。原生指针转换仅接受对应的空值。其余真实地址与解引用反例不得算作正例。
- TASK-030 涉及异常链、重新抛出、首次异常事件、TargetSite、Data、取消令牌和 AggregateException 数组。取消限默认状态或布尔构造。堆栈消息和类型名仍受参数形状、符号和运行平台限制。
- TASK-031 和 032 涉及数组回调、Buffer、Memory、字符切片、文本枚举、Rune、序数比较和插值写入。多维数组限零下界二维与三维 Int32。MemoryCopy 只访问执行器管理的栈内存。比较器支持已绑定的默认实例或空值。字符串的任意区域比较仍未完成。
- TASK-033 涉及委托、事件、DynamicInvoke 和部分 C# 动态绑定。委托的异步入口按目标框架核对 PlatformNotSupportedException，不能据此声明 Task 或异步执行支持。动态绑定仅核对选定规则和表达式结构。
- 后续任务包含对象数组的 GC 根、反射、二进制读写、BitConverter 和 C# 14 组合执行。BitConverter 的 67 个公开静态方法及一个字段经调用轨迹核对。此处按声明计数，不能推断完整数值语义或序列化支持。

### .12 联合复验

Windows x64，MSVC 19.44，Release，SDK 10.0.403，.NET 10.0.14。按[联合构建](../development/DEVELOPMENT.md)启用严格语言、AOT、CoreLib、兼容、增量更新与扩展测试，执行 `cmake --build $b --parallel 6`、`ctest --test-dir $b --output-on-failure -j 6`。[同轮记录](../../tests/compat/windows-x64-priority-12.txt)为 173/173。用时 585.30 秒，仅作执行记录。另执行 `python -B tests/host/verify_install.py --toolchain msvc`，Debug 和 Release 各过 29 项及四个外部 C11 消费者。

普通宿主和插桩宿主各通过 875 个入口、4375 行，主组命中 2287 个声明。验证器拒绝 91 类变异与 5 种句柄替换。独立组包含[直接元组调用](../../tests/compat/priority/tuple_refs/README.txt)，51 个入口、255 行。按 10.0.14 声明清单，上批 1616 个托管键全部保留并新增 901 个，其中 TASK-024 至 033 依次增加 40、0、14、0、148、0、67、196、142、178。优先缺项从 1353 降至 568，全局从 52986 降至 52085。其余增量为 TASK-035 的 5、036 的 9、038 的 8、039 的 15、040 的 9、043 的 2、047 的 68。

安装和 ZIP 分别完成 17 个语言入口、3 个扩展及 4 个值消费者、23 组实时差分。Wasm32 与 x64 原始值一致 4243/4375，与 x86 原始值一致 4284/4375，与显式 LF 的 x86 输入一致 4375/4375。41 行位宽差异与 91 行换行差异分开核对。该轮由作者和隔离进程复跑，未作第三方独立验收。

### .13 复验与后续缺项

在 .12 同配置从源码重新生成全新构建目录，执行 `cmake --build $b --parallel 6` 与 `ctest --test-dir $b --output-on-failure -j 4`。[测试记录](../../tests/compat/windows-x64-priority-13.txt)为 174/174，耗时 356.70 秒。安装自检再次通过两种配置各 29 项及四个独立消费者。新增 ValueRefs 和 TextRefs 按[专项说明](../../tests/compat/priority/README.txt)单独执行，不计入 174 项。首次联测有 4 个入口失败。修正动态表达式类型比较、NormalizationForm 局部投影和拆分枚举器的受约束 Dispose 调用后，所有 959 个公开入口共 4795 行通过。验证器另检查一个嵌套类型辅助方法，拒绝 97 类变异及 5 项句柄替换。

主组有 8148 组入口与调用站点、6434 个不同 IL 位置，命中 2484 个声明。26 组证据合计去重得到 2729 个公开和 3 个受保护声明。相对 .10 增加 1116 项，优先十项增加 944 项，余 409 项。按 024 至 033 顺序分别为 47、0、9、0、6、0、69、61、54、163。全局余 49713 个公开与 2157 个受保护声明，成员预检按预期退出 3。验证直接调用时，12 个 Memory 和 Span 重写在非虚引用下返回拒绝，未计为命中。

新增的动态绑定限无用户重写的选定类型，按名称匹配委托限预先验证的本地方法和 ASCII 名称。字符拆分与引用跨度覆盖切片、复制、GC 根和只读引用，未覆盖所有比较器或泛型变体。复合格式限空提供器、确定的参数及格式，文化相关比较限可打印 ASCII。跨程序集激活覆盖参数错误和异常次序。有效类名对照中微软成功创建实例，NovaCLR 在 IL_0016 返回状态 5。

[安装和跨端](../../tests/compat/typed_sdk/README.txt)核对普通安装及 ZIP 各 17 个语言入口、3 个扩展消费者、4 个值消费者与 23 组差分。Wasm32 对 x64 原参照为 4663/4795，对 x86 为 4704/4795，对 x86 显式 LF 为 4795/4795。两种差异仍各为 41 和 91 行。跨端复用 .12 的 24 份语言映像和微软参照，两端重新构建并执行。降级编译另由 Windows 整轮核对。45 个未支持 Task 调用仍为拒绝。

[内联常量](../../tests/compat/priority/literals/README.txt)使用独立编译器和运行时值参照。第一次遇到 Visual Basic 的 vbNullString 为空值时错误地读取了长度。改为区分 null 与空串后，两份完整构建的常量 DLL、字段表和参照逐字节一致。双宿主及独立 Windows 与 Node Wasm32 各验证 5577 项、27885 行。不抵扣任何直接字段缺项。

### .14 复验与剩余行为

使用 .12 节的 Windows x64 配置，从合入后的源文件重新构建安装库和两个宿主。执行 `cmake --build $b --parallel 6` 和 `ctest --test-dir $b --output-on-failure -j 6`，[177 项全部通过](../../tests/compat/windows-x64-priority-14.txt)，耗时 246.09 秒，不作为性能结果。含直接 MemoryRefs、TextRefs、ValueRefs 及 TupleRefs 测试。独立执行 `python -B tests/host/verify_install.py --toolchain msvc`，Debug 和 Release 各通过 29 项及四个 C11 消费者。工作区以 3b234c8 为起点，包含未提交的实现，不能从该提交单独复现本轮。

第一轮联编缺少 algorithm 头。首次完整执行的 1031 个入口中，19 个未通过。发现验证器遗漏区间的受约束调用、编译器隐式生成 Array.Empty<string>()、字符串指针分派未重链和测试辅助方法的 Char 返回限制。补齐可验证的调用，明确按序号比较包含换行的域描述，字符辅助方法使用受支持的整数返回并保留字符局部量。普通方法的任意 Char 返回仍未完成。

最终[优先组](../../tests/compat/priority/README.txt)的 1094 个公开入口各执行 5 次，普通和插桩宿主分别通过 5470 行。验证器检查 1095 个方法，另一个为嵌套类型辅助方法。101 类绑定变异和 5 种句柄替换均被拒绝。实际轨迹按入口与位置共 12829 组，按方法令牌与 IL 偏移去重后共 9579 个位置，主组命中 2683 个不同声明。包含附加组后，每端共 1269 个入口实例、6345 个正向结果。拒绝路径另计。

27 组证据重建后保留 .10 的 1616 个托管声明，新增 1331 个，合计 2883 个公开、64 个受保护声明。优先十项净增 1150 个，后续任务净增 181 个。按 TASK-024 至 033 顺序，缺项由 122、0、23、0、162、0、136、278、257、375 降至 41、0、1、0、6、0、13、40、23、79。全局尚缺 49559 个公开和 2096 个受保护声明。[成员预检](../../tools/compat/coverage/README.txt)退出 3，未获得发布批准。覆盖数量不能代替行为测试或独立接手。

- TASK-024 核对加载上下文快照、卸载可见性及显式基目录配置。映像枚举范围限当前运行时。TASK-026 的 [真实变参](../../tests/compat/priority/vararg_frames/README.txt)在有效帧上取得微软结果，.14 两端均拒绝 5 次，随后同上下文普通方法各成功 5 次。默认执行验收复现失败。该组没有并入正例。
- TASK-030 与 TASK-033 逐位置核对受保护反序列化构造器 48 个、共 240 次。错序、错基类、附加指令和直接调用均在绑定时拒绝。VB 晚绑定验证受限索引、字符串方法和已规划公开字段。FallbackInvokeDefault1 只核对无效调用。委托异步入口的预期异常不能视为异步支持。
- TASK-031 与 TASK-032 修复 .13 中拒绝的 12 个直接重写，核对 60 行。另用 16 个值类型、9 个文本直接入口分别核对 80 和 45 行。Rune 装箱、数组段枚举、格式化参数保活与释放、字符串分块均有执行对照。字符串指针限受检虚拟机栈，sbyte 限 ASCII。
- [跨端](../../tests/compat/typed_sdk/priority-wasm.txt)在 Windows x64 上通过 5470 行。Node Wasm32 对 x64 原参照为 5338/5470，对 x86 原参照为 5379/5470，对 x86 显式 LF 为 5470/5470。保留 41 个位宽及 91 个换行差异。24 份语言 DLL 复用 .12 的微软输入，两端客户端使用 .14 重新构建和重放。
- [内联字段交集](../../tests/compat/priority/literals/worklist14.json)通过完整程序集身份、类型、字段名和签名匹配。5577 个公开常量的 27885 行分别在两宿主、Windows 安装库和 Wasm32 重放。优先缺项中含 46 个内联字段，分别属于 TASK-024 的 18 个、032 的 11 个和 033 的 17 个。未将内联常量抵扣为直接字段命中。

### .15 复验与剩余行为

2026-12-18，沿用 .12 节配置和 .14 节的 Windows x64 命令。MSVC 19.44 Release、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。主工作区从 3b234c8 继续开发，复现依赖未提交文件。以下为作者复验和本机隔离重放，未完成外部独立接手。

首轮发现固定内存的五个方法因类型名未以 Cases 结尾而漏出宿主清单，验证器仍能发现这五个方法。改名后补齐 25 行，新增命名检查，用旧名在隔离副本复现拒绝。域监控测试一度将累计分配差值直接与小数组长度比较，微软结果出现一次 -2。改用 128 KiB 数组并分别检查存活下限与分配累计量增长，Windows x64 连跑 15 次，x86 连跑 3 次，同平台各次结果逐字节一致。

- 首次联合运行 180/181。补入命名检查后，旧索引摘要使 compat_priority_index 拒绝。重新采集后，主 DLL、输入表、原始和去重轨迹逐字节一致。加入 BinderRefs 后 182/182。再补 SearchRefs，最终 [183 项全部通过](../../tests/compat/windows-x64-priority-15.txt)，耗时 167.84 秒，不用作性能数据。独立安装 Debug 与 Release 各通过 29 项和四个 C11 消费者。
- [优先组](../../tests/compat/priority/README.txt)在两个宿主各执行 1164 个公开入口、5820 行。验证器另检查一个嵌套类型辅助方法，拒绝 109 类绑定变异及 5 项句柄替换。实际轨迹按入口和位置共 13581 组，按方法和偏移去重为 10276 处。主组命中 2762 个声明，排除了本地变参 MemberRef。两宿主使用 .14 已拒绝的同一份 [Varargs.dll](../../tests/compat/priority/vararg_frames/README.txt) 均通过 5 次变参调用及 5 次对照。仅验证同模块静态 Int32 形状。
- 验证 StrongBox 整数字段、装箱接口和 GC 后别名。3 个异常字段与 StrongBox.Value 合计 48 处、240 次访问。还覆盖跨度枚举器、固定句柄比较、搜索与分割、跨度委托、动态绑定与属性的受限路径。直接调用可写 Span 的两个 SearchValues 重载，10 次目标调用均有轨迹。AppDomain 和 AssemblyLoadContext 的 ToString 经 Object 分派通过，直接重写调用各拒绝 5 次，仍列缺口。
- [覆盖预检](../../tools/compat/coverage/README.txt)重建 32 组，合计 2989 个公开和 72 个受保护声明。相对 .10 的 1616 个声明无回退，新增 1445 个，优先十项新增 1244 个，后续新增 201 个。按 TASK-024 至 033 顺序缺 30、0、0、0、2、0、4、12、17、44 个，全局仍缺 49453 个公开和 2088 个受保护声明。预检退出 3，未获发布批准。
- [常量交集](../../tests/compat/priority/literals/worklist15.json)确认 5577 个内联常量与 27885 行结果，优先范围含 46 个常量。[直接访问](../../tests/compat/priority/literal_access/README.txt)中微软运行时 230 次反射取值成功、230 次直接加载抛 MissingFieldException，NovaCLR 两宿主各对上述 460 次调用返回状态 5。本地常量另有 5 次读取未绑定，随后对照均通过。内联结果未抵扣缺项。
- [安装和解压包](../../tests/compat/typed_sdk/README.txt)分别通过 23 组差分、主组及独立重放。真实 Task 调用 45 行保持拒绝。[跨端](../../tests/compat/typed_sdk/priority-wasm.txt)的 Node Wasm32 主组对 x64 原表为 5688/5820，对 x86 原表为 5729/5820，对 x86 显式 LF 为 5820/5820。原始差异含 41 个位宽和 91 个换行结果。额外六个程序集对原表为 340/345，SwitchMessage 的 5 行经独立 LF 参照复核。BinderRefs 和 SearchRefs 的双端对照另通过 5 行和 10 行。24 份语言 DLL 沿用 .12 的微软输入，18 份早期语言样本分别复跑。以上不涵盖浏览器、完整 BCL 行为或全语言验收。

## 2026-12-18 · 从 109 条复跑至 58 条

dev.20261218.16 使用 Windows x64、MSVC 19.44、SDK 10.0.403 和运行时及引用包 10.0.14。按[优先组](../../tests/compat/priority/README.txt)构建两个宿主，输入 Priority.dll 的 SHA256 为 `2b41db9dd4aeca8e4fcce3b78cff3fa629cc63512fc5cc363bd6577ec146f159`。1235 个入口各 5 次，双端各 6175 行。验证器另检查 1 个辅助方法，拒绝 115 类变异与 5 项句柄替换。按入口区分有 14453 个站点，按方法与偏移有 11078 处。

- 补充域监测、装载事件、内存管理器、受保护基类构造、异常、格式化与委托调用。动态调用站点缓存只在一次执行中生效，应用域数据不跨调用共享。进程 CPU 时间分别取 Windows 进程计时和 Node process.cpuUsage()。未引入用户程序集自动搜索或任意宿主回调。
- 46 个公开常量各有内联、反射取值、缺失字段异常三类实测。两宿主各返回 230 个外部常量值并捕获 230 个 MissingFieldException，离线复验拒绝 14 个重写摘要的变体。另按[标量目录](../../tests/compat/priority/catalog_access/README.txt)复验 105 个程序集、3997 个字段，每个宿主 39970 行，插桩 99925 行。保留字段直接访问缺项，避免把内联或异常捕获当作读取静态存储成功。
- [Release 回归](../../tests/compat/windows-x64-priority-16.txt) 188/188，耗时 636.86 秒。Debug、Release 独立安装各 29 项通过。[开发包](../../tests/compat/typed_sdk/README.txt)与普通安装均通过 23 组，Node Wasm32 对原始 Windows x64 参照 6043/6175，对 Windows x86 参照 6084/6175，显式 LF 后 6175/6175。异步组仍拒绝 45 行 Task 调用。
- [成员预检](../../tools/compat/coverage/README.txt)使用静态库 `d6c021a799534294ae9c157a3e82badaa0df8cfa1802b972a31c719f969a8bc3`，相对 .15 新增 90 个声明，优先十项按编号分别新增 12、0、0、0、2、0、3、12、6、16。公开仍缺 49376 条，受保护仍缺 2075 条。优先 58 条含 46 个常量、11 个受保护委托成员及 ContractHelper.TriggerFailure。预检返回 3，发布批准为空。以上为本地自检与隔离复跑。

## 2026-12-18 · 委托访问控制与终态任务

dev.20261218.17 在相同工具链下重建。首次链接缺少 UriValues，重新生成 CMake 工程并同步重编引用类型枚举的所有目标后通过。优先组输入 Priority.dll 的 SHA256 为 `1969ab71130388c682b7466b670634daf42beab2182236a6d5d5bdc82796a4b2`，1374 个入口，两个宿主各 6870 行。验证器另查 2 个辅助入口，拒绝 128 类变异和 5 项句柄替换。动态代码功能标志与微软运行时不同，单列记录。

- [委托测试](../../tests/compat/priority/delegate_protected/verify.py)检查 55 次合法调用、55 次精确异常、5 次混合调用和 10 次序列化对照，另外 20 次错误变体在执行前被拒。新增 11 个受保护声明。日期特性 getter 另有 5 次直接调用。
- [异步组](../../tests/compat/priority/async_cases/README.txt)每端 30 次回调结果、30 次终态任务结果、5 次预期异常及 15 次拒绝。新增 List<int>、TimeSpan、Decimal、Convert、表达式树、HTTP(S) URI 和字符串常量读取。BooleanArgument 现可执行，原拒绝判据已通过旧宿主单独复验。
- [Release 回归](../../tests/compat/windows-x64-priority-17.txt) 189/189，耗时 565.82 秒。Debug 和 Release 独立安装各 29 项通过。开发 SDK 普通安装和 ZIP 两套各 23 组。Node Wasm32 对 Windows x64 参照 6728/6870，位宽差 51 行、换行差 91 行，对 Windows x86 显式 LF 参照 6870/6870。
- 安装库 SHA256 为 `75823b517735e70da1cf15f7d481b216ee31499880ce5dc1ef01ef3806aa9e6e`。主组 3479 个声明，全组去重 3795 个。相对 .16 新增 644 个声明。优先组余 47 个，全局余 50807 个，含公开 48744、受保护 2063。未授权发布，预检返回 3。本记录为本地自检与隔离复跑，不能推断完整兼容。

## 2026-12-18 · 余下的 46 个直接字段声明

dev.20261218.18 的输入 Priority.dll SHA256 为 `fc9f6aabd1064118207894862b38f89e79bae6d4e900d7cc585793ebf0dcb9d6`。普通与插桩宿主各 1469 个入口、7345 行，验证器 1471 个入口，拒绝 131 类内建变异及 5 种句柄替换。根据主组站点和 17 个独立程序集等证据，主组 3689 个声明，全组 4006 个托管声明。相对 .17 新增 211 个，TASK-030、034、038、039、040、042、045、047、048 分别新增 1、27、2、16、43、58、2、41、21。

- [合同通知](../../tests/compat/priority/contract_refs/README.txt)使用独立参照子进程，调用前核对三份程序集、平台、监听器传播及调试状态。普通和插桩宿主对同一份 ContractRefs.dll 各 5 行通过，97 条轨迹中有 5 次目标调用。只验证由监听器抛出托管异常的路径。无监听器或正常返回时，两个宿主各拒绝 10 次并通过后续 10 次恢复，禁止在微软参照执行这些[负例](../../tests/compat/priority/contract_rejection/README.txt)。
- .17 尚缺的 47 项中，仅以上一项新增执行证据。余下 TASK-024 的 18 项、032 的 11 项和 033 的 17 项均是公开常量。每个字段有内联值、元数据读取和无存储异常对照。[常量结果](../../tests/compat/coverage/literal-summary.json)与成员表按完整键核对，不会抵扣直接字段缺项。全局缺 50596 个声明，其中公开 48533、受保护 2063。预检退出 3，发布批准为空。
- [异步组](../../tests/compat/priority/async_cases/README.txt)各 30 次回调、40 次终态任务结果、5 次预期异常、5 次挂起不支持。初次验证无法读取 DateTime.MaxValue 的字段地址，修订只读接收者检查后通过，错误构造写入仍拒绝。相对 URI 保留字符集修订后复跑通过。新增窄整数枚举 1123 项，常量目录合计 5315 项，详见[生成器](../../tools/compat/literals/README.txt)。
- [Release 回归](../../tests/compat/windows-x64-priority-18.txt) 190/190，用时 685.64 秒。Debug 和 Release 各验证 29 项。首轮 Emscripten 3.1.56 缺少浮点 from_chars，保留语法验证，仅在 __EMSCRIPTEN__ 下使用该工具链支持的浮点扫描函数，重新构建 SDK。Windows 初次完整回归和修订后新构建的主组分别留存，两个版本的 DLL、cases.tsv、raw.tsv 和 trace.tsv 逐字节相同。修订后 Windows 安装与解压 SDK 各通过主组 7345 行，Node Wasm32 原始 Windows x64 参照匹配 7203 行，x86 匹配 7254 行，显式 LF 的 x86 对照全部匹配。以上为本地自检与隔离复跑。

## 2026-12-18 · 任务完成源、等待器及状态机恢复

dev.20261218.19 使用 SDK 10.0.403、.NET 10.0.14 引用包与微软参照，Windows x64 MSVC 19.44 Release。按[优先组步骤](../../tests/compat/priority/README.txt)重建主体，Priority.dll 的 SHA256 为 `9facb799a9f395e8a542226ba8ec3bf6410096bde35e44fdbe36b3f2bfd6288c`。普通与插桩宿主分别通过 1567 个入口、7835 行，现场与隔离构建的输入和轨迹逐字节一致。验证器检查 1569 个方法，拒绝 136 类变异及 5 种句柄替换。HelperPlatform::Dynamic 与 NamedDelegateCases+Base::Compute 只参与验证。入口和执行位置组合有 15266 个，按方法和偏移去重 12244 处。

### 可复验行为

- [相同异步 DLL](../../tests/compat/priority/async_cases/README.txt) 的 SHA256 仍为 `88c715f6ddb67ce5ace96aaa3587ae7974687efe58d857af192c320cfebd6793`。每端 30 个回调结果、45 个任务结果、5 个预期未捕获异常。首次挂起时输出任务仍未完成，随后在原调用内通过显式完成源驱动恢复，覆盖成功、异常和取消。另拒绝 20 次会无限阻塞的读取。
- [长链](../../tests/compat/priority/async_depth/verify.py)每端 45 个成功结果及 5 次未完成退出拒绝。检查 1024 个等待点各进入 MoveNext 两次，另有 256 个延续回调。主组还验证共享任务、反序完成、多次挂起和回收时的引用保活。限单线程、受检状态机和调用内完成。
- [字节跨度](../../tests/compat/priority/ByteSpan19.cs)修复首次 UTF-8 目标写入测试暴露的下标绑定问题，用原测试映像再次执行三个方法各五次。元素地址仅允许受检的单字节读取与写入。另加 69 项宽整数常量。四张运行时目录合计 5384 项，独立 3997 项目录测试仍限 Int32 枚举和 Char。
- [十进制字段](../../tests/compat/priority/decimal_refs/README.txt)核对五个真实静态只读字段和 25 个输入，按成员键与主组去重。LINQ 限受检整数序列，UriBuilder 限已支持的 HTTP(S) 行为，日期和数字格式仅覆盖指定文化与格式。
- [Release 回归](../../tests/compat/windows-x64-priority-19.txt) 192/192，耗时 358.16 秒。隔离源码的 Debug 和 Release 安装各通过 29 项。安装库 SHA256 为 `45e9998b0ee39ac781846fc46ee2dd88f2d34fae2a732688ae51fb7ed91e887f`。普通安装和 ZIP 解压安装各通过 23 组差分，主组各 7835 行。Node Wasm32 对微软 Windows x64 原始参照为 7693/7835，51 行来自位宽、91 行来自换行。对 Windows x86 原始参照为 7744/7835，对显式 LF 的 x86 参照为 7835/7835。不能据此推断浏览器或其他后端已通过。

### TASK-024 至 TASK-053 同批进度

使用[成员预检与差分命令](../../tools/compat/coverage/README.txt)对比 dev.20261218.15 和 dev.20261218.19。分母固定为 52442 个公开声明及 2160 个受保护声明。去重后的托管声明由 3061 增至 4137，公开 4040、受保护 97。相对 .18 净增 131 个，当前仍缺公开 48402、受保护 2063。组件静态证据及参考运行不单独抵扣缺口。

| 任务 | 目标 | .15 缺项 | 新增索引 | .19 缺项 |
| --- | --- | ---: | ---: | ---: |
| TASK-024 | 跨程序集加载与解析上下文 | 30 | 12 | 18 |
| TASK-025 | 完整签名与类型系统 | 0 | 0 | 0 |
| TASK-026 | 带类型 IR 与调用帧 | 0 | 0 | 0 |
| TASK-027 | 对象创建与字段布局 | 0 | 0 | 0 |
| TASK-028 | 值类型与装箱 | 2 | 2 | 0 |
| TASK-029 | 虚调用与泛型调度 | 0 | 0 | 0 |
| TASK-030 | 通用异常处理 | 4 | 4 | 0 |
| TASK-031 | 数组、Span 与托管地址 | 12 | 12 | 0 |
| TASK-032 | 字符串托管链路 | 17 | 6 | 11 |
| TASK-033 | 委托、事件与动态调用 | 44 | 27 | 17 |
| TASK-034 | 浮点、十进制和通用数学 | 13486 | 121 | 13365 |
| TASK-035 | GC 生命周期与资源管理 | 236 | 0 | 236 |
| TASK-036 | 反射与元数据服务 | 3625 | 6 | 3619 |
| TASK-037 | 完整线程与同步 | 664 | 0 | 664 |
| TASK-038 | Task 与异步状态机 | 962 | 67 | 895 |
| TASK-039 | 集合与缓冲 | 2063 | 57 | 2006 |
| TASK-040 | LINQ、表达式树和动态代码 | 2500 | 141 | 2359 |
| TASK-041 | 编码、正则与全球化 | 1317 | 0 | 1317 |
| TASK-042 | 日期时间与标识符托管调用 | 1093 | 153 | 940 |
| TASK-043 | 平台调用与非托管互操作 | 1823 | 12 | 1811 |
| TASK-044 | 文件、流与压缩 | 2259 | 0 | 2259 |
| TASK-045 | 网络与 HTTP | 4411 | 58 | 4353 |
| TASK-046 | 安全与密码学平台服务 | 4201 | 0 | 4201 |
| TASK-047 | 序列化和结构化数据 | 8060 | 297 | 7763 |
| TASK-048 | 诊断、进程和操作系统服务 | 1870 | 72 | 1798 |
| TASK-049 | 共享框架全清单差分 | 2786 | 0 | 2786 |
| TASK-050 | C# 14 完整执行与历史语言回归 | 10 | 8 | 2 |
| TASK-051 | 完整 IL 与内部调用闭合 | 66 | 21 | 45 |
| TASK-052 | 宿主与后端一致性 | — | — | — |
| TASK-053 | 完整兼容发布验收 | — | — | — |
| 合计 | 同一版声明清单 | 51541 | 1076 | 50465 |

TASK-052 和 TASK-053 分别验证跨宿主一致性及发布条件，无单独的声明分母。优先十项余下 46 个字段都有编译器内联、反射值及 MissingFieldException 对照，[逐字段记录](../../tests/compat/coverage/literal-fields.csv)中每项各验证五次。直接访问清单仍保留这些无静态存储的常量，不计成正常字段加载。没有其他优先声明缺项。零缺项也不能推断所有泛型实例、异常路径、后端与平台均通过。

本节是作者自检与同机隔离复跑。30 项仍为 ACTIVE，执行范围及未覆盖行为见[实施单](TASKS.md)。预检退出 3，release_approval 为空。没有执行完整上游测试、跨平台应用验收及正式发布。

### TASK-052 的浏览器差分

使用[浏览器复验步骤](../../tests/compat/typed_sdk/priority-wasm.txt)另行链接同一静态库，仅使用 Web 环境。在 Chrome 159 与 Edge 159 的无头隔离配置分别执行原始 DLL。两端对 x64 原表各匹配 7688 行，对 x86 原表各匹配 7739 行，对 x86 显式 LF 表各匹配 7830 行，分母均为 7835。[浏览器摘要](../../tests/compat/typed_sdk/browser19.json)的 SHA256 为 `baddbe7214219a51b7fb29658ef77196d8d851440dfce2f16971634b677c3357`。

首次按 Node 全匹配判据运行 Chrome，发现 DomainValueCases::ProcessClock 的五个输入均在 IL_0007 得到状态 5。浏览器没有提供 process.cpuUsage，结果槽保留哨兵值。复跑保留原始参照与错误，Chrome 的原始报告和 Wasm 文件与首次运行逐字节相同。每端另拒绝 12 份变异报告。旧版 TASK-008 标量 AOT 的 count 与 final 两种构建也在两个浏览器分别重跑通过，仅覆盖原有夹具。浏览器解释执行仍有上述 5 行缺口，验收未通过。

## 2026-12-18 · 字段语义与未完成任务组合

dev.20261218.20 使用 .NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14、Windows x64 MSVC 19.44 Release。按[优先组](../../tests/compat/priority/README.txt)构建主程序集，SHA256 为 `3beee26d65963b87ec7dcf0bd8d352e6430d986433b52778f631f47beb077ef1`。普通版和插桩版各执行 1793 个入口、8965 行，零未捕获异常。两次采集的 DLL、输入及轨迹逐字节一致。验证器检查 1795 个方法，拒绝 139 类操作变异和 5 个句柄替换。方法与入口组合站点 19177 处，按物理方法与偏移去重 14270 处。

### 优先十项的直接字段与语义证据

[语义索引](../../tests/compat/coverage/semantic-fields.csv)逐个关联所有 46 个成员的编译器内联值、原始常量、反射值及装箱身份和属性标志。新组 276 个方法，每端 1380 行。只读普通字段的 5 次拒绝和 5 次恢复另记。取地址和写入在 .19 各返回 230 次状态 5，.20 在两个宿主上各捕获 230 次对应的 MissingFieldException，另保留 230 次强制加载异常。见[三种访问的逐字段记录](../../tests/compat/priority/literal_access/storage-fields20.csv)。交叉复验拒绝 9 个声明或证据字段变异以及 2 个轨迹变异。五张常量表合计 5449 项。没有将元数据结果算成成功访问存储的直接字段指令。

### 后续能力与失败复现

- [完成组合](../../tests/compat/priority/TaskJoin20.cs)的 55 行在 .19 全部拒绝。相同输入在 .20 通过。另核对 45 行等待链、30 行回收及 10 次未决退出拒绝。仅覆盖单线程、单次调用内的 Task<int> 集合。
- 首轮联合运行出现 Decimal20 中两个窄整数局部、一个只读 TimeSpan 接收者以及三个 URI 重载失败。修正槽位截断、验证和绑定后，原始窄局部程序集的十行再次执行通过。追加 LINQ 容量、筛选顺序和 Math.Round 极值差分。数值样本不能证明全部浮点末位一致。
- 新增 87 个受保护异常序列化构造器直接证据，范围限受检快照。委托负例原断言要求 unsupported external signature，.20 对全体绑定器未命中的外部调用报告 unbound external method。两个验证器用 --b19 重放历史文案，保留失败位置、状态码及恢复断言。
- 编码新增 Ascii、Utf8 和 CharUnicodeInfo 实际调用。整数序列只支持指定数组、列表和默认比较器，日期限定已支持的格式、区域和时间种类。主组新增 403 个键，DecimalOperatorRefs 与 PlatformRefs 额外贡献 16 个不重复声明。

### 全部三十项的同版差分

[预检](../../tools/compat/coverage/README.txt)对照 dev.20261218.19，采用同版公开 52442、受保护 2160 个声明。旧 4137 个键没有丢失，现有公开 4372 和受保护 184 个键。全局还缺公开 48070、受保护 1976。预检退出 3，未批准发布。

| 任务 | 目标 | .19 缺项 | 新增索引 | .20 缺项 |
| --- | --- | ---: | ---: | ---: |
| TASK-024 | 跨程序集加载与解析上下文 | 18 | 0 | 18 |
| TASK-025 | 完整签名与类型系统 | 0 | 0 | 0 |
| TASK-026 | 带类型 IR 与调用帧 | 0 | 0 | 0 |
| TASK-027 | 对象创建与字段布局 | 0 | 0 | 0 |
| TASK-028 | 值类型与装箱 | 0 | 0 | 0 |
| TASK-029 | 虚调用与泛型调度 | 0 | 0 | 0 |
| TASK-030 | 通用异常处理 | 0 | 0 | 0 |
| TASK-031 | 数组、Span 与托管地址 | 0 | 0 | 0 |
| TASK-032 | 字符串托管链路 | 11 | 0 | 11 |
| TASK-033 | 委托、事件与动态调用 | 17 | 0 | 17 |
| TASK-034 | 浮点、十进制和通用数学 | 13365 | 146 | 13219 |
| TASK-035 | GC 生命周期与资源管理 | 236 | 0 | 236 |
| TASK-036 | 反射与元数据服务 | 3619 | 10 | 3609 |
| TASK-037 | 完整线程与同步 | 664 | 9 | 655 |
| TASK-038 | Task 与异步状态机 | 895 | 6 | 889 |
| TASK-039 | 集合与缓冲 | 2006 | 1 | 2005 |
| TASK-040 | LINQ、表达式树和动态代码 | 2359 | 16 | 2343 |
| TASK-041 | 编码、正则与全球化 | 1317 | 51 | 1266 |
| TASK-042 | 日期时间与标识符托管调用 | 940 | 41 | 899 |
| TASK-043 | 平台调用与非托管互操作 | 1811 | 17 | 1794 |
| TASK-044 | 文件、流与压缩 | 2259 | 20 | 2239 |
| TASK-045 | 网络与 HTTP | 4353 | 29 | 4324 |
| TASK-046 | 安全与密码学平台服务 | 4201 | 7 | 4194 |
| TASK-047 | 序列化和结构化数据 | 7763 | 52 | 7711 |
| TASK-048 | 诊断、进程和操作系统服务 | 1798 | 6 | 1792 |
| TASK-049 | 共享框架全清单差分 | 2786 | 8 | 2778 |
| TASK-050 | C# 14 完整执行与历史语言回归 | 2 | 0 | 2 |
| TASK-051 | 完整 IL 与内部调用闭合 | 45 | 0 | 45 |
| TASK-052 | 宿主与后端一致性 | — | — | — |
| TASK-053 | 完整兼容发布验收 | — | — | — |
| 合计 | 同一版声明清单 | 50465 | 419 | 50046 |

不同测试组按完整声明去重。两项平台与发布任务没有声明分母。所有任务仍为 ACTIVE，以上为作者自检和同机隔离复跑。

### .20 的安装和浏览器验证

[MSVC Release](../../tests/compat/windows-x64-priority-20.txt) 198/198，耗时 1610.06 秒。Debug、Release 两套独立安装各 29 项。安装库 SHA256 为 `a02655765e136b67ff4a17547ce0354cdd416346f2aea3bea87528f0d6ffbadf`。开发 ZIP 摘要为 `7c389dfe7effa60506008338a436dbd0e3b6d24234462a0cc669035cd8b3fc91`。普通与解压安装均通过 17 个严格入口、3 个扩展消费者、4 个值消费者和 23 组差分。每套安装主组均匹配 8965 行。

[Node 和 Web 差分](../../tests/compat/typed_sdk/priority-wasm.txt)使用相同的 DLL。Node Wasm32 对 Windows x64 原表匹配 8823 行，对 x86 原表匹配 8874 行，对显式 LF 的 x86 参照匹配 8965 行。位宽与换行分别影响 51 和 91 行。Chrome 与 Edge 对上述三张表分别匹配 8818、8869、8960 行。[浏览器报告](../../tests/compat/typed_sdk/browser20.json)保留五个缺失 CPU 时钟输入的拒绝，完整兼容验收未通过。

## dev.20261218.21 · 常量全量反射与执行扩展

固定 .NET 10.0.14 清单，MSVC x64 Release。同机隔离构建和作者自检，尚无发布批准。由[执行站点](../../tests/compat/coverage/priority-sites.csv)及安装重放逐声明核验。主 DLL 摘要为 `1afd16ad947e50ff7e5c8be684ae880179aff92af01660313632c035a7970d4f`。普通宿主与追踪宿主分别匹配 1975 个入口、9875 行。验证器检查 1977 个入口，另测 145 种内建调用变异及 5 个句柄替换。首轮失败集中于类型名称的虚分派和任务内联数组的泛型绑定，修正后两次构建的主 DLL、输入、原始与展开轨迹均一致。

### 优先十项

[直接缺项与常量声明交集](../../tests/compat/priority/literals/worklist21.json)仍为 46。TASK-024 有 18 个，TASK-032 有 11 个，TASK-033 有 17 个。反射和编译器内联值分别核验。强制加载、取址及写入每项各有 5 个输入，两个宿主均观察到可捕获的 MissingFieldException。[三种指令的逐字段核对](../../tests/compat/priority/literal_access/storage-fields21.csv)和[属性及装箱结果](../../tests/compat/coverage/semantic-fields.csv)分别留档。11 项交叉核对变异均被拒绝。常量没有静态存储位置，反射和异常通过均不增加成功直接读写的计数。

[公开常量全量复验](../../tests/compat/priority/all_literals/summary21.json)独立读取参考包，含 5245 个枚举字段，其中 91 个字段的枚举类型不同于声明类型。.20 的相同测试有 4178 个字段通过，.21 的 59 批、5577 个字段全部通过，每端 27885 个输入。按参考 IL 复算 838720 条反射调用记录，核对标志、原始值、装箱值与类型身份。另拒绝十份变异证据，包括更新摘要后重排的轨迹。全量扫描为 [CTest 外独立步骤](../../tests/compat/priority/README.txt)。另一个错误签名测试有 35 条输入返回 5，微软运行时在测试方法中捕获缺失字段异常。该差异独立记录，未计为通过。

### 后续执行范围

- 任务、内存和回调。非泛型 TaskCompletionSource 及 WhenAll、WhenAny 支持数组和受限跨度，IEnumerable 路径要求实际数组。异步状态机限受支持的参数、等待器与临时量布局。256 层非泛型任务链五次输入触发 2560 次 Relay.MoveNext。验证字节内存切片、别名写回、Pin 释放及回调临时根。事件回调中的 GC 已有正例。DynamicInvoke 和异常筛选器内嵌比较器的 GC 仍有限制。
- 数值与日期。扩展 Math、MathF、位运算、浮点与 Guid，覆盖无参版本 7。浮点估算按误差验证，未证明逐位相同。DateOnly、TimeOnly 仅验证限定格式及转换。缺少 DateTimeOffset 版本 7 和完整区域性。参见[Guid 原生对照](../../tests/compat/guid/README.txt)。
- 序列、编码与网络。整数序列支持多级稳定排序等操作，比较器限默认值或空引用。扩展 UTF-8、UTF-16、UTF-32、ASCII 和 Latin-1。流式编解码未覆盖。IPAddress 的 38 个签名按字面量解析与格式化验证，未执行网络访问。
- 类型反射与诊断。支持已登记常量属主的名称和类型属性，以及显式配置的托管监听器回调。默认宿主监听器和任意对象消息仍待验证。异常扩展限实测构造与序列化路径。

### 30 项任务对账

[预检](../../tests/compat/coverage/preflight-summary.json)按预期退出 3。前一版 4556 个托管声明全部保留，本批新增 583 个公开与 5 个受保护声明。合计 4955 个公开和 189 个受保护声明，剩余 47487 个公开和 1971 个受保护声明。两版共用 54602 条分母，组件和参照专属记录没有加到托管分子中。

| 任务 | 目标 | .20 缺项 | 新增索引 | .21 缺项 |
| --- | --- | ---: | ---: | ---: |
| TASK-024 | 跨程序集加载与解析上下文 | 18 | 0 | 18 |
| TASK-025 | 完整签名与类型系统 | 0 | 0 | 0 |
| TASK-026 | 带类型 IR 与调用帧 | 0 | 0 | 0 |
| TASK-027 | 对象创建与字段布局 | 0 | 0 | 0 |
| TASK-028 | 值类型与装箱 | 0 | 0 | 0 |
| TASK-029 | 虚调用与泛型调度 | 0 | 0 | 0 |
| TASK-030 | 通用异常处理 | 0 | 0 | 0 |
| TASK-031 | 数组、Span 与托管地址 | 0 | 0 | 0 |
| TASK-032 | 字符串托管链路 | 11 | 0 | 11 |
| TASK-033 | 委托、事件与动态调用 | 17 | 0 | 17 |
| TASK-034 | 浮点、十进制和通用数学 | 13219 | 178 | 13041 |
| TASK-035 | GC 生命周期与资源管理 | 236 | 0 | 236 |
| TASK-036 | 反射与元数据服务 | 3609 | 4 | 3605 |
| TASK-037 | 完整线程与同步 | 655 | 0 | 655 |
| TASK-038 | Task 与异步状态机 | 889 | 25 | 864 |
| TASK-039 | 集合与缓冲 | 2005 | 0 | 2005 |
| TASK-040 | LINQ、表达式树和动态代码 | 2343 | 23 | 2320 |
| TASK-041 | 编码、正则与全球化 | 1266 | 63 | 1203 |
| TASK-042 | 日期时间与标识符托管调用 | 899 | 179 | 720 |
| TASK-043 | 平台调用与非托管互操作 | 1794 | 0 | 1794 |
| TASK-044 | 文件、流与压缩 | 2239 | 7 | 2232 |
| TASK-045 | 网络与 HTTP | 4324 | 45 | 4279 |
| TASK-046 | 安全与密码学平台服务 | 4194 | 7 | 4187 |
| TASK-047 | 序列化和结构化数据 | 7711 | 1 | 7710 |
| TASK-048 | 诊断、进程和操作系统服务 | 1792 | 56 | 1736 |
| TASK-049 | 共享框架全清单差分 | 2778 | 0 | 2778 |
| TASK-050 | C# 14 完整执行与历史语言回归 | 2 | 0 | 2 |
| TASK-051 | 完整 IL 与内部调用闭合 | 45 | 0 | 45 |
| TASK-052 | 宿主与后端一致性 | — | — | — |
| TASK-053 | 完整兼容发布验收 | — | — | — |
| 合计 | 同一版声明清单 | 50046 | 588 | 49458 |

TASK-052 和 TASK-053 按平台及交付条件验收。表内 0 只表示清单无缺项，全部 30 项继续 ACTIVE。

### .21 的构建、安装与平台差分

[MSVC Release 详细记录](../../tests/compat/windows-x64-priority-21.txt)首跑 197/198，耗时 1705.44 秒。隔离目录中委托与显式引用的旧摘要触发 compat_priority_index 失败。保留原始失败并同步同批采集的委托、跨度、显式引用与主组证据后，test_priority.py 的 15 项全部通过，独立 CTest 复跑 1/1。Debug 和 Release 独立安装各通过 29 项及外部 C11 消费者。

同批普通安装库 SHA256 为 `de34ed40f14d8dce97117839ed62501c3e7c260cf3eaad40ce7b385c006fdb80`。开发 ZIP 的 SHA256 为 `095a8007f2f1af4146e452a85763ae5116a552d2b01fac8eb2e4e12e301cf9f3`。打包首轮 CMake 超过 240 秒。仅以外部启动器延长 CMake 等待上限至 2400 秒，二次打包与解压复核通过。普通与 ZIP 安装分别通过 17 个严格入口、3 个扩展消费者、4 个值消费者和 23 组差分，主组均为 9875/9875。

[同 DLL 的 Node Wasm32 对照](../../tests/compat/typed_sdk/priority-wasm.txt)在 x64 原表匹配 9726 行，x86 原表匹配 9779 行，x86 显式 LF 参照匹配 9875 行。位宽和换行分别影响 53、96 行。首次预期漏计 ExceptionDetailCases.Line 的 5 行。核对 10.0.14 的 MalformedLineException.ToString 后确认其调用基类拼接内部异常文本。LF 参照只调整这对表达式的换行，微软原表与主 DLL 不变。独立复算哈希并拒绝 20 次输入变异。[浏览器报告](../../tests/compat/typed_sdk/browser21.json)中 Chrome 和 Edge 对三张表各匹配 9721、9774、9870 行，均缺 5 个进程 CPU 时钟输入。另行验证 59 份反射 DLL 在 Windows 与 Node 各 27885 行通过。

## dev.20261218.22 · 字段签名与异常

本次为独立 MSVC x64 Release 源码构建。本版已复验 Windows 开发包和完整 CTest。跨平台与全量成员索引基线仍为 dev.20261218.21。没有给 .22 新增任何直接索引或发布结论。

- [同一 DLL 的前后对照](../../tests/compat/priority/missing_literal/comparison22.json)中，普通宿主与追踪宿主分别将 35 个签名不一致输入中的 30 个由状态 5 改为调用方捕获 MissingFieldException。两端原 30 个精确签名控制输入均通过。另 5 个把静态类当作值类型，仍在执行前拒绝，与微软运行时的报错顺序有差异。
- 新增[可复验测试](../../tests/compat/priority/missing_literal/README.txt)每端 45 个捕获、80 个执行前拒绝、5 个新进程恢复输入。另验 100 行轨迹，四个替换字段绑定身份的计划均在原方法和 IL 位置拒绝。见[CTest 详细日志](../../tests/compat/priority/missing_literal/ctest22.txt)。
- 独立构建的主 DLL、输入、原始与展开轨迹均与 .21 逐字节一致。1975 个入口计 9875 行通过。[常量内联](../../tests/compat/priority/literals/summary22.json)重新生成并执行，[全量反射](../../tests/compat/priority/all_literals/summary22.json)使用 .21 的 59 个固定 DLL 与微软参照重新执行。每端两组各通过 27885 个输入。反射的 838720 条轨迹另作离线复验。优先十项的[加载、取址和写入](../../tests/compat/priority/literal_access/storage-fields22.csv)每端各匹配 230 条预期异常。
- [七项定向 CTest](../../tests/compat/priority/missing_literal/focus22.txt)全部通过。首次安装缺少可选扩展目标，补编 novaclr_bcl、novaclr_bcl_aot 并安装后，[独立 C11 消费者](../../tests/compat/priority/missing_literal/installed22.json)仅链接安装目录的 novaclr.lib，重放主组、内联和三组字段用例。主组标准输出与 .21 安装版一致，拒绝组按预期退出 1。
- [全量字段分组](../../tests/compat/priority/all_literals/partition22.json)沿用 .21 的成员清单，将编译器内联和实际反射测试按完整字段签名配对。49458 条直接缺项中，5577 条为已验公开字面量。其余 43881 条包含 31795 个方法、7823 个属性、3203 个构造函数、936 个其他字段和 124 个事件。两批输入独立分组，两份 CSV 均逐字节相同。该分组没有增加直接覆盖率。
- 范围仅限已知常量的受支持数值及枚举引用。错签名 Boolean、String、取地址和写入不在新增范围。未进行 .22 浏览器、全部安装差分或发布验收。

### .22 的 Windows 验证

[MSVC x64 Release 全套 CTest](../../tests/compat/windows-x64-priority-22.txt)在独立构建目录通过 199/199，耗时 791.81 秒，包含新增的字段签名验证和上一版首跑失败的索引检查。Debug、Release 安装各 29/29，外部 C11 客户端各通过 4 组。普通安装与本地开发包分别通过 17 个 C# 14 严格入口、3 个扩展消费者和 4 个值消费者。

[本地 SDK 复验](../../tests/compat/priority/missing_literal/sdk22.json)的 ZIP 摘要为 `a66cdd8a95b5ea94f0bd8173d89ea37ce57249b30a7a9c0b81dca5b9a7d35ee7`，清单摘要为 `25d31b56048ef6792a5c7cfddbfe351bde806b4d0e75fd3078e0d5c3d471a9bc`。CMake 通过外部启动器使用 2400 秒等待上限。原包与解压包分别校验清单，并在各自静态库上重新编译客户端。每端均核验 9875 行主组、45 次捕获、80 次预期拒绝和 5 次新进程恢复。联合构建与独立 SDK 库摘要分开记录，均未授予发布批准。尚未复跑 .22 的安装双端 23 组差分、Wasm 和浏览器，.21 的对应结果不得移用。

### 2026-12-19 补验 .22 和 dev.20261218.23

.22 补验了原安装与解压安装的 23 组差分。该结果归属原包。没有使用后续的浏览器结果反推 .22。

.23 的 [Windows x64 Release CTest](../../tests/compat/windows-x64-priority-23.txt) 通过 199/199，用时 819.26 秒。MSVC Debug 与 Release 各通过 29 项安装测试和 4 组外部 C11 客户端。普通安装与解压安装各通过 17 个 C# 14 严格入口、3 个扩展消费者、4 个值消费者、23 组差分。开发 ZIP 摘要为 `06882e34ffdc104b5f63eeb2da937e2dd525373c8f61c7e370a9a0a792911726`。同批主组在两端各通过 2193 个入口共 10965 行，主 DLL 摘要为 `8e62a392acdbf647aef73a2cde64f51b42c207c1460b28808efa12f118d58046`。验证器检查 2196 个入口及 148 类绑定变异，拒绝 5 类句柄替换。

相对 .21 的索引，新增 777 个公开和 2 个受保护声明，共覆盖 5923/54602。另见[常量分组](../../tests/compat/priority/all_literals/partition23.json)。缺少直接索引的 48679 个声明中，5577 个公开常量已分别验证[内联](../../tests/compat/priority/literals/summary23.json)和[反射](../../tests/compat/priority/all_literals/summary23.json)。复用 59 份固定的字段 DLL 和 .NET 参照表，在同版两个新宿主重新执行。其余 43102 个声明仍需按签名开发。TASK-024 至 033 的 46 个常量直接抵扣为零。新增的 Boolean、String 字段引用测试按[缺失字段异常](../../tests/compat/priority/missing_literal/README.txt)验收。

首次编译 Wasm 时 clang 报告硬件枚举分支缺失。.23 Web 结果来自单独修复分支的副本，修正已纳入 .24。Node Wasm32 对 Windows x64 表有 149 行差异，其中 53 行涉及指针宽度，96 行涉及换行。对明确选择 LF 的 x86 表通过全部 10965 行。Chrome 与 Edge 各对三张表匹配 10811、10864、10960 行，最后 5 行均为进程时钟调用拒绝。见[浏览器记录](../../tests/compat/typed_sdk/browser23.json)。这些验证均为同机隔离复跑或作者自检，无独立发布验收。

### 2026-12-19 dev.20261218.24

[主组及成员差分](../../tests/compat/priority/README.txt)使用 .NET 10.0.14、SDK 10.0.403 与 Windows x64 MSVC。主 DLL 的 SHA256 为 `a5d66c8cca5b37184cd57615b7537c7359716b22f89d483dfb80f4b7dc919dd0`。两套宿主各通过 2453 个入口、12265 行。新增 260 个入口、1932 对入口与外部调用点。验证器另查 2456 个入口、148 种绑定变异和 5 类句柄替换。直接索引为公开 6427、受保护 191，预检退出 3。缺口表摘要 `1b6e0d456833269534989a8f0798729359afbced0f03cd176624a2376f7f5de9`。

复验[公开常量内联](../../tests/compat/priority/literals/summary24.json)和[反射](../../tests/compat/priority/all_literals/summary24.json)，重新执行 59 个固定反射输入程序集，每端 27885 次调用、跟踪端 838720 行轨迹。离线回放拒绝 10 组篡改。[完整签名分组](../../tests/compat/priority/all_literals/partition24.json)把 47984 个直接索引缺口分为 5577 个公开常量和 42407 个其余声明。下表只列后者。TASK-024 至 033 的其余声明均为零，46 个常量仍缺直接索引。TASK-052 和 053 按交付和证据验收，不分配成员数。

| 任务 | .23 其余声明 | 净增直接索引 | .24 其余声明 |
| --- | ---: | ---: | ---: |
| TASK-034 | 12578 | 252 | 12326 |
| TASK-035 | 199 | 0 | 199 |
| TASK-036 | 2631 | 33 | 2598 |
| TASK-037 | 540 | 0 | 540 |
| TASK-038 | 800 | 16 | 784 |
| TASK-039 | 1989 | 0 | 1989 |
| TASK-040 | 2135 | 8 | 2127 |
| TASK-041 | 1046 | 174 | 872 |
| TASK-042 | 609 | 10 | 599 |
| TASK-043 | 1438 | 68 | 1370 |
| TASK-044 | 1819 | 3 | 1816 |
| TASK-045 | 3037 | 24 | 3013 |
| TASK-046 | 3480 | 0 | 3480 |
| TASK-047 | 7099 | 2 | 7097 |
| TASK-048 | 1400 | 0 | 1400 |
| TASK-049 | 2288 | 105 | 2183 |
| TASK-050 | 0 | 0 | 0 |
| TASK-051 | 14 | 0 | 14 |
| 合计 | 43102 | 695 | 42407 |

首个可链接候选在整套 DLL 上暴露静态字节引用探针错误、Uri 签名游标和旧的 TaskAwaiter 身份假设。修复前 11 个 Uri 入口和 1 个同名委托入口各失败 5 行，修复后使用相同的 DLL 及输入重跑。初版索引测试也因旧摘要不一致被拒绝。初次构建和重建记录分开保存。

[安装复验](../../tests/compat/typed_sdk/README.txt)使用独立构建的普通安装和本地 ZIP。两端各通过 17 个严格入口、3 个扩展消费者、4 个值消费者、23 组差分，主组输出与同版普通宿主逐字节一致。三个测试在清理临时宿主时遇到访问错误，分别重新编译、复跑、校验后计入。ZIP 摘要 `9b463cf897e2d83a40a3dd0754abd7d1c96e3b524e7dab9d4285c31efae0ab02`。独立的 Debug 与 Release 安装分别通过 29 项及 4 组外部 C11 客户端。

[Wasm 对照](../../tests/compat/typed_sdk/priority-wasm.txt)保留原表差异。Node 对 x64 表有 149 行差异，对 x86 表有 96 行差异，对 x86 显式 LF 表通过全部 12265 行。[Chrome 和 Edge](../../tests/compat/typed_sdk/browser24r.json)分别对三张表匹配 12111、12164、12260 行。最后一张表的 5 条进程时钟调用不可用。结果属于同机隔离复跑，未获发布批准。

[Windows x64 Release CTest](../../tests/compat/windows-x64-priority-24.txt) 共通过 200 个不同测试。先跑除 compat_priority_index 以外的 199 项，耗时 1675.18 秒。成员归档更新后独立复跑该索引测试 1 项，耗时 5.93 秒。合计以去重的测试名称为准。Debug 与 Release 的安装结果另计。

TaskAwaiter 的编号 6 之前属于非法标识，新增非泛型等待器后是有效类型。已将其同类型存储、不同类型存储及非法编号 7 分开验证，并用原始 CSharp14.dll 在重编验证器上复验 17 个入口、47 个可达方法及 12 个变异。

### 2026-12-19 dev.20261218.25

本机 Windows x64 Release，Visual Studio 2022 17.14.44 和 MSVC x64，.NET SDK 10.0.403 和 .NET 10.0.14。用[完整主组](../../tests/compat/priority/README.txt)分别复验普通、插桩宿主，均通过 2709 个入口、13545 行。另有 2712 个验证器入口、149 类内建变异和 5 类句柄替换。独立采集的 27731 对入口与调用点中，比 .24 多 2431 对。

用 .24 的普通宿主重放本批 256 个新增入口的相同 DLL。255 个入口共 1275 行失败，其余 5 行用于已有行为回归。第一轮完整链接后仍有 9 个入口失败，涉及基类特性虚属性、异常构造的 Type 实参、端点基类及集合复制容量。修复后在同一组输入上完成复验。另有一次构建中途发生跨对象签名不一致，已重编。Debug /WX 报告特性分派末尾的不可达语句，删除该语句后重新链接。成员表绑定于首次通过的 Release 宿主。重新链接后的两宿主另行复验，结果及下列四个文件与首次采集逐字节一致。

| 文件 | SHA256 |
| --- | --- |
| Priority.dll | `59e50518c49ac7642b82c12afe6dc9b260ae686b45757c8203726d3d91b2ecc4` |
| cases.tsv | `57db9102d4b7497d653934d99651317db4f06a3248b310fa5d24b5aff056c89a` |
| raw.tsv | `af8745789aa85b70c695b89d01c92e221150d9533ec1a95023252f531fe529aa` |
| trace.tsv | `f050c0b96877c2988ed070717ddbedb00f25c491ce036d9f0d839edf65742fdb` |

[分组记录](../../tests/compat/priority/all_literals/partition25.json)由本批直接缺口清单、[内联](../../tests/compat/priority/literals/summary25.json)及[反射](../../tests/compat/priority/all_literals/summary25.json)交叉生成。预检退出 3，直接索引为公开 7234、受保护 191，清单 SHA256 为 `f3900aee9517f4a427f365c3626d26e1f9751401a3d22c6a3694e96a4ccf25fb`。47177 个直接缺口包含 5577 个公开常量，另有 41600 个声明尚无直接索引。TASK-024 至 033 剩下的 46 个均在常量组内，TASK-052 和 053 单独验收。下表只统计其余组。

| 任务 | .24 其余声明 | 净增直接索引 | .25 其余声明 |
| --- | ---: | ---: | ---: |
| TASK-034 | 12326 | 33 | 12293 |
| TASK-035 | 199 | 2 | 197 |
| TASK-036 | 2598 | 27 | 2571 |
| TASK-037 | 540 | 5 | 535 |
| TASK-038 | 784 | 14 | 770 |
| TASK-039 | 1989 | 34 | 1955 |
| TASK-040 | 2127 | 0 | 2127 |
| TASK-041 | 872 | 27 | 845 |
| TASK-042 | 599 | 73 | 526 |
| TASK-043 | 1370 | 238 | 1132 |
| TASK-044 | 1816 | 9 | 1807 |
| TASK-045 | 3013 | 13 | 3000 |
| TASK-046 | 3480 | 12 | 3468 |
| TASK-047 | 7097 | 10 | 7087 |
| TASK-048 | 1400 | 24 | 1376 |
| TASK-049 | 2183 | 285 | 1898 |
| TASK-050 | 0 | 0 | 0 |
| TASK-051 | 14 | 1 | 13 |
| 合计 | 42407 | 807 | 41600 |

主组和额外测试存在重合。独立重链后又从 .NET 10.0.14 运行六份参照，检查路径、NFloat、XML、等待器、网络和类型关系，每端 515 行匹配。未把这些行数当成新增声明。部分功能只覆盖具体封闭类型或调用内状态，例如 Stack 和 Queue 仅验证 Int32，颜色限默认调色板，配置等待器没有证明跨线程调度。端点查询没有触发网络通信，ProcessStartInfo 只处理本地配置。

#### .25 安装和平台差异

运行 `python -B tests/host/verify_install.py --toolchain msvc`。Windows x64 Debug 与 Release 各通过 29 项测试和 4 个外部 C 客户端。普通安装、开发 ZIP 和本轮重链的 x64 宿主复跑同一主组，标准输出 SHA256 均为 `0f3f96cef140e159b97890c6cec0d993651af79b91ac2f9c1c5bbe6f543eaa59`。本地开发 ZIP SHA256 为 `b89ff567621144579c09aca47878a49d1a91e915e3190445be9d30a789d06adf`。普通安装和解压包各有 23 组[安装差分](../../tests/compat/typed_sdk/installed-suites-summary.json)及[解压差分](../../tests/compat/typed_sdk/zip-suites-summary.json)。每端还分别通过了 17 个 C# 14 严格入口、3 组扩展、4 组值类型。普通安装中的 calendar_exec 和 generic_owner_exec 首次清理临时 host.exe 时遇到 WinError 5，两项均独立重编复跑通过，保留原始失败。未进行对外发布。

| 执行端 | x64 参照匹配行 | x86 参照匹配行 | x86 显式 LF 参照匹配行 | 仍然拒绝 |
| --- | ---: | ---: | ---: | --- |
| Node Wasm32 | 13375 | 13430 | 13540 | WindowsOptions 5 行 |
| Chrome 159 Wasm32 | 13370 | 13425 | 13535 | ProcessClock 5 行、WindowsOptions 5 行 |
| Edge 159 Wasm32 | 13370 | 13425 | 13535 | ProcessClock 5 行、WindowsOptions 5 行 |

每张表共 13545 行，其中 55 行随指针宽度变化，110 行随换行方式变化。不得以切换参照消去真实拒绝。[Node 核对脚本](../../tests/compat/typed_sdk/priority_wasm.py)及[浏览器报告](../../tests/compat/typed_sdk/browser25.json)保留差异。两端浏览器每端另拒绝 133 项变异。Windows 主组通过没有消除这些平台限制。

#### .25 TASK-034 失败样本

使用[直接指令调用探针](../../tests/compat/priority/hardware/isa.py)和[六项自测](../../tests/compat/priority/hardware/test_isa.py)验证[诊断摘要](../../tests/compat/priority/hardware/isa25.json)。.25 清单中 7259 个不含指针或引用参数的指令方法各有一个直接调用。按程序集、类型、方法名和签名检查编译后的 MemberRef，无重复。两次独立构建得到同一 DLL `525f8e1f58061453ed17b464e72d2af529a2fc6f59ed6e63e0ffea1b94d14568`，调用点、参照输出及每端原始失败日志分别一致。

在 x64 .NET 10.0.14 关闭硬件加速的环境下，7258 个方法抛出 PlatformNotSupportedException，X86Base.CpuId 正常返回。这里只比较控制流。两个 NovaCLR 宿主分别拒绝 36295 个输入，状态码均为 5。7091 个方法在方法体、节或局部变量检查处被拒绝，另 168 个在对应调用点报告外部方法未绑定。探针按预期退出 1。这些记录属于其余 41600 项中的子集，不增加直接索引，也没有证明硬件实现。

#### .25 Windows x64 Release 回归

[CTest 三份原始记录](../../tests/compat/windows-x64-priority-25.txt)合计 200 个不同测试。首次执行除成员索引之外的 199 项，耗时 1416.12 秒，198 项通过。compat_typed_verify 在 0x0600000E 的 IL_0001 报告操作数类型不匹配。原负例把配置等待器编号 1 当作非法编号，期待在 IL_0000 拒绝读取。该编号现在对应合法的非泛型类型，在写入不同类型的局部变量时应于 IL_0001 拒绝。

按[验证器的类型约束](../../src/vm/typed/verify.cpp)修正[测试](../../tests/compat/typed_verify/verify_test.cpp)。对 ConfiguredTask 和 ConfiguredAwaiter 各测试 0 至 3 的全部 16 对源与目标，同类型允许、异类型拒绝。每种类型另验证编号 4 仍在 IL_0000 拒绝。重新编译验证器测试目标后在同一份 CSharp14.dll 上通过，CTest 复跑包括自动带上的 typed_csharp14_fixture，共耗时 36.82 秒。独立成员索引测试通过，耗时 3.61 秒。同一测试源码的 priority_verify 也已重编，用相同的 Priority.dll 验证 2712 个入口、149 类变异和 5 个句柄替换。修正只涉及测试，未改动运行时。按最后一次结果去重，200 项均通过。

### 2026-12-19 dev.20261218.26

Windows x64、MSVC Release、.NET SDK 10.0.403、.NET 10.0.14。按[主组](../../tests/compat/priority/README.txt)生成同一 DLL，两套宿主各匹配 2980 个入口、14900 行。验证器报告 `2983 builtin entries, 151 mutated builtin kinds, 5 handle substitutions rejected`。与 .25 对照，增加 271 个入口、4793 对入口和调用点。旧版普通及插桩宿主分别有 1355、1355 行新增输入未匹配。

普通主组新增 787 项直接索引，涉及 OpCodes、日期、文本、集合、异常、异步完成源、进程配置和 XML 等。另有 7258 项来自[硬件调用](../../tests/compat/priority/hardware/README.txt)。.25 两套宿主均拒绝该组 36290 行，.26 在关闭加速的参照下分别匹配全部行，逐条记录实际调用与 PlatformNotSupportedException 捕获。排除 X86Base.CpuId。该结果不能用来声明向量计算或真实硬件指令可用。另测参数求值和异常过滤、finally、8 组 DLL 变更和 17 组证据变更。

| 主组文件 | SHA256 |
| --- | --- |
| Priority.dll | `c5cf266457af82d4cfde9ad7942af3b702c6f9dc6fbedadf9719ee377c703eba` |
| cases.tsv | `849aa06790c4de7f6f1ca5cc3b9ba956dd483394e898db606d1f85615eaa9e5a` |
| raw.tsv | `ecaa2bb7634184f709d9178774187f3e728df961633a7e3cb64a0f7656c64d73` |
| trace.tsv | `2a954baecd0f491d0683028c02639a6a22ab01776ebeca5238b9ecf636cafe4d` |

[成员预检](../../tools/compat/coverage/README.txt)按完整声明去重，新增 8045，公开 15276，受保护 194。各任务新增量为 TASK-034 增 7258、TASK-036 增 10、TASK-038 增 41、TASK-039 增 60、TASK-040 增 239、TASK-041 增 55、TASK-042 增 20、TASK-043 增 43、TASK-044 增 29、TASK-045 增 30、TASK-046 增 2、TASK-047 增 121、TASK-048 增 129、TASK-049 增 8。

预检返回 3，缺 39132 条直接索引。按[常量分组](../../tests/compat/priority/all_literals/partition26.json)复核 5577 个内联及反射常量，重放 838720 行反射轨迹并拒绝十组证据变更。这些字段没有新增直接索引。TASK-024、032、033 中的 18、11、17 条字段仍在此列。TASK-034 至 053 余 33555 条非常量声明。

[Windows 回归](../../tests/compat/windows-x64-priority-26.txt)共 201 个不同测试，全部通过。首轮 196 项后，启用 NOVACLR_AOT_METRICS 和 NOVACLR_AOT_ROOTS 补跑四项，并在采集完成后单独执行 compat_priority_index。Debug 和 Release 独立安装消费者均通过。两套 Windows 开发安装分别通过 17、3、4、23 组和主 DLL，安装后另行复验 36290 行硬件禁用输入。SDK 打包只对 CMake 构建沿用 2400 秒外部时限。

### 2026-12-20 dev.20261218.27

Windows x64，MSVC Release，.NET SDK 10.0.403，.NET 10.0.14。按[主组说明](../../tests/compat/priority/README.txt)编译，普通和插桩宿主各匹配 3149 个入口、15745 行。验证器报告 `3152 builtin entries, 154 mutated builtin kinds, 5 handle substitutions rejected`。与 .26 比较增加 169 个入口、1824 对入口和调用点。旧普通与插桩宿主回放同一 DLL 的新增用例，分别有 845 和 845 行不匹配。

主组中包含 Windows 几何值、CommandID、数据提供程序常量名称、异步完成态、XML 与 SOAP 元数据、读取器和静态字节数据。首次联合验证发现清理委托参数类型不匹配。现先验证元数据中的 Boolean 标签，再按求值栈的 I4 消费布尔值。修正后 169 个新入口的 845 行全部匹配。Debug 和 Release 安装消费者及两套开发 SDK 的 17、3、4、23 组均通过。Web 实测见[跨平台记录](../../tests/compat/typed_sdk/priority-wasm.txt)。

| 主组文件 | SHA256 |
| --- | --- |
| Priority.dll | `5743043efa44957648e1eaeb8a23bd563ce9d6dee9ea48cb378b3454479233a1` |
| cases.tsv | `0d5ad2cdcd544b393811bc5148f156c7f696082b4f24fd1fff0a7a8ffd6afdef` |
| raw.tsv | `9dd39f715492462afdd5cb439b302afc0992ca5104ac67385c8216449cf2b84d` |
| trace.tsv | `baa0334baef81904547930134e43f2ce91401d4de2cbf579ae3fcabeba92cf04` |

[成员预检](../../tools/compat/coverage/README.txt)按完整声明去重，新增 586，累计公开 15862，受保护 194。新增量为 TASK-034 增 45、TASK-035 增 13、TASK-038 增 6、TASK-039 增 21、TASK-040 增 3、TASK-041 增 23、TASK-042 增 8、TASK-044 增 13、TASK-045 增 17、TASK-046 增 2、TASK-047 增 190、TASK-048 增 30、TASK-049 增 206、TASK-051 增 9。

预检返回 3，仍缺 38546 条直接索引。[常量分组](../../tests/compat/priority/all_literals/partition27.json)单列 5577 个内联与反射验证的公开常量，包含 TASK-024、032、033 的 18、11、17 个字段。TASK-034 至 053 仍有 32969 个非常量声明未取得直接执行证据。

[Windows 回归](../../tests/compat/windows-x64-priority-27.txt)先运行 201 项，再独立复跑 compat_priority_index，合计 202 项通过。

### 2026-12-20 dev.20261218.28

Windows x64，MSVC Release，.NET SDK 10.0.403，.NET 10.0.14。按[主组说明](../../tests/compat/priority/README.txt)编译，普通和插桩宿主各匹配 3544 个入口、17720 行。验证器报告 `3547 builtin entries, 156 mutated builtin kinds, 5 handle substitutions rejected`。与 .27 比较增加 395 个入口、4099 对入口和调用点。旧普通与插桩宿主回放同一 DLL 的新增用例，分别有 1921 和 1921 行不匹配。

新增 395 个入口，包含 202 个向量软件计算入口。另对相同输入核对关闭硬件加速时的 NaN 载荷。与开启硬件加速的浮点归约可有负零差异。旧版已有 10 个新增回归入口通过。首次回放的字符数组在六字节 FieldRVA 上失败，修正后原 DLL 双端复验通过。故意修改 InitializeArray 的操作编号时，短静态数据在 ldtoken 处即被拒绝。测试按数据来源选择最早错误位置并核对方法令牌及错误码。另测取消源 TryReset、回调先后顺序、几何装箱、参数名和 Half 舍入。

| 主组文件 | SHA256 |
| --- | --- |
| Priority.dll | `44cb6aecf63c508af2966c4de1cb0bd28ceff537dfa2399d77fa36eb6c72faee` |
| cases.tsv | `0be926078297fddc0a645b9e3931dbb9fdf4f56215df6f6a9e329050adf5c749` |
| raw.tsv | `57d26ebe76a8d354d9583d5ee65c7b9f5892fe4672f0fbccd34960a80f830375` |
| trace.tsv | `f2b859fb07328d4884f48671299b0ff930c67d8940138a18b15cceb2c8e22d31` |

[成员预检](../../tools/compat/coverage/README.txt)按完整声明去重，新增 1246，累计公开 17108，受保护 194。新增量为 TASK-034 增 895、TASK-036 增 4、TASK-038 增 3、TASK-039 增 16、TASK-041 增 64、TASK-042 增 1、TASK-043 增 9、TASK-044 增 40、TASK-045 增 29、TASK-046 增 13、TASK-047 增 122、TASK-048 增 50。

预检返回 3，仍缺 37300 条直接索引。[常量分组](../../tests/compat/priority/all_literals/partition28.json)单列 5577 个内联与反射验证的公开常量，包含 TASK-024、032、033 的 18、11、17 个字段。TASK-034 至 053 仍有 31723 个非常量声明未取得直接执行证据。

[Windows 回归](../../tests/compat/windows-x64-priority-28.txt)先运行 201 项，再独立复跑 compat_priority_index，合计 202 项通过。

#### .28 的独立复验与跟进修正

[Windows 安装](../../tests/compat/typed_sdk/README.txt)的普通和 ZIP 两端均通过 17 个严格语言入口、3 组扩展、4 组值消费者和 23 组实时差分。第一次预检检测到 SDK 报告正由 .27 切换至 .28，两版摘要不一致。八份报告对齐后，原消费者脚本的六项检查全部通过。独立解码并重建的表与正式清单一致。成员预检中的安装和平台报告绑定到采集时的 Release 库。

[字符数组修复](../../tests/compat/priority/CharRva28.cs)覆盖 6、8、10 字节，含代理对、空字符和副本独立性。两套宿主各通过 24 个独立向量边界入口、120 行和 510 次调用。浮点专项覆盖 72 个入口、360 行。软件参照中两个 NaN 的载荷顺序与硬件路径的零符号要分别记录。早期任务另行组合复验 46 个常量的缓存、非空目标及 GC 后的装箱身份，共 184 个入口、920 行、6440 条调用轨迹，未增加字段直接索引。

首次 Debug 独立安装在 convert_value.cpp 报 C4702。Half 已在专用路径返回，改用编译期互斥分支后，普通浮点解析不再实例化到 Half 路径。随后[组合测试](../../tests/compat/priority/language28/check.py)发现扩展属性内的 using 在 IDisposable.Dispose 调用处被拒绝。跟进修正只接受验证过的读取器句柄。两套宿主分别匹配开启和关闭优化的 7 个入口各 35 行，验证正常返回和抛异常后的关闭状态。最终补丁版 Debug、Release 各通过 29 项安装测试和独立 C11 消费者。三个实现文件与上述冻结采集版本不同。 主 DLL、输入、原始轨迹和去重轨迹在补丁版重新编译及回放后与冻结版本逐字节一致。跟进测试不增加主组覆盖统计。

#### .28 跟进补丁的复跑证据

[补丁版 Windows 回归](../../tests/compat/windows-x64-priority-28-follow.txt)同一次运行通过 202 项。dev.20261218.28-follow 使用上述三个文件的修正。开发包校验后解压，重新链接的普通宿主通过 3544 个入口和 17720 行输入，与原始输出逐字节相同。另跑两种优化配置各 7 个入口、35 行。独立安装验证覆盖 Debug 和 Release，开发包没有发布审批。

[平台记录](../../tests/compat/typed_sdk/priority-wasm.txt)使用跟进前的 .28。按 32 位和 LF 校正后，Node 匹配 17715/17720 行，Chrome 与 Edge 各匹配 17710/17720 行。WindowsOptions 在三端各差 5 行，ProcessClock 在两款浏览器各差 5 行。微软 .NET 10.0.14 WebAssembly 的两项异常消息在文本模式下匹配 10/10 行，在默认资源键模式下仍有 8 行差异。这些结果不外推到补丁包。

### 2026-12-20 dev.20261218.29

Windows x64，MSVC Release，.NET SDK 10.0.403，.NET 10.0.14。按[主组说明](../../tests/compat/priority/README.txt)编译，普通和插桩宿主各匹配 3805 个入口、19025 行。验证器报告 `3808 builtin entries, 156 mutated builtin kinds, 5 handle substitutions rejected`。与 .28 比较增加 261 个入口、4014 对入口和调用点。旧普通与插桩宿主回放同一 DLL 的新增用例，分别有 1285 和 1285 行不匹配。

主组含数值实例、固定宽度向量、Vector2 至 Vector4、托管异常、反射、集合、非空 SQL 值、日期、文本规范化、内存流、配置对象与 Visual Basic 运算。首次组合复验检出流窗口 Seek 返回值、公历年初周数和 TaskFactory 构造指令校验三处差异。按 .NET 10 的窗口相对位置和公历周序修正实现，验证器对工厂构造仅接受精确的构造操作。

单独比较长整型 LINQ 归约时，64 项数组只有下标 0、1、8 分别为 Int64.MaxValue、-1、1。顺序累加与关闭硬件加速的参照一致，默认硬件路径在同一通道累加时可能溢出。越界 ShuffleNative 和最小负整数的 CopySign 同样保留硬件差异。

[指针重载](../../tests/compat/priority/hardware/README.txt)独立复跑 1756 个重载、8780 行。仅接受验证通过的空地址。禁用加速时，48 个 Gather 重载中无效比例的 192 行先抛 ArgumentOutOfRangeException，其他 8588 行抛 PlatformNotSupportedException。非空地址变异在执行前拒绝，输出哨兵不变。首次预检未计入此组。下文记录同一宿主补录后的结果。

| 主组文件 | SHA256 |
| --- | --- |
| Priority.dll | `ca5cca810fe155059472efe5ab82c69327830165bb195c965a63a615565ecfdc` |
| cases.tsv | `7f21b137f5037663d56c76622c3d66956adf7a308e081168c68c79443924f904` |
| raw.tsv | `9ac4a67e7d6d9c3714c72dcab871e9735b0ce00aeefc4f158004336b1e3a7032` |
| trace.tsv | `c9cdfdcb0c8e9f506450ea168e3c7ca02f0f9cebca3f39516280a48092460358` |

[成员预检](../../tools/compat/coverage/README.txt)按完整声明去重，新增 1477，累计公开 18583，受保护 196。新增量为 TASK-034 增 833、TASK-035 增 12、TASK-036 增 5、TASK-037 增 29、TASK-038 增 33、TASK-039 增 14、TASK-040 增 4、TASK-041 增 8、TASK-042 增 55、TASK-043 增 2、TASK-044 增 36、TASK-045 增 80、TASK-046 增 1、TASK-047 增 251、TASK-048 增 34、TASK-049 增 80。

预检返回 3，仍缺 35823 条直接索引。[常量分组](../../tests/compat/priority/all_literals/partition29.json)单列 5577 个内联与反射验证的公开常量，包含 TASK-024、032、033 的 18、11、17 个字段。TASK-034 至 053 仍有 30246 个非常量声明未取得直接执行证据。

[Windows 回归](../../tests/compat/windows-x64-priority-29.txt)先运行 201 项，再独立复跑 compat_priority_index，合计 202 项通过。

#### .29 的平台与安装结果

[跨平台差分](../../tests/compat/typed_sdk/priority-wasm.txt)对同一 DLL 保留原始、32 位及 32 位 LF 三组参照。对齐后 Node 匹配 19020/19025 行，Chrome 和 Edge 各匹配 19015/19025 行。三端均拒绝 WindowsOptions 的 5 行，两个浏览器另拒绝 ProcessClock 的 5 行。新增 261 个入口也在打开栈保护的 64 KiB 默认栈下匹配 1305 行。详见[双浏览器报告](../../tests/compat/typed_sdk/browser29.json)。

Windows 普通安装和解压安装分别通过 17 个严格语言入口、3 组扩展、4 组值消费者和 23 组差分，主组及禁用硬件加速的 7258 个入口两端一致。Unicode 规范化数据补充了来源，打包器初次因公告摘要变化拒绝。核对新旧差异和生成结果后更新受信摘要，改错版本的公告仍被拒绝。独立安装 Debug 与 Release 各通过 29 个测试和 C11 消费者。Windows 严格语言组的 17 个入口、136 个变体和 220 个历史用例均通过，另跑早期版本矩阵。

早期任务的 46 个字段另测 184 个入口、920 行，6440 条调用轨迹未变。数组压力测试含 34 种长度和 5 种模式，另含主组的 5 个入口，共 875 行。两项复验均不增加正式成员计数。

#### .29 同批宿主的指针重载补录

沿用 dev.20261218.29 生产库、两套宿主及 3805 个主入口。按[指针重载校验](../../tools/compat/coverage/README.txt)独立解析、核对直接调用记录、非空指针拒绝和两份宿主摘要。补入 1756 个 TASK-034 签名，与原 7258 项互斥。上文 .29 初次预检的 1756 个待补签名现均记入禁用硬件加速时的异常分组。未验证非空地址、硬件分派或硬件结果。

[补录后分组](../../tests/compat/priority/all_literals/partition29b.json)共有 20535 个声明带直接执行索引，仍缺 34067 项，含 5577 个仅有内联及反射证据的常量和 28490 个其他声明。预检按预期退出 3，发布审批为空。

#### .29-follow 的流释放和运行时辅助方法

本次跟进修正影响 8 个生产文件。主组、补录后的预检表、八份安装报告及 Web 记录仍属于冻结的 .29。用跟进库再次运行同一个 3805 入口 DLL，双宿主结果和原始调用轨迹与冻结版逐字节一致。

[组合回归](../../tests/compat/priority/language28/Streams.cs)新增 4 个入口，原库拒绝 20 行。修正后，开启和关闭优化的 DLL 各 11 个入口、55 行匹配。最初流句柄不能参与 IDisposable 分派。修复后，扩展属性仍因本地方法拒绝流参数而失败。当前仅允许经过验证的本地方法接收 Stream 或 MemoryStream，禁止由这些方法返回流。释放流不会关闭同时存活的读取器。

[运行时辅助方法](../../tests/compat/priority/runtime30/check.py)覆盖本地模块、已验证的非泛型委托方法、类型关联内存及 Marshal 读写。独立输入 8 个入口、40 行，编入临时扩展 DLL 时共 3813 个入口、19065 行。另一模块 5 行验证初始化器重入时计数仍为一。双宿主分别拒绝 35 行越界访问、无效句柄、超预算、外部模块和流返回，保持输出哨兵。首次独立项目把参考程序放在构建输出目录下，编译时未包含 Main。分开工程与构建目录后复跑。独立组未计入 .29 索引。

#### .29-follow 的干净构建与开发包

从 1973 个工作区文件的隔离副本在 Windows x64 配置 Ninja、MSVC Release 和 .NET SDK 10.0.403。[干净构建回归](../../tests/compat/windows-x64-priority-29-follow.txt)先执行 202 项。初次配置结束后新增了两个 CTest 入口，重新配置后分别执行 compat_priority_language28、compat_priority_runtime30，两项均通过。复验的两个宿主另跑字段组 184 个入口、数组组 175 个入口、禁用加速组 7258 个入口和空指针组 1756 个入口，各自输出和调用轨迹均与 .29 一致。

本地包 dev.20261218.29-follow 的 ZIP 摘要为 `d8d0cbccaba1ea7aea9854fe28d1650ef6a3f90315c760311232aee971809082`。原包与解压副本通过 TASK-004、TASK-010，10 个条目通过 CRC 和逐字节检查。C11 消费者重链后，主组 3805、临时扩展组 3813 和两份优化配置各 11 个入口的输出均与跟进宿主一致。这里只记录 Windows 开发验证，Web 证据仍属于 .29。

#### .29-follow 的安装报告

普通安装与开发包解压安装均通过 17 个严格语言入口、3 组扩展、4 组值消费者及 23 套差分。八份报告逐项核对各自的头文件和静态库摘要。报告摘要清单 SHA256 为 411ef5ef01263f0829649093006bfc462cfe6c1de3547aef8d788368e1837464。首次镜像遗漏两份扩展库，补齐后在新前缀重跑。此次独立复验不改变 .29 的正式登记。

#### dev.20261220.31 的主组与扩展组

在 MSVC x64 Release 和 .NET 10.0.14 下执行[主组与隔离扩展](../../tests/compat/priority/README.txt)。18 份新增源码共 108 个入口和 540 行，跟进版旧宿主有 483 行拒绝或结果不符。另有 .29-follow 的 8 个入口。合计 116 个入口首次联合验证有 10 行在 Stream.ReadExactly 的数组重载提前拒绝。修复后同一 DLL 的双宿主结果均为 580 行一致。早期编译重复声明了反射程序集常量，已合并。扩展组初次注册 CTest 的输出目录包含参考工程，引发 CS5001，分离路径后复跑通过。

与 .29 的 3805 个入口合并后共 3921 个入口、19605 行。主 DLL SHA256 为 `5a725cccb1ff04cf51ef2b7c53544af0d69029b81987865257b1517847b88f93`。候选与工作区各自从源码编译并运行两个宿主，DLL、样本、原始及去重轨迹逐字节一致。主组验证器通过。同步复核 35 行负例及独立模块初始化。再次用两个宿主执行 184 个字段、175 个数组、7258 个禁用加速和 1756 个空指针入口，各自原始轨迹与输出和 .29 一致。常量、异常及平台限制保持独立记录。

[新增运行时边界](../design/013-compatibility.md)包括受检的类型关联内存、流、数值、向量、反射特性、诊断和内存配置。修正集合枚举器失效时机、数组非法维数检查、时间格式和异常参数。有效的任意多维数组构造、自定义编码回退、真实套接字收发、线程调度与完整 SQL 和 XML 处理均不在本次证明内。

本地开发包 ZIP SHA256 为 `c86d2924803881a52ecfeb16e10ab9f8cd5695aba9141621f1df367d3fd53937`，普通和解压包通过 TASK-004 与 TASK-010。10 个条目均通过 CRC 及逐字节检查，8 个 ABI 入口不变。

#### .31 的组合及解压包复验

[C# 14 组合](../../tests/compat/priority/language28/Cross31.cs)补充 3 个入口。开启和关闭优化各 14 个入口、70 行通过，两份 DLL 不同且结果一致。隔离目录与工作区各运行两种配置，分别核对 DLL、输入、原始轨迹及去重轨迹一致。用解压开发包重新链接 C11 宿主，3921 个主组入口和 116 个独立入口分别匹配主线输出，标准错误均为空。后者是前者的子集。

#### .31 的预检、常量和安装记录

[候选回归](../../tests/compat/windows-x64-priority-31.txt)在 Windows x64、MSVC 19.44、Ninja Release、.NET SDK 10.0.403 上完成 205 项 CTest。候选按 3805 主组、116 扩展组和两个独立组分别执行。最终工作区把扩展入口纳入主项目后，另跑合并的 3921 个主组入口、116 个扩展组入口、运行时辅助组和优化开关各 14 个组合入口。安装和解压的两套 SDK 各通过 17 个语言入口、3 组扩展、4 组值消费者、23 套差分，八份报告的 SHA256 清单摘要为 `d465e6b5d6ee3d9d51fda6e8835bf22efac9b668359967bbe7a83a30191bc55b`。

[正式采集](../../tests/compat/coverage/priority-summary.json)共记录 44163 个外部调用与入口的对应关系，比 .29 多 1702 个。与 .29 补录版逐键对比，新增 376 个公开声明，无移除。TASK-034 增 171、036 增 3、038 增 2、041 增 2、043 增 43、044 增 6、045 增 22、047 增 101、048 增 11、049 增 11、051 增 4。两组 ISA 另行重编并核验 9014 个禁用加速时的异常入口。该组不提供硬件计算或非空指针语义的证明。

[正式预检](../../tests/compat/coverage/preflight-summary.json)返回 3。54602 个声明中 20715 个公开、196 个受保护声明带直接索引。缺 33691 个，其中 5577 个公开常量已按[内联](../../tests/compat/priority/literals/summary31.json)和[反射](../../tests/compat/priority/all_literals/summary31.json)分别验证。各宿主每组 27885 行，反射轨迹 838720 行，均未增加直接索引。TASK-024、032、033 各余 18、11、17 个常量。TASK-025 至 031 没有缺索引的声明。TASK-051 的 23 个缺项均为常量。详见[分区](../../tests/compat/priority/all_literals/partition31.json)。其余 28114 个缺项中，TASK-047 有 6302 个、046 有 3450 个、045 有 2822 个、036 有 2549 个。发布审批为空，TASK-024 至 TASK-053 均保持 ACTIVE。

#### .31 的 Web 差分

[三端记录](../../tests/compat/typed_sdk/web31-summary.json)沿用同一份主 DLL 和采集站点。Windows x64 参考下，Node 匹配 19420 行，Chrome 与 Edge 各匹配 19415 行。按[位宽和换行复核](../../tests/compat/typed_sdk/priority-wasm.txt)独立验证 60 行位宽和 120 行换行差异后，Node 匹配 19600 行，两个浏览器各匹配 19595 行。每端总计 19605 行。WindowsOptions 在三端各拒绝 5 行，ProcessClock 在两个浏览器各拒绝 5 行，未计入匹配。

#### .31 的独立复核

按[重建与对比流程](../../tools/compat/coverage/README.txt)完成七套共 65 个单元测试，另运行 test_coverage.py 独立重建公开和受保护成员表，两个表与正式采集一致。对比确认 376 个新增键且无丢失，优先组的 46 个字段直接计数仍为零。分别用 .29-follow 普通宿主运行组合组的两个 DLL，每份在新增的 3 个入口上均有 15 行因未绑定方法而拒绝，.31 两个宿主全部匹配。全量测试及离线复核属于作者自检与隔离复跑，不等于发布批准。

#### dev.20261220.32.1 的独立复跑与缺项

在 Windows x64、MSVC 19.44、Ninja Release 上从同一次构建[分两组复跑](../../tests/compat/windows-x64-priority-32.txt)。先跑除主组和索引以外的 204 个测试，再用核对过的索引跑这两项，共 206 个不同的测试，均通过。主组 DLL 的 SHA256 为 `c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0`。用旧 .31 运行新增的 3193 个方法、15965 行输入，15925 行首次对照失败。修订版运行全量 7114 个方法、35570 行，两套 NovaCLR 宿主各自与同一 DLL 的 .NET 10.0.14 结果一致。诊断宿主还保留[90922 个入口与调用点配对](../../tests/compat/coverage/priority-sites.csv)，比 .31 增加 46759 个。

[成员预检](../../tests/compat/coverage/preflight-summary.json)按完整键核对，新命中 9504 个公开声明和 19 个受保护声明，无移除。分项新增如下。

| 任务 | 新增 | 任务 | 新增 | 任务 | 新增 | 任务 | 新增 |
| --- | ---: | --- | ---: | --- | ---: | --- | ---: |
| TASK-034 | 1248 | TASK-038 | 266 | TASK-042 | 146 | TASK-046 | 253 |
| TASK-035 | 121 | TASK-039 | 1272 | TASK-043 | 238 | TASK-047 | 2046 |
| TASK-036 | 1174 | TASK-040 | 654 | TASK-044 | 322 | TASK-048 | 227 |
| TASK-037 | 266 | TASK-041 | 346 | TASK-045 | 425 | TASK-049 | 519 |

预检按约定退出 3。54602 个声明中 30434 个有直接执行索引，仍缺 24168 个。已命中组含 9014 个只在禁用硬件加速时验证的异常入口，未证明硬件路径。[缺口分组](../../tests/compat/priority/all_literals/partition32.json)中的 5577 个常量有[内联](../../tests/compat/priority/literals/summary32.json)及[反射](../../tests/compat/priority/all_literals/summary32.json)证据。[字段复验](../../tests/compat/priority/literal_fields/audit32.json)另用 177 个程序集，两个宿主各对 5577 个常量的三种字段操作和五个输入核对 83655 次可捕获异常，未增加直接声明计数。TASK-024、032、033 分别还有 18、11、17 个常量。TASK-051 有 23 个。其余 18591 个非字面量和已列行为边界继续按任务验收。

开发包 dev.20261220.32.1 的 ZIP SHA256 为 `32fa16a77393e55cd7b077334759b4f903a03755a86d659c363e7a2bdfdbbce3`。普通安装及解压安装分别通过 17 个语言入口、3 组扩展、4 组值测试和 23 套差分。八份[安装记录](../../tests/compat/typed_sdk/README.txt)的摘要清单 SHA256 为 `4f9fae19a08e257123750278a4cc6d5daeb57b3e02f646fe652e80ba2ee9004a`。解压包另以 C11 重链普通宿主，35570 个输出行与同版构建一致。旧 .32 在两种安装的 tail_exec 上均因 1 MiB 栈溢出而失败，旧包不用于交付。修订版保持原栈设置、来宾深度和预算，复测普通递归、资源上限、异常、非法输入及批处理恢复。

[Web 对照摘要](../../tests/compat/typed_sdk/web32-summary.json)单独记录平台差异和拒绝。Windows 安装冻结时的 priority_browser.py 仍使用 64 KiB 报告限制。Web 复验另使用仅优先组申请 256 KiB 的脚本，主树保留已复验的浏览器版本。Windows 的执行器、DLL 与期望值不受这个报告入口影响。未验证所有操作系统、AOT、外部应用、上游全套测试或正式发布。

## 2026-12-20 · TASK-054 文档与前置复跑

作者自检。Windows x64，基于 3b234c8 加本地未提交实现、测试和文档，使用 Python 3.14、.NET SDK 10.0.403 及 10.0.14 输入。以下为[审计实施单](054-bcl-audit.md)的接手起点，不是 TEST-054 实施验收。各命令在仓库根运行，退出 0。

| 命令 | 本次观察 |
| --- | --- |
| `python -B tests/compat/il/verify.py --patch 10.0.14` | 172 个托管程序集，137,880 个方法，131,802 个带 IL，2,851,785 条指令。解码夹具和错误补丁、版本错配、不完整运行时拒绝通过。输出 NovaCLR=NOT_RUN |
| `python -B tests/compat/coverage/test_coverage.py` | 52,442 个公开声明，2,160 个受保护声明，归属及拒绝测试通过。托管索引 30,219 加 215 共 30,434，独立组件独有 1 条不并入 |
| `python scripts/check_docs.py` | 106 页，54 条追踪记录，检查任务结构和本地链接。人工核对 ADR-0008、REQ-054 到 TEST-054 的对应关系与发布条件 |

实现方法数含非公开成员，声明索引含字段等非方法成员。两者无法直接计算原版方法体执行比例。未运行 NovaCLR 宿主、AOT、Wasm32 或性能测试，本轮仅修改文档。尚无路径审计结果、迁移结果或独立接手结论。

## 2026-12-20 · BCL 审计前的归档整理

同一 Windows x64 工作区，Python 3.14。作者自检及作者隔离复跑，尚无独立接手。仅清理离线工具和本机生成物，未改变运行时、ABI 或旧证据。原生替代是否能撤回仍由 [TASK-054](054-bcl-audit.md) 取证。委托辅助函数 task_continuation_delegate 在运行库外有[绑定测试调用](../../tests/compat/typed_bind/bind_test.cpp)，不能依据 src 内部引用数删除。

- `python -B tools/compat/bcl_audit/baseline.py --by-task` 对账 28 个归属任务，54,602 个声明等于 30,434 个直接索引、5,577 个已另验常量和 18,591 个其余缺项之和。静态 IL 清单的 207 个 InternalCall 标志和 1,211 个 P/Invoke 标志不能当作缺失绑定数。原版执行和原生替代数量均为 UNKNOWN。
- 运行 `python -B tests/compat/bcl_audit/test_baseline.py` 通过 5 项。分别以 `python -B` 运行 tests/compat/coverage 下的 test_compare_runs.py、test_compare_sites.py、test_preflight.py，通过 10、4、6 项。没有重建 BCL 或测量运行时性能。
- 隔离复现 Git 换行问题。在临时仓库以 core.autocrlf=true 写入和检出原始样本，evidence.csv 及工具 Program.cs 字节发生变化。增加属性后初检仅 .gitattributes 自身换行变化，固定其为 LF 后，复制当时 Git 可见的 tests/compat、tools/compat 和属性文件，在临时仓库执行 `git add .` 和 `git checkout-index --prefix=restored/ -a`，1,547 个文件逐字节一致。检出副本内基线及两组比较测试共 19 项通过。原工作区没有暂存。
- 两份被忽略的 literal_access 旧工作目录和五份 Python 缓存已移至本机 out/local-history 下独立目录。复跑不依赖它们。需要查看旧日志时使用 literal-access-before-task054 下的 _run 和 _test。正式复验仍使用[全新输出目录](../../tests/compat/priority/literal_access/README.txt)。

## 2026-12-20 · TASK-054 实际执行与移除实验

作者自检、同作者隔离实验。见[审计报告](../evidence/bcl-054.md)、[冻结摘要](../evidence/bcl-054/summary.json)和[原始输入清单](../evidence/bcl-054/inputs.sha256)。本次不使用外部 VM 代替 NovaCLR，微软进程负责生成行为参照和静态清点。

- 复跑 `python -B tests/compat/il/verify.py --patch 10.0.14` 和 `python -B tests/compat/coverage/test_coverage.py`，均退出 0。初次路径反例因缺少 paths 模块失败。添加工具和独立插桩宿主后，5 项路径测试及 5 项基线测试均通过。
- 按报告在 Windows x64 构建并实际运行各步骤。误在 172 份装载结果收齐前汇总时，工具拒绝不完整输入。初版按单一来源汇总遗漏三个交集，已改成多来源并增加回归。最终 20,073 个声明命中原生处理，3 个也命中原版 IL，34,529 个未知。不能将其解释为完整支持率。
- 以 `python -B tests/compat/bcl_audit/verify.py --replay <采集目录> --ref out/NovaCLR-compat-10.0.14 --out out/task054-verified` 回放成功，五张 CSV 与上次修正后汇总的 SHA256 相同。使用隔离安装的 jsonschema 检查摘要及错误目标负例。只读数据包 task054.zip SHA256 为 `30982016c2aba66bb93f1d66dc4ba786f07ed7ac5f038b9e51b404e3c57b5dcc`，ZIP 自检通过。不包含运行时 DLL、宿主或编译语料，复跑需自行从指定版本与本仓库恢复源输入。
- [对照](../evidence/bcl-054/control.log.txt)与三个单项移除组均达到实验断言。对每组五次失败复核首错位置、状态与结果哨兵，篡改位置的反例被拒绝。正式源码未删除绑定。
- 运行 [effects.py](../../tests/compat/bcl_audit/effects.py)，五组输入均在 Sum 溢出后读回 1。对[记录](../evidence/bcl-054/effects-trace.tsv)核对每次只递增和分派一次。另在报告发布前注入中断，目标未生成，上轮结果未变，重试得到相同的五张 CSV 和摘要，重用目标被拒绝。
- 使用 Scan 的 --locate 按装载首错逐个反查，得到[六个方法及特性](../evidence/bcl-054/locations.txt)。[分派索引](../evidence/bcl-054/handlers.txt)中的 229 组均能定位到 C++ 分支，201 组有迁移候选。反查单目标 FastAllocateString 得到 22,416 个声明，与正向统计一致。加入异常资源查询后得到 22,449 个唯一声明。

## 2026-12-21 · TASK-054 重采集核对及实例复核

同作者隔离复跑。按[复验步骤](../evidence/bcl-054.md)检查 --hosts 生成的全新目录，五张 CSV 和摘要逐字节匹配 --replay。对其 Priority.dll 和用例重跑加强断言的 ablate.py，四份日志与首批逐字节一致。effects.py 再次生成相同的写入轨迹。317 个静态未匹配项均有基类签名候选，继续保留未知。

本机 out/task054-verified/task054-audit-20261221.zip 在首批归档基础上加入报告、分派索引、继承与实例分析。45 个文件的 ZIP 完整性检查通过，补充文件逐个与原件核对。归档 SHA256 为 `41f7c92069af2dd512033720e9a33ff15e0d246d891230f2b39d02e0be0f6ca3`。归档未包含 DLL 与宿主，不能独立运行。文档检查及 Git 已跟踪文档的空白检查通过。

新增 --instances 后重新编译 Scan，默认扫描摘要未变。实例补充输入 SHA256 为 `8449ae2d8a099a8f3ed7d34b1a058b89b3ba3f5843b59314385498b6e9d632e5`。8 项路径测试、5 项基线测试、4 项实例测试通过。[实例复验](../../tests/compat/bcl_audit/verify_instances.py)覆盖 530,824 个调用点的分类对账、两个代表入口、10,936 个非泛型候选和两项反向计数。2,331 个泛型候选尚未批量展开，动态目标与服务缺失仍需逐项取证。未执行独立接手、AOT、Wasm32 或性能验收。

## 2026-12-21 · 原版 BCL 第一阶段

作者自检和同作者隔离复跑。命令、环境和边界见[阶段报告](../evidence/bcl-phase1.md)。172 个官方 DLL 分进程全部通过装载。Math.Sign 独立入口通过五组输入。三个 VB Int32 绑定已删除，Widthint 通过五组输入，15 个外部解释返回均能关联调用点。7,114 个入口共 35,570 组输入与参照一致。逐批核对[新摘要](../evidence/bcl-phase1/summary.json)与旧快照，主组原生命中减少 3 个，未知数保持 34,529。历史报告回放逐字节相同。

独立双参数库、同句柄补载、深度及预算、缺依赖、身份歧义、访问和签名错误、显式初始化拒绝、错误特性与合法无体访问器拒绝执行均通过。18 项 CTest、实例反查及 Sum 异常写入复验通过。本批为 Windows x64 静态库的限定子集，未做独立接手、AOT、Wasm32 或性能测试。

## 2026-12-26 · TASK-054 原版 BCL 第二阶段

作者自检及同作者隔离复跑，Windows x64、MSVC 14.44、.NET 10.0.14。[阶段报告](../evidence/bcl-phase2.md)给出命令、范围与证据。入口显式加载 System.Runtime 和 System.Private.CoreLib。对同一调用方按旧选择、原版优先仍保留旧绑定、撤销旧绑定三次运行。旧宿主的两条多层入口共 10 行拒绝。后两次均通过 18 个入口 90 行，45 对带类型事件和 150 条托管返回完全一致。标量与带类型五层深度和 23、30 步预算边界通过，已发生的写入保留，失败批次输出保持原值。

[八个 CoreLib 签名](../evidence/bcl-phase2/changes.csv)撤销替代。原版成功返回覆盖 11 个声明，原生分派 20,065 个，来源未知 34,526 个。主组 7,114 个入口 35,570 行通过，172 个 DLL 各自装载成功。三批[回放](../evidence/bcl-phase2/frozen.log.txt)和实例反查均通过。错误目标、篡改或缺失返回轨迹均拒绝。Release 联合配置 [181 项测试](../evidence/bcl-phase2/ctest-all.log.txt)全部通过，整数回放 78,336 行和 28 个包装方法的 1,792 行合格。首次 Debug 构建遇到 C4702 和 C1128，调整浮点估算分支和单文件对象格式后，Debug、Release 基础安装各 29 项通过。

重新生成主组及六组配套引用归档、十组差分回放和两套安装树的八份验收记录。独立编译的[两套 SDK 宿主](../evidence/bcl-phase2/sdk-clients.log.txt)各通过 35,570 行，标准输出与审计宿主逐字节一致。预检按预期退出 3。[当前批次](../evidence/bcl-phase2/preflight-summary.json)与 .32.1 工作清单只有安装摘要不同，缺直接用例索引 24,168 项。尚未验证独立接手、AOT、Wasm32 或性能。完整兼容验收继续阻塞。

### 2026-12-26 · TASK-054 第三阶段基础标量

[第三阶段原版 IL 报告](../evidence/bcl-phase3.md)与[校验摘要](../evidence/bcl-phase3/inputs.sha256)记录 48 个 Abs、Clamp、CopySign 声明、异常来源和共享预算。专项 910 行中，719 次正常返回，191 次异常捕获。两台 Release 宿主各测九组 1,410 行。默认栈的集合回调溢出及跨两类调用图的可达 IL 总量问题均已修复并加入边界复测。主组 35,570 行通过，原版 75 个、原生 20,019 个、交集 16 个、未知 34,524 个。172 个程序集装载通过。四批历史重放和第三阶段重新采集均已核对摘要与整表。

联合 [Release 测试](../evidence/bcl-phase3/ctest-all.log.txt)185 项通过，基础安装 Debug 和 Release 各 29 项通过。两套 Windows 开发安装各通过 23 组差分，另用两个外部 C11 宿主验证主组结果。AOT 只覆盖既有 39 个入口，11 个迁移后的入口使用解释器。[预检](../evidence/bcl-phase3/preflight-summary.json)退出 3，缺直接索引 24,168 项，尚无发布批准。独立接手、跨程序集 AOT、Wasm32 托管路径和性能未验收。

### 2026-12-26 · TASK-054 跨库值类型与共享依赖

[Decimal 按值调用](../evidence/bcl-values.md)和[范围限制](../evidence/bcl-scale.md)合计撤销五个重载的直接替代。复核跨程序集类型身份、四字结果、私有构造、只读数据、不同缩放、软件乘法、异常消息、重抛与外逸。旧版 192 行消息差异在新采集中消失。Release 每台宿主 3,430 行，三轮实测核对每个清单原件后仅归一化输出路径，结果一致。独立 Debug 同样每台 3,430 行。期望拒绝及未处理异常均单列。

本批共 85 个原版声明、20,014 个原生声明、21 个交集、34,524 个未知。[静态归并与实际阻塞](../evidence/bcl-candidates.md)列出 10,883 个非泛型入口和 31,513 个闭合实例。单独复现 List 扩容、整数数组求和、运行时类型及空参数抛出。实测阻塞仍未覆盖所有静态候选。对照软件 ISA 的 Sum 60 行全匹配，与本机默认加速环境有 9 行差异。

[证据摘要](../evidence/bcl-scale/inputs.sha256)覆盖开发包 dev.20261226.bcl3r6 和同批回放。Windows Release CTest 185 项全部通过，Debug 和 Release 独立安装各过 29 项及四个 C11 消费者，安装版和解压版各过 23 组实时差分与 179 条错误行为检查。预检返回 3，仍有 24,168 个声明缺直接索引。作者自检与隔离复跑不等于独立接手或正式发布。

### 2026-12-26 · TASK-054 第七批和第八批

[第七批](../evidence/bcl-mixed.md)撤销 17 个直接绑定，主组 1,420 次改走原版，105 次相同操作号的分派保留，另验三种集合 CopyTo 的诊断、异常和恢复。[第八批](../evidence/bcl-signed.md)再迁四项，178 个根的 134 个位置切换 6,651 次。保留 13 个邻近签名的 1,258 次分派。与第三阶段开始前相比，基础和 Decimal 数学重载合计 53 个，后续两批 21 个。三阶段累计[85 个唯一直接签名](../evidence/bcl-signed/direct-signatures.csv)。

- **作者自检**　基于 3b234c8 的未提交工作区，Windows x64，MSVC 19.44、SDK 10.0.403 和 10.0.14。按[第八批步骤](../evidence/bcl-signed.md)从空目录构建，Release [185/185](../evidence/bcl-signed/ctest-all.log.txt)，普通和审计宿主各核对 7,114 个入口及 35,570 行。第三阶段首次调用图检查因五个宽度用例各含两个绑定而退出。修正目标和位置判定后，重新从空目录通过全部 14 步。首次日志保持在原工作目录的 suite-first，原始日志中的 suite 路径记载的是移名前的位置。
- **隔离复跑**　独立安装的 [Debug 和 Release](../evidence/bcl-signed/installed.log.txt)各 29/29 及四种 C11 消费者。dev.20261226.bcl3r8 普通与解压安装各 23 组 SDK 差分、179 条公开错误断言和 35,570 行主组。首次冷编译两次超出 240 秒，真实[双包回滚](../evidence/bcl-signed/sdk-rollback.log.txt)在调整编译和整包超时后通过。解压版提前启动造成参照缺件，待完整输入就绪后另建目录复跑成功。首次 [原生诊断](../../tests/replay_native.py)未加载 jsonschema，按 [requirements.txt](../development/requirements.txt)使用 jsonschema 4.26.0 和 PyYAML 6.0.3，重新通过 [22 项归档检查](../evidence/bcl-signed/native-replay.log.txt)，未测时。首次 ISA 对账缺同批预检，完成正式预检后第七和第八批各通过 27 组追踪核对及 22 项拒绝。
- **独立接手复核**　其他代理用同机留存的真实原件独立重算 [1–4](../evidence/bcl-signed/test-01-04.log.txt)、[5–8](../evidence/bcl-signed/test-05-08.log.txt)、[9–12](../evidence/bcl-signed/test-09-12.log.txt) 和 [13–16](../evidence/bcl-signed/test-13-16.log.txt)。另有隔离 C11 复编和 DLL 实验。复核涵盖映像、调用位置、返回顺序、首错与恢复，未在外部机器独立重建全套 VM 和全部发布目标。四个审核记录是分工复核摘要，复跑命令见实施单和报告。

新旧标量调用链各核验 150 次有序返回和 45 对带类型分派。加强冻结位置对照后分别拒绝 7 项改写。离线别名和签名检查分别增加 14 与 31 项拒绝，内部单映像 AOT 增加 5 项回执拒绝。外部筛选器独立补测每台 30 行，外部方法自身带筛选器的五行仍在执行前拒绝。生产库仅归档 122 个 src 对象，与上批相同的八个公开 C 入口，未将测试宿主纳入普通安装。

[仅解码驱动](../../tests/compat/typed_decode/README.txt)的旧手工对象列表无法链接。改为连接 CMake 构建的 novaclr 静态库后，Debug 和 Release 各核对 203 行静态结果。10.0.10 和 10.0.14 的 203 种编码全部通过。Release 的 17 个原始入口执行 446 步，另有 10 个 sizeof 与四个 volatile 入口。构建路径不同会改变 VolatileCases.dll 的调试路径和 MVID，两份产物的四个 MethodDef IL 一致，未以新摘要覆盖历史记录。

[预检](../evidence/bcl-signed/preflight-summary.json)与[常量联验](../evidence/bcl-signed/literal-links.json)独立重建的 26 个文件一致。预检退出 3，仍有 24,168 个声明缺直接用例索引，未许可发布。[共享阻塞](../evidence/bcl-blockers.md)按当前实测的六个受限声明、独立包装和消融对照分开交接。TASK-054 只验收来源清点和代表路径，未知项继续阻断兼容发布。

在 x64 开发环境中运行 `python -B scripts/check_docs.py --all --toolchain msvc` 通过。检查覆盖 116 个页面、54 行需求追踪、八个历史批次及八个 ABI 声明。对第八批 1,386 条输入和产物逐文件复读，清单 SHA256 为 `d3b4d1ce0aba74eb5a40de49a9e99e2ad2b7797805c13a4af18f2364db8def0c`。清单内 133 个归档件与证据目录双向吻合。第七批原件保留单独摘要，沿用的四张 InternalCall 静态表见共享阻塞清单。

## TASK-054 审计验收索引 · 2026-12-26

按[TEST-054](../development/acceptance.md)顺序查找原始证据。范围是 Windows x64，.NET 10.0.14，解释器与注明的内部单映像 AOT。各批保持独立输入，后续组没有重测的结果保留初次取证批次。测试通过表示符合对应行的行为和拒绝要求。

| 核验内容 | 可直接检查的证据与判定 |
| --- | --- |
| 标量和返回位 | [48 个直接重载](../evidence/bcl-phase3.md)及[本批方法级证据](../evidence/bcl-signed/math-summary.json)。负零与 NaN 用原始位检查，缺依赖时不得返回旧实现的结果 |
| 跨库抛出与捕获 | [第三阶段复跑](../evidence/bcl-signed.md)的 910 行包括 719 次正常返回和 191 次捕获。核对原版辅助方法、IL、重抛与 finally，外逸返回 6 并保留输出 |
| 图和总预算 | [图规模](../../tests/compat/bcl_audit/graph_limits.py)和[计划注入](../../tests/compat/bcl_audit/scalar_limits.cpp)分验 128 个实例、128 个入口、4,096 字节与累计 1 MiB。越界一单位时为 7 |
| 混合声明 | [第七批](../evidence/bcl-mixed.md)迁移 17 项，保留 105 次同号调用。[第八批](../evidence/bcl-signed.md)四项再切换 6,651 次。保留反向转换与 UInt32.BigMul，依赖补载和重复身份用[同上下文调用](../../tests/compat/bcl_audit/signed_recovery.c)复核 |
| 非泛型 CopyTo | [三种集合的 45 行](../evidence/bcl-signed/copy-to-sites.tsv)含 15 次外逸。核对 array、消息、HResult 和恢复，仍属原生 |
| 依赖去重 | [静态清单](../evidence/bcl-signed/potential-manifest.json)和[图变异](../../tests/compat/bcl_audit/test_potential.py)区分重复、环、开放实参和未决分派 |
| 栈与恢复 | [深度组](../../tests/compat/bcl_audit/depth_cases.py)在默认 1 MiB 预留栈上核验 64 层调用、65 层拒绝和上下文恢复，未测栈峰值 |
| 异常及资源身份 | [专项执行](../evidence/bcl-signed/focused.log.txt)逐组核对格式化结果、字面量身份、筛选器重入、异常链、回收和恢复 |
| 拒绝错误的调用树 | [变异实验](../evidence/bcl-phase3/graph-mutations.log.txt)核对 85 个闭合实例、150 条边及 215 个调用者。错误实现标志和同步方法提前拒绝 |
| 跨映像方法身份 | [第二阶段](../evidence/bcl-phase2.md)与[新采集](../evidence/bcl-signed/scalar-sites.log.txt)各比较 150 次返回与真实调用点，检查父返回、调用顺序、异映像同号 Token 和目标错换 |
| 全量静态清点 | [逐任务账](../evidence/bcl-signed/by-task.csv)覆盖 54,602 个声明，其中 54,285 个有实现映射，317 个未决。内联常量的结果不计作读取字段 |
| 区分相同结果的来源 | [真实后端对照](../evidence/bcl-signed/core-aot-classification.tsv)区分解释、AOT、包装层原生调用及只有索引或缺少轨迹的情形 |
| 独立宿主执行 | [主组记录](../evidence/bcl-signed/priority-managed.tsv)与[实际绑定](../evidence/bcl-blockers.md)保留原版帧、服务与原生分派。每个入口必须核对具体签名和位置 |
| 共享阻塞 | [List 隔离移除](../evidence/bcl-signed/shared.log.txt)用一个精确绑定、两个静态可达声明和一个实测受阻声明验证重复边与环，接口分派保留未知 |
| 异常与副作用 | [禁用硬件](../evidence/bcl-signed/isa-audit.log.txt)的异常与正常返回分列。[写入轨迹](../evidence/bcl-signed/effects-trace.tsv)核对溢出前只写一次。无热点证据的路径仍在[候选清单](../evidence/bcl-candidates.md)内 |
| 错配、中断与恢复 | [历史批次](../evidence/bcl-signed/historical-replay.csv)、[反例](../evidence/bcl-signed/historical-refusals.log.txt)及[已发布目录保护](../evidence/bcl-signed/recovery.log.txt)验证错误补丁、引用包、错误目标、混合摘要和真实进程中断不能发布结果 |

仍缺完整的实际缺失绑定并集、所有动态实参、逐平台和逐后端行为。按[共享依赖与责任任务](../evidence/bcl-blockers.md)继续开发。以上证据不能证明 .NET 10 BCL 全量兼容、外部应用覆盖或发布资格。

### 实例与索引迁移的补充复验

详见[集成复跑](../evidence/runtime-2431.md)。第十二批普通和审计宿主各通过 35,570 行。固定入口不增加，258,155 次直调改走原版。单映像 AOT 与跨映像解释组共保留 22,134 行。外部组要求在没有依赖的单映像模式下拒绝，并逐行检查跨库执行和预算。

第十三批新增三个公开 Char 方法和三个内部辅助方法的进入与返回。详见[方法映射](../evidence/bcl-hex/README.txt)。十个双宿主专项通过。长度扫描使用默认硬件参照仍有 6 行差异。

合并复核使用 stageH 和 relH。初始化预算、闭合接口继承及只读跨度防御性复制的四项 CTest 均通过。普通和审计宿主各自复验固定的 35,570 行。分派表、托管轨迹、两份输出及错误流与第十三批的逐文件摘要相同。详见[复验输入和结果](../evidence/runtime-2431.md)。

文档全套检查包括 MSVC C11、C++17 声明，前八批摘要及五批紧凑证据。缺少输出项、同名项重复、摘要格式错误及 changes.csv 内容漂移在隔离副本中各被拒绝。脚本没有代替真实宿主测试。

stageG 的 Windows x64 Release 在同一轮通过 242/242 项 CTest。后续 stageH 的独立安装复验在 Debug、Release 下各通过 29 项和 4 个外部 C11 客户端。x64 与 Node Wasm32 在标量 AOT 组核验 8 种路由，不计作全 VM 通过。见[联合回归的版本边界](../evidence/runtime-2431.md)。
