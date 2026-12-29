TASK-010 · BM-601 · Windows x64 开发包与宿主体积

2026-12-18 作者自检与离线回放

python -B tests/sdk/size/measure.py verify tests/sdk/size/windows-x64.json
python -B tests/sdk/size/rejections.py tests/sdk/size/windows-x64.json

两条退出 0，第二条给出 BM-601 16 rejection controls OK。原始记录 SHA-256 为
c34b9e4ce7bad516ee8dc5c13174da8a56c7a1304cae0fc7b1aa50878d8594cc。
同次 dev.1 构建的两份 /Z7 Windows x64 包，完整清单摘要分别为
bcl     692e3f81907e14fc958b52be1534601479d6586a272f6fa4405199d05db327b3
bcl-aot fdefdab77e3f9d76f9715d73e0e1bfe59c605d47a6c66779643d8cfd071c188a

两份开发包先执行全包验证，再对五个组合分别重链两次，十个程序都已执行通过。
五份 PDB 的 GUID 和 age 均与相应 EXE 一致。初版检查把 coffgrp 误判成调试符号，
空宿主的 /DEBUG:NONE 链接因此被拒。用 dumpbin 复核后改为识别 CodeView，
空宿主双链接复跑通过，再开始全组采集。未做无工具链机器上的独立接手验收。

组合       raw 字节   stripped 字节    ZIP 字节    较上一组 raw / stripped / ZIP 增量
empty        456192          9728          4096           —
vm          2315776        132608         56745           +1859584 / +122880 / +52649
bcl         3043328        163840         71389            +727552 /  +31232 / +14644
app         3256832        205312         92196            +213504 /  +41472 / +20807
aot         3397632        223232        100267            +140800 /  +17920 /  +8071

外部 CoreLib 16,033,576 字节未捆绑。开发包 bcl 全量 18,776,790 字节，ZIP 3,877,703 字节。
开发包 bcl-aot 全量 19,870,850 字节，ZIP 4,123,028 字节。实际制品的时间戳、
符号路径、工具及源码快照变化都可能影响大小与摘要。未比较运行速度或不同平台。

准备与采集

从仓库根使用 VS 2022 x64 Developer PowerShell。需要 Python 3.11+、CMake、Ninja、
MSVC、dumpbin、Git、.NET 10 SDK 和本机单独安装的 Microsoft.NETCore.App 10.0.10 win-x64。
仅对可信自建包操作，整个测量期间保持原包及依赖只读。每步退出 0 再继续。

$pair = Join-Path $env:TEMP ("novaclr-pair-" + [guid]::NewGuid().ToString("N"))
$core = Join-Path $env:ProgramFiles "dotnet\shared\Microsoft.NETCore.App\10.0.10\System.Private.CoreLib.dll"
python -B tools/sdk/full_sdk.py build-pair $pair --corelib $core --version size.1 --debug-symbols
$bcl = (Get-Content -Raw "$pair/bcl.sha256").Trim()
$aot = (Get-Content -Raw "$pair/bcl-aot.sha256").Trim()
$report = Join-Path $env:TEMP ("novaclr-size-" + [guid]::NewGuid().ToString("N") + ".json")
python -B tests/sdk/size/measure.py collect "$pair/bcl" --sha256 $bcl --aot "$pair/bcl-aot" --aot-sha256 $aot --corelib $core --host lab01 --out $report
python -B tests/sdk/size/measure.py verify $report
python -B tests/sdk/size/rejections.py $report

前两项摘要来自刚刚构建的成对制品，另行保存并与构建输出核对。对历史包使用构建方单独保管的摘要。
不得从待测包重新计算摘要并据此授权执行。外部依赖只读，未复制或压入任何输出。
机器标签用匿名短名。采集器先核验两份开发包，再在不同临时目录重新生成宿主。
输出路径须全新，父目录须存在。采集或回放失败退出 1，参数错误退出 2。
出错时保存标准错误和原始现场，隔离失败目录，再从完整、匹配的制品重新测量。

测试设计

共五组。有序比较每组与紧邻前一组的字节差额。空组增量记零。所有非空组强制引用
八个 ABI 符号以保留同一基础 VM。单独说明链接选项和自测行为，避免把删除未使用函数
造成的差值误判为组件大小。每组使用一个 /MD /O2 /GL- /Z7 /W4 /WX C11 目标文件，
链接两次，均启用 /OPT:REF,ICF 和 /INCREMENTAL:NO。两次都运行独立进程并检查退出码与输出。

empty   tests/sdk/metrics/host.c，空宿主直接退出。
vm      同一源码加 WITH_VM，检查 ABI 版本、创建与销毁。
bcl     包内 consumer.c 加 NOVACLR_BCL_ONLY，验证截短输入拒绝、真实 CoreLib 激活与重复激活拒绝。
app     同一 BCL 包加 Probe.dll，调用标量、批量、对象方法并检查结果与错误路径。
aot     同一基础构建的 bcl-aot 包，启用 NOVACLR_WITH_AOT，附 Probe.dll、Scalar.dll。
        执行上述业务检查，另验证 AOT 错目标、除零、正常值和真实入口计数。

raw      /DEBUG:FULL 的 EXE、配对 PDB 与本组业务 DLL 字节之和。用 Windows DbgHelp 比对
         PDB GUID 和 age。编译 VM、扩展库、调用者时均带 /Z7，测量后只保留统计和摘要。
stripped 同一对象和库以 /DEBUG:NONE 重新链接的 EXE 及相同业务 DLL。用 dumpbin 检查
         不再指向 CodeView 符号，并确认目录中无 PDB。允许保留 MSVC 的 coffgrp 记录。
zip      stripped 组合按文件名排序、固定时间戳、ZIP DEFLATE 9 在内存中压缩，含 ZIP 文件头。
         相邻差额按整组字节数相减。另保留 raw 压缩数与两套开发包目录全量 ZIP 数。

这些值包括宿主变化、链接器优化与对齐，不等同于单个模块代码段大小。没有测量网络开销、
补丁大小、运行时内存或帧率。System.Private.CoreLib.dll 为外部只读输入，单列其原始字节，
在 bcl、app、aot 三组中各需同一份。Windows 与 VC 运行库由系统提供，不计入。
开发包另含 .lib、头、许可证、示例和测试数据，不能与已链接宿主的总数相加。
本地开发测试没有引入任何外部运行时分发授权，不是发布制品。

离线记录 sdk-size-v1

UTF-8 JSON 一次一个 series_id。plan 固定五组的主体、参数、输入和传输边界。environment
记录工具链与采集条件。tools 保存检查程序及调用样例摘要，external 为外部输入的长度和摘要。
packages 中的两份清单保留原字节对应的 UTF-8 文本，用其摘要复核外置 pin 及基础清单。
sdk 和各阶段 archive 按相对文件名记录 [字节数, SHA-256]，另列 zip_bytes 与 zip_sha256。
stages 保留两次链接的自测结果、目标文件、配对标识和归档统计。

verify 仅需 Python 标准库与本仓库对应脚本。重算清单摘要、检查组件与输入一致性、
自测结果和清单完整性，汇总长度及相邻差额。rejections.py 在副本中篡改 16 项输入。
离线回放不会执行清单中的命令，不能凭摘要还原原文件、证明来源或独立重算压缩字节。
需验证整体记录时使用另行保存的原始 JSON SHA-256。工作量、ABI、输入或计量口径变化时
新建套件，原始证据由对应版本的回放器只读复核，不能与历史 sdk-scalar-v1 合并。
