# R7 协作暂停、精确根与异步排空复验

2026-12-30（UTC+8） · [REQ-073](../product/PRD.md) · [TASK-073](../tasks/TASKS.md) · [TEST-073](../development/acceptance.md) · [执行权与协作回收](../design/029-cooperative-gc.md) · [K12、G5 与 H 组](../development/kernel-validation.md)

**最新同源复验索引。** 本页保留历史 `stage15`/`stage16` 快照记录；当前工作树 `final18`（基于已推送提交 `4ff169e` `final17b`，`final18/源文件 tree` **415/415** 实测源码文件一致，`#1378` 刷新非 `docs/` 冻结基线 `6,741` 文件 `aa30a09b...`，`novaclr.lib` Debug `7bfc2a09...` / Release `1d4fb218...`）同源双配置 R7/R9（全量 **272/272** CTest D+R [新增 `kernel.wave15_r9_platform_sync`]、**72/72** R7/R9/W13–W15 专项 CTest、**3/3** Wave 15 独立对抗复审 `SOUND`、`drain/verify.ps1`、**扩充 `verify_cooperative_aot.ps1`（`Interior` + `SimdCoopInt` 31 方法/3,096 步 + `SimdCoopFloat` 104 方法/78,643 步 + 恶意 MXCSR `0xdfc0` 保全，全量/增量/退回/压力 GC 与 `.NET 10.0.14` 参照 100% 一致）**、`sdk/verify_consumer`、`verify_deferred.ps1` 96/96 [16×3 D+R]、`verify_cwt_lifetime.ps1` 22/22、`kernel.finalizer_unified` 16/16、`kernel.tracing_win32_etw` 14/14、`tail` 40/40 `095435b8...`、`TEST-051` 218/219 + `5/5 alternatives`、纯 C11 `ADR-0035` 外部参照 **`22/22`** C1/C2 `.NET 10.0.14` 逐位一致 + **`38/38`** R0–R8 默认零步拒检 + **`38/38`** `ncr_aot.exe` B-1 拒检 `c0a2712f...`、新目录纯 C11 外部 SDK 复跑 **`81/81`** `.NET 10.0.14` 参照匹配 `ef8c0b3e...` + **`44/44`** R0..R8 零步拒检 + 实时 R9 嵌入清单资源 `12/12` 含 `ParamName` `18/18` 与 R8×R9 强根撤销 `140fe942...` + `7/7` R9 C2 `SR` 入口全清 `0x060000DE`（`2/7 PLANNED_OK`、`5/7 -> 0x110005D0`，`51eddd07...`），以及 Wasm32 **12/12** 含 `verify_timer_wasm` `ca293dfb...` + `verify_profile_wasm` `57bf1fb4...` [Wasm32 R9 `NCR_UNSUPPORTED`，0 ADR-0035 泄漏] + `verify_values_wasm` `6d3d2d95...` + `verify_wasm_simd` `69d5c547...` Node+Chrome）实测见 [R5–R9 同源基线（final18）](kernel-r5.md)。

**结论。** Windows x64 的所有者线程可以提交一次性定时请求、推进回调结果、执行预解析的 `i32(i32)` 入口并排空关闭。对同一方法，纯解释和三种混调组合均执行 39 步，外部暂停和内部回收观察到相同的存活对象。Wasm32 另有真实调用的拒绝证据。仅覆盖单一执行所有者，未验证多线程并行执行托管代码、通用 Task 调度或暂停时延上限。

## 1. 哪个构建产生了哪些结果

基础提交 `0368fc229ddc65b356ed3cb96ae0cfa1dd1f6567` 加未提交变更。stage15 和 stage16 分别基于两版 R6 输入。下文沿用实验标识以便区分实物，两个 ZIP 均为未发布的开发包。工作树可能继续演进，复验历史结果应核对外部保存的摘要。

| 批次与证据来源 | 安装隔离及依赖检查 | Debug / Release 安装库 SHA-256 |
| --- | --- | --- |
| 主树隔离 `root-iso1.log`，stage15 版本 | 83 个归档对象、85 个生产翻译单元含工具，另跑 R5 驱动与安装版生成器 | `20696c5a6f0060255fd442036aa72b67797b9c7c5dc92c7a6e79788378e9e4ee` / `1e51ee94170b2906fd3444c63ebb3faebc31d392bd427d5daf3f577a4167c71e` |
| stage15 专项作者构建 `stage15-work.log` | 83 个归档对象、85 个生产翻译单元，配套 SDK 收录 430 个源文件 | `509f8ebdb3aecf2b9320fda97e4d290d2276ac1c94de655557ead690f9b9d01c` / `bdba11339a351140eef1419124e90ef71b0de60002fac6972fd3f574d4da3523` |
| stage16 专项作者构建 `stage16-work.log` | 保留 R6 更新的枚举证明和资源描述符，84 个归档对象、86 个生产翻译单元，SDK 收录 432 个源文件 | `496ce46241b6a0453e04cc654a92171c352edef447d52b9c80074af32ce358ca` / `09e6c6b83005e74f9f322cd78478adb3bec9e46996e2e9463d1934264fa0adc5` |

排除[隔离脚本](../../tests/kernel/verify_install.py)为负控生成的内部头和离线对象源后，主树隔离目录的 253 个文件逐项匹配 stage15 的 `R7-SHA256SUMS.txt`，stage16 隔离目录的 255 个文件匹配各自清单。该比对只涵盖构建输入子集。表中的主树与 stage15 SDK 库摘要不同，不能相互代作同一二进制的验证。两版 SDK 的公开头 SHA-256 均为 `7359b77ad12b22527ef32ad345abe229a8d084052655d1e657d35828f818e7d1`。

三次隔离各自从默认 34 项 CTest 开始，加入外部用户 DLL 和四份框架输入后，Debug、Release 各通过 69 项。移位安装后的外部 C11 程序仅用安装头和库消费，C 入口只有 `ncr_query`。跨配置、传递引入解释器头、准备层读取 VM 静态区、消费者引入私有目录、多出 C 符号、混入离线对象或导出工具依赖均按预期拒绝，恢复后重验。主树另有两配置 `R5 fixture drivers passed` 和安装版生成器检查通过，仍记录动态能力探测被拒。两版专项安装未开 `--r5-dotnet`，没有把主树扩展结果转记到 stage16。

## 2. 安装与专项复验入口

Windows x64 MSVC 开发环境、PowerShell 7、Python 3.11 以上、CMake 3.20 以上、Ninja、.NET SDK 10.0.403 和 win-x64 Microsoft.NETCore.App 10.0.14。使用[受信框架和用户输入](kernel-r3.md)，两次安装的 `Calls.dll` SHA-256 为 `f8e111821fbd452fdf41fd7617db4540e3b5cb05d737755612df4401c6de5e7c`。每个输出目录须为新路径，原生进程报错即停。下例从与目标包匹配的源码根运行，预先将 `$sdk` 和 `$legacy` 分别设置为已验证解包的 R7 和 R6 根目录，均含 Debug、Release。若只复跑主树安装，按 [R2](kernel-r2.md) 准备 Calls.dll，给安装命令追加 `--r5-dotnet $dn`。

```powershell
$work = (New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid()))).FullName
$dn = (Get-Command dotnet.exe).Source
$fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
./tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir "$work/inputs"
$cases = "$work/inputs/original/KernelCases.dll"
$probe = "$work/inputs/Probe.dll"
./tests/kernel/calls/run.ps1 -Prefix "$sdk/Debug" -Configuration Debug -Dotnet $dn -Cases $cases -Probe $probe -OutDir "$work/calls"
python -B tests/kernel/verify_install.py --toolchain msvc --cases $cases --probe $probe --calls "$work/calls/Calls.dll" --framework-dir $fx --aot-tool --out "$work/install"
if ($LASTEXITCODE) { throw 'R7 installation failed' }
foreach ($cfg in 'Debug','Release') {
    $prefix = "$sdk/$cfg"
    ./tests/kernel/drain/verify.ps1 -Prefix $prefix -LegacyPrefix "$legacy/$cfg" -Configuration $cfg -Dotnet $dn -Cases $cases -OutDir "$work/drain-$cfg"
    ./tests/kernel/thread_static/verify_thread_static.ps1 -Prefix $prefix -SourceRoot "$sdk/sources" -Configuration $cfg -Dotnet $dn -OutDir "$work/tls-$cfg"
    $pair = (New-Item -ItemType Directory -Path "$work/pair-$cfg").FullName
    Copy-Item -LiteralPath "$prefix/bin/ncr_aot.exe","$prefix/lib/novaclr.lib" -Destination $pair
    ./tests/kernel/threading/verify_cooperative_aot.ps1 -BuildDir $pair -SourceDir "$sdk/sources" -Config $cfg -Cases $cases -Framework $fx -OutDir "$work/coop-$cfg"
}
```

以上按分步实测整理，重建树和 SDK 专项各用各自的库。保留安装日志、各配置的 `Testing/Temporary/LastTest.log`、外部宿主日志、TLS 两份输出和协作驱动逐组输出。专项结果属于作者自检，主树为集成者隔离复跑，尚无无先验信息的独立接手结论。

## 3. 内存不足与 Debug 迭代器

早期复现先同步执行 Clamp(14) 得 10，再提交同一方法，令所有者首次 C++ 分配抛出 `bad_alloc`。MSVC 14.52 的 Debug 检查迭代器代理分配 16 字节时进入不可抛出构造，触发 `terminate`，测试处理器退出 77。Release 首次分配 136 字节时能恢复。故障发生在回调执行之前。

修正后，CMake 导出目标向 Debug C++ 消费者传播 `_ITERATOR_DEBUG_LEVEL=0`。直接链接的所有 Debug C++ 对象包括生成代码，都要使用 `/MDd /D_ITERATOR_DEBUG_LEVEL=0`。C11 Debug 使用 `/MDd`，Release 使用 `/MD`。直接链接静态库还需 `bcrypt.lib`。混用不同迭代器配置的 C++ 对象不在契约内。

三批的[计时上下文测试](../../tests/kernel/threading/timer_context_test.cpp)中，逐次注入冷准备分配失败，Debug 恢复 97 次，Release 恢复 93 次，均未发布请求。预热后另有 3 处注册分配逐次回滚再成功。首个计时上下文分配失败后，Statics(14) 同步执行仍为 112、324。分配或释放时重入关闭，内部返回 Busy。覆盖限于被测所有者的 C++ 分配点，不能推断所有操作系统资源耗尽路径。

## 4. 暂停、根和增量回收

- [准入与暂停](../../tests/kernel/threading/gate_test.cpp)覆盖阻塞方持有唯一根、未到齐超时、旧代次迟到和恢复授权。超时不调用扫描器。[协作驱动](../../tests/kernel/threading/cooperative_driver_test.cpp)的 Statics 为 112、324，首轮 28 次轮询、28 步。ReadOnly 循环在 350 步耗尽预算。写后故障定位 IL 偏移十进制 13，阻止下一条就绪请求执行。
- [无活动帧和停靠点](../../tests/kernel/threading/cooperative_managed_test.cpp)分别验证线程静态唯一根、Monitor 持有的对象、程序集和类型镜像。普通外线程直接读静态区被拒，持有扫描权时经只读根视图扫描。清除线程静态后可回收。[线程静态对照](../../tests/kernel/thread_static/thread_static_test.cpp)中，独立微软观察器和两配置实测均依次为 121111、151211、−1、37、37、−1。覆盖泛型初始化、保存、回收后读取和清空。额外[初始化异常测试](../../tests/kernel/threading/cooperative_initializer_test.cpp)只在 stage15 双配置单独运行，压力下释放 1 个对象、保留 3 个并复用初始化失败。
- [增量实验](../../tests/kernel/gc/incremental_test.cpp)在同一冻结图上用 1、2、7、64、1000 五档预算核对对象身份，192 个对象中 128 个存活。另有 64 次动态改写、迟到根、写屏障和全量退回。[暂停联验](../../tests/kernel/gc/incremental_gate_test.cpp)做 32 轮阻塞根、超时、旧代次与已扫槽改写。访问测试覆盖反向边、别名、重叠搬移和跨批次值。没有据此启用公开并发移动回收。

stage16 的 Interior(37) 保留数组内部引用、子对象和生产者根。外部收集线程在已发布精确图的停靠点扫描，恢复后 VM 自身再收集。两次均见 2 个根、3 个对象。返回后剩生产者根对应的 1 个对象，解除租用后归零。Unwind(Int32.MaxValue) 在压力回收下返回 51。

| 路径 | 编译 / 解释方法数 | 原 IL 步数 | 增量片数 / 屏障数 | 强制退回次数 |
| --- | --- | --- | --- | --- |
| 纯解释 CTest | 0 / 6 | 39 | 11 / 1 | 1 |
| 仅入口编译 | 1 / 5 | 39 | 11 / 1 | 1 |
| 仅子项编译 | 5 / 1 | 39 | 11 / 1 | 1 |
| 全编译 | 6 / 0 | 39 | 11 / 1 | 1 |

每行分全量、增量、强制退回三次运行。全量和退回组的增量片数与屏障数均为 0。后面三行来自[同配置生成器和安装库](../../tests/kernel/threading/verify_cooperative_aot.ps1)，包号 7011，6 个计划方法、1295 个证明字。数字描述本夹具的执行路径，不能据此推导吞吐量或暂停上界。

## 5. 定时、取消与关闭

[Windows 一次性计时器](../../tests/kernel/threading/timer_vm_test.cpp)的 Wrap(Int32.MaxValue) 返回 Int32.MinValue，4 次轮询。Clamp(11) 返回 10，8 次轮询。取消和生产者故障均为 0 次轮询。[回调桥](../../tests/kernel/threading/callback_gate_test.cpp)和[原生生产者](../../tests/kernel/threading/timer_producer_test.cpp)分别覆盖排队、桥内暂停、撤销、清理延迟和唯一根。原生生产者确认停止与桥内在途访问归零两个条件都满足后才允许释放一次。仅收到了排队完成通知不足以释放。

[公开 C11 宿主](../../tests/kernel/drain/drain.c)在成功启动后拒绝普通同步关闭。所有者用 `request_close` 并继续 `advance`，新请求被拒。报告缓冲为空或比 32 字节少 1 字节时，输出保持原值，关闭不能提交。给足容量后只交付一次 CLOSED，再推进旧上下文返回过期句柄。错线程、旧请求号和跨代方法另有拒绝断言。只读方法耗尽 1,000,000 步后可继续，写后耗尽相同预算则禁止新业务，最终报告一次性带回失败。

stage16 中，同一个旧 C11 对象重链 R6 和 R7 均通过前缀调用。新对象重链旧库在读取扩展表尾前拒绝。[取消竞争](../../tests/kernel/drain/verify.ps1)每配置 32 次，Debug 取消 24 次、完成 8 次，Release 取消 23 次、完成 9 次。只要求每次恰有一种结果，不固定比例。两组均见 Interior=17、退役两个上下文。另一次专项把用户映像封闭改为 `seal_static(7011)`，分别链接三种实际生成物，其余 C11 断言保持不变，两配置六组均通过。这项改动属于单独实验，常规脚本未自动包含该变体。

复验额外重链时，保留第 2 节两种配置的独立输出。每次在 `$work/drain-$cfg` 复制 drain.c 为 linked.c，只把加载 System.Collections.dll 之后第一处 `CHECK(sync->seal(c.context) == NCR_OK);` 改为 `CHECK(api->base.seal_static(c.context, 7011) == NCR_OK);`，保留 Fault.dll 的普通封闭。按 [C11 消费脚本](../../tests/kernel/drain/verify.ps1)同配置选项编译一次 linked.obj。分别与 `$work/coop-$cfg` 下的 root.obj、callees.obj、all.obj 及当前目录的 current/novaclr.lib、系统 bcrypt.lib 链接。每个程序以 `current` 为唯一参数运行，检查退出 0、取消与完成合计 32、故障报告恰好一次。禁止混入另一配置的生成物。

## 6. Wasm32 单列拒绝证据

独立早期 R7 源快照以 Emscripten 3.1.56、工具包 10.0.16 编译 Release 后移位安装。公开头摘要与第 1 节一致。该结果不归入两个 Windows ZIP，也没有在 stage16 整树重做。Node 26.15.1 下普通输入为 0、4、10、0、5、6、−2147483648，Statics 为 112、324、112，线性内存由 16,908,288 增至 20,316,160 字节，3 个外目标框架输入被拒。

[定时器消费者](../../tests/kernel/threading/timer_unsupported.c)在 Node、Chrome 和 Edge 均输出 `R7 TIMER UNSUPPORTED OK`。四个入口 start_timer、cancel_timer、request_close、advance 均返回 NCR_UNSUPPORTED，输出不改。启动失败记录 0 步、0 效果，可继续执行 Clamp(11) 得 10 并用同步 close 关闭。此项证明目标拒绝语义，浏览器定时执行仍未实现。移位安装库 libnovaclr.a 的 SHA-256 为 `e8c8ea21542f8f08fedcea0eed4473b49d8e1e11f24f327855efc0f98b400bca`，timer.wasm 为 `deca9e78cbb513c2acdd313806fc0843a6c14e0c99536aec7d7a186b5e13cded`。

使用第 2 节的输入和工作目录，另设 `$packs` 为 Emscripten 工具包所在的 dotnet/packs，`$chrome`、`$edge` 为两个浏览器的可执行文件。以下为[基础目标](../../tests/kernel/targets/verify_wasm.py)和[拒绝驱动](../../tests/kernel/threading/verify_timer_wasm.py)的复验入口。换源后需另记结果。

```powershell
python -B tests/kernel/targets/verify_wasm.py --dotnet $dn --packs $packs --cases $cases --probe $probe --negative-fx $fx --out "$work/wasm"
if ($LASTEXITCODE) { throw 'Wasm build failed' }
python -B tests/kernel/threading/verify_timer_wasm.py --prefix "$work/wasm/relocated" --packs $packs --cases $cases --browser $chrome --browser $edge --out "$work/timer"
if ($LASTEXITCODE) { throw 'Wasm timer check failed' }
```

## 7. 包核对与可复现范围

| 本地开发包 | 文件数 | ZIP SHA-256 | R7-SHA256SUMS.txt 的 SHA-256 |
| --- | --- | --- | --- |
| stage15 | 453 | `095a368d6f67844c0b07fb0545be38f9f099ba4c43f0bd4fcd2199d789d387dd` | `faaa6545f3edc29a2888a68324f77c97e891af858e8c09506d148652fa7015fa` |
| stage16 | 455 | `22897809d0c31e3e83ad45928212f0aa8302bc4563bca09fe1bcd4ad13aec149` | `0da15a66e6416408383577dc946a1aea9a5ae07139f9a26430691367d7d12297` |

两包各通过 [16 项包装测试](../../tests/kernel/release/test_pack.py)，包括缺件、混装、摘要不符、Debug 契约及禁止覆盖。包内清单用于一致性检查，验包需独立持有 ZIP 摘要。[验证并提取](../../tests/kernel/release/pack.py)时把 `$zip` 指向对应实物，`$pin` 取上表 ZIP 列，`$sdk` 是尚不存在的目录。该步骤在第 2 节消费 SDK 前执行。

```powershell
python -B tests/kernel/release/pack.py --stage R7 --aot-tool --verify $zip --sha256 $pin --extract $sdk
if ($LASTEXITCODE) { throw 'R7 archive mismatch' }
python -B tests/kernel/release/test_pack.py --stage R7 --zip $zip --sha256 $pin
if ($LASTEXITCODE) { throw 'R7 package checks failed' }
```

实物未随仓库分发，不能用新打包得到的摘要替代历史摘要。没有历史实物时可用同版源树和已备好的三份用户输入重做隔离构建，以两个新安装前缀运行专项，另存摘要并标为新构建。不要据此宣称二进制逐字可重现、跨平台行为一致或 R8 发布验收完成。
