# 第八批原版 BCL · 符号位与有符号位转换

2026-12-26，Windows x64，MSVC 19.44、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，基于 3b234c8 的工作区变更。目标来自[第七批混合声明](bcl-mixed/mixed-sites.csv)。这四个方法在原版 Min、Max 等方法内部已能执行，本批将应用程序的直接调用也移至 CoreLib IL。

## 删除范围

| 公开静态方法 | CoreLib MethodDef | 主组改走原版的直接调用 |
| --- | --- | ---: |
| BitConverter.SingleToInt32Bits(Single) | 06000D4B | 5,921 |
| BitConverter.DoubleToInt64Bits(Double) | 06000D49 | 349 |
| Double.IsNegative(Double) | 0600120F | 326 |
| Single.IsNegative(Single) | 06001D97 | 55 |
| 合计 | | 6,651 |

[外部调用选择](../../src/vm/typed/linked_scalar.cpp)先核对类型、名称、参数与返回投影，再由[方法解析](../../src/vm/managed_calls.cpp)校验程序集身份、可见性和完整签名。[位转换表](../../src/vm/typed/bit_converter.cpp)删掉前两个入口，[浮点绑定](../../src/vm/typed/math_scalar.cpp)将对应的 IsNegative 处理限制到 Half 和 NFloat。保留反向的 Int32BitsToSingle、Int64BitsToDouble 以及 UInt32.BigMul、泛型接口与其他位宽。不能按操作号整段删掉共享实现。

每次转换进入原版方法后，调用以实际类型实参闭合的 Unsafe.BitCast。IsNegative 还会嵌套调用同宽位转换。BitCast 属于 VM 提供的底层服务，单独计数。原版优先版与删除版在依赖完整时使用同一组输入，两版普通输出、审计输出、分派和托管轨迹按文件逐字节一致。

## 执行证据

[逐项变化](bcl-signed/changes.csv)、[按任务归属](bcl-signed/by-task.csv)与[执行摘要](bcl-signed/summary.json)使用相同的 54,602 个公开及受保护声明。表内四个类别互斥，观察范围限于本次捕获。

| 观察到的来源 | 第七批 | 第八批 |
| --- | ---: | ---: |
| 仅原版 IL | 81 | 85 |
| 仅原生 | 19,989 | 19,989 |
| 两种均有 | 8 | 4 |
| 未知 | 34,524 | 34,524 |

原版命中 89 个，含交集的原生命中从 19,997 降至 19,993。第三阶段直接迁移了 48 个基础标量重载、5 个 Decimal 重载和两批共 21 个混合声明。与前两阶段的 3 个和 8 个直接签名合计 85 个。[85 个直接签名](bcl-signed/direct-signatures.csv)在各自迁移前的主组中有 56 个仅原生、24 个混合、5 个未知。五个未知为 Math 的 Int32 重载 Max、Min、Sign、Abs 和 Clamp，另有直调专项。迁移入口数和历史主组已观察到的原生声明数应分开报告。

[逐行核验](../../tests/compat/bcl_audit/test_signed_delta.py)比较同一 Priority.dll、7,114 个入口的 35,570 行输入。2,912,342 条分派中，178 个根的 134 个位置上仅上表 6,651 条改变来源。13 个相近签名的 1,258 条原生调用原样保留。第七批 5,623 条托管事件按原有顺序保留，新增 7,032 对进入和返回、6,651 次 BitCast 服务，合计 [26,338 条事件](bcl-signed/priority-managed.tsv)。[事件汇总](bcl-signed/linked.json)仍记录 12 次原版抛出、26 帧展开。九列事件中有 9,651 次进入、9,625 次返回、26 帧展开、6,969 次服务和 12 次抛出。[12 条异常链](bcl-signed/exceptions.tsv)包含十次溢出和两次参数错误。其中十条展开两帧，另两条经 Int16.Abs 展开三帧。[另有 55 条旧式返回](bcl-signed/legacy.tsv)，包括 40 个直接返回与 15 个子调用。按调用位置依次连接回分派，有 8,444 个正常根和 12 个异常根。

[剩余四个混合声明](bcl-signed/mixed-sites.csv)含两个 Decimal 关系比较、带 out 的 Math.BigMul 和 [ReadOnlySpan&lt;T&gt; 索引器](bcl-signed/item-sites.csv)。共 4,423 次直接原生调用，指定见证 20 次，另有 34 次原版嵌套进入。194 个物理位置对应 116 个去重根，和本次迁移重叠 5 个根。按调用点分别处理跨映像值类型、输出地址和闭合只读引用。只凭某个子帧成功无法撤销另一个调用位置的绑定。

[静态候选](bcl-candidates.md)降至 13,209 个普通托管声明。[实例复核](bcl-signed/candidate-instances.txt)覆盖 10,878 个非泛型根、31,513 个唯一闭合实例。另有 2,331 个入口缺实际类型或方法实参。[原生处理位置](bcl-signed/handlers.txt)中另列 6,784 个待复核边界声明。按处理器加总复核列为 6,790，去重为 6,784。IParsable、ISpanParsable 与 IUtf8SpanParsable 的 Parse 和 TryParse 各有两种处理器见证。处理器表列出声明见证，其他闭合接收者仍要查调用点。未知、缺实参和实测首错的含义见[共享依赖与阻塞](bcl-blockers.md)。

## 输入、拒绝与恢复

- 两台独立 C11 宿主分别运行相同输入。普通宿主不记审计事件，审计宿主额外记录映像、IL 位置、调用顺序及服务。两者都按 ABI 实际返回值核对期望，正例汇总中的通过结果不当作单独采集的原始返回缓冲区。
- [浮点位模式检查](../../tests/compat/bcl_audit/float_bits.py)对 Single 和 Double 分开核验正负零、次正规数、正规数、无穷、带载荷的静默与信号 NaN。Min、Max 通过整数位序与第一个 NaN 的完整位模式独立复算，防止只检查结果属于左右操作数时漏掉错误的零符号或 NaN。
- [专项调用](../../tests/compat/bcl_audit/signed_cases.py)从每个宽度的 25 个模式构造直接与跨库调用。[11 组记录](bcl-signed/signed-summary.tsv)分别核对装载和调用。与 SignedBridge 同身份而方法签名不同的映像可以装入。125 行跨库调用在方法解析时因 `missing managed method signature` 返回状态 5，125 行直接调用照常成功。用独立 .NET 10 进程和整数运算生成期望，NovaCLR 不调用该进程执行方法。
- [依赖矩阵](../../tests/compat/bcl_audit/signed_dependencies.py)从上一批原始轨迹选取 178 个根，每种组合 890 行。删除版在依赖齐全、逆序装载、额外装载 VB 和恢复时通过。五种缺件或重复身份组合均按预期返回状态 5，保留输出哨兵，无分派或托管事件。每组 330 行首错落在新目标，25 行先遇到既有依赖，535 行在保留的标量路径拒绝。不能把 890 行都算作四个方法的绑定失败。矩阵恢复使用新进程。[17 项变异](bcl-signed/load-rejections.log.txt)均拒绝，恢复原输入后重新通过。
- [隔离三版本对照](bcl-signed/load-stages.tsv)中的优先版仍保留旧绑定。仅加载 CoreLib 或两库都没有时各有 150 个根的 750 行成功、140 行拒绝。只加载 System.Runtime 时 890 行全部拒绝。删除后缺件拒绝必须成立。依赖由宿主显式提供，不扫描磁盘。

### 结果位与同名方法

[确定性位模式差分](../../tests/compat/bcl_audit/signed_patterns.py)采用固定种子 0x4E6F7661434C5208。两个宽度各 640 个模式，分别观察符号和整数位，Double 拆成两个 32 位结果。每台宿主对 640 个入口先运行 3,200 行正常比较，再逐行翻转期望值最低位，强制调用者报告实际 ABI 返回值。第二轮 3,200 行均返回状态 0 且报告预期差异。由实际值重建的 1,280 个完整模式全部吻合。[审计记录](bcl-signed/patterns.json)按每轮核对 12,800 条分派、4,480 对进入和返回、3,200 次服务。另验证九项反例。

[相邻签名](../../tests/compat/bcl_audit/signed_aliases.py)在同一方法里分别通过泛型约束与直接静态调用判断符号。前者仍走原生投影，后者进入原版 IL。对照包括 Half、NFloat、整数、反向转换，以及有符号与无符号扩展。完整装载时每台宿主 180 行成功。缺件时 105 行对照成功，75 行受控拒绝。45 行在 MemberRef 首次遇到未绑定方法，另 30 行保留标量编译器在 conv.i8 或 conv.u8 的诊断。[42 项反例](bcl-signed/aliases-negative.log.txt)及恢复回放均符合预期。离线复核曾在构造字典时合并重复行，漏掉相互矛盾的结果。现在先检查用例、列、行数、次序、期望和两份原始日志，再构建索引。两种装载状态下[新增 14 项篡改](bcl-signed/aliases-replay.log.txt)全部拒绝。

[独立读位](../../tests/compat/bcl_audit/observer_cases.py)用 GetBytes 与对应数组读取 API 观察结果。带件、缺件各 300 行。每种装载状态执行 1,350 次调用，审计宿主每次记录两行分派，共 2,700 行。原版符号判断和标量位转换均无分派。读写两端共用底层字节序逻辑，因此另外使用上述独立参照、实际返回值和反向入口交叉核对。

[同批审计](bcl-signed/delta.log.txt)已从完整构建重新采集，五张 CSV、托管汇总和摘要均与隔离版逐字节一致。差异验证拒绝四个目标退回原生、十三个对照被替换和二十九种托管轨迹变异。[八批历史回放](bcl-signed/historical-replay.csv)核对 45 个生成文件、31 个附表或摘录与八次反向实例检查。静态表可跨批字节相同，单靠文件名或首个摘要命中无法判定来源。[52 个反例](bcl-signed/historical-refusals.log.txt)包含六批有托管轨迹的报告之间全部 30 个有序错配。这是单独的历史回放实验。普通 `--replay` 每次只重建一批。bcl-values 归档的 70 行为增量摘录。

### 同一上下文补载

[独立 C11 调用者](../../tests/compat/bcl_audit/signed_recovery.c)先解析十个入口，再分别按两种次序加载转发和实现程序集。只补一件仍拒绝，两件齐备后原方法句柄可用。跨库入口另需装入匹配的 SignedBridge。同身份的错误签名不能由追加另一份同名程序集修复，此时诊断为身份歧义，换新上下文后才能成功。销毁前持有的方法句柄在新上下文返回状态 2。

[23 组](bcl-signed/handle-recovery.log.txt)共 575 次单行调用和 115 次五行原位批调用。按调用计 300 次成功、390 次状态 5，另测 1 次过期句柄。检查首错的模块、方法、IL、批次首行、哨兵及缓冲区两端，合计 3,657 项断言。本批失败组首错在 `row=0`，未验证任意后续行失效，也没有测试卸载或更换已装入的依赖。

## 数学重载、异常和调用图

[53 个数学签名](bcl-signed/math-signatures.csv)包括 System.Math 自身的 22 个、MathF 的 2 个、其他基础数值类型的 26 个和 Decimal 自身的 3 个。下表中 Decimal 列按参数及返回值分类，包括 System.Math 上两个 Decimal 重载。

| 方法 | 基础标量 | Decimal 重载 | 合计 |
| --- | ---: | ---: | ---: |
| Abs | 15 | 2 | 17 |
| Clamp | 24 | 2 | 26 |
| CopySign | 9 | 1 | 10 |
| 合计 | 48 | 5 | 53 |

本批从[原始数学专项](bcl-phase3.md)沿用 48 个基础标量重载和独立参照。新调用者用 GetBytes 及数组读取结果，避免把刚迁入的位转换作为唯一判断依据。与旧版相比，[摘要](bcl-signed/math-summary.json)仅改变调用者、分派与托管轨迹三项身份。182 个入口的 910 次原版根调用中有 719 次正常返回，170 次由 ThrowMinMaxException 抛出，21 次由 ThrowNegateTwosCompOverflow 抛出。191 次异常合计展开 459 个帧。外层包装器捕获全部异常，因此 910 行的 ABI 状态都是 0。74 个 IL 定义闭合成 85 个实例，另外记录 11 个服务实例。[24 个反例](bcl-signed/proof-control.log.txt)全部拒绝，原件复原后通过。

[首次调用图检查](bcl-signed/mutation-first.log.txt)假定每个包装器只有一个外部绑定。宽度测试中五个入口先调 Middle.dll 的 Second.Calc.Map，再使用原版位转换，触发该假设。修订后的[检查程序](../../tests/compat/bcl_audit/linked_mutations.cpp)按入口核对绑定数量、调用目标和位置。215 个调用者有 220 个绑定，图内有 85 个闭合实例与 150 条边。[旧调用者对照](bcl-signed/mutation-old-input.log.txt)仍拒绝额外读取结果的旧 Math 路径。保留原批摘要用于历史回放。更新后用空目录重跑，不能将首次失败目录中的步骤拼成成功记录。

| 正式复跑 | 完成步骤 | 末项检查 |
| --- | ---: | --- |
| [第三阶段基础标量](bcl-signed/suite-completion.log.txt) | 14 | 调用图变异、数学证明拒绝、资源服务拒绝及恢复 |
| [Decimal](bcl-signed/verified-completion.log.txt) | 15 | 值类型字段、跨库异常和证明变异 |
| [第七批混合声明](bcl-signed/mixed-completion.log.txt) | 5 | 有符号转换对照、宽乘法、浮点极值与 CopyTo |

[逐次执行表](bcl-signed/focused-runs.tsv)另含本批符号位与独立读位。[复核摘要](bcl-signed/focused-verification.json)记录 115 对日志逐字节相同。共同输入每台宿主 11,420 行，其中状态 0、5、6、7 分别为 6,365、4,990、29、36。普通宿主另有五次单端测试，2,740 行均为预期状态 5，普通宿主合计 14,160 行。表内 9,950 行另有结果表逐行对应。记录数不等于不同 API 数，独立位模式、别名和依赖矩阵也没有加到这个分母中。

[栈与计划预算](bcl-signed/limits-summary.json)分开复核。七个 Debug 和四个 Release x64 PE 的栈预留均为 1 MiB，初始提交 4 KiB。两种配置的普通及审计宿主分别通过 64 行并在第 65 层拒绝 16 行，后续调用正常。未测本机栈峰值。每个外部图 128 个闭合实例、单个外部方法 4,096 字节、每份计划 128 个外部入口各自验证上限及超出一单位。计划内本地与外部 IL 合计 1 MiB 的测试在解析后调整私有视图，只验证计划构建与超限诊断。

### 跨库异常筛选器

[三组异常取证](bcl-signed/exception-review.log.txt)复核 45 行捕获、20 行外逸与恢复、70 行栈定位，共 982 个托管事件。420 次进入与 288 次返回、132 次展开对应。另有 94 次服务调用、36 次抛出、8 次重抛，以及 2 对等待筛选器结果的挂起与恢复。调用树会合并挂起和恢复，核对此顺序须读原始事件。

资源身份另有 45 行，其中 40 行成功，5 行为未处理异常外逸。四个筛选器重入用例另有 20 行和 132 条事件，包含 4 对挂起及恢复。重抛与 Sign 在不同映像出现相同 Token 和 IL 位置时，必须同时核对映像。[逐项复核](bcl-signed/test-05-08.log.txt)将资源和重入分开，未并入上述 982 个事件。

[独立补测](../../tests/compat/bcl_audit/foreign_filter.py)使用相同的 GuardLib.dll 区分主映像与依赖中的方法。每台宿主另跑 30 行，不计入上述五组。直接在[主映像执行筛选器](bcl-signed/filter-local.log.txt)通过五行。作为外部依赖时，普通 catch 五行成功，方法自身含筛选器的五行在 [Entry.Blocked 的 IL_000D](bcl-signed/filter-foreign.log.txt) 返回状态 5。此时没有进入被拒绝的方法，哨兵保留。拒绝前后的十行读取均为 5，证明没有执行调用前的自增。相同上下文中由调用者筛选外部异常的五行成功。每条成功路径的五个输入中，仅 Int32.MinValue 实际抛出。主映像和调用方各出现一对挂起与恢复。[核对结果](bcl-signed/foreign-filter.log.txt)及[独立变异](bcl-signed/filter-checks.log.txt)覆盖这一边界。[强化后的检查](bcl-signed/filter-strict.log.txt)按顺序核对静态读写、分派和 Math.Abs 子帧，34 项变异全部拒绝。编译新输入并重新执行，结果与先前两台宿主的四份日志逐字节一致。仍需为外部筛选器补齐类型投影，也未验证原受拒句柄重新绑定。

## 执行后端和恢复

[第二阶段标量复验](bcl-signed/scalar-sites.log.txt)同时检查 45 对带类型分派和 150 个有序返回。过去只查标量调用位置是正偏移且 MemberRef 前缀正确，可能漏掉同一映像内的操作数或位置错配。现按已审查的第二阶段事件核对实际映像、IL 偏移、操作数与返回次序。第二阶段原件与本批各通过七项拒绝及恢复。

[Release CTest](bcl-signed/ctest-all.log.txt)在启用兼容与内部 AOT 的同一构建中通过 185/185。[原版 AOT 核对](bcl-signed/core-aot-first-frames.tsv)涵盖 357 条实际回执的 582 个帧。286 次 AOT 命中中，281 次归原版方法，另 5 次归应用包装器。八个原版入口均已计入主组。MathSign 包装器的首个原版帧在第二层，五次均进入解释器。IntPopCount 的十次包装调用进入原生服务 9。[同值分类](bcl-signed/core-aot-attribution.tsv)仍将缺轨迹与仅索引标为未知。另有[七项编译拒绝](bcl-signed/core-aot-compile-rejections.tsv)与[十八个帧反例](bcl-signed/aot-reject.log.txt)。离线检查现在从两份编译命令和参照表重建完整的输入与执行模式，逐行核对返回值和步数。[五项附加反例](bcl-signed/aot-controls.log.txt)在第七和第八批均被拒绝。保留解释执行作为公开方式，本批未验证公开 SDK 的 AOT、跨程序集 AOT 和 Wasm32。

[三版专项](bcl-signed/stage-summaries.tsv)按[各自文件摘要](bcl-signed/stage-evidence.sha256)分开记录。删除版与正式版的 47 份表逐字节一致。使用旧绑定的优先版在缺件时可能仍返回正确结果。正式版的直接调用分别在无依赖、缺转发库和缺实现库的 125 行上全部拒绝，没有分派和托管事件。[独立对账](bcl-signed/direct-delta.json)将每个改走原版的调用连接到进入、服务与返回，四个签名共 6,651 次，另外有 381 次嵌套转换。

[专项记录离线核对](../../tests/compat/bcl_audit/test_signed_capture.py)先校验经单独审核的输入清单，再核对 11 组测试的行序、期望值、哨兵、两台宿主的完整文本和轨迹。只对比双端相等会漏过双端同错。旧解析器遇到额外记录或重复键时也可能放过矛盾结果。[31 项篡改](bcl-signed/signed-mutant.log.txt)均在副本中被拒绝，75 份文件恢复后与原件一致。

## 实际安装及直接消费

本地开发包 `dev.20261226.bcl3r8` 由 660 个生产输入生成。[与编译超时前快照比较](bcl-signed/sdk-snapshots.log.txt)仅打包脚本不同，运行时源码与公开头文件相同。原来 CMake 编译在两次冷构建中达到 240 秒上限。将这一步单独调到 900 秒。整包外层计时覆盖配置、编译、安装和消费，正常路径增至 1,800 秒。外层风险通过模拟重现，不能把模拟超时当作实机耗时。按[开发指南](../development/DEVELOPMENT.md)执行[四项超时测试](bcl-signed/timeout-final.log.txt)和[两个本地包的真实构建与回滚](bcl-signed/sdk-rollback.log.txt)，均通过。

两份安装树分别通过 [C11 客户端](bcl-signed/sdk-clients.log.txt)的 7,114 个入口和 35,570 行。两份可执行文件摘要不同，结果日志相同。[两份调用者](bcl-signed/abi-client-summary.json)各通过[公共 ABI 错误检查](bcl-signed/abi-errors.log.txt)的 179 个断言。两份库还分别通过 Stock 的 16 个标量、11 项批处理和 5 项批拒绝。[第七批包](bcl-signed/sdk-previous.log.txt)仍能以原摘要核验。用第七批清单摘要验证第八批包时[拒绝](bcl-signed/sdk-cross-pin.log.txt)。

解压版首次启动时早于安装版参照完整生成，找不到 CSharp14.dll。保留失败目录。等安装版 17 个入口的严格检查完成且摘要通过后，从空目录使用同一份参照重跑。实际 SDK 版本、两份库、ZIP、清单与夹具的独立摘要见[安装来源记录](../../tests/compat/typed_sdk/README.txt)。

[隔离安装](bcl-signed/installed.log.txt)的 Debug 和 Release 各通过 29 个测试和四种 C11 调用。两份来源的严格语言矩阵各 17 个入口，另有三组扩展、四组值类型和 23 组实时差分。[八份摘要](bcl-signed/sdk-checksums.txt)均与原件一致。另行执行[十组兼容回放](bcl-signed/replay.csv)，与重建审计报告分开。

[本批预检](bcl-signed/preflight-summary.json)返回 3。缺直接索引 24,168 项，其中公开 22,223 项、受保护 1,945 项。[常量分区](bcl-signed/literal-links.json)进一步分为 5,577 个公开常量和 18,591 个其他声明。内联或反射成功没有增加直接访问计数。59 批反射中三批含浮点位转换，缺件时向量、内联与反射三类输入合计 855 行受控拒绝。常量复核重新生成的 26 个预检文件与本批逐字节一致。发布许可仍为空。

## 归档和复核范围

[输入和产物摘要](bcl-signed/inputs.sha256)的 1,386 项均已按原始路径复读，覆盖源码、独立宿主、采集、回放、安装和证据页附件。以 `evidence/` 开头的项目相对本报告的 bcl-signed 目录。以 `tests/`、`tools/`、`src/`、`docs/` 开头的项目相对仓库根目录。其余项目为外部构建、原始采集和 SDK 工作目录内的文件。归档保存复验摘要和必要明细，未随仓库分发 .NET 运行库、安装包、完整的采集目录或构建产物。测试完成日志用 `$work` 或 `$build` 表示本地路径，proof-control 和 icall 仅摘录拒绝及通过行。四组[验收记录](../tasks/verification.md)为同机独立复核。

[原生诊断回放](bcl-signed/native-replay.log.txt)核对历史归档 22 项，不重测性能。[IL 清点](bcl-signed/il-verified.log.txt)与[调用者检查](bcl-signed/callers.log.txt)使用不同分母。完整历史回放还需原始 capture 下的 scan.jsonl、loads.csv、route-trace.tsv、original.tsv、original.log、vb-oracle.tsv，以及 priority 下的 Priority.dll、cases.tsv、trace.tsv、audit.tsv 和 audit.log。第三至第八批另需完整 managed.tsv，前两批不得混入。用同补丁的 172 个实现映像与 reference、protected 的公共父目录复核。

## 从仓库根复验

使用 [Windows x64 开发环境](../development/DEVELOPMENT.md)和 [10.0.14 输入](bcl-phase3.md)。在 x64 MSVC 开发 PowerShell 中使用全新目录，Python 3.11 以上、Ninja 和固定版本 SDK。正式重跑先构建独立静态库、普通与审计宿主。下列测试返回 0 表示成功和拒绝均与预期一致，任何失败保留本次目录和首错，不用新值覆盖基线。

```powershell
$b = Join-Path $env:TEMP ("nova-signed-" + [guid]::NewGuid())
$p = "$b/tests/compat/priority"
$fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
$a = "tests/compat/bcl_audit"
cmake -S . -B $b -G Ninja -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON
cmake --build $b --parallel 4 --target priority_plain compat_priority priority_verify bcl_audit_host bcl_linked_services bcl_limits bcl_scalar_limits bcl_linked_mutations bcl_decimal_mutations bcl_scale_mutations bcl_linked_span bcl_core_field_data bcl_core_signature compat_aot_test
cmake --build $b --parallel 4
ctest --test-dir $b --parallel 4 --output-on-failure --no-tests=error
python -B "$a/test_float_bits.py"
python -B "$a/test_signed_returns.py"
python -B "$a/signed_cases.py" --hosts $p --runtime $fx --out "$b/signed" --phase removed
python -B "$a/signed_patterns.py" --hosts $p --runtime $fx --out "$b/patterns"
python -B "$a/signed_aliases.py" --hosts $p --runtime $fx --out "$b/aliases"
python -B "$a/test_signed_aliases.py" --evidence "$b/aliases"
$case = "$b/signed"
cl.exe /nologo /std:c11 /utf-8 /W4 /WX /O2 /MD /Idocs/contracts /Fo"$b/recovery.obj" /Fe"$b/recovery.exe" "$a/signed_recovery.c" "$b/novaclr.lib"
& "$b/recovery.exe" "$case/caller/bin/Release/net10.0/SignedClient.dll" "$fx/System.Runtime.dll" "$fx/System.Private.CoreLib.dll" "$case/bridge/bin/Release/net10.0/SignedBridge.dll" "$case/mismatch/bin/Release/net10.0/SignedBridge.dll"
python -B "$a/observer_cases.py" --hosts $p --runtime $fx --out "$b/observer"
python -B "$a/mixed_roots.py" --hosts $p --runtime $fx --out "$b/mixed"
python -B "$a/value_cases.py" --hosts $p --runtime $fx --out "$b/values"
python -B "$a/scalar_cases.py" --hosts $p --runtime $fx --out "$b/scalar"
python -B "$a/test_scalar_capture.py" --capture "$b/scalar" --runtime $fx
python -B "$a/phase3.py" --hosts $p --runtime $fx --out "$b/suite"
python -B "$a/foreign_filter.py" --hosts $p --runtime $fx --out "$b/foreign-filter" --expect-unsupported
python -B "$a/core_aot.py" --build $b --runtime $fx --out "$b/core-aot"
python -B "$a/test_core_aot.py" "$b/core-aot"
python -B "$a/test_core_aot.py" "$b/core-aot" --receipt-controls
python -B "$a/verify.py" --hosts $p --runtime $fx --out "$b/audit"
python -B "$a/verify.py" --replay "$b/audit/capture" --ref "$b/audit/ref" --runtime $fx --out "$b/replay"
```

[中断及恢复](bcl-signed/recovery.log.txt)另需 10.0.10 win-x64 实现、10.0.14 引用包和 10.0.14 browser-wasm 的对照输入。后者只作错目标拒绝，不执行其运行时。以下命令在上一条离线重建完成后执行。`--prior` 指重建目录，不附加 report。七组拒绝均未发布新报告。写入临时 edges.csv 时终止子进程，再从未发布的目的地重试，先前报告未变。首次采集、重建和恢复的七件报告逐字节一致。未测试断电或并发写同一目标。

```powershell
$d = "$env:ProgramFiles/dotnet"
$badPatch = "$d/shared/Microsoft.NETCore.App/10.0.10"
$refDlls = "$d/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$badTarget = "$d/packs/Microsoft.NETCore.App.Runtime.Mono.browser-wasm/10.0.14/runtimes/browser-wasm/native"
python -B "$a/test_replay_recovery.py" --capture "$b/audit/capture" --ref "$b/audit/ref" --runtime $fx --wrong-patch $badPatch --reference-pack $refDlls --wrong-target $badTarget --prior "$b/replay" --out "$b/report-recovery"
```

若复用同一次审计的外部声明清单，首次采集、回放和恢复都用 `--ref` 传入同一目录。此时不会生成 `$b/audit/ref`。以下差异及缺件测试还需要[第七批](bcl-mixed.md)完整原始审计目录 `$previous`。至少保留 `capture/scan.jsonl`、`capture/priority` 及其余采集文件。只保留主组子目录无法重建差异。新采集不得与旧报告拼接。旧版宿主只能用于对应阶段的复验。

```powershell
python -B "$a/test_signed_delta.py" --previous "$previous/capture" --capture "$b/audit/capture" --report "$b/audit/report"
python -B "$a/signed_dependencies.py" --priority "$previous/capture/priority" --runtime $fx --removed $p --out "$b/deps"
python -B "$a/test_signed_dependencies.py" --priority "$previous/capture/priority" --removed "$b/deps/removed" --out "$b/deps-negative"
python -B tools/compat/bcl_audit/mixed_counts.py --capture "$b/audit/capture" --ledger "$b/audit/report/ledger.csv" --out "$b/mixed-sites.csv" --items "$b/item-sites.csv"
```

离线检查需由复核人先确认 signed/inputs.sha256 中的两台宿主、调用者、依赖、参照与采集脚本摘要，再单独保存该文件的 SHA256。以下 `$signedPin` 是本次原件的复验值。自行重新编译时请换用经核验的新值。历史原件与新编译的同名 DLL 不可互换。

```powershell
$signedPin = "f4a9f2f80ca9134d0a62ef0a13e04341be3b0c52a38564001a8b727712587835"
python -B "$a/test_signed_capture.py" "$b/signed" --sha256 $signedPin
python -B "$a/test_signed_capture_mutations.py" "$b/signed" --sha256 $signedPin --work "$b/signed-reject"
```

[候选表复建](bcl-candidates.md)使用同一个 `$b/audit`。复核调用方、实际绑定与错误恢复时按[阻塞清单](bcl-blockers.md)保留批次身份。重建后的二进制文件即使行为相同，也不能冒用上一批的文件摘要。
