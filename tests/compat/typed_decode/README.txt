TASK-026、TASK-028、TASK-030、TASK-033、TASK-051 · 带类型计划的 IL 解码

范围
从不可变映像的 MethodDef 指令范围读取原始操作码与参数。先验证读取范围、
变量编号和元数据表范围，记录每条原始指令的起始偏移。第二遍将跳转、
leave 和 switch 目标转换成代码索引。所有 switch 项相对整张表的尾部。
当前每方法最多 1 MiB IL，超过上限返回 7。损坏输入返回 3，合法的未支持
操作返回 5。此阶段不决定成员签名、异常区域、栈合流和后端执行能力。

复验
从仓库根的 MSVC x64 Developer PowerShell 执行。需要 CMake 3.20 以上、
Ninja、Python 3.11 以上和 .NET 10 SDK。输入来自 ../csharp14/suite，
原始声明和 IL 见 ../csharp14/reference.json。先在独立目录构建运行库，
解码单测与仅解码驱动共用这个静态库。托管样例也复制到此目录后构建。

$repo = (Get-Location).Path
$work = Join-Path $env:TEMP ("NovaCLR-decode-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
Copy-Item -LiteralPath tests/compat/csharp14/suite -Destination $work -Recurse
cmake -S tests/compat/typed_decode -B "$work/audit" -G Ninja -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE) { throw "audit configure failed" }
cmake --build "$work/audit" --target novaclr --parallel 2
if ($LASTEXITCODE) { throw "runtime build failed" }
$runtime = "$work/audit/runtime/novaclr.lib"
Push-Location -LiteralPath $work
try {
    dotnet build suite/CSharp14.csproj -c Release -p:NuGetAudit=false -p:Platform=AnyCPU -o managed
    if ($LASTEXITCODE) { throw "fixture build failed" }
    Get-FileHash managed/CSharp14.dll
    cl.exe /nologo /utf-8 /std:c++17 /MD /O2 /EHsc /W4 /WX "/I$repo/src" "$repo/tests/compat/typed_decode/decode_test.cpp" "$runtime" /Fe:decode_test.exe
    if ($LASTEXITCODE) { throw "native build failed" }
    .\decode_test.exe managed/CSharp14.dll
    if ($LASTEXITCODE) { throw "decoder test failed" }
} finally {
    Pop-Location
}

调试解码单测或仅解码驱动时，另建 $work，使用 -DCMAKE_BUILD_TYPE=Debug
构建 novaclr。对应的 cl.exe 命令把 /MD /O2 换成 /MDd /Od /RTC1 /D_DEBUG。
托管样例仍用 Release。完整审查与托管变体继续使用 Release 的 $work。

预期与边界
59 个方法声明中 55 个有 IL，另 4 个委托运行时方法不带 IL。检查每个
有 IL 方法的原始偏移和操作码。反例替换已解析映像副本里某个无参实例方法
的指令区，只测试解码。跳进操作数、跳进 FE 第二字节、无效参数或局部编号、
错误表号或行号、预留操作码、越界 switch 和截断宽常量均返回 3。arglist
可以解码，其变参调用约定由类型验证阶段检查。失败时核对方法、原始 IL 位置与旧指令区不变。全部通过
退出 0，末行输出 typed IL operands and branch boundaries OK。

2026-12-18 作者自检
Windows x64、MSVC C++17、SDK 10.0.403，Debug 和 Release 均通过。
重建 DLL 的 SHA-256 为 D1E4E0DE50BB1378CCA5D313E8C0A04128570762BD20A64C670AEBFC42629429。
首次直接链接漏列处理器与运行库类型识别依赖，补齐上方源码清单后复跑通过。
本测试没有执行托管方法，也不能作为完整 IL 或任意程序集受支持的证明。

宽数、异常、地址与间接访问
ldc.i8、ldc.r4、ldc.r8 按小端读取到 wide，保留负零和 NaN 载荷。单精度
的高 32 位为零。检查截断宽常量、跳进常量、转换与比较的 FE 双字节编码。
算术和比较共用原始操作码，操作数类型由后续验证决定。地址与异常反例
检查 throw、rethrow、endfilter、endfinally、两种 leave、ldvirtftn、
ldflda、ldsflda、sizeof 与 cpobj 的操作数宽度、令牌类别及跳转边界。fault
使用 endfinally 编码，区域类型由异常表决定。间接访问检查 46–57 与 DF。
合成流不进入验证器或执行器，不能据此推断哪些指针或数值类型可实际使用。

引用数组
ldelem.ref 和 stelem.ref 各占一字节。合成流在 newarr 后写入 null 再读取，
并将这两条指令与携带类型令牌的 ldelem、stelem 混排。检查偏移、跳转
目标，以及错误修饰读取和写入的 readonly.、volatile. 前缀。此处不判定
数组元素的可赋值性或执行效果。

间接调用与类型化引用
calli 保留完整的 StandAloneSig 令牌，校验表号 0x11、非零行号和实际
记录数上界。单指令探针仅借用第一行的表引用，不要求该行内容可调用。
同一张表也可存放局部变量签名，绑定层另行判定签名形状和调用约定。
mkrefany 与 refanyval 校验类型令牌，refanytype 与 localloc 不带操作数。

前缀
constrained. + callvirt 与 readonly. + ldelema 各产生一条带标记的指令。
指令的 IL 起点为前缀，类型令牌与方法令牌分别保存。普通跳转和 switch
均不得绕过前缀直接进入其后的操作码，异常表同样按合并后的边界解析。
错误前缀目标、缺失指令或截断令牌返回 3。constrained. + call 检查类型和
方法令牌并保留约束。绑定层继续检查泛型数值调用和转换挂钩的具体签名。
constrained. + ldftn 在校验令牌后仍返回 5。
unaligned. 接受 1、2、4 三种对齐值。它与 volatile. 可单独使用，也可
按两种顺序组合，修饰间接访问、ldobj、stobj、ldfld、stfld、cpblk 和
initblk。单独的 volatile. 还可修饰 ldsfld 和 stsfld。悬空、重复、
修饰取地址操作、非法对齐和损坏令牌均返回 3。对包含两个前缀的 cpblk
逐字节构造非法目标，包括第二个前缀起点和主操作码的两个字节。

尾调用
tail. 仅与直接相邻的 call、calli 或 callvirt 合并。ins.tail 保留标记，
ins.il 指向前缀，令牌沿用原调用操作码的表号与行号检查。调用后必须紧跟
ret。ret 保持独立指令和合法分支目标。跳过前缀、重复前缀、错误操作码、
截断令牌、缺少 ret 或在 ret 前插入 nop 均返回 3。规则参见 Microsoft
Learn 的 [OpCodes.Tailcall](https://learn.microsoft.com/en-us/dotnet/api/system.reflection.emit.opcodes.tailcall?view=net-10.0)。
解码单测核对合法组合的指令结构。静态同模块子集的验证及执行另见
../tail_exec/README.txt。此处只测试解码，不计为执行通过。

仅复查语法
复用上方的 $work、$repo 和 $runtime。这个驱动只解码样例，不执行其中的
托管方法。输出没有 CSharp14_visits 列，单独保存在 decode-only.tsv。
把此驱动传给默认审查模式会因缺少执行记录而失败。

Push-Location -LiteralPath $work
try {
    cl.exe /nologo /utf-8 /std:c++17 /MD /O2 /EHsc /W4 /WX /DNOVACLR_DECODE_ONLY "/I$repo/src" "$repo/tests/compat/typed_decode/audit.cpp" "$runtime" /Fe:decode_only.exe
    if ($LASTEXITCODE) { throw "decode probe build failed" }
    python -B "$repo/tests/compat/typed_decode/audit.py" --decode-only .\decode_only.exe managed/CSharp14.dll decode-only.tsv
    if ($LASTEXITCODE) { throw "decode probe failed" }
} finally {
    Pop-Location
}

独立审查 coverage.tsv
回到仓库根，沿用首节已配置的 Release 构建目录，在其中构建带计数器的驱动。
脚本只写入显式指定的临时输出路径，读取既有两份 win-x64 IL 清单，
并校验真实样例 DLL 的 SHA-256、expected.tsv 与 reference.json 的返回值。

cmake --build "$work/audit" --target typed_audit --parallel 2
if ($LASTEXITCODE) { throw "audit build failed" }
python -B tests/compat/typed_decode/audit.py "$work/audit/typed_audit.exe" "$work/managed/CSharp14.dll" "$work/coverage.tsv"
if ($LASTEXITCODE) { throw "opcode audit failed" }
$diff = Compare-Object (Get-Content tests/compat/typed_decode/coverage.tsv) (Get-Content "$work/coverage.tsv")
if ($diff) { $diff; throw "opcode counts changed" }

两份框架清单按原始编码计数，保留短码、长码和 FE 前缀。各列含义如下。

  10.0.10_static 与 10.0.14_static 来自 ../il/win-x64-*.json 中
  scan.il.opCodes 的静态出现次数。各清单覆盖 172 个托管 DLL。
  不使用清单中的 inScalarDecoder 标记推导带类型解释器能力。

  decode_status 为独立调用当前 decode 的结果。每种编码单独构造
  一个语法探针，提供零填充、分支落点、局部变量、参数和相应表号。
  对 constrained.、readonly. 分别提供 callvirt 和 ldelema，volatile.
  与 unaligned. 1 各提供 ldind.i4，核对合并后的标记、对齐值和操作码。
  0 表示解码通过，5 表示拒绝该操作。
  其余状态会使审查失败。此列不覆盖所有前缀配对、跨程序集绑定、
  栈类型或执行。尤其不能把通过编码对应的静态出现次数当成执行覆盖率。

  CSharp14_static 是 CSharp14.dll 全部 55 个有 IL 方法的解码指令数。
  样例的静态与动态两列都以合并前缀后的主操作码为单位。
  CSharp14_visits 由独立测试程序对原始 DLL 的 17 个 Language14 入口
  分别调用 typed::compile 和 typed::execute 采集，含嵌套调用。
  CMake 在构建目录生成 execute.cpp 副本，只在主循环和异常过滤器循环
  消耗指令预算后、分派前累计操作码次数。两处计数点数量变化时配置
  会停止，需重新核对源代码。计数表示访问，不保证每次访问均正常返回。
  生产库、公共 ABI 和常规测试不带该计数器。零次访问只说明当前入口
  没走到该指令。此列不能推断其它输入、后端或整个 BCL 的执行支持率。

独立托管变体
从仓库根运行。每个入口都用独立进程和新的静态状态，不合并到 CSharp14
两列。源码来自 ../sizeof_exec 与 ../volatile_exec。布局预期与前者
Oracle 的十个本地结构体一致。静态字段预期按后者的 Cell 初值 0 和
各自方法算式独立计算。用例检查进入分派的指令与返回值，不推断线程间可见性。

dotnet build tests/compat/sizeof_exec/SizeOfExec.csproj -c Release --artifacts-path "$work/size" -p:Platform=AnyCPU -p:NuGetAudit=false --disable-build-servers -m:1 -v:q
if ($LASTEXITCODE) { throw "size fixture build failed" }
dotnet build tests/compat/volatile_exec/fixture/VolatileCases.csproj -c Release --artifacts-path "$work/vol" -p:Platform=AnyCPU -p:NuGetAudit=false --disable-build-servers -m:1 -v:q
if ($LASTEXITCODE) { throw "volatile fixture build failed" }
python -B tests/compat/typed_decode/variants.py "$work/audit/typed_audit.exe" "$work/size/bin/SizeOfExec/release/SizeOfExec.dll" "$work/vol/bin/VolatileCases/release/VolatileCases.dll"
if ($LASTEXITCODE) { throw "variant check failed" }

2026-12-18 作者复查
基于 3b234c8 的开发工作区，Windows x64，MSVC 19.44，C++17。
新增解码反例在 Debug 和 Release 均通过。将 expected.tsv 误传给 DLL
参数的反例在哈希校验阶段失败，未生成报告。将仅解码驱动交给默认模式会因
缺少访问证据而失败。独立审查初次构建先后遇到并行修改中的 storage.cpp
与 verify.cpp 接口不一致，以及 execute.cpp 缺少 transient_initializer、
values_ 等成员。待执行器和计划接口同步后重建。加入过滤器循环时原有
单计数点检查拒绝配置，复核两处预算扣减后更新插桩。一次并发增量构建
在 SpanReadOnly 的 IL_0005 报 expired managed address，独立 Debug 和
新目录 Release 重建未复现，根因未确认。请在源码稳定后用新目录复验。

尾调用增量复查采用独立目录串行 cl.exe。旧实现遇到新增合法 tail. 流
仍返回 5，触发 decode_test.cpp 中的状态断言。接入前缀后 Debug、
Release 解码单测均通过。仅解码驱动重新生成的 203 行与 coverage.tsv
的静态列一致。本次未重采动态列，以下执行记录来自此前完整审查。

两份清单各 203 种编码，按编码逐一构造的 203 个语法探针均解码成功。
10.0.10 与 10.0.14 的清单分别记录 2850494 和 2851785 处静态出现。
这些次数是原清单按操作码分组的合计，本次未逐条读取对应的框架 IL。
清单之外仍有未支持的编码，例如 jmp。两份清单均未出现
cpobj、ckfinite、mkrefany、refanyval 和 tail.，解码单测另有相应字节流。
完整 Release 审查与仅解码驱动的 203 条静态记录逐行一致。真实 CSharp14.dll
静态 421 条指令共 55 种，17 项返回值匹配，446 步访问 54 种编码。
静态存在的 5 条 throw 均未访问。该样例也未访问 ldc.i8、ldc.r4、
ldc.r8、calli、localloc、unaligned.、cpblk、initblk 或 refanytype。
新增语法和异常路径的执行支持需要单独证据。

独立变体的十个 sizeof 方法均仅访问 FE1C 与 ret 各一次。Read(0) 返回 0，
WriteAndRead(-3) 返回 -3，Cycle(7) 返回 239，Fault(1) 返回 1。四次调用
共 7 次静态读和 4 次静态写，逐条检查 is_volatile 均为真。
按上方命令单独重建两份 DLL 后复跑，14 个入口结果及计数相同。
本次 SizeOfExec.dll 与 VolatileCases.dll 的 SHA-256 分别为
43C067AE769A32871ECD6CA655BF68CD4F99BFC1D6A58E82C57E02FB8D308CD0
和 0C5D3D709282899762DE5A138AF11CC896DBE7A2C1C928C7391E4F653390DA85。
