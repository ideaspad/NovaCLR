# DESIGN-030 R8 安装、兼容证据与发布判定

[REQ-074](../product/PRD.md) · [ADR-0026](../adr/0026-release-evidence.md) · [BR-074](../domain/business-rules.md) · [TASK-074](../tasks/TASKS.md) · [TEST-074](../development/acceptance.md) · [R8.1、R8.2](../tasks/055-single-kernel.md)

本页定义本地复核和发布前置条件。以对应制品的执行记录判断当前实现。第 9 节的研究记录来自不同修订，不能相加，也不能作为本轮产品验收成绩。

## 1. 需求背景

交付方需要回答哪一个宿主能从哪一份安装物，在什么目标上按声明运行哪个应用。维护者还需要区分方法无法准备、运行时拒绝、观察到不同结果、缺少证据及不受支持。一个通过的回收样本无法解释同一实现包里的其余声明。旧版程序的同名方法也可能使用不同布局、后端或依赖。

## 2. 目标

从新目录复跑采集与核验。能从目标、调用者和原 IL 位置追到候选文件与对应的独立预期。明确缺项归属、命令、恢复路径。少一个合法用例、替换一份库或将研究包混入送审目录时，不能据此批准产品。

## 3. 非目标

不改变运行库和 ABI。集中复核不执行第三方应用、不运行 Markdown 中的命令、不分发微软实现包、不做自动签名、部署或批准。检查通过的证据结构只允许进一步审查。DHE、未上机目标、新宿主入口和其他提案各自评审。

## 4. 当前基础

沿用 [DESIGN-013](013-compatibility.md) 的兼容输入与行为判定、[DESIGN-014](014-bcl-execution.md) 的声明和路径分层、[TEST-049 至 054](../development/acceptance.md) 的全部断言及 [K13](../development/kernel-validation.md)。历史工具的状态码按其 ABI 和执行主体解释。尤其不能把旧审计协议的未处理异常值直接写入本版 [NCR_Status](../../include/novaclr/api.h)。历史扫描可以提供候选键，使用新内核运行时须重采真实行为。

第一条命令在仓库根使用 Python 3.11 或更高版本的标准库。无需网络、SDK、外部程序集或已安装的 NovaCLR。

```powershell
python -B tests/kernel/release/review.py
if ($LASTEXITCODE -ne 3) { throw 'expected an incomplete review' }
```

预期为研究模式，八组输入缺失，六个专项均未完整验证，release 为 false。若当前工作树未包含脚本，先取得成套测试源，不能把缺文件导致的启动失败记作通过。

## 5. 总体设计

| 输入或组件 | 核对内容 | 交付给下一步 |
| --- | --- | --- |
| 冻结计划 | 由验收方在运行前确定分母、期望和制品，另存计划摘要 | [plan.csv、reports.csv、blobs](../../tests/kernel/release/README.txt) |
| 独立参照 | 同补丁微软进程、规范、手算或有出处的评审记录 | 不含候选实际输出的期望 |
| 测试执行 | 候选库、独立宿主、实际后端、目标专属输入、每次调用和失败 | 原始结果、命令、依赖、退出码和文件摘要 |
| 专项核对 | 按各自输入做清单重算、差分和故障恢复。内部观察器另记 | 逐行证据、首错和未测范围 |
| [集中复核](../../tests/kernel/release/review.py) | 研究模式分别查八组，产品模式只核指定制品与计划，禁止混用 | 单次 JSON，保留未决项，不创建批准记录 |
| 发布评审 | 按目标、身份、声明范围和剩余风险核验全部材料 | 有效授权或停止交付，保留上一可恢复版本 |

两种模式之间没有自动晋级路径。代表性样本只用于找到反例和校验工具。若某批可作为送审证据，须以计划锁定的身份重新组织原始记录并独立验证。不能转换一个总数为一组逐条通过结果。

## 6. 详细设计

### 6.1 身份、分母与有效期

每个送审单元绑定目标、SDK 和实现包、补丁、引用包、应用输入、宿主、ABI 前缀、优化选项、后端及修订。记录源码和工具链摘要、头库依赖、应用许可范围、审批人及时间。共享期望可跨目标引用，同一目标的实现、SDK 和实际运行记录必须匹配。运行后再从送审目录算出的计划摘要无法证明事先冻结。

[基础核验](../../tests/kernel/release/check.py)以 target、group、case_id、backend 为唯一计划键，复核原始收据、实际执行者、后端、结果和配套制品。其 [输入分类](../../tests/kernel/release/inputs.csv)只规定最低组别。仍需逐条比对所有预登记成员、签名、应用及负例，检查正例和拒绝时机。单独覆盖每个组名不足以证明分母完整。

[集中复核](../../tests/kernel/release/review.py)只读本地已知来源、核验期间不变的目录。新输出使用独占创建，已存在时拒绝覆盖。失败保留原件，更换输出路径后重跑。不同修订、位宽、框架授权、指令实现、投影选择、运行时服务或目标变更须重做受影响结果。仅追加日志不改变候选身份。

### 6.2 每组通过条件

| 专项 | 独立分母和关键拒绝 | 必须补齐的证据 |
| --- | --- | --- |
| TEST-049 | 清单按程序集身份、类型、成员种类、名称、完整签名定位。保护成员、继承、接口、转发和余项分别核对 | 逐个声明对照，身份重复、错版本、未分类、未跑和缺少原始记录均阻断。框架授权与实际方法进入分别计量 |
| TEST-050 | 编译器版本、语言开关、组合、历史回归、托管优化、本机 Debug 与 Release 分开。名称负控单列 | 每个合法输入的行为及副作用匹配，严格模式零拒绝。缺失名解析拒绝不可计入正常调用命中 |
| TEST-051 | 编码、前缀、输入形状和服务分别建表。静态出现、解码、验证、投影、真实执行分别计量 | 每条适用指令与组合均有正确结果、异常及边界证据。内部调用和动态依赖闭合，不以投影次数顶替未进入的原始指令 |
| TEST-052 | 各目标的公开安装宿主、值和引用形状、异常、回调、解释、AOT 和双向混调逐项对照 | 核实真实进入、结果提交、根与内存增长后的视图。错包、错签名必须先拒绝。缺后端不能改走其他实现补数 |
| TEST-053 | 独立冻结候选、上游套件、已获准真实应用、部署、符号、安全、许可、性能、回退和授权 | 对每个平台重建和独立运行，核对真实负载与预算，审查未测与差异，缺正式应用或核准的上一版本时停止发布 |
| TEST-054 | 完整声明只计一次，调用点、实例、实际原版 IL、服务、投影、替代和未知逐边记录 | [原审计规范](../tasks/054-bcl-audit.md)中的数值位、异常、深度、资源、栈、绑定和移除回归仍逐项适用。未运行、投影及待审不能改列原版命中 |

### 6.3 两种模式与错误

研究模式接受下表内的任意子集。IL 和路径审计必须同时提供清单。单次只读取一份同类观察，其他修订另报。默认不把不同库汇总为某个候选。

| 参数 | 目录内输入 | 核对重点 |
| --- | --- | --- |
| --inventory | summary.json、members.csv 和清单指定文件 | 同补丁、静态未运行、文件摘要及完整键唯一性 |
| --manifest | result-Debug、result-Release 下的 manifest.log、hashes.csv 和 reference/observed.tsv | 框架引用身份、重定向、包外项及两配置原始观测 |
| --language | summary.json、各配置 build.json 和 observations.jsonl | 逐行执行主体、输入、实际值、负控与两配置一致性 |
| --il | summary.json、observed.tsv、opcodes.csv | 语料摘要、原始轨迹、编码去重及未执行集合 |
| --wasm | summary.json、node.log 和浏览器日志 | 实测目标、工具包版本、输出及浏览器标识。工具包版本不等于实现包补丁 |
| --upstream | 扩展比较 comparison.json 和逐件 DLL | 固定上游样本的调用键、文件摘要、退出及未运行项 |
| --library | library.json、reference 和 client | 第三方库源文件、参照和调用输出，不能标为获准应用 |
| --audit | summary.json、declarations.csv、各组 events.csv、runs.json 和 blobs | 清单身份、原始收据、方法来源、后端和去重声明 |

产品模式只接受 product.py 预审目录、实际归档和独立的 SHA-256，可追加一套完整的包与计划锁。复算分发清单中每个成员的字节与长度，核对回滚演练的前后库、代次和迟到通知。提供计划时调用现有 check.py 并比对 Windows 包身份。任何结构检查都不等同于签名验证或来自应用所有者的授权。

本版 review.py 的 1 表示损坏或错配，2 表示参数错误，3 表示未取得完整发布依据。即使目录齐全，研究观察或产品预审仍返回 3。无自动批准分支。check.py 返回 0 仅代表其计划结构核验通过。原采集器退出语义按各自说明判读，尤其 C# 差分的 1 需要检查是否已生成完整失败记录。

## 7. 影响范围

仅影响测试工具、证据保存与审查流程。无新生产依赖、数据库、宿主回调或在线服务。原始输入、符号和调试资料可能包含专有内容与本机路径，在受控目录保存。产品分发清单与研究材料分别审查。禁止将含第三方程序集的研究页面、嵌入式浏览器夹具、开发版 VM 实现包或私有 PDB 直接纳入可分发声明。

## 8. 风险与应对

- 同名 DLL 或表长相同但库已变化。比较原始文件摘要、实际链接依赖与运行收据，按库和目标分开重验。
- 样本门禁错当发布成功。合成全绿计划仍应保留产品缺项。更换候选摘要、删行、错误目标、重复收据等应触发拒绝。
- 审计改变执行。核对同修订普通宿主与观察宿主的结果、异常和效果。未观测的方法保持未知。工具验证失败时保留首错，不能填零或改分母。
- 产品与真实业务脱节。需要应用所有者授权的版本、工作负载、依赖、期望、可回退数据和明确部署目标。上游切片、第三方库、引擎模板及自研样本不能替代此项。

## 9. 测试方案

### 9.1 工具与研究复验

先用冻结源树自测。合成记录只断言工具行为。按第 6 节准备原始目录，研究命令使用新输出文件。

```powershell
python -B tests/kernel/release/test_check.py -v
if ($LASTEXITCODE) { throw 'base checks failed' }
python -B tests/kernel/release/test_review.py -v
if ($LASTEXITCODE) { throw 'review controls failed' }
$review = 'tests/kernel/release/review.py'
$out = Join-Path $env:TEMP ('nova-review-' + [guid]::NewGuid() + '.json')
python -B $review --inventory $inventory --manifest $manifest --language $language --il $il --wasm $wasm --upstream $upstream --library $library --audit $audit --out $out
if ($LASTEXITCODE -ne 3) { throw 'unexpected research result' }
Get-Content -LiteralPath $out -Raw
```

输入重建见[清单](../../tests/kernel/inventory/README.txt)、[实现包](../../tests/kernel/framework/manifest.txt)、[语言](../../tests/kernel/coverage/csharp/README.txt)、[指令](../../tests/kernel/coverage/il/README.txt)、[跨目标](../../tests/kernel/targets/verify_wasm.py)、[上游抽样](../../tests/kernel/inventory/expanded.txt)和[审计](../../tests/kernel/inventory/observation.txt)。普通与混调审计分别给 --audit，不合并结果。

### 9.2 研究样本复核记录

2026-12-30，Windows x64，Python 3.11。设计作者只复核各组已有原始材料和核验脚本，未独立重建全部运行时。以下为开发期不同库的反例快照。读者用同一最终候选重采时应按实际结果重新判定。

| 样本 | 实际观察及未决项 |
| --- | --- |
| .NET 10.0.14 win-x64 清单 | 静态记录 54,602 个声明。授权实验逐件核对 172 个实现件，932 个包内引用含 126 次重定向，另有 33 个包外请求。授权实验使用单独开发库 |
| C# 语言样本 | 每本机配置 1,436 次合法请求，766 匹配、670 拒绝。84 次名称负控另列。两配置同结果仍有缺口 |
| 解释器指令样本 | 块操作实验两配置中，每份 219 种编码实测 203，16 未执行，含 calli、ldtoken、tail.。另有 8 次投影事件，不加进编码命中数。命中数恰与实现包中静态出现的编码数相同，不能推出集合相同 |
| Wasm32 标量样本 | Node 和两个浏览器的日志记录 Statics 112、324、112，3 次编译入口与 9 次恢复。工具包 10.0.16，不能推出完整框架授权。另有使用开发版实现字节的对象实验，禁止作正式实现包证据 |
| R3 扩大上游样本 | 23 份 DLL、24 次请求，7 匹配、4 失败、13 不支持，20 个 void 入口未跑。未执行整个上游套件 |
| R7 第三方库样本 | 重建 MathNet.Numerics 的 Euclid 文件，19 次拒绝。无应用授权 |
| R4 普通路径审计 | 两配置各 8 次匹配、2 次拒绝。原版 17、运行时服务 25、受限投影 18 均为事件数。去重后仅 16 项待审，54,586 项未跑 |
| R7 混调专项 | Interior(37) 为 37，1 解释、5 编译。Fill(41) 为 42，1 编译、6 解释。分别映射 2 和 8 个声明，不计为新增通过 |

本次 8 组研究报告的 SHA-256 为 `a0fa48315e0f4fe8b9b44d83145306423abffbc60ecef20a435d668878d156ec`。其中指令实验的库摘要为 `74eae5370066b8f68ec3c6bb50e7f131ef7e2c91f73101fd37f4223776abd447`，语言实验 Release 库为 `239f9ef35fb44c278f7325fff846ec934d4a851e05a4ab891a7f8f634b280fe1`。报告使用 R4 Release 普通审计，R4 Debug 与两个 R7 混调记录另外复核。新候选不能复用这两份库的成绩。

### 9.3 产品复验

以独立保存的未发布 R7 静态 SDK 为例。`$zip`、`$prior` 为本地已核准用于演练的 R7、R3 归档，`$pin`、`$oldPin` 为各自独立保存的小写 SHA-256。`$symbols`、`$inventory`、`$cases`、`$fx` 分别提供匹配符号、清单、原始 KernelCases.dll 和指定补丁实现目录。只在可信的 x64 MSVC 开发环境运行演练。符号、第三方库、许可和实际应用限制见[产品预审说明](../../tests/kernel/release/product.txt)。

```powershell
$release = 'tests/kernel/release'
$product = Join-Path $env:TEMP ('nova-product-' + [guid]::NewGuid())
python -B "$release/product.py" --root . --zip $zip --sha256 $pin --stage R7 --symbols $symbols --inventory $inventory --prior $prior --prior-sha256 $oldPin --rollback-tool "$release/rollback/run.py" --cases $cases --framework $fx --out $product
if ($LASTEXITCODE -ne 3) { throw 'product inspection did not finish as expected' }
python -B "$release/review.py" --product $product --zip $zip --sha256 $pin
if ($LASTEXITCODE -ne 3) { throw 'unexpected candidate result' }
```

真实预审输入 ZIP 摘要为 `79b87eaed669326cfc46eb3634110527a2aebb96beed82a054a3298833b7a182`，上一演练包为 `9f52c1d09f2deb410eb42d1b6abb39cfe18a6f86207790e3866cbbcbbd16401b`。复核 307 个成员和两份本机回退记录。全部 11 项产品检查仍为部分或缺失。没有独立锁定的完整应用与双目标发布计划。若另取得计划，在最后一条核验命令追加 `--bundle $bundle --plan-sha256 $planPin`，先审原始证据和应用资格，再依第 6 节检查各项分母。不能拿自测的合成计划代替。

## 10. 迁移与回滚

本轮没有生产状态迁移。演练在新目录启动独立宿主，核实原包、候选、恢复包三个代次互异，候选拒绝原代次，恢复后拒绝候选代次。原包与恢复包的库和包摘要一致。详见[回滚工具](../../tests/kernel/release/rollback/README.txt)。本地演练不证明真实部署或业务数据恢复。

实际发布前保存已批准的上一套宿主、库、框架、制品、配置和数据恢复点。失败时冻结新请求，按宿主协议排空并关闭，隔离候选，恢复整套上一版本和兼容数据，在新代次复跑关键负载和拒绝路径。已有写入不得自动重放。无法排空、缺少已批准基线或数据恢复未经验证时停止切换并升级处理。

## 11. 实施顺序

先锁计划和制品，再以 R8.1 独立安装与目标拒绝固定运行边界。按 R8.2 逐项采集 TEST-049 至 054，运行专项与集中核验。检查应用与实际部署，复演回退，复核全部未决项与授权。[TASK-074](../tasks/TASKS.md) 应分别记录工具验收和产品缺口，不能把工具交付写成完整兼容。

## 12. 验收

- 无候选时报告八组研究输入缺失。将研究输入与产品参数混传时返回 2。替换包、改收据、重复 JSON 键、浏览器缺日志或已有输出时拒绝，恢复有效输入后仍按真实缺项返回 3。
- 同一研究批内的声明、指令、观察记录可分别复算。实际后端、主体、平台或输入身份不符时停止该批核验。静态和动态记录、事件和声明、未测和拒绝不能互换。
- 合成计划满足基础结构时仍不批准发布。仅当全部适用目标的原始记录、差异处理、审查和回退均符合原验收且另有明确授权时，才能进入相应发布流程。本批条件未满足。
