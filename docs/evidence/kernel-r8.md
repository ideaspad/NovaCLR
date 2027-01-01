# R8 Windows x64 开发包与执行差分

**最新同源复验索引。** 本页保留历史 `preview-01`/`preview-02` 快照记录（当时 TEST-050 为 `944/1,436`）；当前工作树 `final18`（基于已推送提交 `4ff169e` `final17b`，`final18/源文件 tree` **415/415** 实测源码文件一致、`#1378` 非 `docs/` 冻结基线 `6,741` 文件 `aa30a09b...`、`api.h` `af03ea36...`、`novaclr.lib` Debug `7bfc2a09...` / Release `1d4fb218...`，**116 生产单元 / 114 Win-x64 对象仅 `ncr_query`**，**3/3** Wave 15 独立对抗复审 `SOUND`、`18/18` 发现闭合）同源双配置 R8/R9（**136/136** CTest D+R = **272/272**；**双口径实测 D == R、0 `DIFFER`、0 回退**：`TEST-050` 默认 `1,042/1,436` + `84/84` [零蔓延 == `final17b`] vs Win-x64 `--profile r9-c2` `five` **`1,268/1,436`（`+226`，C# 14 `640/808 = 79.2%`）** / `trio` **`1,238/1,436`（`+196`）**，`surface` 默认两批 `3,454/5,322` / 三批含 `--core` **`4,879/8,170 MATCH`（零蔓延 == `final17b`）** vs `--profile r9-c2` 两批 `3,830/5,322` / 三批 **`5,455/8,170 MATCH`（`+576`，`66.8%`） / `2,056` `behavior.MATCH`（`+217`） / `1,954` `direct_all_match`（`+216`）**；**Wasm32 12/12 全矩阵 PASS** [`verify_wasm_simd.py` 三端逐位 `13/13` `69d5c547...`、**`112/112` Wasm32 单元/对象仅 `ncr_query`**、`libnovaclr.a` `8691c84e...`、`46/46` Wasm32 核心 CTest、`verify_profile_wasm` `57bf1fb4...` 0 ADR-0035 泄漏、`verify_target_layout.py` D+R、`relink.py` `42/42` Win-x64 + `12/12` Wasm32 `.o`]；跨目标 `matrix.py` `84` 进程 `ee6869dd...` + `cost` `unittest` **4/4 OK**；双目标 `release_sdk` Win-x64 `497ac9e7...` + `PrivateSymbols.zip` `e6cd85dc...` + Wasm32 `d168bc55...` [112/112 动态单元] `test_release_sdk` `10/10`、`#1381` CJK 宽字符 `symbolize.py` `06556576...`；`#1381` 刷新 `pack.py` R8 **946 源 / 969 项** `22bf08da...` + R9 **993 源 / 1,016 项** `8e051c28...` [含 `ADR-0035` + `DESIGN-037`，`test_pack` **26/26**] + **独立解包 R9 ZIP 零仓库依赖回放 PASS** [`collect.py` `e2722359...` == `gaps.PIN`]；**`#1381` 单次合并 `product.py --stage R9 --symbols --inventory --prior R8 --rollback-tool --performance`** `67ee2775...` 诚实退出 3 / `release=False` / 11 项未闭合 [同时满足 `049.members == PARTIAL` + `053.{performance,symbols,rollback} == PARTIAL`，`test_product` **12/12**、`release` `unittest` **28/28 OK**]，以及新目录纯 C11 复跑 **`81/81`** + `44/44` `ef8c0b3e...` 与 `ADR-0035` 外部参照 **`22/22`** + `38/38` + `38/38` AOT B-1 `c0a2712f...`）实测见 [R5–R9 同源基线（final18）](kernel-r5.md)。

## 1. 适用范围

2026-12-30 的两次本地开发构建。Windows x64、MSVC 19.52.37032、Ninja、CMake、Python 3.11.9、PowerShell 7、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。以 [ADR-0026](../adr/0026-release-evidence.md)、[宿主值](../contracts/host-values.md) 和[目标判据](../design/032-target-execution.md)区分真实执行、预期拒绝和缺证。这里的 R8 表示调用表修订与本地开发阶段。**未通过完整兼容验收，未签发，未发布。** 以下均属作者复验和独立目录重建，未声称由无历史背景的接手人完成产品验收。

同一修订内只比较冻结的安装库和真实实现包。下表 ZIP 位于生成者本地的 `out`，不进入源码版本控制。历史包内 `sources` 固定当时的构建输入。另需本仓库对应测试、外部工具链和微软原件。后续代码重建需重新采集结果。不要用新包的成员表验证旧快照，也不要期望本机路径和编译时间改变后库摘要保持相同。

| 本地 ZIP | SHA-256 | 总项 / 源文件 | 每配置生产单元 |
| --- | --- | --- | --- |
| NovaCLR-R8-preview-01-win-x64-msvc.zip | `2225c0382be23b054346b6225047c478b99e7e5eac7e82ee635f1c433294df36` | 587 / 564 | 91 |
| NovaCLR-R8-preview-02-win-x64-msvc.zip | `d3844ba612db6cb658c387c26bdd5d7cff1fe8f3cf927a606c0ff730ba798333` | 605 / 582 | 92 |

| 安装输入 | preview-01 SHA-256 | preview-02 SHA-256 |
| --- | --- | --- |
| Debug novaclr.lib | `69a59cd41e0fc42bd77a4603010afeff57f7d1aa014dac2516126b103bf22fc3` | `90e2ef67015007c01963e0de01938e6b5aec3b17bac35eec1a7993a547c55b9f` |
| Release novaclr.lib | `d47d3ceeb9b32697c518890fc4fced129ed1261711f56d4dc4dfd2b79a2ffc1e` | `468e47fd4fa1537495124ad74f0e4a06ec5cd2a13adb6b1561d7013e3611959e` |

两版的 api.h 均为 `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81`。两版各执行 Debug 和 Release CTest 84/84，均通过 17 项制品检查。唯一公开 C 符号为 `ncr_query`。将 SDK 搬到独立路径，以安装头和库链接客户端。preview-01 的部分私有 C++ 手工测试未统一 MSVC Debug 迭代器配置。preview-02 显式对齐 `/MDd /D_ITERATOR_DEBUG_LEVEL=0`，普通 C11 宿主仍按 `/MDd` 链接。生产单元数排除离线工具和测试。

## 2. 从源码或本地包复验

在 [x64 开发环境](../development/DEVELOPMENT.md)的 PowerShell 7 仓库根目录执行。先用 [默认构建与跨程序集输入的生成步骤](../tasks/077-r5-closure.md)获得 Calls.dll，摘要必须为 `f8e111821fbd452fdf41fd7617db4540e3b5cb05d737755612df4401c6de5e7c`。把其绝对路径赋给 `$calls`。外部实现包与参照只用于生成测试输入和独立比较，严禁把微软 VM 链入候选。

```powershell
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
$dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
$fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
$work = Join-Path $env:TEMP ("nova-r8-" + [guid]::NewGuid())
if ((Get-FileHash -LiteralPath $calls).Hash -ne 'f8e111821fbd452fdf41fd7617db4540e3b5cb05d737755612df4401c6de5e7c') { throw 'Calls.dll' }
./tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir "$work/ref"
$cases = "$work/ref/original/KernelCases.dll"
$probe = "$work/ref/Probe.dll"
python -B tests/kernel/verify_install.py --toolchain msvc --cases $cases --probe $probe --calls $calls --aot-tool --framework-dir $fx --r5-dotnet $dn --out "$work/install"
if ($LASTEXITCODE) { throw 'isolated install' }
```

复跑历史版本时，先用独立可信的本页摘要核对 ZIP。下例只用于自有受信归档，先验外层摘要，再载入该版检查器核对两份清单、安装头与文件集合。在解开的 `sources` 目录运行上面的安装检查，使用相同外部输入与新的输出目录。没有本地包时可从当前源码重建，按[打包说明](../../tests/kernel/release/pack.py)重采清单和摘要，保留新身份。

```powershell
$zip = "$repo/out/NovaCLR-R8-preview-02-win-x64-msvc.zip"
$pin = 'd3844ba612db6cb658c387c26bdd5d7cff1fe8f3cf927a606c0ff730ba798333'
if ((Get-FileHash -LiteralPath $zip).Hash -ne $pin) { throw 'wrong package' }
$prefix = "$work/unpacked"
Expand-Archive -LiteralPath $zip -DestinationPath $prefix
Push-Location "$prefix/sources"
try {
    python -B tests/kernel/release/pack.py --stage R8 --aot-tool --verify $zip --sha256 $pin
    if ($LASTEXITCODE) { throw 'package manifests' }
    python -B tests/kernel/release/test_pack.py --stage R8 --zip $zip --sha256 $pin
    if ($LASTEXITCODE) { throw 'package controls' }
} finally { Pop-Location }
```

preview-01 与 preview-02 各自从解包源码完成 Debug 和 Release 安装复验。除正常消费外，每版的 11 次预期拒绝覆盖缺失扩展、双向配置错配、准备层越界、传递私有头、消费者读取或搜寻私有头、额外 C 符号、离线对象混入归档、离线目标与传递工具库污染。撤销试验改动后复跑正常消费。每次使用独立目录，保留首次失败。

## 3. 公开行为和原版路径

```powershell
./tests/kernel/host_values/reference.ps1 -Dotnet $dn -OutDir "$work/value-ref"
foreach ($cfg in 'Debug','Release') {
    $a = @{Prefix="$prefix/$cfg"; Configuration=$cfg}
    ./tests/kernel/host_values/run.ps1 @a -Framework $fx -Reference "$work/value-ref" -OutDir "$work/value-$cfg"
    ./tests/kernel/framework/run.ps1 @a -Stage R5 -Cases $cases -Dotnet $dn -OutDir "$work/base-$cfg"
    ./tests/kernel/collections/run.ps1 @a -SourceRoot $repo -Dotnet $dn -Cases $cases -OutDir "$work/list-$cfg"
    ./docs/examples/kernel/values.ps1 @a -Dotnet $dn -OutDir "$work/example-$cfg"
}
```

两版分别核对原始 11 行正序与逆序、集合专项和 14 条多值记录。以下为 preview-02 安装消费者的两配置结果。一条为宿主导入标记，其余为托管方法行为，不能把标记当成独立执行样例。

| 观察项 | 两配置一致的值 |
| --- | --- |
| Map | `06000001` |
| Read / Same / Update / After / Empty | 37 / 1 / 42 / 42 / −1 |
| Apply / Twice | 45 / 119，核对授权与真实回调次数 |
| Long | 5124095576030413 |
| Single / Double / Mix | `80000000` / `7FF80000000000C5` / `4046A00000000000`，按位比较 |
| Inspect / Recovered | 1 / 97，核对异常句柄及后续调用 |

另用[外置 C11 示例](../examples/kernel/values.md)在 preview-02 两配置运行，均得到 `same=1 value=42 mix=4294967337.75`。先撤销原句柄，再经别名跨 GC 读取。撤销最后一份后读取返回过期，输出逐字保持。示例在本仓库，未收入前两版归档。普通 seal 的记录不外推到静态值包。

## 4. 当前版本的完整分母

以下命令在仓库根使用 preview-02 头与库。测试工具与业务 DLL 另保留摘要。私有 C++ 测量必须指向同版 `src`。每轮执行前确认 [C# 清单](../../tests/kernel/coverage/csharp/README.txt) 与 [IL 编码规则](../../tests/kernel/coverage/il/README.txt) 没有改变。语言工具遇合法必过项拒绝时进程返回 1，读取完整结果确认原因。测试输入生成、重放异常或结果文件缺失时停止并定位原因。

```powershell
$cs = 'tests/kernel/coverage/csharp'
python -B "$cs/reference.py" "$work/ms" --repo .
if ($LASTEXITCODE) { throw 'reference' }
python -B "$cs/test_matrix.py" "$work/ms"
if ($LASTEXITCODE) { throw 'denominator' }
foreach ($item in 'observe','observe_manifest') {
    $dest = "$work/$item"
    python -B "$cs/$item.py" "$work/ms" $dest --debug "$prefix/Debug" --release "$prefix/Release" --framework
    if ($LASTEXITCODE -notin 0,1 -or !(Test-Path "$dest/summary.json")) { throw 'incomplete observation' }
    Get-Content "$dest/summary.json"
}
$il = 'tests/kernel/coverage/il'
foreach ($cfg in 'Debug','Release') {
    $extra = @()
    if ($cfg -eq 'Debug') { $extra += '--debug' }
    $dir = "$work/il-$cfg"
    python -B "$il/managed.py" --runtime $fx --fixtures "$work/ref" --candidate "$prefix/$cfg/lib/novaclr.lib" --source "$prefix/sources" --out $dir @extra
    if ($LASTEXITCODE) { throw 'managed IL' }
    python -B "$il/test_measure.py" "$dir/scalar"
    if ($LASTEXITCODE) { throw 'scalar replay' }
    python -B "$il/test_managed.py" $dir
    if ($LASTEXITCODE) { throw 'managed replay' }
}
```

| 门槛 | preview-02 观察 | 尚缺证据 |
| --- | --- | --- |
| TEST-049 | 语言实验分别加载三件、五件受信实现文件 | 必须另对完整框架和逐声明行为取证 |
| TEST-050 | 每种加载方案和每套 ABI 均有 944 / 1,436 正例匹配、492 在准备期拒绝，另 84 个负控符合。两套结果逐行相同 | 四轮覆盖同一分母，不能相加。首个未通过项 `Language14::SpanWritable` 期望 31，CoreLib `06003a16 IL_0028` 请求的服务未获授权，零步、零效果 |
| TEST-051 | 两配置均为 218 / 219 个编码实际执行。各 11 个标量和 40 个托管变异均拒绝，恢复原件后通过 | `FE19 no.` 未执行。即使与目标运行时的拒绝一致也应另列。不能由编码数推断操作数组合与内部服务全覆盖 |
| TEST-052 | Windows x64 安装、原版路径和普通值宿主结果见上 | 同一应用、全部后端与正式 Wasm32 实现尚未联验 |
| TEST-053 | 605 项开发制品逐件复核，产品检查和二次审查均退出 3，列出 11 个未闭合项。7 个产品测试中 5 个执行通过，未提供配套调试符号和回退记录的 2 个跳过 | 需将独立符号验证、应用、部署、性能、回退、许可和批准绑定同一候选 |
| TEST-054 | 原始 11 行与集合专项有独立观察 | 还需对完整类库核对原版 IL、服务、投影、异常、资源和副作用，旧实验验收不可继承 |

保留两个观测分母的 `summary.json` 摘要供本轮复核。C# 三件为 `03b3e5f629e6e3025ce16dcb9543bb475d11c537093fc838a15a188171174b27`，五件为 `b41ddb25a525313e86815343f92e386ef095fd496cb394916c69be38ec878dea`。IL Debug 为 `ed381318901bde3276c92a41fa652a3b3efe50b228896cc33bf569af4fe6c0f2`，Release 为 `e2d309e9419707a467c45a574584ea3be94a86792845a9b16ce6b1808718518b`。新环境先核对方法、位值、步数、效果与计数，再解释路径和工具造成的摘要变化。

## 5. 交付复核与下一次接手

```powershell
$p = 'tests/kernel/release'
$members = '3718686d3446605e1fb884927403ea87f24344bf6289e26f8c3f3e5c2f227cb0'
python -B "$p/product.py" --root . --stage R8 --zip $zip --sha256 $pin --members-sha256 $members --out "$work/product"
if ($LASTEXITCODE -ne 3) { throw 'inspect development candidate' }
python -B "$p/review.py" --product "$work/product" --zip $zip --sha256 $pin --out "$work/review.json"
if ($LASTEXITCODE -ne 3) { throw 'review development candidate' }
python -B "$p/test_product.py" --root . --zip $zip --report "$work/product"
if ($LASTEXITCODE) { throw 'product controls' }
```

上述成员名摘要只识别 preview-02。正式审核需要独立的冻结清单和授权。另有[独立 Release 和私有符号预演](../../tests/kernel/release/release_sdk.txt)，该构建的物料、工具选项和库摘要均不同，不能抵销本页缺证。新修订先保存本次拒绝的原始位置，再重跑同一 DLL、同一调用顺序及反序。满足 [TEST-074](../development/acceptance.md) 四组判据后再独立判断整体资格。
