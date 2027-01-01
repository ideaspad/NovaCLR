# Wave 7 实施计划 · 默认 R5 决策与 R8 首拒复核

[任务状态](TASKS.md) · [追踪矩阵](TRACEABILITY.md) · [final18 最新证据](../evidence/kernel-r5.md) · [ADR-0032 评审材料](../evidence/adr-0032-decision.md) · [ADR-0033](../adr/0033-simd-software.md) · [ADR-0034](../adr/0034-r9-resources.md) · [ADR-0035](../adr/0035-r9-platform-sync.md) · [验收目录](../development/acceptance.md)

## 目标与边界

**先交付两份可裁决的结果。** R5 由 TASK-080、079 整理默认宿主的生命周期授权问题，交项目负责人评审。同期由 TASK-076 复现 R8 的三组首拒，先定位 BitCast 闭合实参，再分别处理数组取值和只读接收者。TASK-077、078、079 按调用义务、借用证明和服务边界承接通用实现。沿用现有编号，阶段顺序仍以[任务表](TASKS.md)为准。

- 默认 R0 至 R8 宿主保持既有封闭边界（[ADR-0032](../adr/0032-finalization.md) 在本计划实施 `final10` 时处于 `Proposed`，已于 2026-12-31 采纳 Option C 并在 `final11`..`final18` 仅通过版本化 R9 `seal_profile` 显式开放；[ADR-0034](../adr/0034-r9-resources.md) 与 [ADR-0035](../adr/0035-r9-platform-sync.md) 同样严格限定于 Win-x64 R9 `seal_profile`；默认 R0..R8 宿主零放行蔓延）。内部实验、平台资源、公开宿主和静态包分开判定。继续使用原版 .NET 10.0.14 IL、既有 C ABI 和独立参照进程。
- 首个实现目标是使能证明合法的调用沿原方法体执行。首拒移到下游、保留有依据的拒绝、结果一致、目标实际进入分别计数。116 次是排查范围，不能预报新增 116 次成功。
- 不按样例名、方法名、令牌或固定输入放行。令牌只定位当前映像。服务资格按 [ADR-0008](../adr/0008-bcl-il.md)、[ADR-0031](../adr/0031-runtime-boundaries.md) 和[原版路径审计](054-bcl-audit.md)核对完整身份、签名、布局及调用位置。无新增平台、默认开关、发布或任务结案安排。

## 前置与现场

从仓库根运行 `python -B scripts/check_docs.py`，预期退出 0 并打印 `Docs OK`。核对 `git status --short --branch`、已暂存和未暂存差异，保存参与构建的未跟踪源码清单与摘要。按[开发指南](../development/DEVELOPMENT.md)选用 Windows x64 MSVC、PowerShell 7、Python 3.11+、Ninja、SDK 10.0.403、引用及实现包 10.0.14。用 `dotnet --list-sdks` 和 `dotnet --list-runtimes` 核对同一安装根。只有其他版本时仍可重放已有日志，重新采样前先切回匹配工具链。

**2026-12-31 计划作者复核**　按下文命令重放 final9 已有日志。四份 `summary.json` 和重算的两份合并报告 SHA-256 与[基线表](../evidence/kernel-r5.md)一致。两批逐请求结果、来源和失败快照跨配置一致，各批各配置 12 项负控通过。此次没有重新执行 DLL、构建内核或完成独立接手。

| 每个配置单独统计 | 调用 | MATCH | 拒绝 | 首拒 060039E8 | 其他首拒 | direct_all_match 声明 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| extra | 2,142 | 1,594 | 548 | 502 | 46 | 631 |
| numeric | 3,180 | 1,844 | 1,336 | 882 | 454 | 491 |
| 合并 | 5,322 | 3,438 | 1,884 | 1,384 | 500 | 1,122 |

合并覆盖 1,779 个选中声明，DIFFER 为 0。按首拒分类，500 次中的 116 次列入下表，另 384 次保留逐行记录。后者包括环境变量、指针运算、数值格式化及其他服务边界。后续按实际新首拒重排，不能从现有首拒推断下游可达性或授权。

| 顺序与定位 | 调用 / 声明 | 公开入口 | 准备期实际首错 |
| --- | ---: | --- | --- |
| A · numeric `06008369` | 100 / 29 | 整数 Parse 88 次，Convert 12 次 | `NCR_UNSUPPORTED`，`BitCast requires ordinary value storage`，无 IL 偏移 |
| B · extra `06000266` | 12 / 6 | Array.GetValue 8 次，非泛型 BinarySearch 4 次 | `NCR_UNSUPPORTED`，`Unrepresented managed value type`，无 IL 偏移 |
| C · extra `0600A28C` | 4 / 2 | 泛型 `BinarySearch<int>` 两个重载 | `NCR_BAD_IMAGE`，`Controlled address requires a read-only consumer`，IL_0039 |

三组均为映像索引 1、`NCR_STAGE_PREPARE`、零步、零效果、无结果。偏移 `0xffffffff` 表示未提供位置。入口按包装声明归类，内部类型必须另取证。

**2026-12-31 Wave 7 实施结案实测（final10，历史归档对照）**　在同源双配置冻结基线 `final10`（`source-{Debug,Release}.json` 368 文件 `bd83f924a42502092349a60af5c5a1d58ec0be84ca98bd1d308267fe1b2973d3`，109/109 D+R CTest，107 生产单元，105 x64 / 103 Wasm32 对象且公开 C ABI 仅 `ncr_query`，见 [同源证据](../evidence/kernel-r5.md)）上完成全部五步交付：**A/B/C 三组 116 / 116 目标 `surface` 首拒 100% 清零**（0 残留、0 回退、0 `DIFFER`、0 溢出、Release == Debug 逐字节一致），同步交付经独立审计的 [ADR-0032 评审决策材料](../evidence/adr-0032-decision.md)（当时 [ADR-0032](../adr/0032-finalization.md) 保持 `Proposed` 且逐字节冻结）。

| `final10` 每配置统计 | 调用 | MATCH | 拒绝 | 首拒 `060039E8` | 其他首拒 | `direct_all_match` 声明 | 相对 `final9` 迁移（逐行对照） |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| extra | 2,142 | 1,594 | 548 | 514（93.8%） | 34 | 631 | B 组 `06000266` **12 -> 0**（8 -> `060039E8`、2 -> `0600A2B5`、2 -> `110005D0`）；C 组 `0600A28C IL_0039` **4 -> 0**（4 -> `060039E8`）；`NCR_BAD_IMAGE` 归零 |
| numeric | 3,180 | 1,844 | 1,336 | 980（73.4%） | 356 | 491 | A 组 `06008369` **100 -> 0**（98 -> `060039E8`、2 -> `06003D10`） |
| 合并 | 5,322 | 3,438 | 1,884 | 1,494（79.3%） | 390 | 1,122 | `match_stable = 3,438`、`new_match = 0`、**`still_rejected_moved = 116`**、`same_rejection = 1,768`、`regression = 0`、`differ = 0`、`spillover = 0`、`direct_il_lost = 0` |

- **验收行 A / B / C 独立实测（正例直接 `MATCH` + 全部强制反例保留）：** A 组未放宽 `src/bcl/net10/bit_cast.h`，通过闭合类型死分支裁剪清除全部 100 次首拒，扩展 `bit_cast_identity_test.cpp`，`w7_bitcast_probe` 584/584 位级一致（`-0.0`/qNaN/sNaN）、`w7_branch_audit` 142+96+64、三目标 `{8,8}`/`{4,8}`/`{4,4}` 矩阵与 `w7_bitcast` 80/80 全部通过；B 组落地 `ArrayGetValueQuery` + `BoxArrayElement` 与范围守卫补强，新增 `kernel.array_get_value`，`w7_group_b` 4 组合 `ref_0266` 128 -> 0 且直接 `MATCH` 176/176（含值复制隔离、引用身份/`null`、`Nullable<T>` 零分配、OOM 与压力 GC）；C 组落地 `ConstrainedReadonly` 三层证明，`w7_group_c` 含控制流重排等价程序集与 `0600A2CB` `Array.IndexOf<double/float>` 直接 `MATCH` 280/280、`0600A28C_IL0039` 176 -> 0、12 类对抗负控 96/96 全拒。
- **默认宿主与后续演进（`final11` -> `final13` -> `final14` -> `final15b` -> `final16` -> `final17b` -> `final18`）：** `final10` 交付后，项目负责人先后批准采纳 [ADR-0032](../adr/0032-finalization.md) Option C（`final11` / `8685876` 落地 R9 `seal_profile` Phase C1/C2 并闭合 `TEST-080.4`）、[ADR-0033](../adr/0033-simd-software.md) Option A（确定性纯软件 SIMD / `System.Numerics`）、[ADR-0034](../adr/0034-r9-resources.md) Option B（Win-x64 R9 专属纯内存嵌入清单资源，已在 `1c7f066` 推送，Wave 14 `final17b` 已在 **`4ff169e`** 推送）与 [ADR-0035](../adr/0035-r9-platform-sync.md)（Win-x64 R9 专属受控平台、同步与零泄漏只读环境服务，27 项服务 `0x80000401u..0x8000041bu`，零 `SR.UsingResourceKeys()` 绕过）。在最新 Wave 15 同源基线 **`final18`**（基于已推送提交 **`4ff169e`** `final17b`，`415/415` 实测源码文件一致，**272/272** CTest，**116** 生产单元 / **114** Win-x64 对象 / **112** Wasm32 对象仅 `ncr_query`，Wasm32 **12/12**，**3/3** Wave 15 独立对抗复审 `SOUND`、`18/18` 审计发现闭合、`0 P0/P1/P2`，见 [final18 证据](../evidence/kernel-r5.md)）上完成**双口径同源实测（D == R、0 `DIFFER`、0 回退）**：（a）**默认 R0..R8 严格零蔓延**：`surface` 两批稳守 **`3,454 / 5,322 MATCH` / `1,128` `direct_all_match`**，三批含 `--core`（3,046 声明 / 8,170 调用）稳守 **`4,879 / 8,170 MATCH` / `1,839` `behavior.MATCH` / `1,738` `direct_all_match`**（与 `final17b` `0` 行偏差；保留默认 `3,291` 条拒绝账本：`2,751` ADR-0032 `060039E8` + `354` Cat B + `186` 上游受阻 Tier A2），`installed.py` `188/232` 与 `TEST-050` `1,042/1,436` 零回退；（b）**Win-x64 `--profile r9-c2`（[ADR-0035](../adr/0035-r9-platform-sync.md)）实测跃升**：`surface` 两批升至 `3,830 / 5,322 MATCH` / `1,244` `direct_all_match`，三批跃升至 **`5,455 / 8,170 MATCH`（`+576`，`66.8%`） / `2,056` `behavior.MATCH`（`+217`） / `1,954` `direct_all_match`（`+216`）**（`--extra` `1,728`、`--numeric` `2,102`、`--core` `1,625`），`TEST-050` `five` 跃升至 **`1,268/1,436`（`+226`，`C# 1–13` `628/628`、`C# 14` `640/808 = 79.2%`）**、`trio` 跃升至 `1,238/1,436`（`+196`），Pure-C11 `ADR-0035` 外部参照 **`22/22`** 逐位一致且 `7/7` R9 C2 `SR` 入口全清 `0x060000DE`（`2/7 PLANNED_OK`、`5/7 -> 0x110005D0`）。**剩余 R9-C2 阻塞账本（三批 `surface` `2,715` 条拒绝）：** `0x110005D0`（`TextInfo::ToLowerAsciiInvariant` / `ResourceManager` `1,918c`）、`0x06001AEE`（`140c`）、`0x1100034B`（`Number::TryNegativeInt*` `112c`）、`0x11000374`（`76c`）、`0x060034A4`（ICU/NLS `66c`）、`0x0600050C`（`52c`）、`0x1100034D`（`34c`）与 `0x06001CCB`（`28c`）。Wave 15 `final18` 改动当前保留于工作树尚未提交/推送；明确区分**作者自检**、**隔离复跑**与尚待第三方签署的**独立接手**；TASK-071 与 TASK-076 至 TASK-080 保持 ACTIVE。

## 文件与契约

| 责任 | 现有入口 | 交给下一层的证据 |
| --- | --- | --- |
| TASK-076 观察与复现 | [采样说明](../../tests/kernel/surface/README.txt)、[对照逻辑](../../tests/kernel/surface/compare.py)、[执行来源](../../tests/kernel/surface/trace.cpp) | 固定包装、输入、声明键、独立期望、失败快照和实际进入事件。观察器只读 |
| TASK-077、078 调用与借用 | [准备器](../../src/prepare/managed_plan.cpp)、[类型传递](../../src/il/transfer.cpp)、[写入分析](../../src/prepare/write_analysis.cpp) | 按[调用义务](../design/033-call-obligations.md)与[跨方法摘要](../design/034-cli-summaries.md)区分签名检查、实际可达调用和可写别名 |
| TASK-079 服务与对象 | [位转换](../../src/bcl/net10/bit_cast.h)、[服务目录](../../src/bcl/net10/service_catalog.cpp)、[对象操作](../../src/vm/object_ops.cpp)、[调用驱动](../../src/runtime/call_driver.cpp) | 依[服务设计](../design/035-runtime-boundaries.md)核对准备与执行一致性。数组和对象归托管堆，临时根覆盖分配与收集，借用不能越过所有者寿命 |
| TASK-080 内部生命周期 | [弱目标设计](../design/036-weak-lifetime.md)、[资源所有权](../../src/vm/resource_ownership.cpp)、[内部联验](../../tests/kernel/runtime/verify_cwt_lifetime.ps1) | 分列堆内结果、调度与关闭、真实平台登记和公共拒绝。不得把内部准入传入默认计划 |

## 实施顺序

1. **冻结对照。** 在修改前按下文生成同源双配置基线。用批次、`case_id`、包装方法、投影 `part`、实参和行号定位新旧请求。保存原始首错、调用链、闭合类型、IL、效果与源文件摘要。输入或版本漂移先解释并重建对照。
2. **A 先判明拒绝分支。** 从 `UInt64.Parse(string, NumberStyles)` 和一个 Convert 包装各取一例，在 `require_bit_cast_layout` 记录实际 TFrom/TTo、值类型与 byref-like 标志、宽度、引用与借用偏移、填充及调用方。按相同原因核对全部 100 次。已有实现支持同类型恒等和满足布局约束的跨类型转换。若闭合类型错误先修绑定，若仅冷分支触发先核对调用义务。遇到跨类型借用时保留现有拒绝，单列所需寿命和别名证明。普通值路径有实证缺口才补实现。
3. **B 独立定位数组取值。** 从 `Array.GetValue(int)` 对照长索引、索引数组和非泛型搜索。沿 `InternalGetValue` 查明具体被拒类型、所在签名或局部及首次物理存储需求。区分未表示的指针和实际装箱缺口。优先复用现有元素布局与装箱操作，核实下标、异常顺序、值复制、引用身份和分配时的根。不得把任意指针映射成可执行原生整数。
4. **C 分开证明只读调用。** 从 `InternalBinarySearch` 的 IL_0039 反查地址来源、接收者、实际分派目标和正常及异常后继。验证闭合调用是否只读，或原 IL 是否已生成防御性副本。仅在证据覆盖所有目标时传播只读属性。保留 `transfer.cpp` 的通用赋值检查。B 与 C 均可在 A 需要额外设计时继续，不以非泛型结果证明泛型调用。
5. **R5 决策与上述工作并行。** 按 TEST-079、080 列出根、计费、线程身份、重入等待、故障封闭、在途关闭、资源登记失败与回调排空的已测和缺项。提交负责人分别裁决终结调度、允许的宿主组合及真实平台清理责任。维持提案时复核默认拒绝，TEST-080.4 保持未验。若决策获采纳，先把授权范围写回 ADR、设计和验收，再按获批组合另行接入并重跑。不得把 1,384 次首拒直接转记为成功。
6. **逐项集成。** 每组先提交可重现的失败断言给集成者，再按 A、B、C 中有完整证明的项逐个合入候选并复测。共享准备器和调用驱动由同一集成者核对。对仍需设计的项保留最小样本和停止原因。

## 验收与失败

| 项目 | 正例与观察 | 反例和停止条件 |
| --- | --- | --- |
| A | 扩展[位转换测试](../../tests/kernel/bcl/bit_cast_identity_test.cpp)。同类型借用保留来源，普通同宽值与独立参照逐位一致，覆盖负零和 NaN 载荷。另验真实 Parse、Convert 包装 | 错宽、跨类型含引用或填充、未经证明的跨度转换及错位调用仍拒绝。不能靠删除现有 `ReadOnlySpan<char>` 到 `ReadOnlySpan<byte>` 反例通过 |
| B | 在 `tests/kernel/bcl` 补公开调用回归。值元素装箱后修改原数组，旧箱值不变。引用元素保留对象身份及 null。对照两种非泛型搜索 | 检查越界、错误秩、空数组及分配失败。按参照检查异常或记录未支持的首拒，单列已发生效果。不得返回伪对象、越界读取或留下半成品 |
| C | 独立用户程序集加改变控制流的等价版本。整段及区间搜索分别验证命中、未命中时插入点按位取反、空区间和边界值 | 同返回值但写接收者、保存别名或逃逸的变体不得取得只读证明。验证比较抛错的异常路径及数组内容 |
| 默认宿主 | 按[联合复验](077-r5-closure.md)逐行复核 installed、extensions、refcheck 和 TEST-050。final9 的 installed 为 188/232，TEST-050 为 1,042/1,436 | 保留未授权构造与等待的首拒。资源键实验、事件源开关、代跑或跳过异常路径均停止集成 |

每组拒绝后按[宿主协议](../contracts/ABI.md)检查状态、诊断、输出哨兵与可恢复性。在允许继续的上下文重试独立正常调用，已封闭的域按协议关闭并新建。预先固定正反例，在 [TEST-076、078、079](../development/acceptance.md) 对应范围检查原始位、计费、根、所有后继与来源。原 MATCH 丢失、直接进入证据消失、新 DIFFER、双配置不一致或授权扩大均阻止交付。新增样例独立计数，保留原 5,322 次请求。

## 复验命令

**重新采样（实施阶段执行）。** 按[双配置构建](077-r5-closure.md)“前置与现场”第一段脚本准备 `$work`、`$source`、`$fx` 和两套安装前缀。按[清单说明](../../tests/kernel/inventory/README.txt)运行 collect 和 verify，设 `$inventory = "$dir/static"`。修改前后各用新目录，下列命令依照[采样脚本](../../tests/kernel/surface/run.py)及[审计说明](../../tests/kernel/surface/README.txt)。仅这里的 run 和 review 退出 3 表示研究观察尚未完成验收。

```powershell
$out = Join-Path $work 'surface'
foreach ($batch in 'extra','numeric') {
    foreach ($c in 'Release','Debug') {
        $dest = "$out/$batch/$c"
        python -B tests/kernel/surface/run.py --root . --inventory $inventory --runtime $fx --source $source --install "$work/sdk-$c" --config $c --out $dest "--$batch"
        if ($LASTEXITCODE -ne 3) { throw "run $dest" }
        python -B tests/kernel/release/review.py --inventory $inventory --audit $dest --out "$out/$batch/check-$c.json"
        if ($LASTEXITCODE -ne 3) { throw "review $dest" }
    }
}
```

**已有日志重放（本次已执行）。** `$out` 指向含 `extra` 和 `numeric` 的同一候选输出根，各含 Release、Debug。也可接上段的新采样。使用仓库根目录，新建报告目录。recheck 与 combine 均须退出 0，逐项核对每个配置的结果和摘要。

```powershell
$reports = Join-Path $env:TEMP ('nova-plan-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $reports | Select-Object -ExpandProperty FullName
$suite = 'tests/kernel/surface'
foreach ($batch in 'extra','numeric') {
    python -B "$suite/recheck.py" "$out/$batch/Release" "$out/$batch/Debug"
    if ($LASTEXITCODE) { throw "recheck $batch" }
}
foreach ($c in 'Release','Debug') {
    python -B "$suite/combine.py" "$out/extra/$c" "$out/numeric/$c" --out "$reports/combine-$c.json"
    if ($LASTEXITCODE) { throw "combine $c" }
    Get-Content -Raw "$reports/combine-$c.json" | ConvertFrom-Json |
        Select-Object selected,calls,direct_all_match,runs
}
Get-FileHash "$out/*/*/summary.json","$reports/*.json"
```

**按首拒复算。** 双配置相等后取 Release，输出每组的调用数、去重声明数和最常见的两个入口名称。按 `method` 关联包装，按 `case_id` 统计声明。用 `oracle/calls.jsonl` 核对外层调用，闭合实参另查准备器。

```powershell
@'
import collections, json, pathlib, sys
for batch in ('extra', 'numeric'):
    base = pathlib.Path(sys.argv[1]) / batch / 'Release'
    def read(name):
        return json.loads((base / name).read_text(encoding='utf-8'))
    members = {g['method']: g['member'] for g in read('oracle/signatures.json')}
    groups = collections.defaultdict(list)
    for r in read('Surface/runs.json'):
        if r['status'] == 'REJECTED':
            f = r['failure']
            key = (f['image_index'], '%08X' % f['token'], f['il_offset'],
                   f['stage'], r['code'], f['diagnostic'])
            groups[key].append(r)
    for key, rows in sorted(groups.items()):
        names = collections.Counter(members[r['method']]['name'] for r in rows)
        print(batch, key, len(rows), len({r['case_id'] for r in rows}), names.most_common(2))
'@ | python -B - $out
if ($LASTEXITCODE) { throw 'grouping' }
```

## 交付与撤回

- 集成者交付同一候选的源码清单、公开头和库摘要、原始日志、最小失败 DLL 与重建命令、正反例、逐行新旧对照和未测项。按[内核联验](../development/kernel-validation.md)运行双配置 CTest、受影响的专项和 R5 默认回归。涉及共享布局或执行器时补目标宽度、Wasm32 及静态包复验。文档检查和日志重放不能替代这些运行结果。
- 对照表逐行区分新增 MATCH、仍拒且位置改变、原位置拒绝、回退与 DIFFER，另列直接进入变化。复核者在新目录重跑一条正例和一条拒绝，分别记录作者自检、隔离复跑与独立接手。更新[证据](../evidence/kernel-r5.md)、[交接](HANDOFF.md)和[任务表](TASKS.md)。
- 失败时保留现场，停止对应路径的准入，排空受影响上下文并整体换回上一套匹配的头、库及工具。只撤回本轮相关修改，不覆盖既有工作树。下一位接手者先核对基线，再交付 A 的闭合类型清单和 R5 的授权缺项表。
