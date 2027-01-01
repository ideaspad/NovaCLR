# R6 静态链接与跨帧混调历史复验

2026-12-30（UTC+8） · [REQ-072](../product/PRD.md) · [TASK-072](../tasks/TASKS.md) · [TEST-072](../development/acceptance.md) · [R6.1、R6.2](../tasks/055-single-kernel.md) · [K11 和跨帧见证](../development/kernel-validation.md)

**最新同源复验索引。** 本页保留历史 `r16` 快照记录；当前工作树 `final18`（基于已推送提交 `4ff169e`，`415/415` 实测源码文件一致、`116` 生产单元 / `114` Win-x64 对象仅 `ncr_query`、`272/272` D+R CTest、`ncr_aot.exe` Debug `4a103f3f...` / Release `577c87c5...`）同源双配置 R6（含 R6 子方案 B-1 `ncr_aot.exe` **`4/4` 正例** [含纯软件 SIMD `SimdVector128Sum` `4640075c...` 与 `SimdFloatRoot` `Vector4`/`Matrix4x4` `5ec3ee42...` `NCB1` `protocol=3`/`0u,0u,0u` D==R 逐字节一致] + **`30/30` 负控** [含 R9 清单资源拒检] + **`38/38` `ADR-0035` B-1 硬拒** [含全部 27 项 `0x80000401u..0x8000041bu` 标签四门与 `mixed_manifest.cpp` 拒检]、3/3 Wave 15 独立对抗复审 `SOUND`、`static/verify.ps1` 76 项静态证明变异、`static/shapes` 36/36 `9fcbdd27...`、`static/verify_borrows.ps1` 11/11 NCB1 篡改与负控、`compat` 42/42 Win-x64 R0..R9 + 12/12 实测 Wasm32 `.o` Node 重链 `9d84aab7...`、`cost` `report.json` `61f2467b...` 14 项拒检与跨目标 `matrix.json` `ee6869dd...` 16 项拒检、`TEST-051` `coverage/il` 218/219 [`FE19 no.` 经 `.NET 10.0.14` 语义锁确认] 且 `alternatives 5/5 RETURNED` [`M29Indirect = RETURNED`]、`tail` 40/40 `095435b8...` 及 Wasm32 **12/12** `libnovaclr.a` `8691c84e...` **112 对象**含 `--aot-tool` `24c24190...`、`verify_wasm_simd.py` 13/13 三端逐位、46/46 核心 CTest 与 `NovaCLR-wasm32-Release.zip` `d168bc55...`）实测见 [R5–R9 同源基线（final18）](kernel-r5.md)。

**结论。** Windows x64 的 r16 候选能将指定方法的生成代码静态链接进独立宿主。7 个入口各自打包、链接、运行，全部与 11 行微软参照相符。私有驱动对 17 组托管输入和另 8 组集合输入交换编译与解释方向，实测入口及逐指令轨迹。逐预算截点仅测了标量。没有同时固定 7 个根的证据。

**验证主体。** 运行数据取自 R6 作者自检和同一作者的隔离复跑。归档时另用 r16 的打包器复验原始 ZIP，比对安装前缀与解包后的库和工具散列，逐行核对两种配置的静态入口、混调和集合日志。归档过程未重跑宿主。此记录不授予独立接手、正式发布或当前工作树通过的结论。

## 1. 固定候选与修订边界

r16 以 R5/s16 为底图，增量清单 51 项，源清单 398 项，运行库 78 个编译单元，另有 2 个离线工具单元。Windows x64 使用 MSVC、Ninja 和匹配配置的 `CMAKE_BUILD_TYPE`，开启 `NOVACLR_BUILD_AOT_TOOL=ON`，关闭 `BUILD_TESTING`。压缩包共 421 项，含 `sources`、`Debug`、`Release`。微软框架需另备。

| 实物 | SHA-256 |
| --- | --- |
| `NovaCLR-16-R6-win-x64-msvc.zip` | `deedee8b363475f80962daa6ad8c3b3b57f366be642ffe92518e7293684f0c6f` |
| 外部源清单 `r16.sha256` 文件自身 | `d1e373ead47d02bdebc9bec89250bd8bd131bdd20d9041f411db8451fb314cc2` |
| `Debug/lib/novaclr.lib` | `60330669a0a978fb12988d652c51a5be7baeb9d71221b3c307652646ee82ce6c` |
| `Debug/bin/ncr_aot.exe` | `48b2767fa23b9f528741f32f78462346a2e258e851bda60e5a9df45ea39d6a86` |
| `Release/lib/novaclr.lib` | `ccf93d9f13a6f8a79cbe07ed5ef18bfabdd2bf462c16faeee8774b32046b8f61` |
| `Release/bin/ncr_aot.exe` | `fcb35ebfb9a45f4bce765501462cedf2e9a465a5dd845bd07aeec8dc8bfdbf89` |

作者的封包测试另含 11 项反证。`r7-compat16.log` 记录 R7/stage16 打包器读取同一 ZIP，文件数和摘要相同。该交叉核验只覆盖包格式。

| 旧修订与证据 | 已观察到的边界 |
| --- | --- |
| R5/s2 → stage，`full.log`、`recheck-*-link.log` | 同字节源树 c4 默认 24/24，Debug、Release 各 53/53。每配置 13 个静态宿主，4 代客户端对 5 代库重链 20 组。`-Dispatch` 当时因线程静态字段拒绝 |
| R5/s12 → r12、r12b，`replay12.log`、`check12b-*.log` | 默认 25/25，两配置各 55/55。旧 `static/retry.cpp` 将新增只读索引的六字记录按五字读取，静态测试中止。r12b 仅修夹具，沿用原库重跑缺失步骤，两配置各 14 个宿主与混调通过。`dispatch12.log` 仍在 `0x060039E8` 的 IL 0 拒绝需终结服务的对象 |
| R5/s15 → r15，`full15.log`、`collect15-*` | 两配置各 56/56。框架 11 行两种顺序均通过，扩展集合仅 4/8，Empty、One 两输入及 ListFault 在上述位置拒绝 |
| R5/s16 → r16 | 下文列出本次专项。未运行此修订的 CTest，不沿用 r15 的 56/56 |

## 2. 复验入口与制品边界

使用 VS x64 Developer PowerShell 7、Python、.NET SDK 10.0.403、Microsoft.NETCore.App 与引用包 10.0.14。按 [R3 输入步骤](kernel-r3.md)取得 `KernelCases.dll`，其 SHA-256 为 `8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3`。以下以受信的 r16 源树为当前目录，ZIP 和该 DLL 放到当前目录。先校验再解包，不从待验包启动校验器。

```powershell
$zip = 'NovaCLR-16-R6-win-x64-msvc.zip'
$digest = 'deedee8b363475f80962daa6ad8c3b3b57f366be642ffe92518e7293684f0c6f'
$work = Join-Path $env:TEMP ('r6-' + [guid]::NewGuid())
$pkg = Join-Path $work 'sdk'
New-Item -ItemType Directory $work | Out-Null
python -B tests/kernel/release/pack.py --stage R6 --aot-tool --verify $zip --sha256 $digest --extract $pkg
if ($LASTEXITCODE) { throw 'R6 verification failed' }
$src = "$pkg/sources"
$t = "$src/tests/kernel"
$cases = (Resolve-Path ./KernelCases.dll).Path
foreach ($cfg in 'Debug','Release') {
    $p = "$pkg/$cfg"
    $o = "$work/$cfg"
    $args6 = @{ Cases = $cases
                Dotnet = (Get-Command dotnet.exe).Source
                Configuration = $cfg }
    & "$t/framework/run.ps1" @args6 -Prefix $p -Stage R5 -OutDir "$o-framework"
    & "$t/collections/run.ps1" @args6 -Prefix $p -SourceRoot $src -OutDir "$o-collections"
    & "$t/static/verify.ps1" @args6 -Prefix $p -OutDir "$o-static"
    & "$t/mixed/verify.ps1" @args6 -Library "$p/lib/novaclr.lib" -OutDir "$o-mixed" -Fill -Dispatch
}
```

这是按包内脚本整理的重放顺序。原记录分段使用 `pkg-r16-Debug`、`pkg-r16-Release` 两个直接安装前缀，七根专项使用解包前缀。外部组合入口 `run-package.ps1` 和两份补充脚本 `verify_static_11.ps1`、`verify_k10.ps1` 均未打进 ZIP。下文给出重建专项所需的差别。`fw16-{Debug,Release}.log` 中正序、逆序分别匹配 11 行，`collect16-{Debug,Release}/results.csv` 各 8 行通过首次、复用、重建，核对接口分派、装箱、清理及 Dispose。两组均走普通入口。

## 3. 安装版 CLI 与 C11 宿主

安装头为 `include/novaclr/api.h`。生成文件依赖 `share/novaclr/aot` 下的 `static_package.h`、`mixed.h` 私有头。下例在上节的框架输出目录为一个根生成 C++，不启动托管代码。

```powershell
$p = "$pkg/Release"
Push-Location "$work/Release-framework"
try {
    $fx = 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll'
    & "$p/bin/ncr_aot.exe" Interior.cpp 77 managed all Nova.Tests.KernelCases Interior 'i32(i32)' KernelCases.dll --framework @fx
    if ($LASTEXITCODE) { throw 'Generation failed' }
} finally {
    Pop-Location
}
```

`ev-r16-{Debug,Release}-static` 各 14 个 EXE。`static/verify.ps1` 对 `Sample.Calls.Pending` 的 `scalar root`、`scalar callees`、`scalar all` 和 `Interior` 的 `managed root` 各做一次原样直连、一次带入口计数的链接。另有缺包、坏末符号、末映像截短、错协议、同目录重试和跨入口委托共 6 个宿主。

- 显式请求缺包或错号 78 返回 `NCR_UNSUPPORTED`，末符号入口为空返回 `NCR_RESOLUTION_FAILED`，坏映像返回 `NCR_BAD_IMAGE`。失败定位到 `NCR_STAGE_SEAL`，步数与效果均为零，解析仍返回 `NCR_WRONG_STATE` 且未改写输出句柄。
- `static/retry.cpp` 在同一目录依次注入错误，含最后一个方法的受检 IL 只改变一个字的制品。首次成功固定前无生成入口，修正后入口序列为 `0,1,3,2,4,0,1,2,4`，初始化审计值保持 1，两次业务调用累计写入 2 次。
- `Cross.Invoke(7)` 首次返回 1007，`Save(42)` 引入包外委托目标。再次调用在固定路径的准备阶段返回 `NCR_UNSUPPORTED`，零步、零效果，结果仍是哨兵 `INT32_MIN`。普通目录重新准备后返回 49。
- 私有混调还检查错目标、末个证明字、重复或缺失符号、错误令牌、内部根图和线程静态存储类别。拒绝时检查静态状态占用不变。预链接的 C++ 实现属于受信输入，描述信息一致无法证明函数体行为。

### 七次单根链接

`static11-{Debug,Release}.log` 每种配置各有下列 7 个 EXE。`verify_static_11.ps1` 在 `framework/framework.c` 的查询和大小检查使用 `NCR_ApiR6`，把普通封存调用替换为 `((const NCR_ApiR6 *)base)->seal_static(context, 77)`。逐根替换上例输出名与方法名，复制生成文件为 `generated.cpp`，用 `static/observe.cpp` 包装首个符号，仅在 `resume == 0` 时计数。C11 宿主和 C++17 观察器使用同一配置的 CRT，链接 `novaclr.lib` 与 `bcrypt.lib`，用 `R5 forward ReferenceRuntime.dll` 运行。剔除计数行后全文比对 `expected.csv`。

| 唯一固定根 | 计划方法数 | 证明字数 | 观察到的首符号进入次数 |
| --- | ---: | ---: | ---: |
| Clamp | 1 | 351 | 3 |
| Dispatch | 16 | 7181 | 1 |
| Fill | 7 | 8568 | 1 |
| Interior | 6 | 1295 | 2 |
| Statics | 3 | 674 | 2 |
| Unwind | 2 | 990 | 2 |
| Wrap | 1 | 291 | 1 |

每个 EXE 顺次执行原 11 行及框架宿主额外的 `Interior(INT32_MIN)`。后者解释了 Interior 的第 2 次进入。同一 EXE 中其余外部根走普通调用。`all` 的范围是当前根的闭包。

## 4. K11 混调、计费和跨帧见证

`ev-r16-{Debug,Release}-mixed.log` 每配置 16 行标量比较和 68 行托管观测。`mixed/consumer.cpp` 先以预算 512 建立解释基准，再对每种适用的编译选择从预算 1 递增到基准总步数。提前耗尽时核对 `LimitExceeded`、方法令牌、IL 位置和消耗步数，恰好足够时须完成。还逐项比较方法、PC、IL 轨迹、剩余预算、结果、初始化与静态写标记、故障状态、峰值帧与槽数、总进入次数。

| 标量 | 结果 | 最后一个预算截点 | 对照解释的编译选择 |
| --- | ---: | ---: | --- |
| Twice | 15 | 12 | 全选、仅根、仅被调 |
| Sum | 45 | 85 | 全选。递归只占一个符号 |
| Remote | 22 | 11 | 全选、仅根、仅被调 |
| Initialized | 142 | 23 | 全选、仅根、仅被调 |
| Pending | 22 | 18 | 全选、仅根、仅被调 |
| Isolated | 13 | 26 | 全选、仅根、仅被调 |

另在四种模式下令第 4 次轮询拒绝，已执行 3 步、剩余 509，失败位置与当前 IL 一致。各托管输入采用预算 4096，核对 `executed == trace.count`、`remaining + trace.count == 4096` 及逐项方法、PC、IL 一致，并启用压力收集。以下进入次数顺序为全解释、仅根编译、仅被调编译、全编译。恢复同一帧不增加方法进入次数。跨调用、收集和异常仍由统一 VM 驱动。

| 托管输入 | 返回值 | 步数 | 生成代码进入次数 | 观察 |
| --- | --- | --- | --- | --- |
| Interior(37 / -9) | 37 / -9 | 各 39 | 0/1/5/6 | 各显式收集 1 次，唯一内部根保留 2 个对象，压力收集 18 次 |
| RoundTrip(30) | 37 | 47 | 0/1/7/8 | 引用返回，显式收集 2 次、压力收集 14 次 |
| Unwind(1 / INT32_MAX) | 13 / 51 | 23 / 34 | 0/1/1/2 | 均清理 1 次，溢出时另有筛选与处理器各 1 次 |
| Search(1 / 0 / INT32_MAX) | 1234 / 1235 / 1235 | 66 / 66 / 60 | 0/1/4/5 | 各 1 次显式收集、筛选、清理与处理器，末次显式收集记录 1 个根 |
| Fill(37) | 38 | 147 | 0/1/6/7 | 压力收集 80 次 |
| Dispatch(37) | 38 | 221 | 0/1/17/18 | 清理 1 次、压力收集 147 次 |

其余 7 组按输入、结果、步数记录为 `Delegate(30)=37/26`、`Indirect(30)=37/10`、`Virtual(30)=53/42`、`Virtual(-1)=-14/38`、`AfterGc(30)=30/33`、`Step(2)=121111/36`、`Save(37)=37/34`。

## 5. K10 集合增量与拒绝边界

`k10mixed16-{Debug,Release}.log` 各 8/8。`verify_k10.ps1` 按集合输出的 `microsoft.stdout` 对方法分组，校验混调目录的框架与 KernelCases 身份。Dispatch 选 `KernelCases.dll` 的 `Nova.Tests.KernelCases`，其余选 `CollectionCases.dll` 的 `CollectionCases.Workload`。各用安装版 CLI 的 `77 managed all` 和 `managed_generate.exe` 对同一输入分别生成。执行时链接的是后者输出与 `managed_consumer.obj`、`mixed_calls.obj`、`mixed_manifest.obj`、`managed_ir.obj`、对应库和 `bcrypt.lib`。CLI 在这一组提供生成准入证据，执行证据来自私有混调消费者。

| 输入 | 结果 | 每模式步数 | 清理 / 处理器次数 |
| --- | --- | --- | --- |
| Dispatch(7 / -3) | 8 / -2 | 各 221 | 1 / 0 |
| Empty(7) | 7 | 80 | 1 / 0 |
| One(7 / -3) | 8 / -2 | 各 260 | 1 / 0 |
| Alternate(7) | 20809 | 249 | 2 / 0 |
| ListFault(INT32_MAX) | 41 | 235 | 1 / 1 |
| CursorFault(INT32_MAX) | 41 | 104 | 1 / 1 |

`controls16-Release` 另用 R5/s16b 夹具和已解包的 r16 Release 库重测原 8 行。新增 MixedWrite、Repeated 在同一类型表中均于 `0x060039E8` 的 IL 0 拒绝。安装版 CLI 两次均退出 1，未写出 C++ 文件。两项说明失去枚举证明时仍会阻断。s16b 夹具未装入 r16，未取得这两项 Debug 证据。

## 6. 独立 Wasm32 增量

`run-wasm.ps1` 串联 `wasm_overlay.py`、Windows Release 主机工具构建和增量树的 `tests/kernel/targets/verify_wasm.py`。历史底图依次为 stage、R7/alpha1、r12、R7/stage、R7/stage16。最后一次为 R7/stage16 叠加 `w7r16overlayb`，源清单 433 项。首次 Clang 将未穷举的 ResourceScale、ResourceAdd 警告视作错误，修订 b 显式把两项导向原有 Unsupported 路径。此改动没有实现资源窗口运算。

`w7r16b.log` 与 `w7r16b-last.txt` 指向的汇总记录使用 .NET 10.0.405 Wasm 工具包，目标编号 2、32 位指针、64 位槽。重建对应增量后给验证脚本传入 `--aot-tool`、`--dotnet`、`--packs`、`--cases`、`--probe`、`--negative-fx`、两次 `--browser` 和全新 `--out`。在 Node 26.15.1、Chrome 159、Edge 159 实际执行的标量 Statics 均返回 112、324、112，生成根进入 3 次、恢复 9 次，被调解释执行。线性内存从 16973824 增至 20381696 字节。另验证错目标、缺目标尾、错误架构、缺链接符号和 3 份外来框架输入被拒绝。

r16 Windows 压缩包没有交付 R7 或该 Wasm32 增量。此处仅覆盖标量根编译和被调解释，不外推到托管根、异常、四向混调或其他平台。后续接手仍需单列托管逐预算截点、普通代码驱逐后固定入口与静态值保持、各目标独立复验，按 [TEST-072](../development/acceptance.md)逐项判定。
