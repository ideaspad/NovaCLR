默认 R5 成对复核（Windows x64，TASK-077 差分 2）

只对自己在可信、干净的源码和外部目录中刚刚构建的本地测试产物运行。
observe.py 会实际执行工作目录中的 EXE 和 DLL。记录用于复核，不能认证别人交来的制品。
不复制到 SDK。需要 PowerShell 7、x64 MSVC 开发环境、Python 3、.NET SDK 10.0.403
和 Microsoft.NETCore.App 10.0.14。不修改启动参数、事件源、资源键或文化输入。

先按 docs/tasks/077-r5-closure.md 第一节生成 $source、$dn、$fx、$work、ref、两个
build-$c 和 sdk-$c。保留完整配置、构建、安装与 CTest 日志。源码快照从联合脚本开始，
故还须独立保证构建前后源码不变。不要在两种配置间编辑源码、更新编译器或清理工作目录。
每轮都需选择全新的 $result、$obs 和 $tail。下列命令可在仓库根复跑。外置测试目录
可将 $s 改为含这些脚本的绝对路径。具体验收仍按实施单另做 verify_install.py。

$s = "$source/tests/kernel/r5"
$result = "$work/joint"
$obs = "$work/individual"
$tail = "$work/tail"
python -B "$s/test_evidence.py"
if ($LASTEXITCODE) { throw 'negative controls' }
$codes = [ordered]@{}
foreach ($c in 'Release','Debug') {
    python -B "$s/joint.py" --source $source --work $work --dotnet $dn --out $result --config $c
    $codes[$c] = $LASTEXITCODE
}
python -B "$s/observe.py" --work $result --dotnet $dn --out $obs
$codes.individual = $LASTEXITCODE
python -B "$s/pair.py" --source $source --work $work --dotnet $dn --result $result --obs $obs
$codes.pair = $LASTEXITCODE
python -B "$s/tail.py" --source $source --work $work --framework $fx --out $tail
$codes.tail = $LASTEXITCODE
$codes
if (@($codes.Values | Where-Object { $_ -ne 0 }).Count) { throw 'review raw evidence' }

joint.py 分别执行实施单各条原始脚本。每次运行单独记录退出码、超时、原始输出、
输入及一级输出文件 SHA-256。Release 另执行 calls，产物在 $result/calls-Release/Calls.dll。
据实施单同样校验固定哈希后再作隔离安装。附加 verify_install.py 包含独立重建与负控，
它的静态库另一份，不能将隔离脚本中的 R5 fixture drivers 当作本次联合通过。
CMake 缓存、安装头、安装库、工具、输入和脚本来源在 commands-*.jsonl 和 source-*.json。
源码清单只覆盖 CMakeLists.txt、src、cmake、include、tests/kernel 和 docs/examples。
它不验证编译器内部、缓存来源或全部系统依赖。缺日志、输入漂移、形状改变或脚本失败须复查。

observe.py 独立重放两配置的 6 次微软参照和 232 次候选请求。每组固定方法及参数，
同一 DLL，在全新进程中只送一个输入。每配置 Fill 10 方法 × 3 输入 × 3 模式，
All 3 方法 × 2 输入，Assignment 10 方法 × 2 输入。Resize 的两个方法已在 Assignment
计算，独立脚本结果仍保留。rows.csv 的 match 只比较返回码和完整单行结果。
首拒、空输出及超时保留在逐请求文件，不从一个提前退出推断其余输入的运行情况。
单行匹配不能证明组合调用顺序、原版路径、实际执行次数、异常、清理、授权或零副作用。
私有跟踪打印的拒绝不能补填公开 ABI 才提供的阶段、effects 和 steps。

pair.py 复核输入、启动命令、安装库路径、配置、原始哈希和重放结果。额外核对两种加载
顺序、集合 8 个请求各 3 模式的实际参数和结果、清理与异常计数、克隆 10 行的移动与轮询
分支，以及 P04 移除 ContainsReferences 的原始控制。P04 不能代替 B5 的移动、屏障、
轮询逐项缺件。对照 tests/kernel/bcl/verify_required.ps1 时保留其独立输出与注入对象，
若该脚本未随候选提供须注明未执行。pair.py 不执行隔离重建、单独缺件或尾段测试。

tail.py 保留 1025 对引用原始测试，另在外部新目录复制原驱动及 oracle，只将数组改为
1024 对并同步尾索引。x64 从长度区起算 8 + 1024 × 16 字节。首批 16384 字节只到
第 2047 个引用，尾批还应有 8 字节。因此 Batches 需两次轮询。保留原驱动的内部断言，
一旦首个输入拒绝或断言失败，不能将第二个输入也算作已观察。轮询数本身不能证明
暂停时源、目标、末槽和引用图正确，还需 O5/B5 逐槽及根见证。

脚本返回 3 表示有实际不匹配或原脚本失败，其他非零代表检查本身未完成。各步骤分别
留痕，任一失败均不能由其他成功项抵消。全部为零也只覆盖上述样本。不能据此关闭
TEST-071、077、078、079，或声称其他目标平台、后端及配置通过。

直接指定同一轮两份已安装 SDK

当组合验收、异常和语言矩阵共用已安装库时，可用 installed.py 指定两个安装前缀。
使用上面的工具环境与可信输入，Python 3.10 以上。$dn 指向 dotnet.exe 的绝对路径。
下例从独立保留的构建目录取库摘要，若前缀另有命名，仅替换对应路径。可以同时省略
两个摘要参数，此时只能证明使用的两份实物是什么，构建来源另行核实。即使有摘要，
仍需保留 CMake、源码与构建日志证明两配置同源。不要将输出放入源码快照所遍历的目录。

$s = "$source/tests/kernel/r5"
$out = "$work/installed-joint"
$options = @(
    '--source', $source, '--debug', "$work/sdk-Debug", '--release', "$work/sdk-Release",
    '--debug-sha256', (Get-FileHash "$work/build-Debug/novaclr.lib").Hash,
    '--release-sha256', (Get-FileHash "$work/build-Release/novaclr.lib").Hash,
    '--cases', "$work/ref/original/KernelCases.dll", '--probe', "$work/ref/Probe.dll",
    '--dotnet', $dn, '--out', $out
)
python -B "$s/installed.py" @options
$capture = $LASTEXITCODE
python -B "$s/installed.py" @options --verify
$audit = $LASTEXITCODE
python -B "$s/test_installed.py" --dotnet $dn --out $out
if ($LASTEXITCODE -or $capture -ne $audit) { throw 'invalid evidence' }
if ($audit) { throw "not accepted ($audit)" }

默认分支按原配置运行 joint 全部脚本，另加 B5 七项安装和逐项缺件控制，以及 O5
1024 对引用尾段。保留原 1025 对和 P04。读回各自日志和原始结果，逐组对应安装库。
只用 --array-dispatch 作数组及分派回归时，采集与复核均须加该参数，选择 Fill、
collections、All 和 Assignment，省去其他专项。两种范围均运行原 232 个逐输入请求，
保留原分母和顺序。只对比相同范围，历史结果使用独立目录保存。obs/rows.csv 以
cfg、group、method、input、mode、expected 和 prefix 对齐，obs/managed.json
摘要不同或请求键变化时停止比较。每行 prefix 对应原始 stdout 和 stderr。

新目录下 joint/ 存原脚本证据，tail/ 存补充尾段，obs/ 存逐输入结果，installed.json
独立列出脚本失败和逐输入不匹配。返回 0 仅表示默认范围已通过，1 表示选集匹配但
未全跑，3 表示有原脚本失败或逐输入不匹配，参数、摘要、结构不符等错误不得计作通过。
--verify 需要原环境及原路径，只读取归档并重新核算，不运行候选。test_installed.py
在临时副本里做缺行、重复命令、框架缺件和输出替换，另验证缺件后的副作用和部分结果
均被拒绝。不替代语言矩阵、跨 DLL 参数、异常和副作用测试，也不评价未执行的专项。
