TASK-033 委托显式 MemberRef 差分

在已配置 NOVACLR_COMPAT_TESTS 的 Windows x64 Developer PowerShell 中，
$b 指向根项目构建目录。运行以下命令需要 Python 3.11+、.NET SDK 10 和运行时 10.0.14。

cmake --build $b --target compat_priority priority_plain
$p = "$b/tests/compat/priority"
python -B tests/compat/priority/delegate_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

可附加 --output 指定新的空路径，保留每个 DLL、参照 TSV、令牌表和原始调用轨迹。
退出码 0 表示三份正例逐值一致且两份负例被拒绝。失败返回非零并保留工作目录。

输入来自 fixture/Slots.cs。ordinary 由 C# 14 编译器生成，虚调用从 Object 或 Delegate 取槽。
Program.cs 通过 PEReader 定位 MemberRef 表和签名堆，在副本中调整引用，保持 IL 不变。
base 将 Equals、GetHashCode 的声明类型换成 Delegate。
multi 将这两项、GetInvocationList 和两个相等运算符换成 MulticastDelegate，
并同步修改运算符签名中的两项参数。两个操作数在三份输入中均符合更窄的签名。
每份 DLL 先由独立 AssemblyLoadContext 执行 0、1、-1、Int32 两个边界值。
然后让普通及插桩版 NovaCLR 宿主从独立进程分别读取同一 DLL 对照返回值。
哈希比较只要求相等委托的哈希一致。插桩版额外核对每个调用点、操作码、令牌和执行次数。
wrong 只替换相等运算符的声明类型，保留 Delegate 参数。
direct 只将第一个 Object.GetHashCode 的 callvirt 换成 call，防止直接调用误用委托重写语义。
两份负例只给 NovaCLR，各要求五次状态 5、错误位置与正常版对应调用位置一致、
输出哨兵完好且无已执行调用。

Windows x64 作者自检使用 .NET 10.0.14，两个宿主各通过 15 个结果和 10 个拒绝，
位置分别为 IL_006C 和 IL_0093。独立取证的这些 DLL 均不计入主 Priority.dll 清单。
以上槽引用测试不覆盖 DynamicInvoke、开放实例、新委托类型构造或跨映像绑定。

当前槽位索引与第八批原件的联合复验

在仓库根用 Python 3.11+ 运行以下命令。两项均应退出 0，可离线执行，无需 SDK 或宿主。

python -B tests/compat/bcl_audit/test_boundary_coverage.py -v
python -B tests/compat/coverage/test_priority.py

第一项从 docs/evidence/bcl-signed/inputs.sha256 取 probes/coverage-stage 下的八项记录。
在临时目录中按原名组合 docs/evidence/bcl-signed/delegate-refs.json 与
tests/compat/coverage 下另外七份同批文件。逐份核对 SHA256 后，再校验整批摘要。
测试也核对当前源码与两份宿主的摘要、参照数据和轨迹，比较两份报告的 3 个 Delegate 和 6 个
MulticastDelegate 调用位置及完整绑定。错批、缺件、改动原件和替换宿主均应拒绝。
第二项复核优先组索引。上述离线检查不运行 DLL，也不证明 open 下的行为已经通过。

tests/compat/coverage/delegate-refs.json 是当前报告。源码摘要递归包含 open 中的
.cs 和 .csproj 文件，即使只修改开放委托也要重新采集。见 tools/compat/coverage/README.txt
的“委托声明的独立轨迹”。只有普通和跟踪宿主均与 priority-summary.json 匹配，才可单独
更新当前报告。不要改动 bcl-signed 的原件、输入清单或联合摘要。开放委托另跑下方 verify_open.py。

历史边界审计另需外部原始采集。先把 $accept 设为第八批验收材料的目录，
$shapes 指向同批 instances.jsonl，对应清单项 scan/instances.jsonl。
fresh 中须有完整的 report 与 capture。coverage-stage 须含上述同批八份原件。
省略 --coverage 时由仓库提供历史原件并复核当前报告。两次输出使用不同的新目录。

$fresh = Join-Path $accept "fresh"
$coverage = Join-Path $accept "coverage-stage"
$out = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("nclr-boundary-" + [guid]::NewGuid()))
python -B tests/compat/bcl_audit/verify_boundaries.py $fresh $shapes "$out/default"
if ($LASTEXITCODE -ne 0) { throw "Default coverage failed" }
python -B tests/compat/bcl_audit/verify_boundaries.py $fresh $shapes "$out/explicit" --coverage $coverage
if ($LASTEXITCODE -ne 0) { throw "Explicit coverage failed" }

两次的六份 CSV 和 summary.json 应逐字节相同，摘要与清单中 probes/boundaries 下的记录一致。

$pins = Select-String -LiteralPath "docs/evidence/bcl-signed/inputs.sha256" -Pattern '^([0-9a-f]{64})  probes/boundaries/([^/]+)$'
if ($pins.Count -ne 7) { throw "Expected seven boundary files" }
foreach ($pin in $pins) {
    $hash, $file = $pin.Matches[0].Groups[1,2].Value
    foreach ($mode in "default", "explicit") {
        if ((Get-FileHash -LiteralPath "$out/$mode/$file").Hash -ne $hash) { throw "$mode $file" }
    }
}

显式目录须独立提供八份原件。将当前 tests/compat/coverage 传给 --coverage 会报
wrong coverage batch，失败时不发布新目录。复验第七批须提供该批自己的原件。

完整 ISA 审计还要有 $accept 下同批的 probes 和 preflight。$historyHosts 指向
priority-summary.json 锁定的普通与跟踪宿主目录。同名的新构建不能代替原二进制。
当前源码使用默认路径。下面两个命令也接受 --coverage $coverage，此时要从匹配原件的
源树运行，尤其要保留原有 open 夹具，否则 isa_audit.py 会拒绝 delegate input drift。

python -B tests/compat/bcl_audit/isa_audit.py --accept $accept --hosts $historyHosts
python -B tests/compat/bcl_audit/test_isa_audit.py --accept $accept --hosts $historyHosts --shapes $shapes --work $out

审计检查 9,014 个异常入口，变异测试应拒绝全部 22 项。详见 docs/evidence/bcl-blockers.md。
不要把本机绝对路径、编译缓存、宿主二进制或原始采集树写入仓库。

泛型委托与开放实例

主入口 ../Delegates.cs 中 GenericActions 和 GenericFuncs 使用具有捕获变量的 C# 14 lambda，
分别触达 Action 的 1 至 16 个参数和 Func 的 0 至 16 个参数。调用会依次更新共享状态。
另测同类型委托的组合和解绑、委托类型冲突、开放静态、绑定首参数的静态方法及对 null 的绑定。
在上述同一环境中可另行执行开放实例差分。

python -B tests/compat/priority/delegate_refs/verify_open.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

open/fixture/OpenSlots.cs 编译出 ldnull、ldftn Proxy、newobj Func<Target,int,int>。
open/Program.cs 只调整 ldftn 操作数，让同一个委托类型绑定到普通实例方法 Target.Add。
Proxy 和 Add 两份 DLL 分别交给 .NET 10.0.14 以及两个 NovaCLR 客户端。
实例方法由调用时的首个参数提供接收者，检查两个不同实例、多播、Target 及空接收者解引用。
Wrong 副本指向 Target.Wrong(string)，第一个实例实参匹配，但剩余参数与委托不匹配。
两个原生宿主都必须在 newobj 处拒绝，状态 3，输出哨兵完好且无调用轨迹。
脚本同样支持 --output 指定新目录，验证失败保留工作目录并返回非零。

Windows x64 作者自检在独立编译的 Delegates.cs 上两个宿主各通过 11×5 行。
GenericActions 和 GenericFuncs 两者合计命中 66 个不同的构造器与 Invoke 成员引用。
泛型委托限 System.Runtime 的 Action、Func，按映像中的完整 TypeSpec 编码匹配同一类型。
泛型参数限 Int32、Object、String 和受支持的本地非泛型引用类。

开放虚方法与多播

verify_open.py 还要编译 open/fixture/VirtualSlots.cs。Static 保留原始静态回调 Template，
Virtual 将两个 ldftn 的方法令牌替换为 Root.Apply。它们分别供 Func<Root,int,int> 与
本地委托 Transform 的构造器使用。两份映像由独立的参照上下文执行，再交给各宿主。
Construct 检查多播移除最后一个匹配子列表、克隆、快照重组、更换接收者和 null 接收者。
Custom 保存调用列表，CallSaved 在下一入口回收后用 DynamicInvoke 调用这个列表，
验证开放虚委托随接收者重选原槽的重写，忽略同名新槽。两个入口共用同一个程序集实例。
DirectBaseCall 保留显式基类调用。Rebind、CloseShadow 和 BindFromOverride 检查
以 MethodInfo 闭合委托时按绑定对象选槽，以及方法身份、委托相等和错误接收者。
RebindDirectBase 检查没有其他虚调用帮助准备槽表时，显式基类委托仍可重新闭合到派生对象。
NullBinding 检查闭合到 null 时原方法体的副作用。跟踪宿主另查构造点与回调执行顺序。
WrongReceiver、WrongInput、WrongReturn 和 WrongPrimitive 只交给 NovaCLR，分别检查
接收者过窄、剩余参数不匹配、返回值不匹配以及 Boolean 与 Int32 共用求值栈种类的情况。
每个错误映像的两个入口均须在 newobj 处拒绝，状态 3，保留输出哨兵且无执行轨迹。

以上各组对每个宿主要求 10 行普通调用、90 行静态与虚方法对照，以及 45 行签名拒绝。

开放接口与显式实现

同一 verify_open.py 还编译 open/fixture/InterfaceSlots.cs。Forward 用静态包装函数调用
默认接口方法。Interface 将三个 ldftn 令牌替换为 IDefault.Step 或 IDefault.Signal，
分别覆盖本地委托、Func 和 Action。两份映像各有 14 个入口、每入口五个输入。
每个宿主应与 .NET 10.0.14 逐值一致。插桩版检查回调的先后顺序和次数，并确认包装函数
只在 Forward 版本执行。RawRequired 始终通过普通接口调用到达抽象声明的实际实现。

Bound 要先运行，再用相同的程序集实例依次执行后续入口。由此覆盖持久化委托目标
包含私有且 final 的显式实现时，另一入口读取 MethodInfo 并重新绑定的场景。
OpenAgain 将移除最后一个匹配子列表后的快照重新组合并保存。InvokeSaved 在另一入口
回收后使用 DynamicInvoke。NarrowAgain 与 DerivedAgain 分别验证实现类和派生接口的
接收者类型。ExplicitAgain、ExplicitClosed、CloseAgain 和 RejectOther 检查最终实现、
空接收者、同名公开方法、方法相等、委托相等和无关类型。StopAndRecover 验证回调中的
GC.Collect、多播异常中断、TargetInvocationException 包装和原实例的再次调用。

IMarker、IRival、IReabstract 采用 ../.. 下 interfaces/Oracle 的 InterfaceImpl 替换手法，
仅改变 Chosen 的接口关系。FaultingSlot 分别命中派生接口默认实现、歧义实现异常、
缺失实现异常。AfterFault 更换接收者并在新入口回收后继续调用同一个多播委托。
CloseFault 对照绑定与调用期间的异常时机。三份映像共 45 行，每一份都应能调用正常对象。

OtherContract 使用签名相同的无关接口，只给 NovaCLR，三个入口应在 newobj 处拒绝。
AbstractContract 直接对抽象声明 IRequired.Run 使用 ldftn，参照抛出 BadImageFormatException，
两个 NovaCLR 宿主均须在该 ldftn 处拒绝。两种错误共 20 行，要求状态 3、输出哨兵完好且无执行轨迹。
开放实例构造限显式 ldnull 与 ldftn，首参须可赋给目标声明类型。虚槽验证限本映像中可解析的
非泛型本地引用类或接口。未覆盖装箱值类型接收者、任意泛型嵌套、完整签名方差或跨映像目标。
