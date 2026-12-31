TEST-050  Windows x64  已登记的 C# 语法、历史行为和组合回归

在仓库根的 MSVC x64 开发者环境运行。需要 Python 3.11+、.NET SDK 10.0.403、
Microsoft.NETCore.App 及对应引用包 10.0.14。$debug 和 $release 分别指向
同一候选的两个独立安装前缀，每个应有 include/novaclr/api.h 和 lib/novaclr.lib。
所有生成目录都必须是新路径。每条命令执行后先检查进程退出码。

    $p = 'tests/kernel/coverage/csharp'
    $out = Join-Path $env:TEMP ([guid]::NewGuid().ToString('N'))
    python -B "$p/reference.py" "$out/ms" --repo .
    python -B "$p/test_matrix.py" "$out/ms"
    python -B "$p/observe.py" "$out/ms" "$out/candidate" --debug $debug --release $release --framework

--framework 要求 R3 前缀，显式装载哈希固定的三个 .NET 10.0.14 实现程序集
System.Private.CoreLib、System.Runtime 和 System.Collections。仅在回看 R2 标量基线时
移除此参数，使用 load 装载业务程序集。宿主不尝试自动降级。每份 DLL 用独立进程，
每条请求独立解析与执行。故障上下文按 disposition 关闭，后续请求新建上下文。
同一 DLL 上健康的上下文可以继续使用。每次执行检查失败时目标输出没有改写。
宿主只有 DLL、入口名和输入，不接收预期值，不连接微软 VM 或历史运行时。

已授权五个实现程序集的候选可以单独使用以下命令。observe_manifest.py 还核验和装载
System.Memory、System.Threading，使用与上面相同的参照。两种框架装载方案的结果必须
分别保存。候选未通过时，可对已完成的单配置记录执行 PowerShell 7 诊断。

    python -B "$p/observe_manifest.py" "$out/ms" "$out/five" --debug $debug --release $release
    & "$p/triage.ps1" -Results "$out/five/Release" -OutDir "$out/why"

failure_image 由宿主按故障所属程序集句柄匹配此次已加载映像。triage.ps1 按记录读取
该映像及 MethodDef、IL 偏移，写出 requests.csv 以及 by-reason、by-entry、by-method、
by-opcode 四张 CSV。相同令牌在不同程序集里可能代表不同方法。拒绝位置仅说明
最先阻塞观测的步骤，不能由其推断后续路径。缺少映像标识或日志不完整时停止诊断。
此脚本用于分析拒绝，数值差异、控件和完整性判定仍以候选比较器为准。

已登记分母

每个本机配置分别运行以下两种托管优化，每种 26 份 DLL、718 次调用和 42 次解析负控。
合计每个本机配置 52 份 DLL、1,436 次调用和 84 次解析负控。

  组别                             每种优化的调用数     负控
  17 个 C# 14 入口，原版、改名重排、
  改值及两者组合                          68            34 个旧名
  7.3、8.0 到 14.0，逐级保留旧入口        110             8 个缺失名
  1 到 7.2 的九种语言开关                 225             0
  MixedCases 十个特性组合                  50             0
  Cs14Cases                                90             0
  CSharp14Matrix 和 CSharp14StructAssign    90             0
  CSharp14NextMatrix                       85             0

后五组对每个入口传 0、1、-1、Int32.MinValue、Int32.MaxValue。Debug 在手动调用
Roslyn 的组合和早期历史组表示关闭优化。7.3 至 14 的历史组还写 portable PDB，
其 Debug DLL 摘要会受输出路径影响。对照只比较同一次生成的同一份 DLL。
Microsoft .NET 单独核对九类 C# 13 降级诊断、十六个历史降级诊断、编译器生成字段、
方法组缓存和文件式应用输出 70。这些检查不计入 NovaCLR 调用通过数。

reference.py 复用 tests/compat 的 C# 源、语言变体和历史编译参照，以及早期历史的手算
预期和降级检查。Oracle.cs 只在微软进程中运行，以反射枚举公开 int(int) 入口，逐项调用
两次并核对稳定性。reference.json 保存 Microsoft .NET 结果、独立负控、来源摘要和入口
MethodDef。按语言组、版本、优化、名称、令牌、输入和预期排序后核验固定 SHA-256，
同时检查重复、漏项、跨优化差异和 DLL 复用。test_matrix.py 演练缺项、重复、改值、
改输入、缺优化、旧名成功、拒绝误算、输出损坏等错误。

候选侧 summary.json 记录参照摘要、框架、两个本机配置的结果数、首错及逐行一致性。
配置目录保留 build.json、依赖清单、真实 DLL、逐 DLL 请求 .in、原始 .tsv、.err 及
observations.jsonl。对照时按 group、optimization、entry、argument 关联同一 ABI 内的行。
method_token 是入口令牌，token 是失败位置令牌，il 和 file 为 UINT32_MAX 时位置未知。
成功行除 actual 外的诊断数字是占位 0，不能当作成功路径步数。非零状态保留 API 报告。
解析负控只接受 6 码、6 阶段、零步、无副作用、健康可继续。遇到拒绝、未对齐的异常、
数值错误、旧名仍成功、宿主缺行或两配置结果差异，运行器非零退出。失败时保留整个输出。

新增独立 int(int) 案例时，先将源、类型和入口逐行加入 features.txt，按实际入口数更新
reference.py 的 EXTRA。复核新增行为、双优化参照、令牌和原有差异后才更新固定摘要。
禁止由候选输出更新参照。SDK 命令仅对本仓库受信源码和新建的本地结果目录运行。

边界

这些用例只覆盖登记输入。仍缺通用异步、动态调度、表达式编译、未登记程序集、
任意输入、全部可观察副作用、其他平台与严格预检。某些已捕获异常通过返回值体现，
ABI 的未捕获异常状态本身不足以验证精确异常类型。这里对已登记用例的一致结果
不表示 TEST-050、严格发布或完整语言兼容验收通过。

逐请求比较两个版本

transition.py 只读取可信的本地原始证据，不执行其中的 DLL、EXE 或记录下来的命令。
使用 Python 3.11+。两个候选采用同一个微软参照目录和相同的框架装载集。以下从仓库根
执行。$ms、$before、$after 指向此前 reference.py、observe.py 生成的目录。$delta
必须是不存在的新目录。$sha 是微软参照生成后独立保留的 reference.json 文件 SHA-256，
不要从任何候选的报告中反取。未指定时默认锁定本轮 10.0.14 的原始参照
05ee1143bad0e428701f10613283b26739c77fa2155cfac6aada236cc99afeca。
重建后若不同，先检查来源、原始参照和所有输入，再明确指定新摘要。

    $p = 'tests/kernel/coverage/csharp'
    python -B "$p/test_transition.py" $ms $before --reference-sha256 $sha
    python -B "$p/transition.py" $ms $before $after $delta --reference-sha256 $sha
    $state = $LASTEXITCODE

第一条命令对原始两配置部分匹配基线做负控。它在临时目录中独立篡改工作表、DLL、
请求、状态、JSONL、构建参数、宿主和汇总。原始目录只读。第二条读取两个 summary.json，
重做同补丁微软参照、固定 52 份程序集、每 DLL 请求和原始 TSV、JSONL 的逐行核对。
每个候选的编译器、库、头和 host.c 须仍可按 build.json 中的绝对位置核对。若测试工具
副本放在仓库外，请给两个命令加 --repo 指定含 tests/compat 输入源码的仓库根。
单次拷贝全部日志无法单独证明真实构建、进程执行或两个库的源码同源，另保留原始构建记录。

诊断单配置时可将一侧或两侧换为单配置结果目录并在第二条命令加 --configuration Release
或 --configuration Debug。单配置目录须含且仅含相应配置子目录和 single.json 摘要。
摘要保留 reference、framework 和 results，后者只有对应配置的原始 observe.observe
返回值，缺失字段不补造。若某侧有完整 summary.json，仍会核对这一侧两个配置的证据。
单配置不能证明双配置一致。三件和五件装载必须分别比较。不得把失败后减少程序集的
新观察当作原装载集的改善。这里只支持显式装载的 R3 框架观察。

输出 transition.json 按 ABI 配置列出前后控制、匹配和失败数，保留两侧的参照、框架、
编译输入、库、宿主、汇总和输出摘要。每份 Debug.jsonl 或 Release.jsonl 有 1520 行。
key 固定原请求，before 与 after 各保留原始失败映像、标记、IL、文件位置、状态、
阶段、影响、步数、处置和诊断。changed 列出发生变化的字段。诊断中的空映像和未知
位置保留原值，不从标记猜测归属。成功时步数和效果为原始宿主占位，不能作执行计数。

每配置 1436 条正向与 84 条控制分别核算。new_match 仅指原未匹配的正向请求现已返回
正确值。regressed 是原匹配现在未匹配。control_regressed 和 control_recovered 单列。
rejection_moved 指仍拒绝且失败位置、状态或影响等变化。只有文本或步数变动时另记
rejection_detail_changed。other_unmatched 保留其他未匹配结果。首拒改变不计入新增匹配。
同一管理代码优化下的两个 ABI 记录不能相加当作两种不同语法。

第二条命令退出 0 仅表示新候选的两个配置全量匹配、控制正确且逐行一致。退出 1 表示
证据可核对但没有达到该条件，包括任何单配置诊断。退出 2 表示输入、构建、身份、
形状、状态或摘要不成立，或输出目录不可用，不得将部分输出当作可用比较。即使退出 0，
也不代表完整 TEST-050 或产品结案。不要将本工具的退出约定套用到原观察器。
