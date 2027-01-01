# R5 原版数组填充、集合枚举与缺登记反例复验

2026-12-31（UTC+8） · [REQ-071](../product/PRD.md) · [TASK-071](../tasks/TASKS.md) · [TEST-071](../development/acceptance.md) · [R5.1 至 R5.3](../tasks/055-single-kernel.md) · [K09、K10、P04、O5、B5](../development/kernel-validation.md)

## 2027-01-01 Wave 15 R9 受控平台、同步与零泄漏只读环境服务（[ADR-0035](../adr/0035-r9-platform-sync.md) / [DESIGN-037](../design/037-r9-platform-sync.md)）及双口径验证矩阵全阶段同源复验（final18）

Windows x64 工作树作者自检、独立纯 C11 新目录隔离复跑、**3 路独立只读对抗健全性复审**（Re-Audit 1 `#1363`、Re-Audit 2 `#1362`、Re-Audit 3 `#1380`）与 6 路并行只读验证（`#1360`/`#1378`、`#1364`–`#1367`、`#1369`、`#1379`、`#1381`），MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / pack 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror -fwasm-exceptions`）、Node v26.15.1 与 HeadlessChrome/159.0.0.0。本轮基于已推送洁净基线提交 **`4ff169e`**（`main`/`origin/main`，对应 Wave 14 `final17b`；Wave 15 `final18` 改动当前保留于工作树待用户显式指示提交，未执行 `git add`/`commit`/`push`；未跟踪哨兵文件 `src/interp/内部 header.h` 14 B `aecb9819...` 保持未改动且未提交）。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final18` 冻结同源双配置 SDK（`final18/源文件 tree` 与仓库 **415/415** 实测源码文件逐字节一致；后续 `#1373` 仅合入 2 项测试驱动微修，0 内核二进制变更且不在 `final18/源文件 tree` 内，刷新后非 `docs/` 冻结基线 `6,741` 文件为 `aa30a09b...`；`include/novaclr/api.h` `af03ea36...` 与 [ADR-0032](../adr/0032-finalization.md) `b572e2dd...` 保持逐字节不变），独立执行 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0、`tests/kernel/test_contract_docs.py` 退出 0、`tests/kernel/cost` `unittest` **4/4 OK**、`tests/kernel/release` `unittest` **28/28 OK**。全部 **3/3 Wave 15 独立对抗复审**确认 **`SOUND`**（`0 P0/P1/P2`，全部 **18/18** 审计发现闭合）。**双口径实测结论（D == R、0 `DIFFER`、0 回退）：**（a）**默认 R0–R8 严格零蔓延**：R5 `installed.py` `188/232`、`TEST-078` `320/320`、`TEST-050` `1,042/1,436` + `84/84`、3-batch `surface` `4,879/8,170`（`1,839` `behavior.MATCH` / `1,738` `direct_all_match`）与 `final17b` 100% 逐行一致；（b）**Win-x64 `--profile r9-c2`（[ADR-0035](../adr/0035-r9-platform-sync.md)）显著跃升**：`TEST-050` `five` 跃升至 **`1,268/1,436`（`+226`，C# 14 `640/808 = 79.2%`）**、`trio` 跃升至 **`1,238/1,436`（`+196`）**、3-batch `surface` 跃升至 **`5,455/8,170`（`+576`，`66.8%`） / `2,056` `behavior.MATCH`（`+217`） / `1,954` `direct_all_match`（`+216`）**、Pure-C11 `ADR-0035` 外部参照 **`22/22`** 逐位一致且 `7/7` `SR` 入口全部清除 `0x060000DE`（`2/7 PLANNED_OK`、`5/7 -> 0x110005D0`，零 `SR.UsingResourceKeys()` 绕过）。`product.py --stage R9 --symbols --inventory --prior R8 --rollback-tool --performance` 诚实退出 3 / `release=False` / 11 项未闭合（同时满足 `049.members == PARTIAL` + `053.{performance,symbols,rollback} == PARTIAL`）；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 基线提交 `4ff169e` 上同源树（`final18/源文件 tree` 415 文件；`#1378` 刷新非 `docs/` 基线 6,741 文件） | `aa30a09b9a1ebae836786c9f01e232f8ff93b0e9f4867197f9c8545087f0d30a` |
| Debug 安装库 `迁移 SDK Debug/lib/novaclr.lib`（148,396,278 B，114 x64 对象） | `7bfc2a093f9a376bd6ec5f119037c45ac1534f55fbdc01ea51f6005cbb77cc5b` |
| Release 安装库 `迁移 SDK Release/lib/novaclr.lib`（61,077,212 B，114 x64 对象；`recovered-link` `e2f2341e...`） | `1d4fb2185d6d00581ce4e193a5b6b411aa7d717b5967fde31b911456efeddbe6` |
| 安装公开头 `include/novaclr/api.h`（16,164 B，R9 `NCR_ApiR9`，与 `final11`..`final17b` 一致） | `af03ea36be350f3eb605a8e224ae4fc0cf3c8afcf9fc863155de64e954935561` |
| 冻结决策文档 `docs/adr/0032-finalization.md`（不变） / Debug & Release `ncr_aot.exe`（11,021,824 B / 2,391,040 B） | `b572e2dd983333f2a4f64fc0c677e7441dfc35b2c771b77fc89f3d396fcf13e3` / `4a103f3f...` / `577c87c5...` |
| 默认 R5 `installed.json` / `rows.csv`（`== final17b`） / `--profile r9-c2` `installed.json` | `ec992255...` / `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` / `2eeb594c...` |
| `extensions.json`（`default` / `r9-c2`）/ `RefFields` / `NullableBorrows` / `variance` / `readonly_signatures` | `4b38cf30...` / `01cb263b...` / `20590552...` / `4ac048c9...` / `4ab8c57a...` / `ea7d817d...` |
| `#1379` `refcheck` 原件 / 重建 `identity.json`（`rows.csv` `5459e0cc...` == `final17b`） | `6acab3244b3efff4225c3380252cdad605fa627bad5f4ee45e92f3303e81272f` / `144e890be9b130ed2d08cee9ba2b422a697af9c5a33a0d6d4702fc0c8c4bf9a4` |
| `TEST-050` `default` `trio`/`five` `summary.json`（`== final17b`） / `--profile r9-c2` `trio`/`five` `summary.json` | `aad6a2f6...` / `ad9d4215...` / `e162dffa...` / `299ae8c1...` |
| `surface` `default` `combined-{2batch,3batch}-Release.json` / `combined-{2batch,3batch}-Debug.json` | `54b18fad...` / `a34251bd...` / `6a78d53c...` / `3cc177eb...` |
| `surface` `--profile r9-c2` `combined-{2batch,3batch}-Release.json` / `combined-{2batch,3batch}-Debug.json` | `7a6f8df6...` / `829e8ad8cdabe0765503cefc6eabda938f00dd066889b3e67907addd1c311eb4` / `ebe978fe...` / `dea994ad...` |
| `#1381` 刷新 R8 包 `novaclr-r8-final18.zip`（969 项 / 946 源） / R9 包 `novaclr-r9-final18.zip`（1,016 项 / 993 源） | `22bf08da5548ba44ff2054f28f469aaaf4671d08fd132c3ed4b22507ebd9294c` / `8e051c2848522f1880d12e9dfbb3066bc15a67db77375e2c2f51c1e78b1ccc19` |
| Win-x64 发行包 `NovaCLR-win-x64-Release.zip`（40,275,893 B） / `PrivateSymbols.zip`（16,452,700 B） / `#1381` `symbolization.json` | `497ac9e73254276eea8b24412f20bc1c868999808213e9f1ff2b138a33b34a5d` / `e6cd85dccd5dbd7d41a226a6d9d43e41f8573ec208201c0de629b46214b5908d` / `0655657698ef904559d8515b637be8afdd2d73dd7e13818b7faa89edd0e0f57c` |
| Wasm32 发行包 `NovaCLR-wasm32-Release.zip`（2,192,348 B，13 项，112/112 对象仅 `ncr_query`） | `d168bc5594118ce92892f7eda303bfe15de80aa2a5ee29862ea5a1e76756bd3b` |
| 跨目标基准矩阵 `matrix-final18/matrix.json`（1,951,637 B） / `#1381` 合并 `product-r9/product.json` / 独立 R9 `inventory` | `ee6869dde23ae3555f4cd6d9be13cb043261f58aea4fecf7dd866652498256d1` / `67ee2775ddf9732a70064fe594cfb74b5500ffa0b7507f016eddf31210f64a6f` / `e2722359d27ff6d74196048e47cac5137e814e41e70b39c6ea62d4590a108620` |
| Wasm32 主构建 `libnovaclr.a`（6,984,348 B，112 对象） / `verify_wasm_simd` `summary.json`（13/13 三端逐位一致） | `8691c84eb5cd0feced1687a84997eb244d6e41471cb95fcb437368e6ec68518e` / `69d5c547...` |
| 成本、IL 与 `tail`：`cost/report.json` / `TEST-051` `opcodes.csv` / `tail/summary.csv` | `61f2467bc2f017e1fb4476774806a333e92b805b4623abe64b02cfc19c15a53b` / `b02154805020acb72258e97c7f1ef2fe9f8cde63365c6f0caebdde1196ea4403` / `095435b86e986e05d8b2dfa7cd3c2f3a18264b6364e7896d9e83211c5786c54b` |
| 纯 C11 `ADR-0035` 外部参照 `observed.txt`（22/22） / R9 资源 `c11_Release_out.txt` / `sr_budget_Release.txt` / 外部 SDK `observed.txt`（81/81） | `c0a2712f339928928bf7110328cedd45e6320c611b888afe1d63ee9d28737ae0` / `140fe942...` / `51eddd07...` / `ef8c0b3ecbcc8002ed80bcb354f48372d2781a47077ee6aebd1dff85be7379f8` |

### Wave 15 核心增量与 3/3 独立对抗复审（全部 `SOUND`，`18/18` 发现闭合，`0 P0/P1/P2`）

- **Track W15-1 · [platform_sync_services.{h,cpp}](../../src/bcl/net10/platform_sync_services.h) 27 项服务（`0x80000401u..0x8000041bu`）与两阶段分派加固：** 落地 [ADR-0035](../adr/0035-r9-platform-sync.md) 全部三支柱（7 项核心服务 `0x80000401u..0x80000407u` + 20 项调用方锁定冷抛出/辅助守卫 `0x80000408u..0x8000041bu`，零 `SR.UsingResourceKeys()` 绕过）、`charge_steps` 16 KiB 批量清零扣费、[precise_heap.h](../../src/gc/precise_heap.h) `before_alloc_batch`/`should_collect_batch`、`validate_platform_sync_wrapper` 包装体二次核验与 [dispatch_map.cpp](../../src/types/dispatch_map.cpp) 两阶段显式 `MethodImpl` 非别名加固；新增永久 CTest `kernel.wave15_r9_platform_sync`（[测试](../../tests/kernel/bcl/wave15_r9_platform_sync_test.cpp)，总 CTest 由 135 增至 **136**，双配 **272/272**）。
- **Re-Audit 1（`#1363`, `@pinned-trim`）：`SOUND`**（`DEFECT-W15-PS1..PS8` + `LK1`/`LK2` 全闭合；`86/86` PASS R == D，22/22 活堆 `_message` 与 `.NET 10.0.14` 逐字一致，27/27 标签四门反伪造全拒）。
- **Re-Audit 2（`#1362`, `@borrow-audit`）：`SOUND`**（`[P0]` `DEFECT-W15-DM1`/`DM2` + `LK1`/`LK2` 全闭合；`DmProbes` 10/10 + `DmProbes2` 16/16 零误分派、`Lock` 跨线程 T1/T2 零死锁与 27/27 R6 B-1 AOT 硬拒）。
- **Re-Audit 3（`#1380`, `@bounds-facts`）：`SOUND`**（`DEFECT-W15-H1..H6` 6/6 全部闭合；`surface/trace.cpp` 与 `fill/trace.cpp` 在 `#1373` 修复批量扣费观测语义，`host.c` 38/38 `/sourceDependencies` 证实 `0` 私有头，`recheck.py` 12/12 负控与防跨配置比对全绿）。

### `final17b -> final18` 双口径迁移仪表板（严格分离 `default` R0–R8 与 `--profile r9-c2`，D == R）

| 验证面与宿主配置 | `default` R0–R8（零蔓延门禁） | `--profile r9-c2`（ADR-0035 实测） | 相对 `default` 增量 / 推进 | 差异与回归 |
| --- | --- | --- | --- | --- |
| **3 批 `surface`（8,170 调用 / 3,046 声明）** | **`4,879 / 8,170`**（`1,839` `behavior` / `1,738` `direct`，与 `final17b` `0` 行偏差） | **`5,455 / 8,170`**（`66.8%`；`2,056` `behavior` / `1,954` `direct`；`extra` `1,728`、`numeric` `2,102`、`core` `1,625`） | **`+576` MATCH**（`+538` 经 `0x060000DE` + `+38` 经 `0x0600058A`）、`+217` `behavior`、`+216` `direct`；`060000DE`/`0600058A`/`0600058B`/`0600402E`/`060039E8` 全清零 | `0` `DIFFER`、`0` 回退、`3/3` `recheck.py` D == R（12/12 负控） |
| **`TEST-050` `five`（1,436 正例 + 84 负控）** | **`1,042 / 1,436`** + `84/84`（`C# 1–13` `628/628`，`C# 14` `414/808`，与 `final17b` 一致） | **`1,268 / 1,436`** + `84/84`（`C# 1–13` **`628/628` 100.0%**，**`C# 14` `640/808` `79.2%`**） | **`+226` MATCH**，`168` 推进（余 `128` `0x110005D0`、`20` `0x060034A4`、`10` `0x0600050C`、`10` `0x0600037A`；`0` `060000DE`/`0600402E`/`0600058A`） | `0` `DIFFER`、`0` 回退、D == R |
| **`TEST-050` `trio`（1,436 正例 + 84 负控）** | **`1,042 / 1,436`** + `84/84`（与 `final17b` 一致） | **`1,238 / 1,436`** + `84/84` | **`+196` MATCH**，`138` 推进（余 `118` `0x110005D0`、`60` 缺 `System.Memory`/`Threading`、`10` `0x060034A4`、`10` `0x0600037A`） | `0` `DIFFER`、`0` 回退、D == R |
| **R5 `installed.py`（232 行）与 `TEST-078`（`extensions.py`）** | `installed` **`188/232`**（44 `060039E8`）；`extensions` **`320/320`**（`index`/`snapshot` `4/26/4`） | `installed` **`188/232`**（`44/44` 全清 `0x060000DE -> 0x110005D0`）；`extensions` **`320/320`**（`16/16` 清 `0x060000DE -> 0x110005D0` + `10` `0x0600050C`） | `6/6` `test_installed`、`3/3` `test_evidence`、`refcheck` `37/8/5`、`variance` `20/22`、`readonly_signatures` `45/45`、`RefFields` `9/9`、`NullableBorrows` `40/40` 全绿 | `0` `DIFFER`、`0` 回退、D == R |
| **纯 C11 `ADR-0035` 外部参照与 R9 资源 / `SR` 推进** | Default R0–R8 零步拒检 **`38/38`**（`ADR-0035` 参照）+ **`44/44`**（外部 SDK）+ `12/12` R9 资源；`ncr_aot.exe` B-1 拒检 **`38/38`** | **`22/22`** `.NET 10.0.14` 逐位一致（C1/C2 含 `ArrayPool`/`DefaultInterpolatedStringHandler`/`Lock` 跨线程 `NCR_CALLBACK_FAILED`/`0x3F` 零环境泄漏/R8×R9）；R9 资源 `12/12` + `ParamName` `18/18` | **`7/7` R9 C2 `SR` 入口全清 `0x060000DE`**（**`2/7 PLANNED_OK`**: `ParamsSpanIntFull` 与 `S00002`；**`5/7 -> 0x110005D0`**）；`81/81` 外部 SDK 参照全绿 | `0` 私有头、D == R 逐字节一致 |

### 同源 `final18` 全阶段验证实测结果（6 路并行验证 + 3 路独立对抗复审全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final18` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、归档、隔离安装与文档契约（`@integrator` / `@archive-hygiene`） | 两配置各 **136/136 PASS**（合计 **272/272**，`/W4 /WX` 零警告，新增 `kernel.wave15_r9_platform_sync`）；`rules.py` 与 `CMakeLists.txt` 精确同步（114 运行库 + 2 AOT + 156 头 + 136 CTest）；`audit_headers` **116 生产单元**零越层；`audit_archive` + `audit_interface` **114 Win-x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT 泄漏、0 禁用 Advapi/ETW/FS/Env/Net 符号**（全部 9 个 `.obj` 含 `platform_sync_services`/`dispatch_map` 经 `dumpbin /symbols` + `/directives` 核验）；`verify_install.py --toolchain msvc --aot-tool --r5-dotnet` **退出 0**；`test_contract_docs.py`、`scripts/check_docs.py --all --toolchain msvc`、`cost` `unittest` **4/4 OK** 与 `release` `unittest` **28/28 OK** |
| Wasm32 **12/12** 全矩阵（`@wasm-verify`，Node v26.15.1 + HeadlessChrome/159） | **12/12 100% PASS**（`-Wall -Wextra -Werror -fwasm-exceptions` 0 告警，`FROZEN_CACHE` `libc.a` 未动）：`verify_wasm`、`verify_wasm_graph`（**112 单元 / 112 对象 / 5 包文件 / 仅 `ncr_query`**，7 个 `.o` 含 `platform_sync_services.cpp.o` / `dispatch_map.cpp.o` 经 `llvm-nm -u` 确认 0 禁用符号）、`verify_wasm_objects`、**`verify_wasm_ctests` 46/46**、`verify_values_wasm`、**`verify_profile_wasm`（Wasm32 R9 `seal_profile -> NCR_UNSUPPORTED`，0 ADR-0035 泄漏）**、`verify_timer_wasm`、`verify_wasm --aot-tool`、`compat/relink.py`（42/42 Win-x64 + 12/12 Wasm32 `.o`）、`verify_target_layout` D+R、`verify_wasm_simd.py` **13/13 三端逐位一致** |
| R6、`TEST-051`、`tail`、R7/R9 与纯 C11 复跑（`@t80-wait-oracle`，0 私有头） | **R6（D+R）：** `static/verify`（76 变异）、`static/shapes` **36/36**、`static/verify_borrows`、`cost/run.py`（`BM-101 102.533 ns/op`、`14` 拒检）、`ncr_aot.exe` B-1 **`4/4` 正例 + `30/30` 负控 + `38/38` ADR-0035 B-1 拒检**。**`TEST-051`（D+R）：** `218/219`（`FE19 no.` 语义锁）、`alternatives 5/5 RETURNED`。**`tail`（D+R）：** **40/40**。**R7/R9/W13–W15（D+R）：** **72/72** 专项 CTest、`drain`、扩充 `verify_cooperative_aot`（`SimdCoopInt`/`SimdCoopFloat` + MXCSR `0xdfc0`）、`sdk/verify_consumer`、`verify_deferred` **96/96**、`verify_cwt_lifetime` **22/22**、`finalizer_unified` **16/16**、`tracing_win32_etw` **14/14**、纯 C11 外部 SDK 复跑 **`81/81`** + `ADR-0035` 外部参照 **`22/22`** |
| 跨目标基准、多目标 Release SDK、R8/R9 打包、独立 R9 回放与合并 `product.py`（`@spec-audit` `#1367`/`#1381`） | **`cost/matrix.py`：** `84` 进程 + `16/16` 拒检 + `cost` `4/4`（Win-x64 R1 `104.074 ns/op`、AOT clamp `579.779`、R9 C1 `907.787` [`1.47x`] / C2 `928.929` [`1.50x`]、Wasm32 interp `72.490` / AOT `186.241`）。**Release SDK：** `NovaCLR-wasm32-Release.zip`（**112/112** 动态对象，Node + Chrome PASS）与 `NovaCLR-win-x64-Release.zip`（116 单元 / 114 对象）+ `PrivateSymbols.zip` + `#1381` CJK `symbolize.py` + `test_release_sdk` **10/10**。**`#1381` 刷新打包与合并产品评审：** `novaclr-r8-final18.zip`（**969 项 / 946 源**）+ `novaclr-r9-final18.zip`（**1,016 项 / 993 源**，含 `ADR-0035` + `DESIGN-037`，`test_pack` **26/26**）；**独立解包 R9 ZIP 零仓库依赖回放 PASS**（`collect.py` `e2722359...`）；**单次合并 `product.py`** `67ee2775...` 诚实退出 3 / `release=False` / **11 项未闭合**（`049.members == PARTIAL` + `053.{performance,symbols,rollback} == PARTIAL`，`test_product` **12/12**、`release` **28/28**） |

*诚实边界与证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* 在 `--profile r9-c2` 下，ADR-0035 目标位点（`0x060000DE`/`0x0600402E`/`0x0600058A`/`0x0600058B`/`0x060039E8`）已全部归零；3-batch `surface` 余下 `2,715` 条 R9-C2 拒绝主要集中于 **`0x110005D0`（`TextInfo::ToLowerAsciiInvariant` / `ResourceManager` `1,918c`）**、`0x06001AEE`（`140c`）、**`0x1100034B`（`Number::TryNegativeInt*` `112c`）**、`0x11000374`（`76c`）、**`0x060034A4`（ICU/NLS `66c`）** 与 `0x0600050C`（`52c`）；`TEST-050` `five` R9-C2 余下 `168` 条拒绝集中于 `0x110005D0`（`128`）、`0x060034A4`（`20`）、`0x0600050C`（`10`）与 `0x0600037A`（`ComInteropRequired` `10`）；`refcheck` `Dict` 仍停于 `0x11000EB9`（`PINNED` + `GetRandomBytes`）；默认 R0–R8 继续保持完全封闭，`FE19 no.` 保持 `.NET 10.0.14` 语义锁，`product.py` 11 项发布判据（`release=False`）如实保留。**作者自检**为集成者双配 272/272 CTest 与 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet`；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 复跑（`0` 私有头，`22/22` + `81/81`）与 3 路独立对抗复审；**独立接手**尚待无先验上下文的第三方完成签署。基础提交为已推送的 **`4ff169e`**（`main`/`origin/main`），Wave 15 `final18` 与本轮文档同步改动保留于工作树待用户显式指示提交/推送；保留未跟踪哨兵文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，`6,741` 个非 `docs/` 文件由 `archive-hygiene` 独立核验零漂移。

## 2027-01-01 Wave 14 零 ADR 通用能力扩面（Tier A1 `+112`、`A6+A7+A8` + `#7` 借用证明、Wasm32 12/12 三端 SIMD、R9 `ParamName` / R8×R9 撤销、独立 R9 ZIP 回放与单次合并 `product.py`）全阶段同源复验（final17b）

Windows x64 工作树作者自检、独立纯 C11 新目录隔离复跑、**5 路独立只读对抗健全性复审**（W14-6 `#1216`、W14-3 `#1237`、W14-1 `#1265`、W14-2 `#1286`、W14-4 `#1288`）与 6 路并行只读验证（`#1287`、`#1289`–`#1293`），MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / pack 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror -fwasm-exceptions`）、Node v26.15.1 与 HeadlessChrome/159.0.0.0。本轮基于已推送洁净基线提交 **`1c7f066`**（`main`/`origin/main`，对应 Wave 13 `final16`；Wave 14 `final17b` 改动当前保留于工作树待用户显式指示提交，未执行 `git add`/`commit`/`push`；未跟踪哨兵文件 `src/interp/内部 header.h` 14 B `aecb9819...` 保持未改动且未提交）。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final17b` 原子合入全部 Stage 14.3B 修复补丁并冻结同源双配置 SDK（`final17b/源文件 tree` 与仓库 **412/412** 实测源码文件逐字节一致，`include/novaclr/api.h` `af03ea36...` 与 [ADR-0032](../adr/0032-finalization.md) `b572e2dd...` 保持逐字节不变），独立执行 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0、`tests/kernel/test_contract_docs.py` 退出 0、`tests/kernel/cost` `unittest` **4/4 OK**、`tests/kernel/release` `unittest` **28/28 OK**。全部 **5/5 Wave 14 独立对抗复审**确认 **`SOUND`**（`0 P0/P1/P2` 遗留缺陷）；三批 `surface` 达到 **`4,879 / 8,170 MATCH`（较 `final16` `+112/112` Tier A1 全中，0 失手） / `1,839` `behavior.MATCH`（`+50`） / `1,738` `direct_all_match`（`+41`）**，同步打通 `A6+A7+A8` **`129/129`** 借用清除与 `#7` `18/22` 清除（0 `DIFFER`、0 回退、0 `code=7`、0 Stage-9 故障、0 ADR-0032 / `0600058A` / Cat B 蔓延、D == R）；Wasm32 扩展至 **12/12 全绿**（新增 [verify_wasm_simd.py](../../tests/kernel/targets/verify_wasm_simd.py) 三端 `Win-x64 == Node == Chrome` 逐位 `13/13`）；Win-x64 R9 `seal_profile` 实测纯 C11 嵌入清单资源 **`12/12`** 与 `.NET 10.0.14` 逐位一致（含 `ParamName` `18/18` 与 R8×R9 强根撤销）且 **`7/7` `SR` 入口全清 `0x060085E6 -> 0x060000DE`**；独立解包 R9 ZIP 零仓库依赖回放通过且单次合并 `product.py --stage R9 --symbols --inventory --prior R8 --rollback-tool --performance` 同时诚实报告 `049.members == PARTIAL` + `053.{performance,symbols,rollback} == PARTIAL`（退出 3 / `release=False` / 11 项未闭合）；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 基线提交 `1c7f066` 上同源树（`final17b/源文件 tree` == `E:\NoveCLR` 412 文件；非 `docs/` 冻结基线 6,738 文件） | `20431b190402b91f3361b028ce8f9e2e48afe19d705b4922b7e2290b461f30dc` |
| Debug 安装库 `迁移 SDK Debug/lib/novaclr.lib`（146,615,830 B，113 x64 对象） | `eb19d902ee0843429108bca8c1e8aeae8db5bcaeece42da24ca54cfbe23147f5` |
| Release 安装库 `迁移 SDK Release/lib/novaclr.lib`（60,348,904 B，113 x64 对象；`recovered-link` `40fe53a7...`） | `3868c7c622e77aa1b1149fa98c5110c12c9cb81a5de42bdb2044c5c34da7c616` |
| 安装公开头 `include/novaclr/api.h`（16,164 B，R9 `NCR_ApiR9`，与 `final11`..`final16` 一致） | `af03ea36be350f3eb605a8e224ae4fc0cf3c8afcf9fc863155de64e954935561` |
| 冻结决策文档 `docs/adr/0032-finalization.md`（不变） / `0033-simd-software.md` / `0034-r9-resources.md` | `b572e2dd983333f2a4f64fc0c677e7441dfc35b2c771b77fc89f3d396fcf13e3` / `da45456db5e01e613a61f73e2703355250dce7940603ef1c40dd93f971e05574` / `c174ab5ed0f490b868047b14fd45a96aaee8972b21b1c9e88c7c7211369af2a6` |
| Debug / Release 离线工具 `ncr_aot.exe`（10,783,232 B / 2,336,256 B；`recovered-link` `f2aec42f...`） | `299a702e96ddb2eb637cfbbd8f39a9ccff4af7987fb1e80e670a91f1ee22feee` / `4aa7843f6d78d2ff2c5dca07ea38c6af357e5d3aa63e64ef850fa5d6330172d5` |
| 默认联验 `installed.json` / `obs/rows.csv`（`rows.csv` 与 `final11`..`final16` 一致） | `6c7bf8eef1d64fb499753cce7372699d0b203f0c746c1af9959f89a8ad69c0fa` / `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| `extensions.json` / `RefFields` `results.csv` / `NullableBorrows` `results.csv` | `565578e58b23b1ca9ced5141e49adc5a7ae9bc6c948498d283c6026642c4bb5f` / `20590552c389be44e4c723544685b75942d7ecedd9562566097d816edda72dd0` / `4ac048c967fe75bd958286f3189a7ff6859d812ad90268972852bf2b688a756b` |
| `refcheck` 原件 / 重建 `identity.json`（`rows.csv` `5459e0cc...`）/ `variance` / `readonly_signatures` | `88c3ae554b88a8592587884c4a2e6a6ff4c8298a36068641b9e6a5d0cf6493c9` / `2ef848a16a3dd1636146b13c58ecc195f68d4816f757ed3cffac48ca4fa1c19c` / `4ab8c57a...` / `ea7d817d...` |
| TEST-050 `trio/summary.json` / `five/summary.json`（与 `final11`..`final16` 一致） | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` |
| `surface` `--extra` Release / Debug `summary.json` | `2c62d2d08c958089b332e6fd7897d8ae79fcf4b6f4f36b46dd54a782971939e8` / `6fea5751ed996b06abfeb45bb4439d8d6e7d244a6e5e1ba8194c633ec4fb63e8` |
| `surface` `--numeric` Release / Debug `summary.json`（`+4 MATCH` / `+2 decl`） | `b25990ce94f606d3975302e0e9ecb25d4c2ba832258eeda5874f4f6f0ecda6e8` / `deae500be49a10b53edf86437abaf0faf767ded62ca267fb6c5112c1fcca0d82` |
| `surface` `--core` Release / Debug `summary.json`（`+108 MATCH` / `+48 behavior` / `+39 direct`） | `a0febbe43813875925f76fdee17a29caaf5d377c4e9ec2a1ad0d5445ad86c17b` / `ffa65cb6607018d23dc11f746755b73efaa4df2cf08695111c8ddc064e55f3ad` |
| `surface` `combine-2batch-{Release,Debug}.json` | `f0565887ad8770baae07312ef28d2db5e736c2e06dde836b305c8f9f1f3f5f9e` / `ae290ee1756d377e551da5821fa8afd27200bf20c88ce92dd2e18f14184355de` |
| `surface` `combine-3batch-{Release,Debug}.json` / `transition-final16-to-final17b.json` | `2f78611addc1ef4e727c102888952780961768bac4054bf0abbf807e4d364180` / `45e08a6d8434e36b2a80289af084f76065a162c3555f1249e87b7ef2a01a80b1` / `29308aad5c678ca82fd03fbdb275f63799d8c667065c28da3570355c418f1eb5` |
| R8 本地包 `novaclr-r8-final17b.zip`（966 项 / 943 源） / R9 本地包 `novaclr-r9-final17b.zip`（1,011 项 / 988 源） | `2e78b1fe359dc0c0ea598831c742f1b7672957b1dfd97b3d12af55a8defa4a5c` / `e91368e3ab0f5685acf3a52a9a9f7f81ed929f93aa61ba925bccf443c8fa1887` |
| Win-x64 发行包 `NovaCLR-win-x64-Release.zip`（39,642,821 B） / `PrivateSymbols.zip`（16,163,040 B） / `symbolization.json` | `b22f8b00c1800b0e0065ec59d32c632d045520bf2a7e1d6bc8c447509a828539` / `690c61bb6bc9be8bcd98c6ccd909c1c3e06849f76646743d115168d1585fc266` / `27a825c7035ed441912b12fa8c4992554868f6041028d1dfeed93d6bbc360d24` |
| Wasm32 发行包 `NovaCLR-wasm32-Release.zip`（2,143,240 B，13 项，111/111 对象仅 `ncr_query`） | `297f5abcb105421ede36e82710eeedf29dc8d27bd1cdb30980268054d2d1eb9f` |
| 跨目标基准矩阵 `matrix-final17b/matrix.json`（1,952,875 B） / 单次合并 `product-r9/product.json` / 独立 R9 `inventory` `summary.json` | `e070267872485243c615230411b4c049ca32bede0bc314a061518a8d8233a841` / `b4e0934d9e0bdd836b081a0222a0520754363f2b7299b4a4ffeb6f37a2fb825b` / `e2722359d27ff6d74196048e47cac5137e814e41e70b39c6ea62d4590a108620` |
| Wasm32 主构建 `libnovaclr.a`（6,832,746 B，111 对象） / `verify_wasm_simd` `summary.json`（13/13 三端逐位一致） | `7957a679d8576764e717669325170498c3e089dba9cadcbb331e8e441fc6347e` / `4cd3af71...` |
| 成本、IL 与 `tail`：`cost/report.json` / `TEST-051` `opcodes.csv` / `tail/summary.csv` | `5175a1e7b960e0a2bdc100ecc6f02dac1bcf976b20b3fe121694cfb81441b574` / `b02154805020acb72258e97c7f1ef2fe9f8cde63365c6f0caebdde1196ea4403` / `095435b86e986e05d8b2dfa7cd3c2f3a18264b6364e7896d9e83211c5786c54b` |
| 实时 R9 资源 `c11_{R,D}_out.txt`（12/12 + `ParamName` 18/18 + R8×R9）/ `sr_budget_{R,D}.txt` / 纯 C11 外部 SDK 复跑 `observed.txt`（81/81） | `140fe942cbbd96d9f2bdd46808bcd786fd936500d3c5aadf95da23ce83903733` / `cd1c371d0778135748a703dad4fe9e3303f7d6bec7b97194525381211b8a7944` / `60cfff9d1949b98fab35f359d02a5ca617099660367e715abefe7c6f2bf9cff7` |

### Wave 14 核心增量（5 路独立只读对抗复审全获 `SOUND`，`0 P0/P1/P2` 遗留缺陷）

- **W14-1 · `BitConverter` 写入与 `Math{,F}::SinCos` / `ConvertToIntegerNative<T>`（`A1` `+50` + `A4` `+10` = `+60` MATCH，[位转换写](../../src/bcl/net10/bitconverter_write.cpp)、[测试](../../tests/kernel/bcl/wave14_bitconv_math_test.cpp)）：** 落地 13 组 `TryWriteBytes`/`GetBytes` 受认证写入视图（统一接入 `validate_restricted_method` 4 门校验）、`Math{,F}::SinCos` 与 `{Double,Single}::ConvertToIntegerNative<T>`（11 种整数类型 + `FloatingEnvironment` MXCSR 隔离）；新增永久 CTest `kernel.wave14_bitconv_math`。经 `#1265` 复审确认 **`SOUND`**（`DEFECT-W14-T1-1`/`T1-2` 闭合，61/61 对抗探针 + `2,264/2,264` `.NET 10.0.14` 实时差分含恶意 MXCSR 0 偏差）。
- **W14-2 · `Interlocked` / `Volatile` 全 28 重载与纯地址/跨度操作（`A2` `+24` + `A5` `+14` = `+38` MATCH，[跨度地址操作](../../src/bcl/net10/span_address_ops.cpp)、[读视图](../../src/bcl/net10/read_view.h)、[测试](../../tests/kernel/bcl/wave14_atomic_address_test.cpp)）：** 落地 `Interlocked::{Read,And,Or}`、`Volatile::{Read,Write}Barrier` 及 28 项 `Volatile::{Read,Write}` 完整体校验（封堵 `NEW-HUNT-V1/V2/V4` 17/17 变异）、`Guid::EqualsCore`、`Unsafe::{ByteOffset,AddByteOffset}`、`MemoryMarshal::GetReference` 与 `Ascii::IsValidCore`；新增永久 CTest `kernel.wave14_atomic_address`。经 `#1286` 复审确认 **`SOUND`**（0 遗留缺陷，28/28 `Volatile` + 19/19 实时差分全过）。
- **W14-3 · 闭合 `RuntimeType` 反射查询与 `RuntimeHelpers` 辅助（`A3` `+14` MATCH，[测试](../../tests/kernel/bcl/wave14_runtime_type_test.cpp)）：** 落地 `RuntimeHelpers::{Equals,GetObjectValue}` 与闭合只读 `RuntimeType` 查询（`GetInstantiationPublic`/`IsVisible`/`GetDeclaringType`/`IsInstanceOfType`），12 项新增服务全受 `valid_runtime_type_site` 与 `!plan.instances` 门控；新增永久 CTest `kernel.wave14_runtime_type`。经 `#1237` 复审确认 **`SOUND`**（`0 P0/P1`，20+ 类型 `.NET 10.0.14` 脏填充/NaN/GC 压力全匹配）。
- **W14-4 · 通用空借用与 `ref struct` 借用证明器（`A6+A7+A8` `129/129` + `#7` `18/22` 清除，[空借用证明器](../../src/prepare/null_borrows.cpp)、[测试](../../tests/kernel/bcl/wave14_borrow_prover_test.cpp)）：** 在 `null_borrows.cpp` / `borrow.cpp` 闭合 `{ReadOnly,}Memory<T>::get_Span`（`56/56`）、`MemoryExtensions::Trim*`（`28/28`）、`AsSpan`/`ArraySegment`/枚举器（`45/45`）及 `StringBuilder::AppendSpanFormattable` 受限 `out`（`18/22`），并在 `final17b` 彻底封堵 `[P0]` `DEFECT-W14-T4-5`（条件 `zero_args` 仅汇入可空实参 `null_zero`，绝不污染局部 `Unsafe.NullRef<T>()`）；新增永久 CTest `kernel.wave14_borrow_prover`（总 CTest 由 131 增至 **135**，双配 **270/270**）。经 `#1288` 复审确认 **`SOUND`**（8/8 发现全闭合，[ref_fields.ps1](../../tests/kernel/bcl/ref_fields.ps1) `RefFields` 9/9 + `NullableBorrows` 40/40 与 [verify_borrows.ps1](../../tests/kernel/static/verify_borrows.ps1) D+R 零回退）。
- **W14-6 & W14-5/W14-7 · R9 `ParamName` / R8×R9 撤销、Wasm32 12/12 三端 SIMD、协作 SIMD AOT 与单次合并 `product.py`：** 在 `resource_services.cpp` 对齐 `ManifestResourceStream` 全部 `ParamName`/`HResult`/校验优先级（48/48 `.NET 10.0.14` 实时一致，经 `#1216` 复审 `SOUND`）并新增 R8 `host_values` × R9 `seal_profile` 强根撤销验证；新增 [verify_wasm_simd.py](../../tests/kernel/targets/verify_wasm_simd.py) 实证 `Win-x64 == Wasm32 Node == Wasm32 HeadlessChrome/159` 13/13 三端逐位一致；扩充 `verify_cooperative_aot.ps1` 覆盖 `SimdCoopInt`/`SimdCoopFloat` + 恶意 MXCSR `0xdfc0`；补齐 R9 独立解包 ZIP 零仓库依赖回放（`collect.py` `e2722359...` == `gaps.PIN`）并修复 `tests/kernel/cost/matrix.py` `sys.modules["run"]` 冲突，使单次合并 `product.py --stage R9 --symbols --inventory --prior R8 --rollback-tool --performance` 同时产出 `049.members == PARTIAL` 与 `053.{performance,symbols,rollback} == PARTIAL`。

### `final16 -> final17b` 五维迁移仪表板（明确区分 R0..R8 默认宿主与 R9 显式配置，D == R）

| 验证面与宿主配置 | 新增匹配 | 新增直入 IL 声明 | 已清首拒推进至下游 | 新增回退 | 完整场景通过 |
| --- | --- | --- | --- | --- | --- |
| **R0..R8 默认宿主 `surface` 两批（`extra+numeric`，5,322 调用 / 1,779 声明）** | **`+4`**（`3,450 -> 3,454`，`--numeric` `1,844 -> 1,848`） | **`+2`**（`1,126 -> 1,128`，失 `0`） | `0`（`non-ADR` `250 -> 246 [-4]`，`0600058A` 稳守 `102`） | `0`（`DIFFER = 0`） | `3,454 / 5,322`（`1,180` `behavior.MATCH`，`code=7 == 0`，D == R） |
| **R0..R8 默认宿主 `surface` 三批（含 `--core`，8,170 调用 / 3,046 声明）** | **`+112`**（`4,767 -> 4,879`，**Tier A1 `112/112` 全中**：`A1 +50`、`A2 +24`、`A3 +14`、`A4 +10`、`A5 +14`） | **`+41`**（`1,697 -> 1,738`，`behavior.MATCH` **`1,789 -> 1,839 [+50]`**，失 `0`） | **`129/129` `A6+A7+A8` + `18/22` `#7` 清除**（3-batch 非 ADR `721 -> 540 [-181]`，ADR-0032 `2,682 -> 2,751 [+69]`，Cat B `354/354` 100% 保持拒绝） | `0`（`DIFFER = 0`） | **`4,879 / 8,170`**（`--core` **`1,425/2,848`** / **`610`** `direct_all_match` / **`659`** `behavior.MATCH`，`3/3` `recheck.py` 12/12 负控 D == R 全绿） |
| **R0..R8 默认宿主 `installed` / `extensions` / `refcheck` / `ref_fields` / `TEST-050`** | `0` | `0` | `0`（零默认放行蔓延；R5 默认拒 `12/12` R9 资源零步） | `0` | `installed` `188/232`、`extensions` 参数 `320/320`、`readonly_signatures` `45/45`、`refcheck` `37/8/5`、`variance` `20/22`、`RefFields` `9/9`、`NullableBorrows` `40/40`、`TEST-050` `1,042/1,436` + `84/84` 负控（`C# 1–13` 628/628 100%） |
| **R9 `seal_profile(C1/C2)` 公开宿主（纯 C11 实时资源 + `ParamName` + R8×R9 + `SR` 推进，D == R）** | **新增 `ParamName` `18/18` 实时一致（`ResOracle` `12/12` `.NET 10.0.14 == R9-C1 == R9-C2`）+ R8×R9 强根跨 GC 与关闭撤销全绿** | `—` | **`7/7` `SR` 入口稳清 `0x060085E6` 并诚实停于 `0x060000DE`**（`kernel32.dll!GetCurrentProcessorNumberEx` Cat B；0 `0x0600058A` / `SR.UsingResourceKeys()` 绕过） | `0` | `kernel.finalizer_unified` `16/16`、`kernel.tracing_win32_etw` `14/14`、新目录纯 C11 `44/44` R0..R8 零步拒检 + **`81/81`** `.NET 10.0.14` 参照匹配 + `8/8` 硬边界封闭全绿 |

### 同源 `final17b` 全阶段验证实测结果（6 路并行验证 + 5 路独立对抗复审全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final17b` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、归档、隔离安装与文档契约（`@integrator` / `@archive-hygiene`） | 两配置各 **135/135 PASS**（合计 **270/270**，`/W4 /WX` 零警告，较 `final16` 新增 4 项 Wave 14 CTest）；`rules.py` 与 `CMakeLists.txt` 精确同步（113 运行库 + 2 AOT + 155 头 + 135 CTest）；`audit_headers` **115 生产单元**零越层；`audit_archive` + `audit_interface` **113 Win-x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT 泄漏、0 禁用 Advapi/ETW/FS/Env/Net 符号**（全部 7 个 Wave 13/14 `.obj` 经 `dumpbin /symbols` + `/directives` 核验）；`verify_install.py --toolchain msvc --aot-tool --r5-dotnet` **退出 0**；`test_contract_docs.py`、`scripts/check_docs.py --all --toolchain msvc`、`cost` `unittest` **4/4 OK** 与 `release` `unittest` **28/28 OK** |
| 5 路独立只读对抗健全性复审（`@t80-aot-guard` / `@bounds-facts` / `@pinned-trim` / `@borrow-audit`） | **W14-6（`#1216`）：`SOUND`**（`0 P0/P1`，`ParamName` 48/48 实时一致）；**W14-3（`#1237`）：`SOUND`**（`0 P0/P1`，20+ 类型差分全过）；**W14-1（`#1265`）：`SOUND`**（`0 P0/P1/P2`，61/61 探针 + 2,264/2,264 实时差分）；**W14-2（`#1286`）：`SOUND`**（`0 P0/P1/P2`，17/17 `Volatile` 变异全拒 + 28/28 重载）；**W14-4（`#1288`）：`SOUND`**（`0 P0/P1/P2`，8/8 发现全闭合含 `[P0]` `DEFECT-W14-T4-5`） |
| 3 批 `surface` 8,170 行差分（`@eh-flow`） | 两批（`extra+numeric`）**`3,454/5,322 MATCH`（`+4`） / `1,128` `direct_all_match`（`+2`）**；三批（含 `--core`）跃升至 **`4,879/8,170 MATCH`（`+112/112` Tier A1） / `1,839` `behavior.MATCH`（`+50`） / `1,738` `direct_all_match`（`+41`）**（`--core` `1,425/2,848` / `610` `direct` / `659` `behavior`）；`129/129` `A6+A7+A8` + `18/22` `#7` 借用清除保持 100% 完整；`3/3` `recheck.py` D == R（12/12 负控）；`0` 偏差对比 `final17`、`regressions=0`、`differ=0`、`direct_il_lost=0`、`code=7=0`、`stage9_faults=0`、`Cat B` `354/354` 零蔓延 |
| Wasm32 **12/12** 全矩阵（`@wasm-verify`，Node v26.15.1 + HeadlessChrome/159） | **12/12 100% PASS**（`-Wall -Wextra -Werror -fwasm-exceptions` 0 告警，`FROZEN_CACHE` `libc.a` 未动）：`verify_wasm`、`verify_wasm_graph`（**111 单元 / 111 对象 / 5 包文件 / 仅 `ncr_query`**，6 个 Wave 13/14 `.o` 经 `llvm-nm -u` 确认 0 禁用 OS/Emscripten 符号）、`verify_wasm_objects`、**`verify_wasm_ctests` 46/46 核心 CTest（Node + Chrome）**、`verify_values_wasm`、`verify_profile_wasm`（R9 `NCR_UNSUPPORTED`）、`verify_timer_wasm`、`verify_wasm --aot-tool`、`compat/relink.py`（**42/42 Win-x64 + 12/12 实测 Wasm32 `.o` Node 重链**）、`verify_target_layout` D+R，以及新增 **`verify_wasm_simd.py` 三端逐位 `Win-x64 == Node == HeadlessChrome/159` `13/13` PARITY 全绿** |
| R5、`TEST-050`、`TEST-078`、`refcheck`、`ref_fields` 与实时 R9 资源 / `SR` 推进（`@r5-blocker-trace`） | `installed.py` **188/232**（44/44 稳指 `060039E8`，`test_installed` 6/6，`test_evidence` 3/3）；`extensions.py` 参数 **320/320**；`readonly_signatures` **45/45**；`refcheck` 原件与重建均 **37/8/5（`warm 14/14`，`Dict` `11000eb9`）**；`variance` **20/22**；`ref_fields.ps1` **`RefFields` 9/9 + `NullableBorrows` 40/40**；**TEST-050** `trio` 与 `five` 均 **1,042/1,436 + 84/84 负控**（`C# 1–13` **628/628 100.0%**）；纯 C11 R9 C1/C2 **`ResOracle` 12/12 `.NET 10.0.14` 逐位一致**（含 `ParamName` 18/18 与 R8×R9 强根撤销，R5 默认 12/12 零步拒绝），**`7/7` R9 C2 `SR` 入口全清 `0x060085E6 -> 0x060000DE`**（0 `0x0600058A`/`SR.UsingResourceKeys()` 绕过） |
| R6、`TEST-051`、`tail`、R7/R9 与独立纯 C11 复跑（`@t80-wait-oracle`，0 私有头） | **R6（D+R）：** `static/verify_borrows`（3/3 负控 + 11/11 混调/压测/NCB1 篡改）、`static/verify`（76 变异）、`static/shapes` **36/36**、`cost/run.py`（`BM-101 100.722 ns/op`、`BM-102 105.450 us`，**14 项拒检 OK**）、`ncr_aot.exe` B-1 **`4/4` 正例（含 SIMD `SimdVector128Sum` + `SimdFloatRoot` `NCB1`，D==R 逐字节一致）+ `30/30` 负控（含 R9 清单资源拒检）**。**`TEST-051`（D+R）：** **`218/219` 执行**（`notExecuted=['FE19']`，经 `#1199` 确认 `.NET 10.0.14` `InvalidProgramException` 语义锁）、`alternatives 5/5 RETURNED`、`MFE06 = RETURNED`、`isolated.Indirect = prepare/BadImage`。**`tail`（D+R）：** **40/40 PASS**。**R7/R9/W13/W14（D+R）：** **70/70** 专项 CTest、`drain/verify`、**扩充 `verify_cooperative_aot`（`Interior` + `SimdCoopInt` 31 方法/3,096 步 + `SimdCoopFloat` 104 方法/78,643 步 + 恶意 MXCSR `0xdfc0` 保全）**、`sdk/verify_consumer`、`verify_deferred` **96/96**、`verify_cwt_lifetime` **22/22**、`kernel.finalizer_unified` **16/16**、`kernel.tracing_win32_etw` **14/14**。**新目录纯 C11 复跑（`0` 私有头，D == R 逐字节一致）：** **`44/44`** R0..R8 零步拒检 + R9 C1/C2 + `8/8` 硬边界封闭 + **`81/81`** `.NET 10.0.14` 参照匹配（含 18 项 Wave 14） |
| 跨目标基准矩阵、多目标 Release SDK、R8/R9 打包、独立 R9 回放与单次合并 `product.py`（`@spec-audit`） | **`cost/matrix.py`（`WIN-20261229XKT`）：** `84` 独立进程 + **16 项拒检 OK**（`budgets_approved=False`，`cost` `unittest` **4/4 OK**）：Win-x64 R1 `107.63 ns/op`、AOT clamp `643.79 ns/op`、R9 C1 `932.42 ns/op`（`1.49x`）/ C2 `1033.83 ns/op`（`1.65x`）、Wasm32 interp `74.65 ns/op` / AOT `193.36 ns/op`。**多目标 `release_sdk.py`：** **`NovaCLR-wasm32-Release.zip`**（2,143,240 B，**111/111** 动态对象仅 `ncr_query`，Node + Chrome PASS）；**`NovaCLR-win-x64-Release.zip`**（39,642,821 B，115 单元 / 113 对象仅 `ncr_query`）+ **`PrivateSymbols.zip`**（16,163,040 B）+ `verify` EXIT 0 + UTF-8 `源文件 tree` `symbolize.py` 诚实退出 3（Debug 重定位 `api.cpp:699`）。**打包、独立 R9 回放与合并产品评审：** `novaclr-r8-final17b.zip`（**966 项 / 943 源**）+ `novaclr-r9-final17b.zip`（**1,011 项 / 988 源**，`R9 - R8 = 45`，`test_pack` **26/26**）；**独立解包 R9 ZIP 零仓库依赖回放 PASS**（`collect.py` `e2722359...` == `gaps.PIN`、`upstream.py`、`measure.py`、`test_measure.py` 全部退出 0）；**单次合并 `product.py --stage R9 --symbols --inventory --prior R8 --rollback-tool --performance`** 诚实 **exit 3**（`release=False`，1,011 项，**11 项未闭合**，同时满足 **`049.members == PARTIAL`** [`54,602` 成员] 与 **`053.{performance,symbols,rollback} == PARTIAL`**）；`test_product` **12/12**、`test_release_sdk` **10/10**、`release` **28/28** 全绿 |

*诚实边界与证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* 三批 `surface` 余下 `3,291` 条拒绝中，`2,751` 条（83.6%）为 R0..R8 默认封闭的 ADR-0032 `060039E8`，其余 `540` 条非 ADR-0032 已完整盘点为 **`354` 条严格受 ADR/政策门控的 Cat B**（`136` `PINNED` 局部、`102` `0600058A` 环境变量、`48` `FormatFloat`/`FormatDecimal` 裸指针+SR、`23` 反射 QCall/MD-array、`16` 裸指针/固定缓冲、`12` 全球化/时钟、`12` 用户非安全重解释、`5` OS 线程/栈探测）与 **`186` 条仍位于 `060039E8` 或 Cat B 上游的 Tier A2**；`TEST-050` 余下 `50` 条非 ADR-0032（`30` `0600402E` `Lock::TryEnterSlow` + `20` `0600058A`）、`refcheck` `Dict` `0x11000EB9`（`PINNED` + `BCryptGenRandom` + `060039E8`）、R9 C2 `SR` 下游 `0x060000DE`（`kernel32.dll!GetCurrentProcessorNumberEx` + `SharedArrayPool<T>` 拓扑/QPC/文化/FS 链）均经 Stage 14.0 实证确认为 Cat B；`TEST-051` 唯一未执行编码 `FE19 no.` 经 `#1199` 实证为与 `.NET 10.0.14` CoreCLR（`InvalidProgramException`）一致的语义锁（`0/172` BCL 出现），`isolated.Indirect` 为有意负控；`product.py` 11 项发布判据（`release=False`）如实保留。**作者自检**为集成者双配 270/270 CTest 与 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet`；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 复跑（`0` 私有头，81/81）与 5 路独立对抗复审；**独立接手**尚待无先验上下文的第三方完成签署。基础提交为已推送的 **`1c7f066`**（`main`/`origin/main`），Wave 14 `final17b` 与本轮文档同步改动保留于工作树待用户显式指示提交/推送；保留未跟踪哨兵文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，`6,738` 个非 `docs/` 文件由 `archive-hygiene` 独立核验零漂移。

## 2027-01-01 Wave 13 纯软件 SIMD / `System.Numerics`（[ADR-0033](../adr/0033-simd-software.md)）与 R9 受控内存嵌入清单资源（[ADR-0034](../adr/0034-r9-resources.md)）全阶段同源复验（final16）

Windows x64 工作树作者自检、独立纯 C11 新目录隔离复跑、**4 路独立只读对抗健全性复审**（Track A1 `#1137`、Track A2 `#1181`、Track A3 `#1180`、Track B1+B2 `#1182`）与 6 路并行只读验证（`#1179`、`#1183`–`#1186`、`#1188`），MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / pack 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror -fwasm-exceptions`）、Node v26.15.1 与 HeadlessChrome/159.0.0.0。本轮基于已推送洁净基线提交 **`b428688`**（`main`/`origin/main`，对应 Wave 10–12 `final15b`；Wave 13 `final16` 改动当前保留于工作树待用户显式指示提交，未执行 `git commit`/`push`；未跟踪哨兵文件 `src/interp/内部 header.h` 14 B `aecb9819...` 保持未改动且未提交）。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final16` 原子合入全部 5 份 Stage 13.2B 修复补丁并冻结同源双配置 SDK（`final16/源文件 tree` 与仓库 **404/404** 实测源码文件逐字节一致，`include/novaclr/api.h` `af03ea36...` 与 [ADR-0032](../adr/0032-finalization.md) `b572e2dd...` 保持逐字节不变），独立执行 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0、`tests/kernel/test_contract_docs.py` 退出 0、`unittest discover -s tests/kernel/release` **26/26 OK**。全部 **4/4 Wave 13 独立对抗复审**确认 **`SOUND`**（Stage 13.2 **13/13** 审计缺陷全部闭合，0 遗留缺陷）；三批 `surface` 达到 **`4,767 / 8,170 MATCH`（较 `final15b` `+419`，其中 `System.Numerics` 达到 `423 / 423 = 100.0%` 调用 / `221 / 221 = 100.0%` 声明全匹配） / `1,697` `direct_all_match`（较 `final15b` `+217`）**（0 `DIFFER`、0 回退、0 `code=7`、0 Stage-9 故障、D == R）；R0 至 R8 默认宿主维持封闭零蔓延（`installed` 188/232、`TEST-050` 1,042/1,436、`0600058A` 稳守 `102`），Win-x64 R9 `seal_profile` 实测纯 C11 嵌入清单资源 **`11/11`** 与 `.NET 10.0.14` 逐位一致且 **`7/7` `SR` 入口全数清除 `0x060085E6` 并诚实推进至 `0x060000DE`**（0 `0x0600058A` / `SR.UsingResourceKeys()` 绕过）；`product.py --stage R9 --performance` 诚实报告退出 3 / `release=False` / 11 项发布判据未闭合（`053.{performance,symbols,rollback}=PARTIAL`）；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 基线提交 `b428688` 上同源树（`final16/源文件 tree` == `E:\NoveCLR` 404 文件；非 `docs/` 冻结基线 6,728 文件） | `9c762a676445bb34900521b45abba9434db3aace39697c8ba5182fd4d45046c3` |
| Debug 安装库 `迁移 SDK Debug/lib/novaclr.lib`（143,323,374 B，111 x64 对象） | `55e75f10e750102c43d9761d960898189a1cf79425779199285c97916d8f9d42` |
| Release 安装库 `迁移 SDK Release/lib/novaclr.lib`（58,993,572 B，111 x64 对象） | `d6d0effcb15217cf05dff7f0692b87841766f4c05d5ba228fd09705f01f0e2e7` |
| 安装公开头 `include/novaclr/api.h`（16,164 B，R9 `NCR_ApiR9`，与 `final11`..`final15b` 一致） | `af03ea36be350f3eb605a8e224ae4fc0cf3c8afcf9fc863155de64e954935561` |
| 已采纳决策文档 `docs/adr/0032-finalization.md`（不变） / `0033-simd-software.md` / `0034-r9-resources.md` | `b572e2dd983333f2a4f64fc0c677e7441dfc35b2c771b77fc89f3d396fcf13e3` / `da45456db5e01e613a61f73e2703355250dce7940603ef1c40dd93f971e05574` / `c174ab5ed0f490b868047b14fd45a96aaee8972b21b1c9e88c7c7211369af2a6` |
| Debug / Release 离线工具 `ncr_aot.exe`（10,246,656 B / 2,219,520 B） | `b3620651d7d99cf93a54661f9c2fc9725ac09cad6707850e26544b2c780c5504` / `57fcef67d62dc8574f92270854ca70921f07b42a35ba34543910f10171a5da5b` |
| 默认联验 `installed-joint/installed.json` / `obs/rows.csv`（`rows.csv` 与 `final11`..`final15b` 一致） | `6db309d234e239b4e52304fe2d2b134c1d71db1b65a19ee2526b1371d4cc747f` / `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra-real/extensions.json` / `variance` `results.tsv` / `readonly_signatures` `actual.tsv` | `6a4e6b18a66980355236ce9436f9cc58d80c71b9f9944f2e224bd5540e532b10` / `4ab8c57a19f797cac985705237bf07e68f05c626fdf79fb9565dbfdb0647cb34` / `ea7d817d2e52c274d13879439e4ac426c4ffce6e465d7a07e84928b85981c274` |
| `refcheck` 原件 / 重建 `identity.json`（`rows.csv` `5459e0cc...` 与 `final11`..`final15b` 一致） | `478fe825c0bd3083379f39b42a8cee7fb12c5c0842d297394c9832dcda1d3fef` / `a2e2904203b47be9822cb0620ce0a2f3d718997a87497dd546c488469599fed4` |
| TEST-050 `trio/summary.json` / `five/summary.json`（与 `final11`..`final15b` 一致） | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` |
| `surface` `--extra` Release / Debug `summary.json` | `60b9ec3056cddc975f162d544c010b800c23b64335aa1713a0b8a965744f4817` / `8c74246390494b153645d4260f3ed9cfe769452fd3a08c7894d8f92e08e6c498` |
| `surface` `--numeric` Release / Debug `summary.json` | `d2faa1df69162469c3108a6a07a489a59ead6bf3296ab10973e01a7a20ce0a18` / `50bb5743e76d457e35ac166457a2efd5d2a3d53bf4c32d50d88d79964d214d30` |
| `surface` `--core` Release / Debug `summary.json`（1,267 声明 / 2,848 调用，`+419 MATCH` / `+217 decl`） | `57de9f9764cae8d67f44d6f00587a3d1bae5d595fe5b59c96b6fabfa1048a1b7` / `17f40027620e1d211b43164f4c3a20212671f25f7f3138c01f30bcf13de3ce42` |
| `surface` `combine-2batch-{Release,Debug}.json` | `3163d65a6e3f5b0ddb7d747c9ceb25d6bc43b8a1d5ad268f1614bef4cad22b82` / `d234645504df3f7a64bce63c905496a79387190b12b26d66ea60b155501a353f` |
| `surface` `combine-3batch-{Release,Debug}.json` / `transition-final15b-to-final16.json` | `79e838ce918e91e0110ebe9b7d7ba1ca99a56401c9af6f03a953c33a55bea05d` / `322742dbde8ecea3af2ab8a23f9ca920c92cb54f406e8863c7630ab9b4d352a5` / `23860c551a9055800f6aa022255fa72cf6e4e728cf0d82af2808dad2534633eb` |
| R8 本地包 `novaclr-r8-final16.zip`（958 项 / 935 源） / R9 本地包 `novaclr-r9-final16.zip`（984 项 / 961 源） | `efca9d60598ba6102419035e36127861eba72441136fc69fddb87d6fccb9e62b` / `e4495bcbc7903de452f3dbacb0879f82d5c18729b95b0180109bb2d62634ed09` |
| Win-x64 发行包 `NovaCLR-win-x64-Release.zip`（38,657,407 B） / `PrivateSymbols.zip`（15,708,682 B） / `symbolization.json` | `8ffcf9f1c067478fcfd195743eaa8ff4fe2cc5168bb263b581254fab73c9d73e` / `22a3d0f914a9e0cb2979cb46f9bb1ee7a64aa1f7387d5309d8f70fdf5489672c` / `361a511fd741a4d7534981cf73c0d6485e5534173cd4fdfc31b05a1712bc0bf5` |
| Wasm32 发行包 `NovaCLR-wasm32-Release.zip`（2,045,463 B，13 项，109 对象仅 `ncr_query`） | `90fe281c15138e39f2c1cdf290c075629e098c10fae3a7be8b7c8de3809d84d3` |
| 跨目标基准矩阵 `matrix-final16/matrix.json`（1,952,926 B） / `product-r9/product.json` | `56ff5278da4729df1b7d77365ec4b6d39efb11c841083ae5d33fa7e6db6bfde0` / `0fe197b29ce36b8fc2de83e43a58800f0469fa1d6c4a957a6eeb146959aa9ed1` |
| Wasm32 主构建 `libnovaclr.a`（6,499,784 B，109 对象） / `values.wasm` / `profile.wasm` / `timer.wasm` | `dd08fa065854c4359b41fc717136fd5dc57cce966d2fb51b3a6f0efcab326b97` / `26e83938...` / `aece4156...` / `8f7a6ee0...` |
| 成本、IL 与 `tail`：`cost/report.json` / `TEST-051` `opcodes.csv` / `tail/summary.csv` | `2d085af9138b7ea5e190d77e804c59d569923dfdc8e4992b03bfcde828b85e7f` / `b02154805020acb72258e97c7f1ef2fe9f8cde63365c6f0caebdde1196ea4403` / `095435b86e986e05d8b2dfa7cd3c2f3a18264b6364e7896d9e83211c5786c54b` |
| 实时 R9 资源参照 `c11_{R,D}_out.txt` / `sr_budget_{R,D}.txt` / 独立纯 C11 复跑 `observed-{R,D}.txt`（D == R） | `930e90e32415470a09efd9921d8490f1646f0366c0a09d4e8298756f16313b92` / `cd1c371d0778135748a703dad4fe9e3303f7d6bec7b97194525381211b8a7944` / `6f82c2782ab522f301e97e3810f98f65279697506cdd4338b8d8ced8d9523e05` |

### Wave 13 核心增量（4 路独立只读对抗复审全获 `SOUND`；Stage 13.2 `13/13` 缺陷全部闭合）

- **Track A1 · 跨目标 SIMD 布局、堆对齐与块拷贝（[ADR-0033](../adr/0033-simd-software.md)）：** 在 `managed_layout.cpp`、`precise_heap.cpp`、`block_ops.cpp` 与 `target_layout.cpp` 解除 `{4,8}` 固定向量硬阻断并采用与 CoreCLR 一致的 `effective_heap_alignment = min(align, 8)` / `array_prefix = 8`，完整支撑 `Vector64<T>`（8 B）、`Vector128<T>`（16 B）、`Nullable<Vector64/128<T>>`、数组、装箱、`cpobj` 及全部 7 种 `System.Numerics` 结构体在 Win-x64 与 Wasm32 上与 `.NET 10.0.14` x64/x86 参照逐位一致；严格保持 12 基元 `IsSupported` 白名单与 `Auto`/`Explicit`/`ObjectData > 8` 负控。经 `#1137` 复审确认 **`SOUND`**（0 缺陷，17 种不支持类型 + `0x0f` 全拒）。
- **Track A2 · 确定性纯软件 SIMD 内建与 `BelowUnsigned` 格加固（[SIMD 视图](../../src/bcl/net10/simd_views.cpp)）：** 落地纯软件 IEEE-754 `Vector64<T>`/`Vector128<T>` 与 `System.Numerics` 通道内建、x64 `FloatingEnvironment` MXCSR 隔离、`Vector3` 12 B -> 16 B 严格零填充第 4 通道与受检 `ByRef` 访问，同时在 `checked.h`/`facts.cpp`/`verify.cpp`/`plan_graph.h`/`field_facts.cpp` 加固 `BelowUnsigned` 格并适配目标指针宽度的 `nint`/`nuint` 通道数；新增永久 CTest `kernel.simd_core`（[测试](../../tests/kernel/bcl/simd_core_test.cpp)）。经 `#1181` 复审确认 **`SOUND`**（`DEFECT-A2-1`..`A2-5` + `SimdLaneGet` 全部闭合；7/7 + 5/5 攻击面全拒、`103` 元素 / `512,000` 三元组格穷举 0 失败、AOT v8 证明敏感度实证通过）。
- **Track A3 · `Matrix3x2`/`Matrix4x4` 视图与只读写摘要传播（[矩阵视图](../../src/bcl/net10/matrix_views.cpp)）：** 落地 `Matrix3x2`/`Matrix4x4` ↔ `Impl` 受认证视图与 `valid_matrix_view_body` 完整体校验，并在 `write_summary.{h,cpp}` / `write_analysis.cpp` 支持 `AsROImpl` 只读借用传播与 `simd_lane_get_referent`，将全部 `14/14` `System.Numerics.*.Equals(T)` 推至 `MATCH`（实现 **`System.Numerics` `423/423` [`100.0%`] 全量匹配**）；新增永久 CTest `kernel.matrix_views`（[测试](../../tests/kernel/bcl/matrix_views_test.cpp)）。经 `#1180` 复审确认 **`SOUND`**（`DEFECT-A3-1` `[P0]` 12/12 攻击全拒 + `DEFECT-A3-2` `[P1]` `readonly` 字段/结构体全通 + 50/50 新增对抗探针全绿）。
- **Track B1 + B2 · R9 专属纯内存嵌入清单资源服务（[ADR-0034](../adr/0034-r9-resources.md)、[资源服务](../../src/bcl/net10/resource_services.cpp)）：** 仅在 Win-x64 `NCR_ApiR9::seal_profile` 下基于既有 `ManifestResource` 与 `ResourceWindow`/`ResourceWindows` 开放 `RuntimeAssembly::GetManifestResourceStream(string)`（`0x060085E6`）及同类有界只读嵌入流/名称/元数据服务（12 项高位隔离标签 `0x800003xx`，7 类托管异常与虚 `GetBaseException()` 闭环，chunk-0 前预检 + `ceil(to_copy/16384)` 步数预扣，零磁盘/网络/卫星/`0x0600058A` 绕过，零 `api.h` 改动）；新增永久 CTest `kernel.r9_manifest_resources`（[测试](../../tests/kernel/bcl/r9_manifest_resources_test.cpp)，总 CTest 由 128 增至 **131**，双配 **262/262**）。经 `#1182` 复审确认 **`SOUND`**（`DEFECT-B1-1` + `DEFECT-B2-1`..`B2-5` 6/6 全部闭合；`resource_services.cpp.obj` 0 禁用 OS/ETW/FS/Env/Net 符号）。

### `final15b -> final16` 五维迁移仪表板（明确区分 R0..R8 默认宿主与 R9 显式配置，D == R）

| 验证面与宿主配置 | 新增匹配 | 新增直入 IL 声明 | 已清首拒推进至下游 | 新增回退 | 完整场景通过 |
| --- | --- | --- | --- | --- | --- |
| **R0..R8 默认宿主 `surface` 两批（`extra+numeric`，5,322 调用 / 1,779 声明）** | `0`（稳守 `3,450`，较 `final2` `+921`） | `0`（稳守 `1,126`，失 `0`） | `0`（`non-ADR` 稳守 `250`，`0600058A` 稳守 `102`） | `0`（`DIFFER = 0`） | `3,450 / 5,322`（`code=7 == 0`，`stage9_faults == 0`，D == R） |
| **R0..R8 默认宿主 `surface` 三批（含 `--core`，8,170 调用 / 3,046 声明）** | **`+419`**（`4,348 -> 4,767`，其中 `System.Numerics` **`423/423` = `100.0%`** 全匹配：`Vector3` `87/87`、`Vector2` `86/86`、`Vector4` `86/86`、`Matrix4x4` `51/51`、`Matrix3x2` `49/49`、`Quaternion` `48/48`、`Plane` `16/16`） | **`+217`**（`1,480 -> 1,697`，失 `0`） | **`40`** 条（3-batch 非 ADR `1,100 -> 721 [-379]`，ADR-0032 `2,722 -> 2,682 [-40]`，`adr_to_match = 0`，`0600058A` 稳守 `102`） | `0`（`DIFFER = 0`） | **`4,767 / 8,170`**（`--core` **`1,317/2,848`** / **`571`** `direct_all_match`，`3/3` `recheck.py` 12/12 负控 D == R 全绿） |
| **R0..R8 默认宿主 `installed` / `extensions` / `refcheck` / `TEST-050`** | `0` | `0` | `0`（零默认放行蔓延；R5 默认拒 `11/11` R9 资源零步） | `0` | `installed` `188/232`、`extensions` 参数 `320/320`、`readonly_signatures` `45/45`、`refcheck` `37/8/5`、`variance` `20/22`、`TEST-050` `1,042/1,436` + `84/84` 负控（`C# 1–13` 628/628 100%） |
| **R9 `seal_profile(C1/C2)` 公开宿主（纯 C11 实时资源 + `SR` 推进，D == R）** | **新增 `ResOracle` `11/11` `.NET 10.0.14 == R9-C1 == R9-C2` 逐位一致**（含嵌入 NUL/代理项返 `null`、6 类异常 + 虚 `GetBaseException()`、步数预扣） | `—` | **7/7 `SR` 入口全清 `0x060085E6` 并诚实推进至 `0x060000DE`**（`Fill::BadStart/BadCount`、`Transfer::Mismatch/Reliable`、`Release-START`、`ParamsSpanIntFull`、`S00002`；0 `0x0600058A` / `SR.UsingResourceKeys()` 绕过） | `0` | `kernel.finalizer_unified` `16/16`、`kernel.tracing_win32_etw` `14/14`、新目录纯 C11 `42/42` R0..R8 零步拒检 + `61/61` `.NET 10.0.14` 参照匹配 + `8/8` 硬边界封闭全绿 |

### 同源 `final16` 全阶段验证实测结果（6 路并行验证 + 4 路独立对抗复审全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final16` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、归档、隔离安装与文档契约（`@integrator` / `@archive-hygiene`） | 两配置各 **131/131 PASS**（合计 **262/262**，`/W4 /WX` 零警告，较 `final15b` 新增 3 项：`kernel.simd_core`、`kernel.matrix_views`、`kernel.r9_manifest_resources`）；`rules.py` 与 `CMakeLists.txt` 精确同步（111 运行库 + 2 AOT + 153 头 + 131 CTest）；`audit_headers` **113 生产单元**零越层；`audit_archive` + `audit_interface` **111 x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT 泄漏、0 禁用 Advapi/ETW/FS/Env/Net 符号**（`simd_views.cpp.obj` / `matrix_views.cpp.obj` / `resource_services.cpp.obj` 经 `dumpbin /symbols` + `/directives` 核验）；`verify_install.py --toolchain msvc --aot-tool --r5-dotnet` **退出 0**；`test_contract_docs.py`、`scripts/check_docs.py --all --toolchain msvc` 与 `release` `unittest` **26/26 OK** |
| 4 路独立只读对抗健全性复审（`@borrow-audit` / `@bounds-facts` / `@pinned-trim` / `@t80-aot-guard`） | **Track A1（`#1137`）：`SOUND`**（0 缺陷，Win-x64 + Wasm32 对齐与 `.NET 10.0.14` x64/x86 一致）；**Track A2（`#1181`）：`SOUND`**（5/5 闭合 + `SimdLaneGet`、`512,000` 三元组格穷举 0 失败、AOT v8 证明通过）；**Track A3（`#1180`）：`SOUND`**（2/2 闭合含 `[P0]` 12/12 全拒 + `readonly` 字段全通 + 50/50 探针全绿）；**Track B1+B2（`#1182`）：`SOUND`**（6/6 闭合、0 禁用 OS 符号）；**Wave 13 13/13 缺陷全部闭合** |
| 3 批 `surface` 8,170 行差分（`@eh-flow`） | 两批（`extra+numeric`）稳守 **`3,450/5,322 MATCH` / `1,126` `direct_all_match`**；三批（含 `--core`）跃升至 **`4,767/8,170 MATCH`（`+419` vs `final15b`） / `1,697` `direct_all_match`（`+217`）**（`--core` `1,317/2,848` / `571`；**`System.Numerics` `423/423` [`100.0%`] / `221/221` 声明全匹配**）；`3/3` `recheck.py` D == R（12/12 负控）；`regressions=0`、`differ=0`、`direct_il_lost=0`、`code=7=0`、`stage9_faults=0`、`0600058A` 稳守 `102`（0 政策蔓延） |
| Wasm32 11/11 全矩阵（`@wasm-verify`，Node v26.15.1 + HeadlessChrome/159） | **11/11 100% PASS**（`-Wall -Wextra -Werror -fwasm-exceptions` 0 告警，`FROZEN_CACHE` `libc.a` 未动）：`verify_wasm`、`verify_wasm_graph`（**109 单元 / 109 对象 / 5 包文件 / 仅 `ncr_query`**，`simd_views`/`matrix_views`/`resource_services` 0 OS/Emscripten 符号）、`verify_wasm_objects`、**`verify_wasm_ctests` 46/46 核心 CTest（Node + Chrome，含 `facts` 格测试）**、`verify_values_wasm`、`verify_profile_wasm`（R9 `NCR_UNSUPPORTED`）、`verify_timer_wasm`、`verify_wasm --aot-tool`、`compat/relink.py`（**42/42 Win-x64 + 4/4 Wasm32 布局 + 12/12 实测 Wasm32 `.o` Node 重链**）、`verify_target_layout` D+R（含 `Vector64`/`Vector128`/`Nullable<Vector128>`/`cpobj` 对照 `.NET 10.0.14` x64+x86，`failures=[]`） |
| R5、`TEST-050`、`refcheck`、`variance` 与实时 R9 资源 / `SR` 推进（`@r5-blocker-trace`） | `installed.py` **188/232**（44/44 稳指 `060039E8`，`rows.csv` 与 `final11`..`final15b` 一致，`test_installed` 6/6，`test_evidence` 3/3）；`extensions.py` 参数 **320/320**；`readonly_signatures` **45/45**；`refcheck` 原件与重建均 **37/8/5（`warm 14/14`，`Dict` `11000eb9`）**；`variance` **20/22**；**TEST-050** `trio` 与 `five` 均 **1,042/1,436 + 84/84 负控**（`C# 1–13` **628/628 100.0%**，与 `final15b` 逐字节一致）；纯 C11 R9 C1/C2 **`ResOracle` 11/11 `.NET 10.0.14` 逐位一致**（R5 默认 11/11 零步拒绝），**`7/7` R9 C2 `SR` 入口全清 `0x060085E6 -> 0x060000DE`**（0 `0x0600058A`/`SR.UsingResourceKeys()` 绕过） |
| R6、`TEST-051`、`tail`、R7/R9 与独立纯 C11 复跑（`@t80-wait-oracle`，0 私有头） | **R6（D+R）：** `static/verify`（76 变异）、`static/shapes` **36/36**、`cost/run.py`（`BM-101 100.691 ns/op`、`BM-102 98.900 us`、`BM-103 6.237/9.327 us`，**14 项拒检 OK**）、`ncr_aot.exe` B-1 **`4/4` 正例（含纯软件 SIMD `SimdVector128Sum` + `SimdFloatRoot` `Vector4`/`Matrix4x4` `NCB1`，D==R 逐字节一致 `protocol=3`/`0u,0u,0u`）+ `30/30` 负控（含 R9 清单资源拒检）**。**`TEST-051`（D+R）：** `83 scalar, 218 checked, 218/219 executed, notExecuted=['FE19'], lateRejections=[]`，**`alternatives 5/5 RETURNED`**、`MFE06 = RETURNED`、`isolated.Indirect = prepare/BadImage`。**`tail`（D+R）：** **40/40 PASS**。**R7/R9（D+R）：** **62/62** 专项 CTest、`drain/verify`、`verify_cooperative_aot`、`sdk/verify_consumer`、`verify_deferred` **96/96**、`verify_cwt_lifetime` **22/22**、`kernel.finalizer_unified` **16/16**、`kernel.tracing_win32_etw` **14/14**。**新目录纯 C11 复跑（`0` 私有头，D == R 逐字节一致）：** **`42/42`** R0..R8 零步拒检 + R9 C1/C2 + `8/8` 硬边界封闭 + **`61/61`** `.NET 10.0.14` 参照匹配 |
| 跨目标基准矩阵、多目标 Release SDK、R8/R9 打包与 `product.py`（`@spec-audit`） | **`cost/matrix.py`（`WIN-20261229XKT`）：** `84` 独立进程 + **16 项拒检 OK**（`budgets_approved=False`）：Win-x64 R1 `139.922 ns/op`、AOT clamp `594.057 ns/op`、R9 C1 `1014.755 ns/op`（`1.64x`）/ C2 `960.167 ns/op`（`1.56x`）、Wasm32 interp `98.911 ns/op` / AOT `194.170 ns/op`。**多目标 `release_sdk.py`：** **`NovaCLR-wasm32-Release.zip`**（2,045,463 B，**109/109** 动态对象仅 `ncr_query`，0 开发路径残留，异地 `moved SDK` Node + Chrome PASS）；**`NovaCLR-win-x64-Release.zip`**（38,657,407 B，113 单元 / 111 对象仅 `ncr_query`）+ **`PrivateSymbols.zip`**（15,708,682 B）+ `verify` EXIT 0 + UTF-8 `源文件 tree` `symbolize.py` 诚实退出 3（Debug 重定位 `api.cpp:699`）。**打包与产品评审：** `novaclr-r8-final16.zip`（**958 项 / 935 源**）+ `novaclr-r9-final16.zip`（**984 项 / 961 源**，`R9 - R8 = 26` 含 `ADR-0033`/`ADR-0034`，`test_pack` **24/24**）；`product.py --stage R9 --performance` 诚实 **exit 3**（`release=False`，984 项，**11 项未闭合**：`053.{performance,symbols,rollback,inputs,deployment,licenses,safety}=PARTIAL`，`049.members`/`053.{upstream,application,approval}=MISSING`）；`test_product` **11/11**、`test_release_sdk` **10/10**、`cost` **3/3**、`release` **26/26** 全绿 |

*诚实边界与证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* 三批 `surface` 余下 `3,403` 条拒绝中，`2,682` 条（78.8%）为 R0..R8 默认封闭的 ADR-0032 `060039E8`，其余 `721` 条非 ADR-0032 已清除全部 `System.Numerics` 向量/矩阵阻塞（`423/423` 全匹配），现集中于 OS 环境变量 `0600058A`（102c）、ICU/NLS/P/Invoke 与裸指针修饰签名（`11000374` 76c、`110005CE`/`088D`/`05D0`/`088E`、`060038A8` 等）及 `{ReadOnly,}Memory<T>::get_Span`/`AsSpan`/`StringBuilder::AppendSpanFormattable`/`PickPivotAndPartition` 等多态借用与深层平台边界；R9 C2 下游 `SR` 链清除 `0x060085E6` 后诚实停于 `0x060000DE`（及 `SharedArrayPool<T>` OS 拓扑与计时）；其余硬边界（`FE19 no.`、`0x0600402E` `Lock`、硬封闭 `PinningRequired`/`ComInteropRequired`、`IsHardwareAccelerated == false`）及 `product.py` 11 项发布判据（`release=False`）均如实保留。**作者自检**为集成者双配 262/262 CTest 与 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet`；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 复跑（`0` 私有头）与 4 路独立对抗复审；**独立接手**尚待无先验上下文的第三方完成签署。基础提交为已推送的 **`b428688`**（`main`/`origin/main`），Wave 13 `final16` 与本轮文档同步改动保留于工作树待用户显式指示提交；保留未跟踪文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，`6,728` 个非 `docs/` 文件由 `archive-hygiene` 独立核验零漂移。

## 2027-01-01 Wave 12 通用能力收口（`ReadOnlySpan` 跨调用检索、`RuntimeType` 元数据查询、`Unsafe` 地址比较/偏移、动态数组赋值加固）与全阶段同源复验（final15b）

Windows x64 工作树作者自检、独立纯 C11 新目录隔离复跑、**4 路独立只读健全性复审**（W12-1 `#1100`、W12-2 `#1081`、W12-3 `#1078`、W12-4 `#1080`）与 6 路并行只读验证（`#1099`、`#1101`–`#1105`），MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / pack 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror -fwasm-exceptions`）、Node v26.15.1 与 HeadlessChrome/159.0.0.0。本轮继续基于 Wave 9 本地洁净基线提交 **`8685876`**（`main`/`origin/main`，对应 `final11` 单内核 R0–R9 基线；Wave 10–12 `final15b` 改动当前保留于工作树待用户显式指示提交；未跟踪哨兵文件 `src/interp/内部 header.h` 14 B `aecb9819...` 保持未改动且未提交）。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final15b` 整合 `DEFECT-W12-1-7` 最终微修并冻结同源双配置 SDK（`source-{Debug,Release}.json` **395 文件**摘要完全一致，`include/novaclr/api.h` `af03ea36...` 与已采纳的 [ADR-0032](../adr/0032-finalization.md) `b572e2dd...` 保持逐字节不变），独立执行 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0、`tests/kernel/test_contract_docs.py` 退出 0。全部 **4/4 Wave 12 独立健全性复审**确认 **`SOUND`**（Wave 12 **14/14** 审计发现全部闭合含 `DEFECT-W12-1-7`；**Wave 10–12 累计 56/56 项审计发现全部闭合**，0 遗留缺陷）；三批 `surface` 达到 **`4,348 / 8,170 MATCH`（较 `final14` `+160`，较 `final13` `+226`） / `1,480` `direct_all_match`（较 `final14` `+67`，较 `final13` `+92`）**且与 `final15` 8,170/8,170 逐行一致（0 `DIFFER`、0 回退、0 `code=7`、0 Stage-9 故障）；R0 至 R8 默认宿主维持封闭零蔓延，R9 `seal_profile` 显式授权不变，`product.py --stage R9 --performance` 诚实报告退出 3 / `release=False` / 11 项发布判据未闭合（`053.{performance,symbols,rollback}=PARTIAL`）；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 基础提交 `8685876` 上同源源码清单 `source-{Debug,Release}.json`（395 文件） | `7ef193242430f3e8d856a5ab7d44d0fea8c0a830453d17003beece302df2b273` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib`（140,334,692 B，108 x64 对象） | `354d5b660b5994d9bf46b53e0dbbbb3588243aaf6d7d4db4c9b57a138bafc23c` |
| Release 安装库 `sdk-Release/lib/novaclr.lib`（57,836,844 B，108 x64 对象） | `5028ad9d62569064960cdb915773195d51faeb9992c0d6990352f503603fc2ec` |
| 安装公开头 `include/novaclr/api.h`（16,164 B，R9 `NCR_ApiR9`，与 `final11`..`final14` 一致） | `af03ea36be350f3eb605a8e224ae4fc0cf3c8afcf9fc863155de64e954935561` |
| 已采纳决策文档 `docs/adr/0032-finalization.md`（9,898 B，`Accepted`，不变） | `b572e2dd983333f2a4f64fc0c677e7441dfc35b2c771b77fc89f3d396fcf13e3` |
| Debug / Release 离线工具 `ncr_aot.exe`（9,991,168 B / 2,164,224 B） | `f08b9d344a102e4d37f53bf49be81b837fe9512801f4055b262d367a50aa192f` / `5bf5f53efa0abb51ffcc1982489c6ec974d34157c79c9576f091637871bbde4a` |
| 默认联验 `installed-joint/installed.json` / `obs/rows.csv`（`rows.csv` 与 `final11`..`final14` 一致） | `dbeba06f0d6da743afe170072f27c698da01cd593ea0cb1d0535a1ec2fe640e7` / `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `edf6a5fa3d1de38202b6017290eec45f702cd742818bc0e00db5e91f3b74173f` |
| `refcheck` 原件 / 重建 `identity.json`（`rows.csv` `5459e0cc...` 与 `final11`..`final14` 一致） | `53e0ffc09139e06e4763f52010619c44e568ec9c89c2e6165cba81e0b1393cf1` / `ea071b27115f84da8a65773ac039b50e3a0047992a450065d4a853b18638e050` |
| TEST-050 `trio/summary.json` / `five/summary.json`（与 `final11`..`final14` 一致） | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` |
| `surface` `--extra` Release / Debug `summary.json` | `889e4d1cf2592864a28f05509de3fdfa0ef9b1e8f948471196dce65f6ced0f95` / `c6609782b8b51eaa536ce81f85efed6ec42b4c4842f787f302ccc52bf0ae41aa` |
| `surface` `--numeric` Release / Debug `summary.json` | `61ccec44fab393e009688c7ad6ecbcf95682b9d6f4f4d9ac98c24a4a40944424` / `96fc4c30c6b3628e9a049bdcfa6ea32860e5fd8646cb1cf789aca737e0c15e87` |
| `surface` `--core` Release / Debug `summary.json`（1,267 声明 / 2,848 调用，`+160 MATCH` / `+67 decl`） | `9fcdb698afc1d550145935e8b1e74bb9a4085506b94a318f24c1ee02d6cd40d0` / `6267d56fd94dfa1e56a9d4f5e076f1a4f3215f5d54d829170255a1b53908c416` |
| `surface` `combine-2batch-{Release,Debug}.json` | `0c8dfac57ccaa7a2afe4d76cb1db2e5843b9f9922f59f0fa48b9b29426faafc1` / `66a6d2053242f6263c7de41cd3befa4d50b58a55809cedf9f764c2fbd8174329` |
| `surface` `combine-3batch-{Release,Debug}.json` / `transition-final14-to-final15b.json` | `635f6251f659ac6996e960382f31c7001466b1c85ca6339af223d4f1c0145539` / `c43eb24ef6e985d6f715b91f3ff0e0f6f94ce7ac6e98710eadf38a74206cadf1` / `7863174306e82650fe008e601a6186c3282623fe70d8faed0cef3824a1a6ec47` |
| R8 本地包 `novaclr-r8-final15b.zip`（949 项 / 926 源） / R9 本地包 `novaclr-r9-final15b.zip`（973 项 / 950 源） | `60e4635da9f3038d1bf4d5d15671b93e2f4293dad302b7898ca40fe2fc1b7c2e` / `7bc63e6cc8e9fb8413a7d37814f9ebca116c1fb7ad14209c8e5519f8c86002e9` |
| Win-x64 发行包 `NovaCLR-win-x64-Release.zip`（37,333,389 B） / `PrivateSymbols.zip`（15,310,531 B） / `verified.json` | `d01ffdc0a4a1c817aeaf4b61fd8586b49d206bdbf602482c17e37a2d317d0b19` / `1e254fd77e9209726801f87500ee26ab66a829c385165aa937ac700b2c1b9dc3` / `dfb3672ddad50d284ca6127a03c7270f3e4525f2967b13551d1b7f66fbe3f4e0` |
| Wasm32 发行包 `NovaCLR-wasm32-Release.zip`（1,987,311 B，13 项，106 对象仅 `ncr_query`） | `2ba551425580f98ff368f38938c4f82856db6c666da8369adede05abbde24d6b` |
| 跨目标基准矩阵 `matrix-final15b/matrix.json`（1,952,952 B） / `product-r9/product.json` / `symbolization.json` | `7da65bcea5f02d9ebc9e12803d84904e9bee214c5e311393fdc6d79273e62c78` / `7e6ca78c6dc667f3e4815339af5a2d3962323678fa618eee656ee5d6a8eb7690` / `e6c76ed38037fd771cd7748c80131a369d3e7dd1cd499d15e8855573060306ce` |
| Wasm32 主构建 `libnovaclr.a`（6,323,246 B，106 对象） / `values.wasm` / `profile.wasm` / `timer.wasm` | `d972d97eab52989f8d2560104725cbd7342a67f6d72a1c49a50fe47d987c8142` / `9f308b83220b0b0a4739ea75271f433230c7da4b3a4733f8c4b9ae97df99e84f` / `daed2a4d4c78831c142082deaeff64fcffd5a2f8fa4f5e60ed11f99339277640` / `6c0a06b5a81492fe90f4614e33443d8f35936534b04d1f9b0b357534c2ec0146` |
| 成本与 `TEST-051` IL 覆盖 `cost-Release/report.json` / `coverage-il-{Release,Debug}/summary.json`（`opcodes.csv` `b0215480...`） | `8562e70af607485babc930cc7ebecec4118ef634c9295fe6b5817f7b41d2c6e2` / `923e5976d3a5335e1fc0aca8be8711194696b3e281c990dc3202552f3024a9c9` / `0474941c6596d97d6325d799f4cba8896acee79d83a59999f327dd68ea57f916` |
| 独立纯 C11 复跑 `pure-c11-run/host-{R,D}/observed.txt` / 实时 R9 C2 `r9_c2_prog/out_Release.txt` | `3f9aefe38cbf0cc019049170e42979d67252a759fd24a3652787bb45a921ce3a` / `e17ea14f7d1521b61cc2c1639192e1beb9a8e912ddb08eea68158e33c2b97d32` |

### Wave 12 通用能力增量（4 路独立只读健全性复审全获 `SOUND`；Wave 12 `14/14`、Wave 10–12 累计 `56/56` 审计发现全部闭合）

- **W12-1 · `ReadOnlySpan<T>` / `ReadonlyBytes` 跨调用检索与 `stale_managed` 污点格（`+64` 调用 / `+32` 声明）：** 在[只读字节视图](../../src/bcl/net10/readonly_bytes.h)扩展多跳 `ReadOnlySpan<T>` 检索、比较与 `EndsWith`/`IndexOfAnyExcept` 证明，并在 `final15b` 补齐 `stale_managed` + `stale_managed_site_violation` 格（全面封堵标量覆写/菱形合流/多重覆盖后的旧托管引用复用），新增永久 CTest `kernel.readonly_span_search`（[只读跨度检索测试](../../tests/kernel/bcl/readonly_span_search_test.cpp)）；经 `#1100` 在 `final15b` 复审确认 **`SOUND`**（7/7 缺陷闭合：`DEFECT-W12-1-1`..`6` `#1054` + `DEFECT-W12-1-7` `#1089`/`#1091`，6/6 C# 14 E2E + 7A–7G 全部篡改拒检 D==R）。
- **W12-2 · `RuntimeType` 元数据查询与开放泛型继承判定（`+74` 调用 / `+37` 声明）：** 在[运行时类型视图](../../src/prepare/runtime_type.cpp)与[托管计划器](../../src/prepare/managed_plan.cpp)落地认证 `RuntimeType` 元数据查询（`GetAttributeFlagsImpl`、`IsAssignableFrom`、`IsAssignableTo`、`IsSubclassOf`、`BaseType` 及 `EqualityComparer<T>` 泛型闭合特化），新增永久 CTest `kernel.runtime_type_queries`（[运行时类型查询测试](../../tests/kernel/bcl/runtime_type_queries_test.cpp)）；经 `#1081` 复审确认 **`SOUND`**（3/3 `#1056` 缺陷 `DEFECT-W12-2-1`..`3` 全闭合，243 项 `.NET 10.0.14` 差分 0 偏差 + 反篡改 + AOT 证明 D==R）。
- **W12-3 · `Unsafe` 托管地址比较与偏移（`+18` 调用 / `+9` 声明）：** 在[受限站点](../../src/bcl/net10/restricted_site.cpp)、[托管计划器](../../src/prepare/managed_plan.cpp)与[受管服务](../../src/bcl/net10/managed_services.cpp)落地 5 项认证地址原语（`Subtract`/`IsAddressLessThan`/`IsAddressGreaterThan`/`AreSame`/`ByteOffset`，在 Stage 8 拒绝 `byref-like` 类型偏移、强制同源根以防跨对象 ASLR 地址泄漏并校验 `intrinsic_call` 操作数与 `!plan.instances`），新增永久 CTest `kernel.unsafe_address_ops`（[受检地址操作测试](../../tests/kernel/bcl/unsafe_address_ops_test.cpp)，总 CTest 由 125 增至 **128**，双配 **256/256**）；经 `#1078` 复审确认 **`SOUND`**（2/2 `#1053` 缺陷 `DEFECT-W12-3-1`..`2` 全闭合，37 项 C11 探针 + 18 项 `ncr_aot` 检验 D==R）。
- **W12-4 · 9 路动态数组赋值与完整 CFG/分支证明加固（`+4` 调用 / `+2` 声明）：** 在[数组赋值](../../src/bcl/net10/array_assignment.cpp)加固 9 处写入汇聚点、升级 `same_block` 防御内部跳转入口与全部 22 处分支偏移/8 处汇出口跳转，强制 `Sinks 1/2/6/7` 长度局部邻接与 `BranchProof` 不可伪造校验；经 `#1080` 复审确认 **`SOUND`**（2/2 `#1057` 缺陷 `DEFECT-W12-4-1`..`2` 全闭合，17/17 纯 C11 + 373/373 差分/GC 压力/MXCSR/Wasm32 缩放大矩阵 + 21/21 篡改全拒 D==R）。

### `final14 -> final15b` 五维迁移仪表板（明确区分 R0..R8 默认宿主与 R9 显式配置，D == R）

| 验证面与宿主配置 | 新增匹配 | 新增直入 IL 声明 | 已清首拒推进至下游 | 新增回退 | 完整场景通过 |
| --- | --- | --- | --- | --- | --- |
| **R0..R8 默认宿主 `surface` 两批（`extra+numeric`，5,322 调用 / 1,779 声明）** | `0`（稳守 `3,450`，较 `final2` `+921`） | `0`（稳守 `1,126`，失 `0`） | `2` 条（`--numeric` 内部迁移，`non-ADR` 稳守 `250`，`0600058A` 稳守 `102`） | `0`（`DIFFER = 0`） | `3,450 / 5,322`（`code=7 == 0`，`stage9_faults == 0`，D == R） |
| **R0..R8 默认宿主 `surface` 三批（含 `--core`，8,170 调用 / 3,046 声明）** | **`+160`**（`4,188 -> 4,348`，较 `final13` `+226`：`W12-2 +74r`、`W12-1 +64r`、`W12-3 +18r`、`W12-4 +4r`） | **`+67`**（`1,413 -> 1,480`，较 `final13` `+92`，失 `0`） | **`51`** 条（3-batch 非 ADR `1,291 -> 1,100 [-191]`，ADR-0032 `2,691 -> 2,722 [+31]`；与 `final15` `8,170/8,170` 零偏差；0 终结绕过） | `0`（`DIFFER = 0`） | **`4,348 / 8,170`**（`--core` **`898/2,848`** / **`354`** `direct_all_match`，`3/3` `recheck.py` 12/12 负控 D == R 全绿） |
| **R0..R8 默认宿主 `installed` / `extensions` / `refcheck` / `TEST-050`** | `0` | `0` | `0`（零默认放行蔓延） | `0` | `installed` `188/232`、`extensions` 参数 `320/320`、`readonly_signatures` `45/45`、`refcheck` `37/8/5`、`variance` `20/22`、`TEST-050` `1,042/1,436` + `84/84` 负控（`C# 1–13` 628/628 100%） |
| **R9 `seal_profile(C1/C2)` 公开宿主（实时纯 C11 72/72，D == R）** | 稳守 `DirectEventSource` C2 `NCR_OK` + 纯 C11 `51/51` `.NET 10.0.14` 参照 | `—` | R9 C2 持续清零 `060039E8`/`06000909`/`06003E16`/`06000265`，7 处 `SR` 入口稳在 `060085E6`（`RuntimeAssembly::GetManifestResourceStream`），`SharedArrayPool<int>` 稳在 `060000DE`，`G4` 稳在 `0600037A` | `0` | `kernel.finalizer_unified` `16/16`、`kernel.tracing_win32_etw` `14/14`、新目录纯 C11 `38/38` R0..R8 零步拒检 + R9 C1/C2 + `8/8` 硬边界封闭全绿 |

### 同源 `final15b` 全阶段验证实测结果（6 路并行验证 + 4 路独立复审全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final15b` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、归档、隔离安装与文档契约（`@integrator` / `@archive-hygiene`） | 两配置各 **128/128 PASS**（合计 **256/256**，`/W4 /WX` 零警告，较 `final14` 新增 3 项：`kernel.readonly_span_search`、`kernel.runtime_type_queries`、`kernel.unsafe_address_ops`）；`rules.py` 与 `CMakeLists.txt` 精确同步（108 运行库 + 2 AOT + 150 头 + 128 CTest）；`audit_headers` **110 生产单元**零越层；`audit_archive` + `audit_interface` **108 x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT / 0 `advapi32`、`Threads::Threads;bcrypt` 不变**；纯 C11 `profile/consumer.c`、`verify_calli.ps1` 与 3 参 `kernel_fnptr_aot.exe` D+R 全绿；`verify_install.py --toolchain msvc --aot-tool --r5-dotnet` **退出 0**（含隔离 D/R 各 128/128 + 全部依赖负控）；`test_contract_docs.py` 与 `scripts/check_docs.py --all --toolchain msvc` **退出 0** |
| 4 路独立只读健全性复审（`@bounds-facts` / `@runtime-type` / `@t80-aot-guard` / `@pinned-trim`） | **W12-1（`#1100` `final15b`）：`SOUND`**（7/7 闭合含 `DEFECT-W12-1-7`，6/6 E2E + 7A–7G 全拒 D==R）；**W12-2（`#1081`）：`SOUND`**（3/3 闭合，243 项 `.NET 10.0.14` 差分 0 偏差 + 反篡改 + AOT D==R）；**W12-3（`#1078`）：`SOUND`**（2/2 闭合，37 项 C11 + 18 项 AOT D==R）；**W12-4（`#1080`）：`SOUND`**（2/2 闭合，17/17 C11 + 373/373 差分/MXCSR/Wasm32 + 21/21 篡改全拒 D==R）；**Wave 12 14/14、Wave 10–12 累计 56/56 审计发现全部闭合** |
| 3 批 `surface` 8,170 行差分（`@eh-flow`） | 两批（`extra+numeric`）稳守 **`3,450/5,322 MATCH` / `1,126` `direct_all_match`**；三批（含 `--core`）跃升至 **`4,348/8,170 MATCH`（较 `final14` `+160`，较 `final13` `+226`） / `1,480` `direct_all_match`（`+67` / `+92`）**（`--core` `898/2,848` / `354`）；与 `final15` `8,170/8,170` 逐行一致；`3/3` `recheck.py` D == R（各 12/12 负控）；`regressions=0`、`differ=0`、`direct_il_lost=0`、`code=7=0`、`stage9_faults=0`、`0600058A` 稳守 `102`（0 政策蔓延） |
| Wasm32 11/11 全矩阵（`@wasm-verify`，Node v26.15.1 + HeadlessChrome/159） | **11/11 100% PASS**（`-Wall -Wextra -Werror -fwasm-exceptions` 0 告警）：`verify_wasm` 基础 + `--negative-fx`、`verify_wasm_graph`（**106 单元 / 106 对象 / 5 包文件 / 仅 `ncr_query`**）、`verify_wasm_objects`、**`verify_wasm_ctests` 46/46 核心 CTest（Node + Chrome 双跑，69/69 非框架 CTest 全数交代）**、`verify_values_wasm`、`verify_profile_wasm`、`verify_timer_wasm`、`verify_wasm --aot-tool`（`Root`/`Callees`/`All`/`Calls.dll` 各 11 项篡改）、`compat/relink.py`（42 x64 + 4 布局 + **12/12 实测 Wasm32 `.o` Node 重链**）、`verify_target_layout` D+R（同时核对 `.NET 10.0.14` x64 与 x86 参照，`failures=[]`） |
| R5、`TEST-050`、`refcheck`、`variance` 与实时 R9 C2 推进（`@r5-blocker-trace`） | `installed.py` **188/232**（44/44 稳指 `060039e8`，`rows.csv` 与 `final11`..`final14` 一致，`test_installed` 6/6，`test_evidence` 3/3）；`extensions.py` 参数 **320/320**、`index`/`snapshot` 各 4/34；`readonly_signatures` **45/45 C ABI 0 延迟拒绝**；`refcheck` 原件与重建均 **37 match / 8 exception / 5 missing / 14/14 warm**（`Dict` 稳在 `11000eb9`，`test_run` 5/5）；`variance -AllowFinalizerGap` **20/22**（`failed=0`）；**TEST-050** `trio` 与 `five` 均 **1,042/1,436 + 84/84 负控**（`C# 1–13` **628/628 100.0%**，`C# 14` `414/808` 51.2%，0 回退）；实时纯 C11 R9 C1/C2 推进 **72/72 PASS**（`DirectEventSource` C2 `NCR_OK`，7 处 `SR` 入口稳在 `060085E6`，`S00140`/`S00659` 稳在 `060000DE`，`G4` 稳在 `0600037A`） |
| R6、`TEST-051`、`tail`、R7/R9 与独立纯 C11 复跑（`@t80-wait-oracle`，0 私有头） | **R6（D+R）：** `static/verify`（76 变异 + `TEST_ACTIVATIONS`）、`static/shapes` **36/36**、`cost/run.py`（Release 单跑：`BM-101 100.021 ns/op`、`BM-102 104.050 us`、`BM-103 5.304/9.204 us`，**14 项拒检 OK**）、`ncr_aot.exe` B-1 **2/2 正例（D==R 逐字节一致，`0u,0u,0u` 非终结见证）+ 26/26 负控**。**`TEST-051`（D+R）：** `83 scalar, 218 checked, 218/219 executed, notExecuted=['FE19'], lateRejections=[]`，**`alternatives 5/5 RETURNED`（`M29Indirect = RETURNED`）**、`MFE06 = RETURNED`、`isolated.Indirect = prepare/BadImage`（11+40 变异拒绝）。**`tail`（D+R）：** **40/40 PASS**。**R7/R9（D+R）：** **54/54** R7/R9 CTest、`drain/verify`、`verify_cooperative_aot`、`sdk/verify_consumer`、`verify_deferred` **96/96**、`verify_cwt_lifetime` **22/22**、`kernel.finalizer_unified` **16/16**、`kernel.tracing_win32_etw` **14/14**。**新目录纯 C11 复跑（`0` 私有头，D == R 逐字节一致）：** `38/38` R0..R8 零步拒检 + R9 C1/C2 + `8/8` 硬边界封闭 + `51/51` `.NET 10.0.14` 参照匹配 |
| 跨目标基准矩阵、多目标 Release SDK、R8/R9 打包与 `product.py`（`@spec-audit`） | **`cost/matrix.py`（`WIN-20261229XKT`）：** `84` 独立进程（7×12 单元 + 嵌入 R1 `BM-101..103`，`budgets_approved=False`，**16 项拒检 OK**）：Win-x64 R1 `138.837 ns/op`、AOT clamp `617.096 ns/op`、R9 C1 `976.971 ns/op`（`1.59x`）/ C2 `1465.352 ns/op`（`2.38x`，并发验证负载下）、Wasm32 interp `130.183 ns/op` / AOT `292.432 ns/op`。**多目标 `release_sdk.py`：** **`NovaCLR-wasm32-Release.zip`**（1,987,311 B，106 动态对象仅 `ncr_query`，0 开发路径残留，异地 `moved SDK` Node + Chrome PASS）；**`NovaCLR-win-x64-Release.zip`**（37,333,389 B，110 单元 / 108 对象仅 `ncr_query`）+ **`PrivateSymbols.zip`**（15,310,531 B）+ `verify` EXIT 0 + UTF-8 `源文件 tree` `symbolize.py` 诚实退出 3（Debug 重定位 `api.cpp:699`）。**打包与产品评审：** `novaclr-r8-final15b.zip`（949/926）+ `novaclr-r9-final15b.zip`（973/950，`test_pack` **23/23**）；`product.py --stage R9 --performance matrix-final15b --prior novaclr-r8-final13.zip` 诚实 **exit 3**（`release=False`，973 项，**11 项未闭合**：**`053.performance=PARTIAL`**、**`053.symbols=PARTIAL`**、**`053.rollback=PARTIAL`**、`053.{inputs,deployment,licenses,safety}=PARTIAL`、`049.members`/`053.{upstream,application,approval}=MISSING`）；`test_product` **11/11**、`test_release_sdk` **10/10**、`cost` **3/3**、`release` **25/25** 全绿 |

*诚实边界与证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* 三批 `surface` 余下 `3,822` 条拒绝中，`2,722` 条（71.2%）为 R0..R8 默认封闭的 ADR-0032 `060039E8`，其余 `1,100` 条非 ADR-0032 中所有主要 `>= 8c` 簇现已集中于 SIMD 向量内建（`0600562E`/`5095`/`5096`/`562D`/`5093`/`5094`/`507D`/`2DC8`/`146B` 等）、OS 环境变量 `0600058A`（102c）、ICU/NLS/P/Invoke 与裸指针修饰签名（`11000374` 76c、`110005CE`/`088D`/`05D0`/`088E`、`060038A8` 等），以及 `{ReadOnly,}Memory<T>::get_Span`/`AsSpan`/`StringBuilder::AppendSpanFormattable`/`PickPivotAndPartition` 等多态借用与深层下游边界；其余真实 OS/政策边界（`FE19 no.`、`0x0600402e` `Lock`、`0x060085E6` `GetManifestResourceStream`、`SharedArrayPool<T>` OS 拓扑与计时、硬封闭 `PinningRequired`/`ComInteropRequired`）及 `product.py` 11 项发布判据（`release=False`）均如实保留。**作者自检**为集成者双配 256/256 CTest 与 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet`；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 复跑（`0` 私有头）与 4 路独立健全性复审；**独立接手**尚待无先验上下文的第三方完成签署。基础提交为 `8685876`（`main`/`origin/main`），Wave 10–12 `final15b` 与本轮文档同步改动保留于工作树待用户显式指示提交；保留未跟踪文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，`395/395` `final15b` 构建源码输入零变更。

## 2026-12-31 Wave 11 通用能力深化（`REG-W10C-2` / `TEST-051` 间接调用、动态数组协变与 `MemoryMarshal.Cast`、`IdentityByRef`/`Volatile`、`StackStructView`/`DecCalc`、`surface --core` 三批、`46/46` Wasm32 CTest、跨目标基准与 Wasm32 Release SDK）与全阶段同源复验（final14）

Windows x64 工作树作者自检、独立纯 C11 新目录隔离复跑、**4 路独立只读健全性复审**（W11-1 `#1012`、W11-3 `#1011`、W11-Bonus `#1014`、W11-4 `#1015`）与 6 路并行只读验证（`#1013`、`#1016`–`#1020`），MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / pack 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror -fwasm-exceptions`）、Node v26.15.1 与 HeadlessChrome/159.0.0.0。本轮继续基于 Wave 9 本地洁净基线提交 **`8685876`**（`main`/`origin/main`，对应 `final11` 单内核 R0–R9 基线；Wave 10+11 `final14` 改动当前保留于工作树待用户显式指示提交；未跟踪哨兵文件 `src/interp/内部 header.h` 14 B `aecb9819...` 保持未改动且未提交）。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final14` 原子整合全部 4 路 Stage 11.2B 修复并冻结同源双配置 SDK（`source-{Debug,Release}.json` **392 文件**摘要完全一致，`include/novaclr/api.h` `af03ea36...` 与已采纳的 [ADR-0032](../adr/0032-finalization.md) `b572e2dd...` 保持逐字节不变），独立执行 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0、`tests/kernel/test_contract_docs.py` 退出 0。全部 **4/4 独立健全性复审**确认 **`SOUND`**（17/17 审计缺陷全部闭合，0 遗留缺陷，`REG-W10C-2` 与 `#981` `Pack=1` 函数指针对齐全部闭合）；R0 至 R8 默认宿主维持封闭零蔓延，R9 `seal_profile` 显式授权不变，`product.py --stage R9 --performance` 诚实报告退出 3 / `release=False` / 11 项发布判据未闭合（其中 `053.performance`、`053.symbols`、`053.rollback` 均为 `PARTIAL`）；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 基础提交 `8685876` 上同源源码清单 `source-{Debug,Release}.json`（392 文件） | `99200be63b094e800f77e4036d71f0c9b4002ba6e27e1b428cc22790b1842c35` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib`（136,077,010 B，108 x64 对象） | `6bdcefecfa1d67bfd3a7d1dd48b81f9509938bf2367769453920feb6268b1918` |
| Release 安装库 `sdk-Release/lib/novaclr.lib`（56,080,102 B，108 x64 对象） | `0dcf4b4bca7352fe6819a8918b73f5cb74ee97f7b2f9497d57ccf9854dfbfca5` |
| 安装公开头 `include/novaclr/api.h`（16,164 B，R9 `NCR_ApiR9`，与 `final11`/`final13` 一致） | `af03ea36be350f3eb605a8e224ae4fc0cf3c8afcf9fc863155de64e954935561` |
| 已采纳决策文档 `docs/adr/0032-finalization.md`（9,898 B，`Accepted`，不变） | `b572e2dd983333f2a4f64fc0c677e7441dfc35b2c771b77fc89f3d396fcf13e3` |
| Debug / Release 离线工具 `ncr_aot.exe`（9,461,248 B / 2,045,440 B） | `84d66738d61fb15b50a3506d3daa44a672e7b113344861d2806f7dadee99aa11` / `7063e9041e7451cce7115f34b68c72e83160fcd4d744fc5a79e0387f4239fbf8` |
| 默认联验 `installed-joint/installed.json` / `obs/rows.csv`（`rows.csv` 与 `final11`/`final13` 一致） | `3550997fe4380e8b2b87eba44d18720516bd00b21b9337a1422266c456695e46` / `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `0e23211133748f4e7aa391000d91e72fe645f670d1f225248689c3837f86ef1b` |
| `refcheck` 原件 / 重建 `identity.json`（`rows.csv` `5459e0cc...` 与 `final13` 一致） | `f1324d0d724e03725c8a2babc1505b7cb46dabb721a4feddf356fd315c5de153` / `48d6d839d05b918e5ce896282dcd856c7c2393343c1c826e037c5d8d7607d950` |
| TEST-050 `trio/summary.json` / `five/summary.json`（与 `final13`/`final11` 一致） | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` |
| `surface` `--extra` Release / Debug `summary.json` | `c69a50b564dd291f3a34f0c0f07b55002f0c630c688abe791cef7a02d288e8bc` / `09a8804c12326baddb7899584eda84672d416cfba4ce10eef07b2e43cdea490f` |
| `surface` `--numeric` Release / Debug `summary.json` | `f48bacb385930fcbc0c0e5728967f76f80a196f18625daafe169a1a82f9c847e` / `e4ed17619e305ebad59bf99b02155828f7587824759f6dc4ea7b4b4aed18ceca` |
| `surface` `--core` Release / Debug `summary.json`（新增第 3 批 1,267 声明 / 2,848 调用） | `82af4603456ac2bd903afda0e001daeb793a9ffe427d224199be4d53167824a4` / `6f3fd461ac0e3f4b517796f91da3200fd46c3304fe9da7c1c2650d931c8c09e3` |
| `surface` `combine-2batch-{Release,Debug}.json` | `3efb1d1abd87ace3f28fa84f7421c2956a1bd5154877c819a51a963a439586b0` / `3a5a8951eb577b95c68558c3be6ab33f8dce374e53be0be2a53e0c8605d68e50` |
| `surface` `combine-3batch-{Release,Debug}.json` / `transition-final13-to-final14.json` | `f0d5496ff5320fd88a2c6801b096d8b689c319f13017c9d6a530a08228587e0e` / `1cb761afb4e422e38d5bbcc2d89b5ce12bcfd4e21c8f6b5db980b1f8858e1f8c` / `5bbab59e421289047f1c6bd8123ac85ca9d9a7b2f54048f480b9d00f3f9a64a3` |
| R8 本地包 `novaclr-r8-final14.zip`（946 项 / 923 源） / R9 本地包 `novaclr-r9-final14.zip`（970 项 / 947 源） | `bd085a187431ba1030c1e3f1a8a92592945142541aea05528b00626253896f60` / `d0e7338551b7dc4ac567b03b6e7bf863b658649c129059654dc07e80d615f067` |
| Win-x64 发行包 `NovaCLR-win-x64-Release.zip`（36,373,741 B） / `PrivateSymbols.zip`（14,983,515 B） / `verified.json` | `0d36cb12cbd538e0051dda418c4109b35ab2326cb93dc61b31857d81823c49e1` / `02af47226b861cd19febfdfbc8c7f9728c99421c8712ba8656ed53aacb1604b5` / `4acfd6e34b9ca60b1dc2a86924540fa2062a839037fbd4e720562d663b0de1c5` |
| Wasm32 发行包 `NovaCLR-wasm32-Release.zip`（1,848,588 B，13 项，106 对象仅 `ncr_query`） | `5593cab08613c3bb63ce0b6cd2047311969d76e292d8aca7cc10dd0147e5818f` |
| 跨目标基准矩阵 `matrix-final14/matrix.json`（1,952,252 B） / `product-r9/product.json` / `symbolization.json` | `d1747478783b5bc1704155deaa1a5b968578f13f5641936d713f73d4a3045bdd` / `a54767b19012e7958da7a4ffc87343cfa864df72144ce293af5ad51639829774` / `188a1570cf32e63b822102dd1c5a9c0b2fe75af7c55f6e1477489b1988f80e8d` |
| Wasm32 主构建 `libnovaclr.a`（5,872,586 B，106 对象） / `values.wasm` / `profile.wasm` / `timer.wasm` | `a55c2a6f5e176ca40ad648df2e7d738d9cec5547817178864bb843e7373f68c1` / `6109f4cb8927b734f5bb9235fcdb27143c965ae8cc8d8ed632d6ce550cde69e4` / `e452fd8e1998a4479c87bdcd1e1d61186132c883a83abea` / `c9aa04fe356bbe360fc1fe258c18b1cf55aa2b2fc23709fa4399549f5cf4ab39` |
| 成本与 `TEST-051` IL 覆盖 `cost-Release/report.json` / `coverage-il-{Release,Debug}/summary.json`（`opcodes.csv` `b0215480...`） | `443996fe211ace89c6f101b9accae4a63367804d3b2f550fd0e64c022b793fbe` / `6795e5e36befd20aa5b14ce2a89554c474a11cf43573093fa68951ca9a93103b` / `5947d438c3170b933a6c3c28483a8744bb3246836b9f00bce3d8ffa44beba775` |
| 独立纯 C11 复跑 `pure-c11-run/host-{R,D}/observed.txt` / 实时 R9 C2 `r9_c2_prog/out_Release.txt` | `3f9aefe38cbf0cc019049170e42979d67252a759fd24a3652787bb45a921ce3a` / `7aaaf6946aa8e4e282532ec08cf4150b56c8cd08a821d59e8c4e9259205c86f5` |

### Wave 11 通用能力与工程交付增量（4 路独立只读健全性复审全获 `SOUND`，17/17 审计缺陷闭合）

- **W11-1 · `REG-W10C-2` 闭合、`Pack=1` 函数指针对齐与 `TEST-051` 间接调用（`M29Indirect = RETURNED`）：** 闭合 `Span<FnHolder>.TryCopyTo`/`Clear` 非安全功能缺陷 `REG-W10C-2`（保持公开 `RuntimeHelpers.IsReferenceOrContainsReferences<FnHolder>()` 诚实 `false`）、修正 `#981` `Pack=1` 函数指针对齐（拒绝错位 `Pack=1` 嵌套结构，通过合法 `Pack=1/2/4`）、收紧 `block_ops.cpp` `materialize_zero_window` 零窗校验，并按 `DEFECT-W11-1..4` 补齐 `managed_calli.cpp`/`managed_plan.cpp`/`call_driver.cpp` 生产体与 `VARARG` 双模隔离校验，使 `TEST-051` `alternatives` 全部 **5/5 `RETURNED`**（`M29Indirect`、`M52Byte`、`M5BFloat`、`M5DFloat`、`M5ENative`）且 `MFE06 = RETURNED`、`isolated.Indirect = prepare/BadImage`；经 `#1012` 复审 `SOUND`（4/4 `#984` 缺陷 + `#981` 全闭合，53/53 运行时 + 29/29 AOT D==R 全绿）。
- **W11-3 · 动态数组协变（`06000265` `114 -> 0`）与 `MemoryMarshal.Cast`（`06007BB2`/`06007BB3` `46 -> 0`）：** 在[数组赋值](../../src/bcl/net10/array_assignment.cpp)与[托管值](../../src/vm/managed_values.cpp)落地认证 `Array::CanAssignArrayType`（`array_element_can_cast` 44/44 `Nullable<T>` 动态 `Array.Copy` 与 `.NET 10.0.14` 逐例一致、`widen_primitive_bits` `FloatingEnvironment` MXCSR 隔离、`CopyImplUnBoxEachElement` `Box -> Array` 函数指针同型校验、源端 `ReferenceView` `.read_only()` 与 `valid_assignment_consumers` 完整消费链证明）及 `MemoryMarshal.Cast` 认证站点（`valid_span_cast_site` 拒绝嵌套 `Auto`/泛型/`Nullable`/函数指针与静态 AOT `!plan.instances`），新增永久 CTest `kernel.array_assign_cast`（[数组赋值与转换测试](../../tests/kernel/bcl/array_assign_cast_test.cpp)）；经 `#1011` 复审 `SOUND`（5/5 `#987` 缺陷全闭合，41/41 探针 + 6/6 CTest D==R 全绿）。
- **W11-Bonus · `IdentityByRef` 与 `Volatile.{Read,Write}` 28 重载（`--core +60 MATCH` + `MemoryExtensions::Replace +2`）：** 在[只读视图](../../src/bcl/net10/read_view.h)、[受限站点](../../src/bcl/net10/restricted_site.cpp)、[受管服务](../../src/bcl/net10/managed_services.cpp)与[调用驱动](../../src/runtime/call_driver.cpp)落地认证 `IdentityByRef` 与全部 28 项 `Volatile.{Read,Write}` 重载（保留 sNaN、严格排除 `MemoryMarshal.Cast<T,T>`、并修正 `DEFECT-W11B-2` 抬升全部 38 行 `ReadOnlySpan<T>` `IndexOf`/`IndexOfAnyExcept`/`LastIndexOf`/`Count` `GetReference -> Unsafe.As<T,T>` 站点），新增永久 CTest `kernel.identity_volatile`（[恒等引用与易变读写测试](../../tests/kernel/bcl/identity_volatile_test.cpp)）；经 `#1014` 复审 `SOUND`（4/4 `#988` 缺陷全闭合，56/56 探针 + 6/6 CTest D==R 全绿）。
- **W11-4 · 有界栈结构尾视图 `StackStructView` 与 `DecCalc`（`06000471`/`0475`/`047B`/`047D` `88 -> 0`）：** 新增生产单元[栈结构视图](../../src/prepare/stack_struct_view.cpp)（使生产单元增至 **110** 个：108 运行库 + 2 AOT 工具，x64 归档 **108** 对象，Wasm32 **106** 对象）及永久 CTest `kernel.stack_struct_view`（[栈结构视图测试](../../tests/kernel/bcl/stack_struct_view_test.cpp)，总 CTest 由 122 增至 **125**，双配 **250/250**），覆盖 `Decimal`/`DecCalc` 原始字段尾字节视图并执行 `forbid_raw_bytes`/尾部填充截断/`Auto` 拒绝、`!plan.instances` 全 6 项 `Address*` 禁止与 `AddressCast`/`StructFieldTailView` 双层反篡改；经 `#1015` 复审 `SOUND`（4/4 `#989` 缺陷全闭合，70/70 探针 + 5/5 `.NET 10.0.14` `Decimal` 四则运算逐位一致）。
- **三批 `surface --core`、`46/46` Wasm32 CTest、跨目标基准与 Wasm32 Release SDK：** 新增第 3 批 [surface core.py](../../tests/kernel/surface/core.py)（将总观察面由 `5,322` 扩展至 **`8,170` 调用 / `3,046` 声明**）；将 Wasm32 核心 CTest 扩充至 **`46/46`（Node + HeadlessChrome/159 双跑）** 并补齐 Wasm32 8 字节对齐数组与 `.NET 10.0.14` x64+x86 双参照布局核对；新增跨目标基准矩阵[matrix.py](../../tests/kernel/cost/matrix.py)（`84` 独立进程、16 项拒检）与多目标[release_sdk.py](../../tests/kernel/release/release_sdk.py) `--wasm32`（`NovaCLR-wasm32-Release.zip`，106 动态对象仅 `ncr_query`，0 开发路径残留，异地 `moved SDK` Node + Chrome 验真），升级 [pack.py](../../tests/kernel/release/pack.py) R8（946/923）+ R9（970/947）与 [product.py](../../tests/kernel/release/product.py) `--performance` 接入（`053.performance=PARTIAL`）。

### `final13 -> final14` 五维迁移仪表板（明确区分 R0..R8 默认宿主与 R9 显式配置，D == R）

| 验证面与宿主配置 | 新增匹配 | 新增直入 IL 声明 | 已清首拒推进至下游 | 新增回退 | 完整场景通过 |
| --- | --- | --- | --- | --- | --- |
| **R0..R8 默认宿主 `surface` 两批（`extra+numeric`，5,322 调用 / 1,779 声明）** | `0`（稳守 `3,450`，较 `final2` `+921`） | `0`（稳守 `1,126`，失 `0`） | **`83`** 条（`--numeric` 非 ADR `308 -> 228 [-80]`，`06000471`/`0475`/`047B`/`047D` 全部清零，总 2-batch 非 ADR `330 -> 250 [-80]`，`0600058A` 稳守 `102`） | `0`（`DIFFER = 0`） | `3,450 / 5,322`（`code=7 == 0`，`stage9_faults == 0`，`readonly_slot_faults == 0`，D == R） |
| **R0..R8 默认宿主 `surface` 三批（含新增 `--core`，8,170 调用 / 3,046 声明）** | **`+66`**（`4,122 -> 4,188`：`Volatile::Write +30`、`Volatile::Read +30`、`MemoryMarshal::Cast +4`、`MemoryExtensions::Replace +2`） | **`+25`**（`1,388 -> 1,413`，失 `0`） | **`252`** 条（9 项 Wave 11 目标令牌全部清零 + `DEFECT-W11B-2` 抬升 38 行 `--core`；3-batch 非 ADR `-282` 至 `1,291`，ADR-0032 占 `2,691`） | `0`（`DIFFER = 0`） | **`4,188 / 8,170`**（`--core` `738/2,848` / `287`，`3/3` `recheck.py` 12/12 负控 D == R 全绿） |
| **R0..R8 默认宿主 `installed` / `extensions` / `refcheck` / `TEST-050`** | `0` | `0` | `0`（零默认放行蔓延） | `0` | `installed` `188/232`、`extensions` 参数 `320/320`、`readonly_signatures` `45/45`、`refcheck` `37/8/5`、`variance` `20/22`、`TEST-050` `1,042/1,436` + `84/84` 负控（`C# 1–13` 628/628 100%） |
| **R9 `seal_profile(C1/C2)` 公开宿主（实时纯 C11 72/72，D == R）** | 稳守 `DirectEventSource` C2 `NCR_OK` + 纯 C11 `51/51` `.NET 10.0.14` 参照 | `—` | R9 C2 实测同时清零 **`060039E8`、`06000909`、`06003E16` 与 `06000265`（`Array::CanAssignArrayType`）**：7 处 `SR` 入口由 `final13` `06000265` 推进至 **`060085E6`**（`RuntimeAssembly::GetManifestResourceStream(string)`），`SharedArrayPool<int>` 稳在 `060000DE`，`G4` 稳在 `0600037A` | `0` | `kernel.finalizer_unified` `16/16`、`kernel.tracing_win32_etw` `14/14`、新目录纯 C11 `38/38` R0..R8 零步拒检 + R9 C1/C2 + `8/8` 硬边界封闭全绿 |

### 同源 `final14` 全阶段验证实测结果（6 路并行验证 + 4 路独立复审全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final14` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、归档、隔离安装与文档契约（`@integrator` / `@archive-hygiene`） | 两配置各 **125/125 PASS**（合计 **250/250**，`/W4 /WX` 零警告，较 `final13` 新增 3 项：`kernel.array_assign_cast`、`kernel.identity_volatile`、`kernel.stack_struct_view`）；`rules.py` 与 `CMakeLists.txt` 精确同步（108 运行库 + 2 AOT + 150 头 + 125 CTest）；`audit_headers` **110 生产单元**零越层；`audit_archive` + `audit_interface` **108 x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT / 0 `advapi32`、`Threads::Threads;bcrypt` 不变**；纯 C11 `profile/consumer.c`、`verify_calli.ps1` 与 3 参 `kernel_fnptr_aot.exe` D+R 全绿；`verify_install.py --toolchain msvc --aot-tool --r5-dotnet` **退出 0**（含隔离 D/R 各 125/125 + 全部依赖负控）；`test_contract_docs.py` 与 `scripts/check_docs.py --all --toolchain msvc` **退出 0** |
| 4 路独立只读健全性复审（`@t80-aot-guard` / `@pinned-trim` / `@runtime-type` / `@bounds-facts`） | **W11-1（`#1012`）：`SOUND`**（4/4 `#984` + `#981` `Pack=1` + `REG-W10C-2` 全闭合；53/53 运行时 + 29/29 AOT + `TEST-051` `alternatives 5/5 RETURNED` D==R）；**W11-3（`#1011`）：`SOUND`**（5/5 `#987` 全闭合；44/44 `Nullable<T>` 动态复制 + 5/5 MXCSR + 9/9 FnPtr 拆箱 + 22/22 `Cast` + 6/6 CTest D==R）；**W11-Bonus（`#1014`）：`SOUND`**（4/4 `#988` 全闭合；56/56 `IdentityByRef`/`ROS`/`Volatile`/`Cast` 探针 + 6/6 CTest D==R）；**W11-4（`#1015`）：`SOUND`**（4/4 `#989` 全闭合；70/70 探针 + 5/5 `.NET 10.0.14` `Decimal` 四则运算 + `kernel.stack_struct_view` D==R） |
| 3 批 `surface` 8,170 行差分（`@eh-flow`） | 两批（`extra+numeric`）稳守 **`3,450/5,322 MATCH` / `1,126` `direct_all_match`**（非 ADR `330 -> 250 [-80]`）；三批（含 `--core`）达 **`4,188/8,170 MATCH`（+66） / `1,413` `direct_all_match`（+25）**（`--core` `738/2,848` / `287`）；`3/3` `recheck.py` D == R 逐行一致（各 12/12 负控）；9 项 Wave 11 目标首拒全清零且 `DEFECT-W11B-2` 抬升 38 行 `--core`；`regressions=0`、`differ=0`、`direct_il_lost=0`、`code=7=0`、`stage9_faults=0`、`readonly_slot_faults=0`、`0600058A` 稳守 `102`（0 政策蔓延） |
| Wasm32 11/11 全矩阵（`@wasm-verify`，Node v26.15.1 + HeadlessChrome/159） | **11/11 100% PASS**（`-Wall -Wextra -Werror -fwasm-exceptions` 0 告警）：`verify_wasm` 基础 + `--negative-fx`、`verify_wasm_graph`（**106 单元 / 106 对象 / 5 包文件 / 仅 `ncr_query`**）、`verify_wasm_objects`（8B 对齐数组 + `#981` `Pack=1` 函数指针）、**`verify_wasm_ctests` 46/46 核心 CTest（Node + Chrome 双跑，覆盖全部 69 项非框架 CTest 中 46 项 + 23 项显式排除）**、`verify_values_wasm`、`verify_profile_wasm`、`verify_timer_wasm`、`verify_wasm --aot-tool`（`Root`/`Callees`/`All`/`Calls.dll` 各 11 项篡改）、`compat/relink.py`（42 x64 + 4 布局 + **12/12 实测 Wasm32 `.o` Node 重链**）、**`verify_target_layout` D+R 双通过（同时核对 `.NET 10.0.14` x64 与 x86 参照，`failures=[]`）** |
| R5、`TEST-050`、`refcheck`、`variance` 与实时 R9 C2 推进（`@r5-blocker-trace`） | `installed.py` **188/232**（44/44 稳指 `060039e8`，`rows.csv` 与 `final13`/`final11` 逐字节一致，`test_installed` 6/6，`test_evidence` 3/3）；`extensions.py` 参数 **320/320**、`index`/`snapshot` 各 4/34；`readonly_signatures` **45/45 C ABI 0 延迟拒绝**；`refcheck` 原件与重建均 **37 match / 8 exception / 5 missing / 14/14 warm**（`Dict` 稳在 `11000eb9`，`test_run` 5/5）；`variance -AllowFinalizerGap` **20/22**（`failed=0`）；**TEST-050** `trio` 与 `five` 均 **1,042/1,436 + 84/84 负控**（`C# 1–13` **628/628 100.0%**，`C# 14` `414/808` 51.2%，0 回退）；实时纯 C11 R9 C1/C2 推进 **72/72 PASS**（**`060039E8`/`06000909`/`06003E16`/`06000265` 全清零**，7 处 `SR` 入口推进至 `060085E6` `GetManifestResourceStream`） |
| R6、`TEST-051`、`tail`、R7/R9 与独立纯 C11 复跑（`@t80-wait-oracle`，0 私有头） | **R6（D+R）：** `static/verify`（76 变异 + `TEST_ACTIVATIONS`）、`static/shapes` **36/36**、`cost/run.py`（Release 单跑：`BM-101 99.132 ns/op`、`BM-102 98.500 us`、`BM-103 5.403/9.270 us`，**14 项拒检 OK**）、`ncr_aot.exe` B-1 **2/2 正例（D==R 逐字节一致，`0u,0u,0u` 非终结见证）+ 26/26 负控**。**`TEST-051`（D+R）：** `83 scalar, 218 checked, 218/219 executed, notExecuted=['FE19'], lateRejections=[]`，**`alternatives 5/5 RETURNED`（`M29Indirect = RETURNED`）**、`MFE06 = RETURNED`、`isolated.Indirect = prepare/BadImage`（11+40 变异拒绝）。**`tail`（D+R）：** **40/40 PASS**。**R7/R9（D+R）：** **54/54** R7/R9 CTest、`drain/verify`、`verify_cooperative_aot`、`sdk/verify_consumer`、`verify_deferred` **96/96**、`verify_cwt_lifetime` **22/22**、`kernel.finalizer_unified` **16/16**、`kernel.tracing_win32_etw` **14/14**。**新目录纯 C11 复跑（`0` 私有头，D == R 逐字节一致）：** `38/38` R0..R8 零步拒检 + R9 C1/C2 + `8/8` 硬边界封闭 + `51/51` `.NET 10.0.14` 参照匹配 |
| 跨目标基准矩阵、多目标 Release SDK、R8/R9 打包与 `product.py`（`@spec-audit`） | **`cost/matrix.py`（`WIN-20261229XKT`）：** `84` 独立进程（7×12 单元 + 嵌入 R1 `BM-101..103`，`budgets_approved=False`，**16 项拒检 OK**）：Win-x64 R1 `122.733 ns/op`、AOT clamp `576.822 ns/op`、R9 C1 `934.097 ns/op`（`1.56x`）/ C2 `947.488 ns/op`（`1.58x` vs baseline `600.037 ns/op`）、Wasm32 interp `77.052 ns/op` / AOT `181.371 ns/op`。**多目标 `release_sdk.py`：** **`NovaCLR-wasm32-Release.zip`**（1,848,588 B，106 动态对象仅 `ncr_query`，0 开发路径残留，异地 `moved SDK` Node + Chrome 验真 PASS）；**`NovaCLR-win-x64-Release.zip`**（36,373,741 B，110 单元 / 108 对象仅 `ncr_query`）+ **`PrivateSymbols.zip`**（14,983,515 B）+ `verify` EXIT 0 + UTF-8 `源文件 tree` `symbolize.py` 诚实退出 3（Debug 重定位 `api.cpp:699`）。**打包与产品评审：** `novaclr-r8-final14.zip`（946/923）+ `novaclr-r9-final14.zip`（970/947，`test_pack` **23/23**）；`product.py --stage R9 --performance matrix-final14 --prior novaclr-r8-final13.zip` 诚实 **exit 3**（`release=False`，970 项，**11 项未闭合**：**`053.performance=PARTIAL`**、**`053.symbols=PARTIAL`**、**`053.rollback=PARTIAL`**、`053.{inputs,deployment,licenses,safety}=PARTIAL`、`049.members`/`053.{upstream,application,approval}=MISSING`）；`test_product` **11/11**、`test_release_sdk` **10/10**、`cost` **3/3**、`release` **25/25** 全绿 |

*诚实边界与证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* 明确保留的真实 OS/政策/CLI 边界与未闭合发布项包括：`FE19`（`no.`，CoreCLR 参照一致）、`0x0600402e`（`Lock::TryEnterSlow`）、未获批的 `0x0600058a` 环境变量边界（`102c`）、`SR`/`ResourceManager` 下游 `0x060085E6`（`RuntimeAssembly::GetManifestResourceStream`）、`SharedArrayPool<T>` OS 拓扑与计时边界（`0x060000DE` 等）、继续硬封闭的 `PinningRequired`/`ComInteropRequired`、`surface` 三批余下 `1,291` 条非 ADR-0032（主要为 SIMD `Vector64`/`Vector128` 417c、`0x0600058A` 102c、`11000374` 76c、`RuntimeType::GetAttributeFlagsImpl` 42c、`{ReadOnly,}Memory<T>::get_Span` 56c 等），以及 `product.py` 11 项未闭合发布判据（`release=False`）。**作者自检**为集成者双配 250/250 CTest 与 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet`；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 复跑（`0` 私有头）与 4 路独立健全性复审；**独立接手**尚待无先验上下文的第三方完成签署。基础提交为 `8685876`（`main`/`origin/main`），Wave 10+11 `final14` 与本轮文档同步改动保留于工作树待用户显式指示提交；保留未跟踪文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，`392/392` `final14` 构建源码输入零变更。

## 2026-12-31 Wave 10 通用能力深化（浮点常量折叠、泛型原子、`delegate*`/`calli` AOT、RVA 局部跨度、类型命名空间、Wasm32 11/11 与 R9 发行工具链）与全阶段同源复验（final13）

Windows x64 工作树作者自检、独立纯 C11 新目录隔离复跑、3 路独立只读健全性复审（W10-A/D `#899`、W10-B/E `#900`、W10-C `#923`）与 6 路并行只读验证，MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / pack 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror -fwasm-exceptions`）、Node v26.15.1 与 HeadlessChrome/159.0.0.0。本轮基于 Wave 9 本地洁净基线提交 **`8685876`**（`main`/`origin/main`，对应 `final11` 单内核 R0–R9 基线；Wave 10 `final13` 改动当前保留于工作树，待用户明确指示提交；未跟踪哨兵文件 `src/interp/内部 header.h` 14 B `aecb9819...` 保持未改动且未提交）。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final13` 构建并冻结同源双配置 SDK（`source-{Debug,Release}.json` 387 文件摘要完全一致，`include/novaclr/api.h` `af03ea36...` 与已采纳的 [ADR-0032](../adr/0032-finalization.md) `b572e2dd...` 保持不变），独立执行 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0、`tests/kernel/test_contract_docs.py -v` 退出 0。全部三路独立健全性复审确认 **`SOUND`**（0 安全漏洞，W10-C `270/270` 运行时 + AOT 复审全绿，`REG-W10C-1` `Array.Copy` 已闭合；仅保留一项非安全功能项 **`REG-W10C-2`** 留待 Wave 11 处理）；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 基础提交 `8685876` 上同源源码清单 `source-{Debug,Release}.json`（387 文件） | `a7f47188b702b693f66468993f0b285fa7da32a10e7f4d2f95d2bdfd99e0bb0f` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `7afe7f82386b90dac3407490cc9e1e2428d97e564c1657704c660389febae0c8` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `ae203f8f330d653cb746d286c5bb4ac1ded04a116cf707fc9ee0e63badaada3b` |
| 安装公开头 `include/novaclr/api.h`（R9 `NCR_ApiR9`，与 `final11` 逐字节一致） | `af03ea36be350f3eb605a8e224ae4fc0cf3c8afcf9fc863155de64e954935561` |
| 已采纳决策文档 `docs/adr/0032-finalization.md`（`Accepted`，与 `final11` 一致） | `b572e2dd983333f2a4f64fc0c677e7441dfc35b2c771b77fc89f3d396fcf13e3` |
| Debug / Release 离线工具 `ncr_aot.exe` | `b3283527060c2cb31a185f6ca81d8d17aeb52df928b10406391349ebd73236c6` / `e4b346fae4f0f7b09e17ce7ff41d934fad4d7f4424634621e9c3057c98b3ee21` |
| 默认联验 `installed-joint/installed.json` / `obs/rows.csv`（`rows.csv` 与 `final11` 逐字节一致） | `3af691af67376aef1afc32513622539783c20706f7ece243f6d1e20deaba09dd` / `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `13fea81a7ff8acde7d29b895f382b1ca197c967ea9777504d41fc7774685439d` |
| `refcheck` 原件 / 重建 `identity.json`（`rows.csv` `5459e0cc...` 与 `final11` 逐字节一致） | `a5b91b6d46c0d584e9c68c77350aeaa2fc18f06defdb2af8d46c54fcca8087ca` / `21ed0c784b281f296977e5d838f433a751be6d74e8faf9ab7aadbcf5059a1514` |
| TEST-050 `trio/summary.json` / `five/summary.json`（与 `final11`/`final10` 逐字节一致） | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` |
| `surface` `--extra` Release / Debug `summary.json` | `cc8e5732a1f91f230b926447c32e9e542a0a8aff6ffc4dec6935cc5bae21f2cb` / `bad15177f3b1f2b894b8b67acecb57217379397fef6399de5b9afd4764b126e1` |
| `surface` `--numeric` Release / Debug `summary.json` | `92995bc217c10d7d8b1a27fcdc003e9e69b08a223de9c8d7a88630f2f42eea44` / `afc52c824a13d6041d9ee8cd5035d74d832e84ea0723b1b40cb4c8638dbb7d16` |
| `surface` `combine-{Release,Debug}.json` / `transition-final11-to-final13.json` | `5d6ce3dbb491303d2151c0017bf4e51a169f20114177a06f83f1d4d2684478fb` / `d9b487a8f601bc4a5d6a87baf93a35809764522219d7717ad135506a756bc952` / `6429df0063a4e2c5ce0efb8ee593a8f9083321debac80e051f6a9b57aaf18dc4` |
| R8 本地包 `novaclr-r8-final13.zip`（941 项 / 918 源） / R9 本地包 `novaclr-r9-final13.zip`（956 项 / 933 源） | `b13987b3db0d46a77e57f01df570d48acff09ebead3ba0e350081a983239fc11` / `f6696b9f67c34a32311ca5ef5a740af9bfe862eaa40891dfaff172654ca3fb80` |
| 非 ASCII 路径隔离 R9 包 `novaclr-r9-isolated-final13.zip`（`源文件 tree` PDB） | `6aa4aa42e98d8de4b8da0a5731fbf8977f23bb9dfc1024c2263da87ecbcd4af1` |
| R8/R9 发行包 `NovaCLR-win-x64-Release.zip` / `PrivateSymbols.zip` / `verified.json` | `52ed625bd22a6b81775d3655865280106b5507c8f4898d35b5ea6c30063e74b7` / `2644d531598101b21210663d432d806461079213a6fe9b336423da48b74876de` / `2a6a839842f266d611e186146c2c38fa16310993a3e197c9cd6d13d63e77ad32` |
| Wasm32 `libnovaclr.a`（主构建 / 布局 Release / 布局 Debug） | `e2d6cb1eba993b432ba099897ce36d820ea85d9151368732a401d746a4bca720` / `84a81b752a793680b3649f29aa0057675b26c15d569561bd09e20551f4ba1f95` / `d650e03b2d5daa9e98a075e060578845e833af35c905a61cfbd1b97746300924` |
| Wasm32 `verify_values_wasm` / `verify_profile_wasm` / `verify_timer_wasm` 制品 | `9d475a1dacf907cd828b874b6042e914fef9ce659ebf837706f348f943262f4f` / `9770a00c9c9802c6d0fff3e73715362d3df5100b4aba5108838f6ef1c03e93d5` / `7d8f57031c60ae98be8e69eb7ab542ff9eccd11a99e95f3ce6e87f7d4604bf6f` |
| 成本与 IL 覆盖 `cost-Release/report.json` / `coverage-il-{Release,Debug}/summary.json` | `757fff3b5d64f0ad319eb2211628945ca5f19c1e86daf52afd681c76f616009f` / `336b07be1d2f7f06dd0e3fde4a143624d2c9a0d2046aff7b3b4a2140a6ebdd55` / `228dbe863f12aa2ae0b1e669737d3de6632c31dae4455b35f16533dfa00fa4cf` |
| 独立纯 C11 新目录复跑 `pure-c11-run/host-{Release,Debug}/observed.txt`（D == R 逐字节一致） | `3f9aefe38cbf0cc019049170e42979d67252a759fd24a3652787bb45a921ce3a` |

### Wave 10 通用能力与工具链增量（3 路独立只读健全性复审全获 `SOUND`）

- **浮点常量与分支传播（W10-A，`06001AEE` `12 -> 0`，`surface +12 MATCH` / `+4 direct_all_match`）：** 在[流事实](../../src/il/facts.cpp)为 `F32ToF64`/`F64ToF32` 及浮点条件分支将 `floating::FloatingEnvironment`（`stmxcsr`/`ldmxcsr 0x1F80`）提升至 `unpack`/`std::isnan` 之前，防范 sNaN/非默认舍入/DAZ+FTZ 下的硬件异常与舍入漂移，并新增永久 CTest `kernel.float_facts`（[浮点事实测试](../../tests/kernel/il/float_facts_test.cpp)）；11/11 实时 MXCSR 反例与 `Math.Clamp(double, 2.0, 31.0)` 逐位一致，经 `#899` 复审 `SOUND`。
- **泛型原子交换与比较交换（W10-B，`06003E16` 在 R9 C2 清零）：** 在[原子视图](../../src/bcl/net10/atomic_view.cpp)与[原子访问](../../src/vm/atomic_access.cpp)落地 `Interlocked::Exchange<T>`/`CompareExchange<T>`（同步移除无效 2 参重载并强化 `compile_calls`/`execute_service` 宽度与只读借用双层反篡改校验），新增永久 CTest `kernel.interlocked_generic`（[泛型原子测试](../../tests/kernel/bcl/interlocked_generic_test.cpp)）；经 `#900` 复审 `SOUND`。
- **托管函数指针 `delegate* managed<...>` 与 `calli` 全端打通（W10-C，含 `REG-W10C-1` 闭合）：** 在[托管间接调用](../../src/prepare/managed_calli.cpp)、[托管布局](../../src/types/managed_layout.cpp)、[AOT 托管 IR](../../src/aot/managed_ir.cpp)、[受管服务](../../src/bcl/net10/managed_services.cpp)（仅私有 `Service::ArrayContainsReferences` 对含函数指针元素返回 `1`，公开 `RuntimeHelpers.IsReferenceOrContainsReferences<FnHolder>()` 维持诚实 `false`）、[类型查询](../../src/bcl/net10/type_queries.cpp)与[托管移动](../../src/vm/managed_move.cpp)（`buffer_move` 写屏障路径对 `same_typed_function_elements` 强制同签校验）打通解释、静态 AOT 与 Wasm32 上的 `0x1b` 函数指针，新增永久 CTest `kernel.fnptr_aot`（[函数指针 AOT 测试](../../tests/kernel/ir/fnptr_aot_test.cpp)）并通过 `verify_calli.ps1` D+R；经 `#923` 独立复审 `SOUND`（`7/7` `#872` 安全项闭合、`270/270` 运行时+AOT 复审通过、`REG-W10C-1` 同型 `Array.Copy` 与重叠/GC 压力全绿）。**诚实留待 Wave 11 的非安全功能项 `REG-W10C-2`：** 纯函数指针结构体 `Span<FnHolder>.TryCopyTo` 与 `Span<FnHolder>.Clear` 因 CoreLib 直接按公开 `IsReferenceOrContainsReferences<T>() == false` 进入 `SpanHelpers` 未对齐字节路径，在 Stage 9 触发运行时安全守卫拒绝（`h=2, d=2`，无信息泄漏或类型混淆；对照 `Array.Copy`、`Span<FnHolder>.Fill` 与含引用混合结构 `Span<MixedCell>.{TryCopyTo,Clear}` 均正常通过）。
- **作用域 `LocalAllocPlan` 与 RVA 局部跨度共存（W10-D，`060029BA` `50 -> 0`、`06003D10` `2 -> 0`、`0600A2B5` `2 -> 0`）：** 在[栈分配计划](../../src/prepare/local_alloc.cpp)补齐 Shape 5 死分支写裁剪与孤立/重复 `WriteUnaligned` 拒检，在[字段跨度](../../src/bcl/net10/field_span.cpp)与[托管计划器](../../src/prepare/managed_plan.cpp)支持 `prove_rva_spans(..., ps.ordinary_locals())` 与 `PinnedStringView` 共存，新增永久 CTest `kernel.local_alloc_rva`（[局部跨度测试](../../tests/kernel/bcl/local_alloc_rva_test.cpp)）；经 `#899` 复审 `SOUND`。
- **认证 `RuntimeTypeCache::GetNamespace` 与通用自转发 `[Intrinsic]` 拒检（W10-E，`06000909` 在 R9 C2 清零，`surface` `code=7 == 0`）：** 在[运行时类型视图](../../src/prepare/runtime_type.cpp)认证 `0x06000909`/`0x06000906` 与 `RuntimeTypeHandleChecked`（`0x06000749`），在[托管计划器](../../src/prepare/managed_plan.cpp)守卫 `GenericFactory` 统一 `fold_call`，并在[服务目录](../../src/bcl/net10/service_catalog.cpp)以通用 `forwards_branch_to_self` 在 Stage 8 零步拒绝自转发 CoreLib `[Intrinsic]` 桩（如 `Single/Double::ConvertToIntegerNative<T>`，消除原先的 Stage 9 `NCR_LIMIT_EXCEEDED` `code=7`），新增永久 CTest `kernel.runtime_type_namespace`（[类型命名空间测试](../../tests/kernel/bcl/runtime_type_namespace_test.cpp)）；经 `#900` 复审 `SOUND`。
- **Wasm32 11/11 扩展验证、R9 发行工具链与新增 CTest 注册：** 新增 [verify_wasm_ctests.py](../../tests/kernel/targets/verify_wasm_ctests.py)（Node + Chrome 运行 **14/14** 核心 CTest）、[values_unsupported.c](../../tests/kernel/targets/values_unsupported.c)/[verify_values_wasm.py](../../tests/kernel/targets/verify_values_wasm.py)、扩展 [verify_wasm.py](../../tests/kernel/targets/verify_wasm.py) `--aot-tool`（覆盖 `Root`/`Callees`/`All`/`Calls.dll` 及各 11 项篡改）与 [relink.py](../../tests/kernel/compat/relink.py) **12/12 实测 Wasm32 `.o` + `libnovaclr.a` Node 重链**；升级 [pack.py](../../tests/kernel/release/pack.py)（同时支持 `--stage R8` `941/918` 与 `--stage R9` `956/933`，`test_pack.py` 22/22 零跳过）、[product.py](../../tests/kernel/release/product.py)（`--stage R9` 与 R8->R9->R8 回退，`test_product.py` 10/10 零跳过，诚实退出 3 / 11 项未闭合）、[symbolize.cpp](../../tests/kernel/release/symbolize.cpp)/[symbolize.py](../../tests/kernel/release/symbolize.py)（UTF-8 宽字符 API 修复并通过非 ASCII `源文件 tree` 隔离 PDB 实测）、[第三方说明](../../THIRD_PARTY_NOTICES.txt)对齐单内核 R0–R9，并补注册 `kernel.{batch,frame_borrow,arg_iterator}`（总 CTest 由 114 增至 **122**，双配 **244/244**）。

### `final11 -> final13` 五维迁移仪表板（明确区分 R0..R8 默认宿主与 R9 显式配置，D == R）

| 验证面与宿主配置 | 新增匹配 | 新增直入 IL 声明 | 已清首拒推进至下游 | 新增回退 | 完整场景通过 |
| --- | --- | --- | --- | --- | --- |
| **R0..R8 默认宿主 `surface`（5,322 调用 / 1,779 声明）** | **`+12`**（`3,438 -> 3,450`，较 `final2` `+921`） | **`+4`**（`1,122 -> 1,126`，失 `0`） | **`58`** 条（`06001AEE` `12->0`、`060029BA` `50->0`、`06003D10` `2->0`、`0600A2B5` `2->0`；`non-ADR` `390 -> 330 (-60)`、`code=7 == 0`、`0600058A` 稳守 `102`） | `0`（`DIFFER = 0`） | **`3,450 / 5,322`**（`--extra` `1,606/2,142`、`--numeric` `1,844/3,180`，D == R，`ADR-0032` 占拒绝 `1,542/1,872 = 82.4%`） |
| **R0..R8 默认宿主 `installed` / `extensions` / `refcheck` / `TEST-050`** | `0` | `0` | `0`（零默认放行蔓延） | `0` | `installed` `188/232`、`extensions` 参数 `320/320`、`readonly_signatures` `45/45`、`refcheck` `37/8/5`、`variance` `20/22`、`TEST-050` `1,042/1,436` + `84/84` 负控（`C# 1–13` 628/628 100%） |
| **R9 `seal_profile(C1/C2)` 公开宿主（实时纯 C11 72/72，D == R）** | Wave 10 纯 C11 新增 **`45/45`** `.NET 10.0.14` 参照（`Math.Clamp` / `Interlocked` / `Type.Namespace` / `delegate*`） | `—` | R9 C2 实测同时清零 **`060039E8`、`06000909` 与 `06003E16`**：7 处 `SR` 入口推进至 `06000265`（`Array::CanAssignArrayType`），2 处 `SharedArrayPool<int>` 推进至 `060000DE`（`Kernel32::GetCurrentProcessorNumberEx`），`G4` 稳在 `0600037A`（`ComInteropRequired` 封闭） | `0` | `DirectEventSource` C2 `NCR_OK`（GUID 逐字节一致）、`kernel.finalizer_unified` `16/16`、`kernel.tracing_win32_etw` `14/14`、纯 C11 `38/38` R0..R8 零步拒检 + R9 C1/C2 + `8/8` 硬边界封闭全绿 |

### 同源 `final13` 全阶段验证实测结果（6 路并行验证 + 3 路独立复审全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final13` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、归档、隔离安装与文档契约（`@integrator`） | 两配置各 **122/122 PASS**（合计 **244/244**，`/W4 /WX` 零警告，新增 8 项：`float_facts`、`fnptr_aot`、`interlocked_generic`、`local_alloc_rva`、`runtime_type_namespace`、`batch`、`frame_borrow`、`arg_iterator`）；`audit_headers` **109 生产单元**零越层；`audit_archive` + `audit_interface` **107 x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT / 0 `advapi32`、`Threads::Threads;bcrypt` 不变**；纯 C11 `profile/consumer.c`、`verify_calli.ps1` 与 `kernel_fnptr_aot.exe` D+R 全绿；`verify_install.py --toolchain msvc --aot-tool --r5-dotnet` **退出 0**（含隔离 D/R 各 122/122 + 8 项负控）；`test_contract_docs.py -v` 与 `scripts/check_docs.py --all --toolchain msvc` **退出 0** |
| 3 路独立只读健全性复审（`@bounds-facts` / `@pinned-trim` / `@t80-aot-guard`） | **W10-A/D（`#899`）：`SOUND`**（`stmxcsr`/`ldmxcsr` 汇编码位置核实 + 11/11 MXCSR 实时反例 + Shape 5 篡改负控 + `PinnedStringView`+RVA 共存 + 8/8 CTest D+R）；**W10-B/E（`#900`）：`SOUND`**（`06000909`/`06000906` 6/6 反篡改 + `06000749` 空句柄拒检 + `ConvertToIntegerNative` 4/4 Stage 8 拒检 + `AtomicExchange` 3/3 反篡改 + GC 压力 ~7,900 次 + 8/8 CTest D+R）；**W10-C（`#923`）：`SOUND`**（`7/7` `#872` 安全项闭合、`270/270` 运行时+AOT 复审 0 失败、`REG-W10C-1` `Array.Copy` 闭合；留记非安全功能项 `REG-W10C-2` `Span<FnHolder>.{TryCopyTo,Clear}`） |
| R8 `surface` 5,322 行差分（`@eh-flow`） | **`3,450 / 5,322 MATCH`（较 `final11` `+12`，较 `final2` `+921`）**、**`1,126` `direct_all_match`（`+4`）**（`--extra` `1,606/2,142` / `635`、`--numeric` `1,844/3,180` / `491`）；`recheck.py` D == R 逐行一致（各 12/12 负控）；**`code=7` 归零**（`{0: 3,450, 8: 1,872}`）；`06001AEE` `12->0`、`060029BA` `50->0`、`06003D10` `2->0`、`0600A2B5` `2->0`，`non-ADR-0032` 由 `390 -> 330 (-60)`，`0600058A` 稳守 `102`（0 政策蔓延），`regression=0` / `differ=0` / `direct_il_lost=0` |
| Wasm32 11/11 全矩阵（`@wasm-verify`，Node v26.15.1 + HeadlessChrome/159） | **11/11 100% PASS**（`-Wall -Wextra -Werror -fwasm-exceptions` 0 告警）：`verify_wasm` 基础 + `--negative-fx`、`verify_wasm_graph`（**105 单元 / 105 对象 / 5 包文件 / 仅 `ncr_query`**）、`verify_wasm_objects`、**`verify_wasm_ctests` 14/14 核心 CTest（Node + Chrome 双跑，含 `float_facts` 与 `fnptr_aot`）**、**`verify_values_wasm`**（`-Wpadded` Node + Chrome）、`verify_profile_wasm`、`verify_timer_wasm`、**扩展 `verify_wasm --aot-tool`**（`Root`/`Callees`/`All`/`Calls.dll` 各 11 项篡改，Node + Chrome）、**`compat/relink.py`**（`42` Win-x64 + `4` 布局 + **`12/12` 实测 Wasm32 `.o` + `libnovaclr.a` Node 重链**）、`verify_target_layout` Release + Debug（`failures=[]`） |
| R5、`TEST-050`、`refcheck`、`variance` 与实时 R9 C2 推进（`@r5-blocker-trace`） | `installed.py` **188/232**（44/44 稳指 `060039e8`，`rows.csv` 与 `final11` 逐字节一致，`test_installed` 6/6，`test_evidence` 3/3）；`extensions.py` 参数 **320/320**、`index`/`snapshot` 各 4/34；`readonly_signatures` **45/45 C ABI 0 延迟拒绝**；`refcheck` 原件与重建均 **37 match / 8 exception / 5 missing / 14/14 warm**（`Dict` 稳在 `11000eb9`，`test_run` 5/5）；`variance -AllowFinalizerGap` **20/22**（`failed=0`）；**TEST-050** `trio` 与 `five` 均 **1,042/1,436 + 84/84 负控**（`C# 1–13` **628/628 100.0%**，`C# 14` `414/808` 51.2%，0 回退）；实时纯 C11 R9 C1/C2 推进 **72/72 PASS**（`060039E8`、`06000909` 与 `06003E16` 全部清零，推进至 `06000265` / `060000DE`） |
| R6 / R7 / R9 与独立纯 C11 新目录复跑（`@t80-wait-oracle`，0 私有头） | **R6（D+R）：** `static/verify`（76 变异 + `TEST_ACTIVATIONS`）、`static/shapes` **36/36**、`cost`（Release 单跑：`BM-101 105.913 ns/op`、`BM-102 114.400 us`、`BM-103 5.598/9.767 us`，**14 项拒检 OK**）、`coverage/il`（**218/219 执行**，0 晚拒，`FE19 no.` 唯一未执行，11+40 变异拒绝）、`tail` **40/40**、`ncr_aot.exe` B-1 **2/2 正例（D==R 逐字节一致）+ 26/26 负控**。**R7/R9（D+R）：** `verify_deferred` **96/96**（16×3 D+R）、`verify_cwt_lifetime` **22/22**、`kernel.finalizer_unified` **16/16**、`kernel.tracing_win32_etw` **14/14**。**独立纯 C11 新目录复跑（`/TC /std:c11 /W4 /WX`，`/sourceDependencies` `private_src_headers=0`，D == R `observed.txt` 逐字节一致）：** **38/38** R0..R8 默认零步拒检 + R9 C1（6/6 参照 + R8 强租用）/ C2（双提供方 + 门控 + 回滚 + 外部静默 + `8/8` 硬边界封闭）+ **45/45** Wave 10 纯 C11 `.NET 10.0.14` 参照匹配 |
| R8/R9 打包、`product.py`、宽字符 `symbolize` 与 `release_sdk`（`@borrow-audit`） | `unittest discover tests/kernel/release` **22/22**；`pack.py` **R8**（941 文件 / 918 源，`test_pack` **22/22 零跳过**）与 **R9**（956 文件 / 933 源，`0` 重复，`107` x64 对象仅 `ncr_query`，`test_pack` **22/22 零跳过**，解包独立运行 `ref_fields.ps1 -Suite NullableBorrows` **40/40 Release + 40/40 Debug PASS**）；`product.py --stage R9` 诚实 **exit 3**（956 项，**11 项发布判据未闭合**，`release: false`，含 R8->R9->R8 回退演练，`test_product` **10/10 零跳过**）；`symbolize.py`/`symbolize.cpp` 在常规 `final13` 与非 ASCII **`final13/isolated/源文件 tree`** PDB 均正确输出 UTF-8 `api.cpp,699`；`release_sdk.py` `build --aot-tool` + `verify` + `test_release_sdk` **9/9 PASS**；`THIRD_PARTY_NOTICES.txt` 对齐单内核 R0–R9 |

*诚实边界与证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* 明确保留的真实 OS/政策/CLI 边界包括：`FE19`（`no.`，CoreCLR 参照一致）、`0x0600402e`（`Lock::TryEnterSlow`）、未获批的 `0x0600058a` 环境变量边界（含 `SR`/`ResourceManager` 下游 3 处必经位点）、`SharedArrayPool<T>` OS 拓扑与计时边界（`0x060000DE`、`Stopwatch` 等）、继续硬封闭的 `PinningRequired`/`ComInteropRequired`，以及非安全 Wave 11 待修项 **`REG-W10C-2`**（`Span<FnHolder>.{TryCopyTo,Clear}`）。**作者自检**为集成者双配 244/244 CTest 与 `verify_install.py --toolchain msvc --aot-tool --r5-dotnet`；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 复跑（`0` 私有头）与 3 路独立健全性复审；**独立接手**尚待无先验上下文的第三方完成签署。基础提交为 `8685876`（`main`/`origin/main`），Wave 10 `final13` 与本轮文档同步改动保留于工作树待用户明确指示提交；保留未跟踪文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，`387/387` `final13` 构建源码输入零变更。

## 2026-12-31 Wave 8 ADR-0032 采纳实施（Option C：`NCR_ApiR9` Phase C1 + Phase C2 / `TEST-080.4` 真实 Win32 ETW）与全阶段同源复验（final11）

Windows x64 工作树作者自检、独立干净重建、独立纯 C11 新目录隔离复跑与 15 路并行只读验证，MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / pack 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror`）、Node v26.15.1 与 HeadlessChrome/159.0.0.0。项目负责人基于 [ADR-0032 评审决策材料](adr-0032-decision.md) 正式批准将 [ADR-0032](../adr/0032-finalization.md) 由 `Proposed` 转为 **`Accepted`**（Option C 分阶段实施 Phase C1 + Phase C2，见 [DESIGN-036](../design/036-weak-lifetime.md) 与 [ABI 契约](../contracts/ABI.md)）。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final11` 构建并安装同源双配置 SDK（`source-{Debug,Release}.json` 377 文件摘要完全一致），独立执行 `verify_install.py --toolchain msvc --aot-tool` 退出 0、`scripts/check_docs.py --all --toolchain msvc` 退出 0。本轮通过新增版本化 **`NCR_ApiR9::seal_profile`** 在封闭期显式不可变交付 Phase C1 统一协作终结会话（`NCR_CAP_RUNTIME_LIFETIME`）与 Phase C2 受控平台事件追踪（`NCR_CAP_PLATFORM_EVENT_TRACING`，以 100% 原版 `.NET 10.0.14` IL 与真实 Win32 ETW `advapi32` 宿主适配器端到端闭合 **`TEST-080.4`**），同时严格保持 **R0 至 R8 表前缀与默认宿主 100% 不变且封闭（零默认放行蔓延）**、**`PinningRequired`/`ComInteropRequired`/实验开关/`0x0600058a` 封闭**、**R6 静态 AOT 子方案 B-1（`protocol = 3`、`NCB1` `0u` 见证）**、**Wasm32 `seal_profile` 返回 `NCR_UNSUPPORTED`** 及 **`novaclr.lib` 公开 C ABI 仅 `ncr_query` 且零 `advapi32`/UCRT 泄漏**，并修复 `pack.py` 打包缺漏（补入 `TwinFields.cs`/`TwinUse.cs`/`Boundaries.cs`）。全部 Wave 8 实现均经双路独立只读健全性审计确认 SOUND（0 遗留缺陷）；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 安装联验两份源码清单 `source-{Debug,Release}.json`（377 文件） | `5e389cda0c43b17838e8ada4dc5deacd5e0a5f3f3277606ef88936da5730a130` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `6ee4f020e09f89dc87dc542f04fa9fba17eb1b8e81e664b9949b58e79944303e` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `490586b3e387b575493fd2f4871e6424df5d493154607dc71b8a2e78e2c9f809` |
| 安装公开头 `include/novaclr/api.h`（R9 `NCR_ApiR9`） | `af03ea36be350f3eb605a8e224ae4fc0cf3c8afcf9fc863155de64e954935561` |
| 已采纳决策文档 `docs/adr/0032-finalization.md`（`Accepted`） | `b572e2dd983333f2a4f64fc0c677e7441dfc35b2c771b77fc89f3d396fcf13e3` |
| Debug / Release 离线工具 `ncr_aot.exe` | `bc6c95b7009d5c1753639b7708936ec7c8c959ec47d87cfec04ed4988b5a80f6` / `36a876662b3b1ddbcdcd5a521d9af9d3b5b9e9835ecb24b86eda2b567e9674e6` |
| 默认联验 `installed-joint/installed.json` / `obs/rows.csv`（`rows.csv` 与 `final10` 逐字节一致） | `5019219e71c89082389b2acfe93495455d2b72daf4e830868773b73288139e4b` / `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `64ec492c5c5c1759d59d989a729499860e41759c3133bc3bd583b0f83869ff0f` |
| `refcheck` 原件 / 重建 `identity.json`（`rows.csv` `5459e0cc...` 与 `final10` 逐字节一致） | `23ec3099733bb9a00408d4c8aa4824afa06bdae05dbd3751fc1bf1903def9b0e` / `b0d26b4c1f0bf87b9acbae43706ebbe433d775f2d7eafb5f8e81f27e6f9e3d75` |
| TEST-050 `trio/summary.json` / `five/summary.json`（与 `final10` 逐字节一致） | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` |
| `surface` `--extra` Release / Debug `summary.json` | `bfc9f02eda6ce5979671a0b4045c4c11281513387e3c429024150a9a6bf68e15` / `666f4d4358716e8f2db0fe9bca1770449e04d95d5824d81dd40914b8946551f0` |
| `surface` `--numeric` Release / Debug `summary.json` | `fe6f8293c4eff629cf7fcc7a40bcebb20453cfca0203251b72f16ab6d6dd313c` / `f11f32f284653bc79c931d7810d664ccf4136fc744aea7139027ff991f12aca9` |
| `surface` `combine-{Release,Debug}.json` / `transition-final10-to-final11.json` | `535bd24e974e81a3ab6af0ed8c6e5257c3f72ea0410290009002b8fe5d9b894e` / `4b7aca2a6f72dbfdeba8f18370aa4312cd291bae34a424a7d3e8d615b81682e3` / `10d0d88b8a74f4359e2f4c76eac2c9e3ae7de6eb3922007cf4187c8fd49f71e1` |
| R8 发行包 `NovaCLR-win-x64-Release.zip` / `PrivateSymbols.zip` / `verified.json` | `a7b5aed6ece426e5aee25debd1cc1d0833e406a538d543631a7d6aa44e558612` / `10168f677bf245667462c485d544f8557264eb8f3d39ae831baf98dd876ac706` / `fe885a11fb2aba4384cb3dbb94cb6cee5ae3557c5e13e76836bc5b57480d2056` |
| R8 本地包 `novaclr-r8-final11.zip`（935 项 / 912 源，补全 3 个 `NullableBorrows` 源文件） | `5248b8bba596352d21ed25e26d60a3e0dc0f048eaaab70bc03ada49bd3d79a3f` |
| Wasm32 `libnovaclr.a`（主构建 / 布局 Release / 布局 Debug） | `3b9f56122cc8cff52bc2cf5397f899e4707e5b86892b3a93c4792221fd30420c` / `88f15e6a0e02bfb89b413a527ca8fc3e78d030dc93337be1b8ca8ad49fcbf631` / `9fc0a353df69f8e39d4d37f3e4eae3578dcd9a8e6764242714c1c8d5470cc8af` |
| Wasm32 `verify_timer_wasm` `timer.wasm` / `verify_profile_wasm` `profile.wasm` | `93af247a8d7113e9d3e395998f32432e1d9dfd35f89693e4137489a6372fc166` / `ef7f56693f7895abfa436e0eb2e2a84523c6d496e66e2a776f650d7b4dc441b3` |
| 成本与 IL 覆盖 `cost-Release/report.json` / `il-managed-{Release,Debug}/summary.json` | `5daeaf7c943443e8d4ea411f8487fbdf01637f26c2482f43653bcd09d4967b14` / `12fc3143b29b3094ca5470c93f33f33b6f91064c726a34dc3954088ef745fa63` / `7467892f7e17494f95771f3f5b25891ad3c48fa0db3d341fde48fb895391516e` |
| 独立纯 C11 新目录复跑 `part1` `replay_report.json` / `host-{R,D}/host.log` | `5fef7dc041c87eb77764ed13113b0e9470e2ef46a8a3b8864274c73b3cb2eea1` / `3815cde7c5270a7e856d77f1e009310ad7a4600d00ecce0d927e96260b217a73` |
| 独立纯 C11 新目录复跑 `part2` `final11_replay_report.json` / `host-{R,D}/r9_host.log` / `R9ReplayCases.dll` | `dfea03f1e02fec3ecc6ae06bfd66e81c32fc3afb1b04d3b49097230b3918f49c` / `1e07e8ba03c481ddc1dfaffa6c4a121685881685e2dca1cdacef75ab9fac961a` / `5a14434279ca3444bede8db27c2c1846f71475bbdd7c2ab428ec4d316b114c50` |

### Wave 8 ADR-0032 Option C 核心增量（全部经双路独立只读健全性审计确认 SOUND）

- **Track 8A · `NCR_ApiR9::seal_profile` 协议、契约检查器与 R0..R9 重链：** 在[公开头](../../include/novaclr/api.h)追加冻结 `NCR_ApiR8` 之后的单槽 `NCR_ApiR9::seal_profile`（Win-x64 152 B / Wasm32 80 B）及零填充结构 `NCR_Profile`（32 B）、`NCR_TraceEvent`（96 B）、`NCR_TracingHostGate`（48/28 B）、`NCR_TracingProvider`（80/52 B），同步更新 [ABI 契约](../contracts/ABI.md)、[状态码契约](../contracts/error-codes.md)、[文档与契约检查器](../../scripts/check_docs.py)（19 项声明 + `ABI_SAMPLES[8]` [R9 消费者](../../tests/kernel/profile/consumer.c)）、[契约变异测试](../../tests/kernel/test_contract_docs.py)与 [R0..R9 重链脚本](../../tests/kernel/compat/relink.py)；`<novaclr/api.h>` 严格隔离于[宿主入口](../../src/host/api.cpp)，内部运行时通过[生命周期桥接](../../src/runtime/lifecycle.h)纯 POD 交互，并注册永久 CTest `kernel.profile_abi`（[配置契约测试](../../tests/kernel/profile/profile_test.cpp)）。
- **Track 8B · Phase C1 统一协作驱动与终结执行者（`NCR_CAP_RUNTIME_LIFETIME`）：** 在[执行门控](../../src/threading/execution_gate.cpp)、[协作驱动](../../src/runtime/cooperative_driver.cpp)、[调用驱动](../../src/runtime/call_driver.cpp)、[托管计划器](../../src/prepare/managed_plan.cpp)（含 ECMA-335 `CallVirt` 非空接收者 `arg 0 = NonNull` 传播）与[域目录](../../src/runtime/catalog.cpp)统一 `CooperativeDriver` 与 `FinalizerExecutor` 为单一 `ExecutionGate` 协作会话：硬编码零实验开关 `LifetimePlanOptions{false, false}`，支持 `seal_profile` 与 `seal`/`seal_static` 三向互斥、准备期事务性传递终结器发现与缓存固定、`SyncScope` 覆盖 `invoke_values` `host_publish`、增量 GC `fell_back = true`、同步/定时器协同及 `request_close` + `advance` 交付 32 字节 `NCR_CloseReport`（终结器未处理异常锁存为 `NCR_CALLBACK_FAILED`，关闭绝不代跑用户终结器），并注册永久 CTest `kernel.finalizer_unified`（[统一终结测试](../../tests/kernel/runtime/finalizer_unified_test.cpp)）。
- **Track 8C · Phase C2 受控平台事件追踪与 `TEST-080.4` 真实 Win32 ETW 闭环（`NCR_CAP_PLATFORM_EVENT_TRACING`）：** 新增[追踪服务目录](../../src/bcl/net10/tracing_services.cpp)（24 项高位隔离服务 `0x80000201u..0x80000218u`，含 6 处字节偏移保真投影及严格限定于 `0x06009b32`/`0x06009ac8` 的 `EnterEventListenersLock`/`ExitEventListenersLock`，精确校验 `.NET 10.0.14` IL 与局部签名、`I_00245B58` GUID 命名空间 `482C2DB2-C390-47C8-87F8-1A15BFC130FB` 及 `Family` 子类写事件规则）与[追踪会话](../../src/runtime/tracing_session.cpp)（以可终结 `OverrideEventProvider` 绑定 `vm::ResourceOwnershipTable`、`(event_source, frame_depth)` `InitScope` 非阻塞回滚与双句柄清零、互斥叶锁 DAG、免 GC 预分配 `listeners_lock_`、三态 `poll_quiescent`/`release_source` 单次释放不变量及零 UCRT `snprintf` 纯 C++ 格式化），注册 3 项永久 CTest `kernel.tracing_services`、`kernel.tracing_e2e` 与 **`kernel.tracing_win32_etw`**（[真实 Win32 ETW 测试](../../tests/kernel/runtime/tracing_win32_etw_test.cpp)，7 项真实 `advapi32` `EventRegister`/`EventSetInformation`/`EnableCallback`/`EventWriteTransfer`/工作项 `EventUnregister` 排空场景，总 CTest 由 109 增至 **114**）。
- **R6 静态 AOT 子方案 B-1、Wasm32 显式拒绝与 `pack.py` 打包补全：** 在[混调清单](../../src/aot/mixed_manifest.cpp)加入 `plan.tracing_enabled` 拒检并扩充[静态终结守卫测试](../../tests/kernel/static/finalizer_aot_test.cpp)至 `[1/5]..[5/5]`（覆盖 `0x80000201u..218u`、`seal_profile` 互斥与实时 `ncr_aot.exe` 拒检）；新增 Wasm32 拒绝用例[profile_unsupported.c](../../tests/kernel/targets/profile_unsupported.c)与[verify_profile_wasm.py](../../tests/kernel/targets/verify_profile_wasm.py)（Node + HeadlessChrome/159 双验证 `NCR_UNSUPPORTED` 及普通 `seal` 恢复）；在[打包脚本](../../tests/kernel/release/pack.py)补入 `TwinFields.cs`/`TwinUse.cs`/`Boundaries.cs`（R8 本地包增至 **935 文件 / 912 源**），独立解包后 `ref_fields.ps1 -Suite NullableBorrows` 双配置 40/40 通过。

### `final10 -> final11` 五维迁移仪表板（明确区分 R0..R8 默认宿主与 R9 显式配置，D == R）

| 验证面与宿主配置 | 新增匹配 | 新增直入 IL 声明 | 已清首拒推进至下游 | 新增回退 | 完整场景通过 |
| --- | --- | --- | --- | --- | --- |
| **R0..R8 默认宿主 `surface`（5,322 调用 / 1,779 声明）** | `0` | `0`（稳守 `1,122`，失 `0`） | `0`（`1,884` 同拒，零默认放行蔓延） | `0`（`DIFFER = 0`） | `3,438 / 5,322` `match_stable`（与 `final10` 逐行 `5,322/5,322` 一致） |
| **R0..R8 默认宿主 `installed` / `extensions` / `TEST-050`** | `0` | `0` | `0`（`installed` 44/44 与 `extensions` 60/60 稳拒 `060039e8`） | `0` | `installed` `188/232`、`extensions` 参数 `320/320`、`TEST-050` `1,042/1,436`（`C# 1–13` 628/628 100%，`84/84` 负控） |
| **R9 `seal_profile(C1)` 公开宿主（`NCR_CAP_RUNTIME_LIFETIME`）** | 新增 11 类公开 C1 场景（C11 复跑 `6/6` + `CwtLifetimeCases` `5/5`） | `—`（新公开 R9 能力） | `TEST-050/G4` 清除 `06000043` 推进至 `0600037a`（`ComInteropRequired` 封闭） | `0` | `kernel.profile_abi`、`kernel.finalizer_unified`（8/8 × 3）、纯 C11 复跑 6/6 `.NET 10.0.14` 参照 + R8 强租用 + 终结故障 `NCR_CloseReport` + 6/6 硬边界拒检 |
| **R9 `seal_profile(C2)` 公开宿主（`RUNTIME_LIFETIME \| PLATFORM_EVENT_TRACING`）** | `0`（既有默认 `SR=false` 语料）+ 全套公开事件源场景 | `—`（严格原版 `.NET 10.0.14` IL，禁 `SR=true` 捷径） | 实测清除 `060039e8`：`installed`/`extensions`/`TEST-050` 推进至 `06000909`，`surface/S00140` 推进至 `06003e16 IL_0072`，`ArrayPool.Shared` 推进至 `06000286` | `0` | **`TEST-080.4` 闭合**：`kernel.tracing_services`（24 项）、`kernel.tracing_e2e`、**`kernel.tracing_win32_etw`（7/7 真实 Win32 ETW 场景）**、纯 C11 `DirectEventSource`（42/42）与独立复跑 `r9_phase_c2` 全绿 |

### 同源 `final11` 全阶段验证实测结果（15 路并行验证全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final11` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、目标、归档与隔离安装（`@integrator` / `@archive-hygiene`） | 两配置各 **114/114 PASS**（合计 **228/228**，`/W4 /WX` 零警告，新增 5 项 Wave 8 CTest）；`rules.py` 与 `CMakeLists.txt` 精确同步；`audit_headers(..., aot_tool=True)` 各 **109 个生产单元**（107 运行库 + 2 AOT 工具，149 生产头）零越层；`audit_archive` + `audit_interface` 各 **107 个 x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT 泄漏、`Threads::Threads;bcrypt` 不变**；`dumpbin /directives` + `/symbols` 确认 **`0` `advapi32`/Win32 ETW 导入**；纯 C11 `tests/kernel/profile/consumer.c` 双配 `R9 profile consumer OK`；`verify_install.py --toolchain msvc --aot-tool` **退出 0**；`scripts/check_docs.py --all --toolchain msvc` **退出 0** |
| 独立干净目录重建与健全性复核（`@borrow-audit`） | 独立空目录全量重建（377/377 源码清单匹配 `5e389cda...`）：**228/228 CTest PASS** + Wave 8 11 项核心 CTest × 3 轮压测 **66/66 PASS**、8/8 D+R 审计（109 单元 / 107 对象仅 `ncr_query` / 0 `advapi32` / 0 UCRT）、4 组 C11+C++17 `consumer.c` 全绿、Wave 6 4 配置对抗/篡改套 **816/816** 正例 + **24/24** 负控 + **48/48** 篡改组 0 失败 |
| TASK-080 / Wave 8 Option C 与真实 Win32 ETW `TEST-080.4` 审计（`@t80-weak-audit` / `@t80-aot-guard`） | `0032-finalization.md` 与 `docs/adr/README.md` 同步 `Accepted`；零实验开关/零 `0x0600058a`/零生产代码 `advapi32` 扫描 0 命中；**30/30** TASK-080 与 Wave 8 CTest D+R PASS（含 `tracing_win32_etw` 7/7 真实 Win32 ETW 场景）+ 5×3 压测 30/30 PASS；`verify_cwt_lifetime.ps1` **2/2** PASS；纯 C11 默认公开 ABI 负控 **12/12 R1 + 12/12 R8** D+R 零步零效果拒绝；纯 C11 R9 硬边界探针 D+R 通过（C1/C2 均 5/5 正例 + 2/2 `FromIntPtr` 类型混淆拒检 + 6/6 `Pinning`/`ComInterop`/`SR=false` 封闭拒绝）；R6 B-1 `finalizer_aot_test` 5/5 × 3 D+R + `ncr_aot.exe` 2/2 正例（D==R 逐字节一致，`protocol=3u`、`NCB1`）+ **26/26** 负控（含 `RentPool` `060039e8` 与 `AllocEs` `EventSource`）全拒 |
| 独立纯 C11 新目录隔离复跑（`@t80-wait-oracle`，0 私有头） | `E:/nova-sw-t80-wait-oracle/final11-replay/verify-final11`（`/TC /std:c11 /W4 /WX`，`/sourceDependencies` 确认 `0` 条 `src/` 私有头，D == R 日志逐字节一致）：**Part 1** R0..R8 默认与 Wave 7 A/B/C **68/68**/配（**136/136**，零默认放行蔓延）；**Part 2** R9 `seal_profile` **3/3 套件 D+R 全绿**（校验与 4/4 默认零泄漏、Phase C1 **6/6 `.NET 10.0.14` 参照逐位一致** + R8 强租用 + 终结异常 `NCR_CloseReport`、Phase C2 双提供方 `ArrayPoolEventSource` + RFC-4122 v5 GUID + 38 B 元数据 + 跨线程 `NCR_TracingHostGate` + 6 类事件 + `EarlyInitRollback` 2/2 + `poll_quiescent` 故障锁存与单次 `release_source` + `ArrayPool.Shared` 清除 `060039e8` 推进至 `06000286`） |
| 默认 R5 联验、`extensions`、`refcheck`、TEST-050 与实时 R9 C2 推进（`@r5-blocker-trace`） | `installed.py` **188/232**（44/44 稳指 `060039e8`，`rows.csv` 与 `final10` 逐字节一致，`test_installed.py` 6/6，`test_evidence.py` 3/3）；`extensions.py` 参数 **320/320**、`index`/`snapshot` 各 4/34；`refcheck` 原件与重建均 **37 match / 8 exception / 5 missing / 14/14 warm**（`Dict` 稳在 `11000eb9`，`test_run.py` 5/5）；**TEST-050** `trio` 与 `five` 均 **1,042/1,436 match / 394 拒绝 / 84/84 负控**（`C# 1–13` **628/628 100.0%**，`C# 14` 414/808，0 回退）；实时纯 C11 R9 C1/C2 推进 **42/42 PASS**（`DirectEventSource` 仅 C2 返回 `NCR_OK`，`060039e8` 在 C2 实测清除并推进至 `06000909` / `06003e16 IL_0072`，`G4` 清除 `06000043` 推进至 `0600037a`） |
| Wave 7 A/B/C、跨目标布局与 18/18 核心回归（`@pinned-trim` / `@dict-factory` / `@plan-obligations` / `@types-layout` / `@archive-hygiene`） | **Group A：** `w7_bitcast` 公开 C ABI **80/80** + 11/11 `Parse`/`Convert` 清零 `06008369` + 64/64 负控 + 内部 160/160 + `String::Trim*` 208/208 零回退。**Group B：** 4 组合 136 行 **544/544**（与 `final10` 逐字节一致，`ok=44`/配 = 176/176，`ref_0266=0`，38×`060039e8` 在默认 `seal` 维持封闭）。**Group C：** D+R 364 行 **728/728**（直接 `MATCH` **280/280**，`0600A28C_IL0039=0`，对抗负控 **96/96**）。**跨目标 `{8,8}/{4,8}/{4,4}`：** Win-x64 D+R 与原生 Emscripten Wasm32+Node **3/3** 全绿 + 18/18 类型/元数据 CTest。**核心回归：** **18/18**（含 `readonly_signatures` **45/45 C ABI 0 延迟拒绝**、`byref_errors`、`NullableBorrows`、`RefFields`、`verify_r5`、`verify_countdown`、`verify_closure`、`pinned_count`、`verify_windows_locale`）100% PASS |
| R6 / R7 / R8 / Wasm32 / `release_sdk` 全量 `final11` 复验（`@aot-interp` / `@gc-finalizer` / `@eh-flow` / `@wasm-verify`） | **x64 R6 100%：** `verify_segments`、`aot/verify`（162 向量 / 22,594 截点）、`aot/verify_package`（包 4501）、`static/verify`（76 变异 + `TEST_ACTIVATIONS` 22 方法 / 12,329 字）、`mixed/verify`、`static/verify_borrows`、`static/shapes`（36/36）、**`compat/{verify,relink}`（42/42 R0..R9 双向重链含 `--r8 final10 --r9 final11` + Wasm32 R9 布局 `[20,40,44,48,64,76,80,32,96,28,52]`）**、`cost`（`BM-101 106.891 ns/op`，`BM-102 136.900 us`，`BM-103 8.909/15.266 us`，14 项拒检 OK）、`coverage/il`（218/219 执行，0 晚拒，11/40 变异拒绝）及 8 项独立脚本全绿。**Wasm32 8/8 100%：** Emscripten 3.1.56 `-Wall -Wextra -Werror` 零告警，`verify_wasm_objects`、`verify_wasm`（基础与 `--aot-tool` + `--negative-fx`，Node + HeadlessChrome/159）、`verify_wasm_graph`（**105 单元 / 105 对象 / 5 包文件 / 仅 `ncr_query`**）、`verify_timer_wasm`（Node + Chrome）、**`verify_profile_wasm`（`-Wpadded` 零填充，Node + HeadlessChrome/159 `R9 PROFILE UNSUPPORTED OK`）**、`verify_target_layout`（R+D 双通过，win-x64 `105` / wasm32 `108` 字）。**x64 R7 100%：** 14/14 套件（含 R6 `-LegacyPrefix` 重链 + `seal_static(7011)` 6/6、`verify_thread_static` 17/17、`verify_deferred -Repeats 3` 16×3）+ **82/82** R7/GC/终结/统一/追踪 CTest D+R（含 `kernel.finalizer_unified` 8/8 × 3）全绿。**R8 与发行包 100%：** `surface` 5,322/5,322 零回退零差异、`test_contract_docs`、`manifest`（172 文件）、`tail`（40/40）、`host_values`（14/14）、`boxing`（210+310）、`integers`（14,352 + `narrow` 696）、`numeric`（4,292 + `tanh` 36）、`value_binding`、`variance -AllowFinalizerGap`（20/20 + 2 ADR-0032）、**`pack --stage R8 --aot-tool`（935 文件 / 912 源，17/17 `test_pack`，解包源码独立复跑 `ref_fields.ps1 -Suite NullableBorrows` D+R 40/40 PASS）**、`product`（exit 3 / 11 项未闭合，`test_product` 6/6）与 `release_sdk`（`build --aot-tool` + `verify` + 私有符号化 + `test_release_sdk` 9/9）全绿 |

*证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* **作者自检**为集成者双配置 228/228 CTest 与 `verify_install.py --toolchain msvc --aot-tool` 及各模块作者双配验证；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 Part 1（136/136）与 Part 2 R9 C1/C2 复跑（`0` 私有头）以及独立空目录全量重建（228/228 + 66/66 压测）；**独立接手**尚待无先验上下文的第三方按[实施单](../tasks/077-r5-closure.md)及 `E:/nova-sw-t80-wait-oracle/final11-replay/run_final11_replay.ps1` 完成签署。保留工作区既有未跟踪文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，0 新增 CRLF；`final11` 冻结后仅作文档同步，非 `docs/` 树 6,694 文件零变更。

## 2026-12-31 Wave 7 三组首拒清零（A+B+C 116/116）、ADR-0032 评审材料与全阶段同源复验（final10）

Windows x64 工作树作者自检、独立隔离纯 C11 复跑与 14 路并行只读验证，MSVC 19.52.37032、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror`）、Node v26.15.1 与 HeadlessChrome/159，默认配置，未改变 EventSource、资源键或系统文化。按[双配构建与联验实施单](../tasks/077-r5-closure.md)与 [Wave 7 实施计划](../tasks/076-surface-plan.md)在 `E:/nova-sw-integrator/final10` 构建并安装带 Calls、AOT 工具与 MSVC 依赖记录的双配置 SDK，独立执行 `verify_install.py --toolchain msvc --aot-tool` 退出 0。Wave 7 全部三组通用能力（Group A `06008369` 100 次 + Group B `06000266` 12 次含范围守卫补强 + Group C `0600A28C IL_0039` 4 次含全部 6 处 CoreLib 只读受限虚调用）均经独立只读健全性审计确认 SOUND（0 缺陷），**116 / 116 目标 `surface` 首拒全部清零（0 残留、0 回退、0 `DIFFER`、0 溢出、Release == Debug）**。同期交付面向项目负责人的 [ADR-0032 评审决策材料](adr-0032-decision.md)，[ADR-0032](../adr/0032-finalization.md) 严格维持 `Proposed` 且逐字节冻结（`a62c370cf4fc6eaff0cb075ef628f880db2ccdc3d17c73f073b314c4f42a2154`），公开 C ABI（`ncr_query`）零终结器/弱引用/ETW/EventPipe/环境变量放行；TASK-071、TASK-076 至 TASK-080 保持 ACTIVE（未获无先验背景的第三方独立接手）。

| 实物 | SHA-256 |
| --- | --- |
| 安装联验两份源码清单 `source-{Debug,Release}.json`（368 文件） | `bd83f924a42502092349a60af5c5a1d58ec0be84ca98bd1d308267fe1b2973d3` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `c5482d3fe5b041e66377f69a42c00acf0f6958730eb4125db29fff2c40c84f1b` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `d4c7058834709398018aad50171c3223dd2168fdb4a25c58944e23b47bcdd61e` |
| 安装公开头 `include/novaclr/api.h` | `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81` |
| Debug / Release 离线工具 `ncr_aot.exe` | `142e048f5594936c0de72cb20aa0c15be3b45fa9496bb0705ff00c9d6bddf8fb` / `b66c9939f38da34c4eaec4892fa1c01377a14acccf9cb437020e7361edcf5f91` |
| 默认联验 `installed-joint/installed.json`（集成 / 独立复跑） | `773a52fdbc3e39ed2086aaf3771110a5aa0a29df1b52d2c08ecbf96f3ca32dda` / `fe45e271cbe8cabafbe0c27be15be1d5e2bea8f7ad66678e60cb4f3889806930` |
| 默认联验 `installed-joint/obs/rows.csv`（与 `final9` 逐字节一致） | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json`（集成 / 独立复跑） | `efc23c9ae0181cc00f0e0144da1fb3356fd041238ab66a789735c59505437dbc` / `706a107d12259b67b814922305dcd42b7b5e5c87f946a02451af62802a0e8da4` |
| `refcheck` 原件 / 重建 `identity.json`（集成 / 独立复跑） | `86daf5a3451227e2f4203f80d56c7f9da0c35f51f9b5d42e4fab16331a660286` / `987ac24d279a098e091eaa59297a5c8bb2bac4dbdab75c138077dc67f3c12fda`（独立：`a93d0b801bffaf3dc33e85fbd5ebb7328258c194d9c5eeb5e447b912f9e12da6` / `049319705a3adab51a3b0ed4c12c1eb3049906dc8895215654d7f724e13a441b`） |
| NullableBorrows 优化开 / 关 `Novel.dll` | `f705350e2d38e042d4af7c98107919697e388aef6b03c5c5e601e121cf3d893b` / `740d266c131ea3960273a7e0367e3038bf5aad64e6a890ea53a499355342257c` |
| TwinUse 优化开 / 关 `TwinUse.dll` | `4f25459c0f5936daa8affbdde846c8ed9199c188d00fa97c592fd7997616a708` / `ce8fccae8b3c67ee9847b1def26e99f169fbcb40ee4d540da816aa41e6181822` |
| TEST-050 `trio/summary.json` / `trio-diff-final9` / `trio-diff-a16` | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `9aa394e59ecc0a6c77c8186234294b3252657dae57ea9af46aeaa5c3c71b86d7` / `2e44d0a54565ca221b41c461f2088d3e2e02397769e905a7537c9b703258019b` |
| TEST-050 `five/summary.json` / `five-diff-final9` / `five-diff-a16` | `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` / `3b5628d0110c6989e7ed734e994137f075b1fee456577b9cee0d48e2b582c0f6` / `24e668d1115c48be8483a812a924f8e4676be21f12636e78d54e791a1c931670` |
| `surface` `--extra` Release / Debug `summary.json` | `9fbb0edad61e0cc5f037accb121e6c8fc953704de7ea8948aec2a5e92f28a06a` / `6ea50ddb35850541981d13adac134478b1728aabbe7b2f666aafd693a4f2ed07` |
| `surface` `--numeric` Release / Debug `summary.json` | `9e4cc9b9858f2fe56b73bde7abea5e6882d48e68ffb92809a34cd5842121909c` / `7299c282552a7986df37e58f13e7fdd0de5a944fecd911f99d7595cf31e26064` |
| `surface` `combine-{Release,Debug}.json` / `transition-final9-to-final10.json` | `ee7b814a6bd3780368acb8e43d81a9b707a0fc27de67567db02a20c58875a9cd` / `c1b0e84e37eb8fa6e7933c83a78baa730ef704e23869012e9ead467538ffa31e` / `cf030a244b333246ce186408b6920f0a500836b20d676bc7b0c8ab7f13c1db81` |
| R8 发行包 `NovaCLR-win-x64-Release.zip` / `PrivateSymbols.zip` / `verified.json` | `cdfc42e1625d5058a4868e05f87b1db256325ddebd74983c264a43a70f8ad40b` / `b487512f74a7f766762222e1f8cf88b8f76023ad71a7c1db1a79019e4c868943` / `c0afca6ea552537d207c8c1e4f5c9dd50dcbe8efde4f4b6395fbd929e170aad1` |
| R8 本地包 `novaclr-r8-final10.zip`（923 项 / 900 源） | `e57063f48ca1079e72b01b21ca09c51b9ed5c7812493ef875b7027b86e5890f3` |
| Wasm32 `libnovaclr.a`（Release / Debug）/ `verify_timer_wasm` `timer.wasm` | `46233ff027377f224c32410e693d4751fdb9dda1ed9cd8b5f3a48c7a60b96b18` / `07aae5a984d3ab7950c2e3096821149fee7311b0c19fcf73cbff7bb08a0d0cc5` / `23a2653a2f8928b57e03dab8b9dd1fb2061c5fb9d292c8f4b1b851400c0c58f7` |
| 成本与 IL 覆盖 `cost-Release/report.json` / `il-managed-{Release,Debug}/summary.json` | `f7ce50e1cfe3e30df6e11945c65cf8341e8289d91b366e4e2cbf9c96be1cc800` / `f534f273e5fc4d1b3b0989eba4f030930c942ab724cdfcec915d90753e5fda7d` / `ecbf273c40c3f597e2d4264aebe0fb01b51ad531b11d2840644149a27e4c36ff` |
| TASK-080 `verify_cwt_lifetime` `CwtLifetimeCases.dll` / `oracle.txt` / `observed.txt` | `578828a7c49d9b17949f2df9b831f1f73aa7c8cd0936054b520accbe67c01174` / `122f2d27d4e03e122a04aee7fe454683c4177b531057c253226a7d046864620f` / `51d14ddc2574af5ae3b4ec055433203f5017974d73db82a40f58c39423feae20` |
| 独立纯 C11 新目录复跑 `replay_report.json` / `host-{Release,Debug}/host.log` | `b51d25772962a5812a248c207ed3b7db0715f5349c23608a2a3756e66dffd7e7` / `3e8a20a082ac395d397c1068bf6e5cfa7a53b15b3a7c3429076016ec2c0413ca` |

### Wave 7 通用能力增量（Group A + B + C，全部经独立只读健全性审计确认 SOUND）

- **Group A · `verify_borrow_return` 闭合类型死分支裁剪（`0x06008369`，零 `bit_cast.h` 放宽）：** 实测确认全部 100/100 次 `06008369` 首拒均源于 `NumberFormatInfo::*TChar<char>`（`060037cb`/`060037bb`）中 `typeof(TChar) == typeof(char)` 恒假死 UTF-8 分支里的 `Unsafe::BitCast<ReadOnlySpan<byte>, ReadOnlySpan<char>>`。在不放宽[位转换服务](../../src/bcl/net10/bit_cast.h)（逐字节冻结 `2736bf2b...`，保留跨类型 `ReadOnlySpan<char>` 到 `ReadOnlySpan<byte>` 硬拒）的前提下，在[验证器](../../src/il/verify.cpp)、[借用校验](../../src/il/borrow.cpp)与[受管计划器](../../src/prepare/managed_plan.cpp)新增纯调用者无关的 `ManagedInput::fold_closed_call` 预分析（于 `check_unfolded` 之后在隔离 `Graph` 副本运行，仅裁剪闭合条件分支并经主 `analyze` 后置 `InternalError` 不可弱化校验锁死），并扩充[位转换测试](../../tests/kernel/bcl/bit_cast_identity_test.cpp)覆盖 CoreLib 进展、`-0.0`/qNaN/sNaN 逐位一致及全部极性与调用者事实隔离反例。
- **Group B · `Array::InternalGetValue` 受限投影、堆装箱与范围守卫补强（`0x06000266`，零原始指针映射）：** 在[服务目录](../../src/bcl/net10/service_catalog.cpp)、[数组赋值](../../src/bcl/net10/array_assignment.cpp)（`view_mask_ = 0x13u` 认证 106B 原版 `06000266` 9 处视图与 `ComponentSize` 下沉，`.read_only()` `ReferenceView` 仅限引用数组）、[受管服务](../../src/bcl/net10/managed_services.cpp)与[调用驱动](../../src/runtime/call_driver.cpp)落地 `Service::ArrayGetValueQuery` 与 `Service::BoxArrayElement`（`byte_distance` 精确步长核验、空 `Nullable<T>` 零分配返回 `null`、`before_allocation` 后重导元素地址 `copy_from` 防移动/保活根与 `LimitExceeded` 限额）；同步在[字段事实](../../src/prepare/field_facts.cpp)、[流事实](../../src/il/facts.cpp)（`native_ranked` `NativeUInt32`）与[计划图](../../src/prepare/plan_graph.h)（严格限 `System.Array` 的 `is_array_base`）打通范围守卫循环 `if ((uint)i < (uint)arr.Length) arr.GetValue(i)` 直接执行，并注册永久 CTest `kernel.array_get_value`（[数组取值测试](../../tests/kernel/bcl/array_get_value_test.cpp)，总 CTest 由 108 增至 **109**）。
- **Group C · 闭合 `readonly. ldelema + constrained. callvirt` 只读接收者证明（`0x0600A28C IL_0039` 及全部 6 处 CoreLib 位点）：** 在[虚写入分析](../../src/prepare/virtual_writer.h)（`ConstrainedReadonly` 强制 `(flags & 0x50u) == 0x40u`、引用约束严格 `{Dereference, Unbox}` 且目标数 `>= 1`、值约束精确单例 `Box` 或 `WriteTarget::DispatchMember` `WriteAnalysis::is_readonly(0)` 认证 `BorrowValue`，`finish` 双向 1 对 1 校验）、[验证器](../../src/il/verify.cpp)、[类型传递](../../src/il/transfer.cpp)（保留 `transfer.cpp:114` 通用赋值检查不变）、[槽码编码器](../../src/interp/slot_code.cpp)（Shape 2 `check_call_roots`）与[调用驱动](../../src/runtime/call_driver.cpp)（编译期与运行期防御性 `.read_only()` 写陷阱）建立三层纵深证明，零 IR/AOT/`NCB1` 格式变更，覆盖 `GenericArraySortHelper<T>::BinarySearch`、`GenericEqualityComparer<T>::{IndexOf,LastIndexOf}`、`ObjectEqualityComparer<T>::{IndexOf,LastIndexOf}`、`Enum::AreSorted` 与用户 C# 14 受限检索，并补入[写入摘要测试](../../tests/kernel/il/write_summary_test.cpp)、[编码测试](../../tests/kernel/ir/encoding_test.cpp)、[分派框架测试](../../tests/kernel/types/dispatch_framework_test.cpp)与[托管驱动测试](../../tests/kernel/vm/managed_driver_test.cpp)。
- **Wave 7.1C · ADR-0032 评审决策材料（不改提案状态）：** 交付独立评审文档 [ADR-0032 评审决策材料](adr-0032-decision.md)，收录 `final10`/`final9` 定量首拒面、3,860 次 5 模式实测灵敏度对照、四轴生命周期边界、`TEST-079`/`TEST-080` 八维缺口表、三条负责人裁决轴、四候选方案权衡矩阵与七角色签字放行清单。

### `final9 -> final10` R8 `surface` 逐行对照（5,322 次调用 / 1,779 声明，Release == Debug）

| 分组 / 汇总维度 | `final9` 状态 | `final10` 状态与确切迁移分布 | 备注 |
| --- | --- | --- | --- |
| **A 组 · `numeric` `06008369`（`BitCast`）** | `100` 次拒绝（`29` 声明） | **`100 -> 0`（100% 清零）**：`98` 次移至 ADR-0032 `060039E8 IL_0000`；`2` 次（`S00128` `UInt16::Parse`）移至 `06003D10 IL_0002`（`Unverified RVA field projection`） | `BitCast requires ordinary value storage` 归零 |
| **B 组 · `extra` `06000266`（`Array::InternalGetValue`）** | `12` 次拒绝（`6` 声明） | **`12 -> 0`（100% 清零）**：`8` 次 `Array.GetValue` 移至 ADR-0032 `060039E8 IL_0000`；`2` 次 `S00166` 移至 `0600A2B5 IL_000a`；`2` 次 `S00947` 移至 `110005D0` | 独立公开调用（常界/范围守卫/R8）直接 `MATCH` |
| **C 组 · `extra` `0600A28C IL_0039`** | `4` 次拒绝（`2` 声明） | **`4 -> 0`（100% 清零）**：全部 `4` 次（`S00051`/`S00726` `Array.BinarySearch<int>`）移至 ADR-0032 `060039E8 IL_0000`（外层 `0600A28B` `catch`） | `--extra` 上 `NCR_BAD_IMAGE` 归零；独立 `BinarySearch<T>` 与 `Array.IndexOf<double/float>` 直接 `MATCH` |
| **`--extra` 汇总（2,142 调用 / 899 声明）** | `1,594` MATCH、`502` ADR-0032、`46` 其他 | `1,594` MATCH（`631 direct_all_match`）、**`514` ADR-0032（93.8%，242 声明）**、仅余 **`34`** 次非 ADR-0032（6 处位点） | `recheck.py` R==D，`12/12` 负控通过，`0` `NCR_BAD_IMAGE` |
| **`--numeric` 汇总（3,180 调用 / 880 声明）** | `1,844` MATCH、`882` ADR-0032、`454` 其他 | `1,844` MATCH（`491 direct_all_match`）、**`980` ADR-0032（73.4%，255 声明）**、余 **`356`** 次非 ADR-0032（21 处位点） | `recheck.py` R==D，`12/12` 负控通过 |
| **合并汇总（5,322 调用 / 1,779 声明）** | `3,438` MATCH、`1,384` ADR-0032、`500` 其他 | `match_stable = 3,438`、`new_match = 0`、**`still_rejected_moved = 116`**、`same_rejection = 1,768`、**`regression = 0`、`differ = 0`、`spillover = 0`**、`direct_all_match = 1,122`（`direct_il_lost = 0`）；ADR-0032 **`1,494 / 1,884`（79.3%，497 声明，+110）**，非 ADR-0032 压降至 **`390`**（-110） | 100% 符合 [Wave 7 实施计划](../tasks/076-surface-plan.md) 诚实首拒迁移判据 |

### 同源 `final10` 全阶段验证实测结果（14+ 路验证全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final10` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、目标与归档符号 | 两配置各 **109/109 PASS**（合计 **218/218**，`/W4 /WX` 零警告，新增 `kernel.array_get_value`）；`rules.py` 与 `CMakeLists.txt` 精确同步；`audit_headers(..., aot_tool=True)` 各 **107 个生产单元**（105 运行库 + 2 AOT 工具，147 生产头）零越层；`audit_archive` + `audit_interface` 各 **105 个 x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT 泄漏**；`verify_install.py --toolchain msvc --aot-tool` **退出 0** |
| Wave 7 专项公开 C ABI 与跨目标验证（A + B + C） | **Group A：** `w7_bitcast_probe` 4 组合 **584/584** 位级一致（`-0.0`/qNaN/sNaN across `Half`/`float`/`double`/`Int128`/`UInt128`）+ 28/28 负控 + 8/8 清除 `06008369`；`w7_branch_audit` **142/142** 原始 IL（12 分支指令全极性 + EH + `Switch` + `InternalError` 锁）+ 96/96 C# 14 + 64/64 负控；`w7_bitcast_layout` `{8,8}`/`{4,8}`/`{4,4}` x64 D+R 与原生 Emscripten Wasm32+Node 三目标全绿；`w7_bitcast` C ABI **80/80**（`GenericClosedBranchIdentity` 翻转 `MATCH`）+ 11/11 `Parse`/`Convert` 清零 `06008369` + 内部 160/160 + 64/64 负控 + `String::Trim*` 208/208 零回退。**Group B：** `w7_group_b` 4 组合 136 行 **544/544**（`ref_0266`: `128 -> 0`，直接 `MATCH` `2 -> 44`/配 = **176/176**，含 `Nullable<T>`、`PairWithRef` 压力 GC 深复制、范围守卫循环、5/5 R8 `object(i32)` 与 OOM/步限恢复）。**Group C：** `w7_group_c` D+R 364 行（`GroupCCases` + 控制流重排 `GroupCAltCases`）：直接 `MATCH` **140/140**/配（合计 **280/280**，含 `0600A2CB` `Array.IndexOf<double/float>` 与抛错只读路径）、`0600A28C_IL0039` `176 -> 0`、12 类对抗负控 **48/48**/配（合计 **96/96**）全部在 Stage 8 零步拒绝 |
| 独立纯 C11 新目录复跑（隔离复跑，0 私有头） | `E:/nova-sw-t80-wait-oracle/final10-replay/verify-final10-isolated`（`/TC /std:c11 /W4 /WX`，`/sourceDependencies` 确认 24 条包含中 **0 条 `src/` 私有头**）：`final10` **68/68**/配（合计 **136/136**，D == R `host.log` 逐字节一致），同步保留同目录结构 `final9` 基线对照（68/68），并在全新目录独立重算 `final10-surface` `recheck.py`/`combine.py` 及 5,322 行 `final9 -> final10` 迁移对照（`combine-{Release,Debug}.json` 逐字节吻合）：A 组 5/5 死分支、B 组 8/8 数组取值、C 组 6/6 受限检索均由 `final9` 拒检翻转为 `final10` `.NET 10.0.14` 逐位 `MATCH`，全部 `surface` 镜像清除原首拒，A/C/TASK-080 全部强制负控零步拒绝且输出哨兵未动、上下文可恢复 |
| 独立干净目录健全性复建（`@borrow-audit`） | 独立空目录全量重建 `329/329` 目标（源码清单匹配 `bd83f924...`）：**218/218 CTest PASS**（含 20/20 Wave 7 核心 CTest）、8/8 D+R 头/目标/归档/接口审计 PASS、4 组合 Wave 6 对抗与篡改套 **816/816** 正例 + **24/24** 负控 + **48/48** 篡改组 0 失败 |
| 默认 R5 联验、`extensions`、`refcheck` 与核心回归 | `installed.py` **188/232**（44/44 全指 `060039e8`，`obs/rows.csv` 与 `final9` 逐字节一致，`test_installed.py` 6/6 负控通过，`test_evidence.py` 3/3 通过）；`extensions.py` 参数 **320/320**、`index`/`snapshot` 各 4/34（60/60 非匹配全指 `060039e8`）；`refcheck` 原件与重建均 **37 match / 8 exception / 5 missing / 14/14 warm**（`Dict` 稳在 `11000eb9`，`test_run.py` 5/5）；**18/18** 双配核心回归（含 `readonly_signatures` **45/45 C ABI 0 延迟拒绝**、`byref_errors`、`NullableBorrows`、`RefFields`、`verify_r5`、`verify_countdown`、`verify_closure`、`pinned_count`、`verify_windows_locale`）100% PASS |
| TEST-050 真实 C# 矩阵（D == R，与 `final9` 逐字节一致） | `trio` 与 `five` 均 **1,042/1,436 match**、**394 拒绝**、**84/84 controls**（`0` 回退）；按语言版本：**`C# 1–13` `628/628`（100.0%）零拒绝 + `14/14` 负控**，**`C# 14` `414/808`（51.2%）+ `70/70` 负控**，全部 394 条拒绝均在 C# 14（`five` 中 **344/394 = 87.3%** 为 ADR-0032 + 30 `Lock::TryEnterSlow` + 20 `0600058a IL_0049`） |
| TASK-080 内部生命周期、纯 C11 负控与静态 AOT 守卫 | `0032-finalization.md` 与 `docs/adr/README.md` 严格 `Proposed`；`src/host/*` 与 `include/novaclr/*` **0 泄漏**；**20/20** TASK-080 CTest D+R PASS；`verify_cwt_lifetime.ps1` **2/2** PASS；纯 C11 公开 ABI 负控 **2/2** PASS（**12/12** 入口在 R1 `invoke_i32` 与 R8 `invoke_values` 零步零效果拒绝）；静态 AOT `kernel.finalizer_aot` 12/12 + `ncr_aot.exe` 22/22 TASK-080 负控 + 58/58 Group A 闭合分支终结探针 + 4/4 Group B/C `FinElem[]` 负控全数通过 |
| R6 / R7 / R8 / Wasm32 / `release_sdk` 全量 `final10` 复验 | **x64 R6 100%：** `verify_segments`、`aot/verify`（162 向量 / 22,594 截点）、`aot/verify_package`（包 4501，6 方法 / 1,644 字）、`static/verify`（76 变异 + `TEST_ACTIVATIONS` 22 方法 / 12,329 字）、`mixed/verify`、`static/verify_borrows`、`static/shapes`（36/36）、`compat/{verify,relink}`（20/20 + Wasm32 布局）、`cost`（`BM-101 109.962 ns/op`，`BM-102 154.600 us`，`BM-103 9.214/15.671 us`，14 项拒检 OK）、`coverage/il`（218/219 执行，0 晚拒，11/40 变异拒绝）及 8 项独立脚本全绿。**Wasm32 7/7 100%：** Emscripten 3.1.56 `-Wall -Wextra -Werror` 零告警，`verify_wasm_objects`、`verify_wasm`（基础与 `--aot-tool` + `--negative-fx`，Node + HeadlessChrome/159）、`verify_wasm_graph`（**103 单元 / 103 对象 / 5 包文件 / 仅 `ncr_query`**）、`verify_timer_wasm`（Node + Chrome）、`verify_target_layout`（R+D 双通过，win-x64 `105` / wasm32 `108` 字）。**x64 R7 100%：** 14/14 套件（含 R6 `-LegacyPrefix` 重链 8/8 + `seal_static(7011)` 6/6、`verify_thread_static` 17/17、`verify_deferred -Repeats 3` 16×3）+ **72/72** CTest D+R 全绿。**R8 与发行包 100%：** `test_contract_docs`、`manifest`（172 文件）、`tail`（40/40）、`host_values`（14/14）、`boxing`（210+310）、`integers`（14,352 + `narrow` 696）、`numeric`（4,292 + `tanh` 36）、`value_binding`、`variance -AllowFinalizerGap`（20/20 + 2 ADR-0032）、`pack --stage R8 --aot-tool`（923 文件 / 900 源，17/17 `test_pack`）、`product`（exit 3，`test_product` 6/6）与 `release_sdk`（`build --aot-tool` + `verify` + 私有符号化 + `test_release_sdk` 9/9）全部零回退通过 |

*证据层级区分（依[文档质量验收标准](../development/documentation-quality.md)）：* **作者自检**为集成者双配置 218/218 CTest 与 `verify_install.py --toolchain msvc --aot-tool`；**隔离复跑**为独立只读复核者在全新目录执行的纯 C11 68/68 正反例复跑（`0` 私有头）与独立干净重建 218/218；**独立接手**尚待无先验上下文的第三方按[实施单](../tasks/077-r5-closure.md)及 `E:/nova-sw-t80-wait-oracle/final10-replay/run_replay.ps1` 完成签署。保留工作区既有未跟踪文件 `src/interp/内部 header.h`（14 B，`aecb9819...`）；`git diff --check` 退出 0，0 新增 CRLF。

## 2026-12-31 Wave 6 通用能力收口、TASK-080 内部生命周期与全阶段（R5–R8 / Wasm32 / `release_sdk`）同源复验（final9）

Windows x64 工作树作者自检与 8 路并行独立只读验证，MSVC 19.52、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / 10.0.16（Clang 19.1.0，`-Wall -Wextra -Werror`）、Node v26.15.1 与 HeadlessChrome/159，默认配置，未改变 EventSource、资源键或系统文化。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final9` 构建、安装带 Calls、AOT 工具与 MSVC 依赖记录的双配置 SDK，并独立执行 `verify_install.py --toolchain msvc --aot-tool`。Wave 6 全部 Track 1 / Track 2（TASK-080 内部选择启用）/ Track 3 能力均经独立只读健全性审计确认 SOUND（0 遗留健全性缺陷）并通过独立 4 配置对抗与篡改验证（`816/816` 正例 + `24/24` 准备负控 + `48/48` 计划篡改组）。[ADR-0032](../adr/0032-finalization.md) 严格维持 `Proposed`，公开 C ABI（`ncr_query`）与默认宿主零终结器/弱引用/ETW/EventPipe/环境变量放行；TASK-071、TASK-077 至 TASK-080 保持 ACTIVE（未获独立接手，默认 R5 保留 44/232 条 `060039e8` 终结/ETW 拒绝，TEST-080.4 平台资源登记仍待 ADR-0032 评审）。

| 实物 | SHA-256 |
| --- | --- |
| 安装联验两份源码清单 `source-{Debug,Release}.json` | `7360e46c8546718e0c944c80b1da8b5cb4519481258a85db98c1eee532e8f839` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `b4716ef20e635d81a0167cfe8d41264c6051ed240089a7f9efbd7043ea083740` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `14ea5abc0976f6ff9b0359882200734d04925b27acff87a0c66303b2ef84022e` |
| 安装公开头 `include/novaclr/api.h` | `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81` |
| Debug / Release 离线工具 `ncr_aot.exe` | `8951bda57989c5f85d7893f5413fd8e5599d99e971b60d979f62bbcaabf127da` / `0d97ed4657430b17e06f0bd73017b074bc3639bad17ea8ad847f41a14a83befc` |
| 默认联验 `installed-joint/installed.json`（集成 / 独立复跑） | `488140e765527b20b09b90d5e8b8b068f0cbfba352b8a63bda344bf6349e9b56` / `68b113bf544d5eef7bbca7c95d4904dad693306214b1c4df305fb0f87c446641` |
| 默认联验 `installed-joint/obs/rows.csv` | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json`（集成 / 独立复跑） | `dc54bee3193481549b01e230e0b98661532bf201753b5417cc0051091fa61366` / `4e2c9b95948e58bfa06561972f99a20713e746ed9220cfd106a3da350dc53637` |
| NullableBorrows 优化开 / 关 `Novel.dll` | `f705350e2d38e042d4af7c98107919697e388aef6b03c5c5e601e121cf3d893b` / `740d266c131ea3960273a7e0367e3038bf5aad64e6a890ea53a499355342257c` |
| TwinUse 优化开 / 关 `TwinUse.dll` | `4f25459c0f5936daa8affbdde846c8ed9199c188d00fa97c592fd7997616a708` / `ce8fccae8b3c67ee9847b1def26e99f169fbcb40ee4d540da816aa41e6181822` |
| TEST-050 `trio/summary.json` / `trio-diff-final8` / `trio-diff-a16` | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `811a9ea6a065fad08536c289f1ea49ced6810bc6b419a6ca4d0c75c7d67a2201` / `6e37b6e33384e41a1ed2e9c71878079e1813f1d36e7fe60ca4ec79ddfa07141d` |
| TEST-050 `five/summary.json` / `five-diff-final8` / `five-diff-a16` | `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` / `54b9b27c169de092de087521f32f66567f3b283cce1e8a80ce1a174b85954119` / `5513454b7ff17258b094abad1c183335dcc583863e06d76092fac56f255f4987` |
| `surface` `--extra` Release / Debug `summary.json` | `f870df3faeedb459918550dda2c2fea75d2f07e2953a5f2e49146afdd05308b1` / `506939aa5116b7e16ed8d286d4d08d1c4b21fa1fc76ebbd5ff485869ddfa4977` |
| `surface` `--numeric` Release / Debug `summary.json` | `2389a97ea8b15c02207f2d0a8903439e769e178659c1b4607d7f79fc42fd5c56` / `4d1388804362fb7ff078545d8bb21f82911276e148031fb49a001d57963cdfe3` |
| `surface` `combine-{Release,Debug}.json` | `3c54dc12502d661055ce1848521005c3883373a8e003141222bc3eb377b7c79a` / `fcf8d20f6d4e1199fb286a49c11a1c96b27645c8dc024e9b73539e566eafd111` |
| R8 发行包 `NovaCLR-win-x64-Release.zip` / `PrivateSymbols.zip` / `verified.json` | `763515b2f9e6239d7b6355f770f76880ad8b4ad5a3da26041eab710e03ff8502` / `4a1ce0af869c9be5918b1d04d22e686f6ef45883797cf67bef63d904636cf357` / `90cd9f5c9758a0e5cdb92e7e30b2824bb25e739d5910de15cd04add56f6b2379` |
| R8 本地包 `novaclr-r8-final9.zip`（922 项 / 899 源） | `f3d6228149009d32eeb5f20edc52ca844c8152034cb8913a92eca746f12d2f2d` |
| Wasm32 `libnovaclr.a`（Release / Debug）/ `verify_timer_wasm` `timer.wasm` | `c2dc71c8ad7e5b58834fedf9da723eec34d86d55f5fc4ac851b53b3b5bade000` / `dfda26bb0ea55b7fef693f1b9a72303baa935f4f8d69538b62c2540de7592543` / `20854da0f182f5954251609919185c08765a91cae852e53d974fc28d3c50b053` |
| 成本与 IL 覆盖 `cost-Release/report.json` / `il-managed-{Release,Debug}/summary.json` | `2e0358acc1d50dc439a1f2eaa739d3fdb99ed99099026270507f2afb5a40d4e0` / `5f3fab7f0fbaee0507c722339247327ff52374e5fe9fbf6b08ab75aba9a4e72e` / `b8d0de8660e6dac61da0b4e9e4098999b1d1d68554287b4953cd749bef5dd517` |
| TASK-080 `verify_cwt_lifetime` `CwtLifetimeCases.dll` / `oracle.txt` / `observed.txt` | `578828a7c49d9b17949f2df9b831f1f73aa7c8cd0936054b520accbe67c01174` / `122f2d27d4e03e122a04aee7fe454683c4177b531057c253226a7d046864620f` / `51d14ddc2574af5ae3b4ec055433203f5017974d73db82a40f58c39423feae20` |

### Wave 6 通用能力与 TASK-080 内部增量（全部经独立只读健全性审计确认 SOUND）

- **固定字符串/数组视图与 `localloc` 组合（`0x110001e8` / `0x11000021` / `0x110001df`）：** 在[固定字符串视图](../../src/prepare/pinned_string.cpp)、[栈分配计划](../../src/prepare/local_alloc.cpp)与[槽码编码器](../../src/interp/slot_code.cpp)（新增 `ManagedOp::AddressLoad`）中打通 `LocalAllocPlan` 与 `PinnedStringView` 的有界组合（清除 `0x110001e8` `String::GetNonRandomizedHashCodeOrdinalIgnoreCaseSlow`，`refcheck` `Dict` 由 `110001e8` 前移至 `11000eb9` `RandomizedStringEqualityComparer::.ctor`）、`Service::PinnedArrayView`（清除 `0x11000021` `String::Trim*`）、双固定视图（清除 `0x110001df` `CompareOrdinalHelper`）以及 [cli_tables.cpp](../../src/metadata/cli_tables.cpp) 中 ECMA-335 II.24.2.4 `#US` 尾标志对 `low >= 0x80`（如 NBSP）的修正；配合[流事实](../../src/il/facts.cpp)与[字段事实](../../src/prepare/field_facts.cpp)的倒计数 `BelowLength`、`Char::IsLatin1`（`Latin1CharInfo`）和 `ReadOnlySpan::get_IsEmpty` 非空传播，在默认 ADR-0032 宿主下解锁全部 12/12 `String::Trim*` 与 12 项 `Char::Is*` 谓词。
- **TASK-080 内部生命周期语义、所有权与 AOT 边界（ADR-0032 保持 `Proposed`）：** 在[精确堆](../../src/gc/precise_heap.cpp)按 [DESIGN-036](../design/036-weak-lifetime.md) §6 对齐 `.NET 10.0.14` 重复登记/抑制计数（构造后重登记 2 次触发 3 次回调、连续抑制 1 或 2 次余 2 次）、反序依赖链与全量/增量一致；新增[外部资源所有权](../../src/vm/resource_ownership.cpp)（`kernel.resource_ownership`）实现撤销、排空与最后使用者释放；在[生命周期服务目录](../../src/bcl/net10/lifetime_services.cpp)（`default_authorized = false` 永不变更）补齐全部 22 项 CoreLib 生命周期原语的纯 `const` 站点校验；在[托管堆](../../src/vm/managed_heap.cpp)、[调用驱动](../../src/runtime/call_driver.cpp)与[协作驱动](../../src/runtime/cooperative_driver.cpp)落地严格**仅限内部选择启用**的终结/弱引用/依赖句柄/CWT 执行通道（严格拒绝 `GCHandleType::Pinned`，公开 C ABI 永不开放），并在[混调清单](../../src/aot/mixed_manifest.cpp)落实 DESIGN-036 §7 静态 AOT `NCB1` 终结器边界拒检（`kernel.{cwt_lifetime,finalizer_oracle,finalizer_aot,finalizer_override}` + [verify_cwt_lifetime.ps1](../../tests/kernel/runtime/verify_cwt_lifetime.ps1)）。
- **Track 3 非 ADR-0032 `surface` 通用能力与 `readonly_signatures` 45/45：** 新增[索引搜索测试](../../tests/kernel/bcl/index_of_any_except_test.cpp)覆盖 `0x06001982` `MemoryExtensions::IndexOfAnyExcept` 与 `Service::ByteDistance`（`Overlaps`）；在[分派表](../../src/types/dispatch_map.cpp)与[分派计划](../../src/prepare/dispatch_plan.cpp)落地认证 `SZArrayHelper<T>` 5 个泛型数组接口分派（精确与协变引用元素，拒绝值类型双关与 `ldvirtftn`）并扩展 `DispatchPlan::factories_` 映射支撑 `ArraySortHelper<T>`；在[借用校验](../../src/il/borrow.cpp)与[验证器](../../src/il/verify.cpp)放行通用 `ref struct` 成员借用返回（`ValueListBuilder<T>::AsSpan`、`ValueStringBuilder::AsSpan`）与虚接口借用返回（`readonly_signatures` 由 `35/45` 跃升至 **`45/45`，0 延迟拒绝**）以及 `Number::TryParseDecimal`/`TryParseFloat`/`Enum::Parse` 值类型写摘要（`Uninitialized local address escapes` `80 -> 0`）；在[运行时类型视图](../../src/prepare/runtime_type.cpp)、[数组赋值](../../src/bcl/net10/array_assignment.cpp)（含 `ArrayAssignmentProof::fold` 与[存储视图](../../src/bcl/net10/storage_views.h)重置）、[受管服务](../../src/bcl/net10/managed_services.cpp)与[类型查询](../../src/bcl/net10/type_queries.cpp)落地 `RuntimeType`/`Enum`/`Array` 认证元数据与降阶整型数组复制投影；清零 `surface` 上 10 个非 ADR-0032 诊断桶。
- **健全性加固与 6 项验收补强 CTest：** 修正[受检 IR](../../src/ir/checked.h)中 `meet_fact` 跨字段键合并误留 `order_key`/`length_key` 的格健全性缺陷，补齐 `classify_lifetime_boundary` 守卫，并新增 6 项验收 CTest（`kernel.seal_eviction_order`、`kernel.borrow_stack_growth`、`kernel.callback_controls`、`kernel.finalizer_override`、`kernel.managed_poll_budget`、`kernel.shadow_failfast`），总 CTest 由 97 增至 **108**（+11）。

### 同源 `final9` 全阶段验证实测结果（8 路独立验证全绿，Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final9` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖、目标与归档符号 | 两配置各 **108/108 PASS**（合计 **216/216**，`/W4 /WX` 零警告，新增 11 项 CTest）；`rules.py` 与 `CMakeLists.txt` 精确同步；`audit_headers(..., aot_tool=True)` 各 **107 个生产单元**（105 运行库 + 2 AOT 工具，147 生产头）零越层；`audit_archive` + `audit_interface` 各 **105 个 x64 生产对象、公开 C ABI 仅 `ncr_query`、0 UCRT 泄漏** |
| 隔离安装 `verify_install.py --toolchain msvc --aot-tool` | **退出 0**：隔离两配置各 **108/108 PASS**，归档 **105 个 x64 生产对象**，公开 C ABI 仅 `ncr_query`，全部正反头/消费/符号/归档/AOT 生成负控通过 |
| 默认 R5 联验 `installed.py` + `--verify` + `test_installed.py` | 集成与独立复跑一致：采集退出 `3`、只读复算退出 `3`、6/6 篡改负控退出 `0`；每配 Fill `72/90`、All `6/6`、Assignment `16/20`，合计 **188/232**，`obs/rows.csv` 与 `final8` 逐字节一致，44/44 条首拒全部指向 `060039e8 IL_0000`（ADR-0032） |
| 附加联验 `extensions.py` | 退出 `1`，三组 `parity=true`：参数两配各 **320/320**；`index` 与 `snapshot` 两配各 **4 match**、`26 prepare_rejected`、`4 observation_failed`；全部 60 条非匹配失败令牌 **100% 指向 `060039e8`** |
| `refcheck`（`--rebuild` 与 `--original`） | `test_run.py` **5/5 PASS**；原件与重建两配均 `capture=0, verify=0, require_all=3`：**37 match、8 exception、5 missing、7/7 warm**；`Dict` 清除 `110001e8` 并前移至 **`11000eb9`**（`RandomizedStringEqualityComparer::.ctor` `PINNED(BYREF(MarvinSeed))`，已在 [run.py](../../tests/kernel/bcl/refcheck/run.py) 同步并仍判 `missing`） |
| 双配置核心与借用回归（9/9 × D+R = 18/18） | 两配置全部 **100% PASS**：`readonly_signatures` 跃升至 **45/45 C ABI 匹配（0 延迟拒绝，较 `final8` `+10`）**、`byref_errors`（600 C11 + 2,400 内部调用）、`NullableBorrows`（40/40 × 4）、`RefFields`（9/9 × 4）、`verify_r5`（11/11 驱动）、`verify_countdown`、`verify_closure`、`pinned_count`（`4/2/0` & `5/3/0`）、`verify_windows_locale`、`borrow_queries`、`eh_initialization`、`vm/verify_eh`（含 `cooperative_initializer_test`）与 `verify_clone` 全绿 |
| TASK-080 内部生命周期与纯 C11 公开 ABI 负控（`@t80-weak-audit`） | `docs/adr/0032-finalization.md` 与 `docs/adr/README.md` 严格 `Proposed`；`src/host/*` 与 `include/novaclr/*` **0 终结/句柄泄漏**；两配置 10/10 关联 CTest（合计 **20/20 PASS**，含 5 项 TASK-080 专项 CTest）；`verify_cwt_lifetime.ps1` D+R **2/2 PASS**（11/11 `.NET 10.0.14` 参照一致）；外部纯 C11 公开 ABI 负控 D+R **2/2 PASS**（12/12 终结/弱引用/依赖句柄/CWT 入口在 R1 `invoke_i32` 与 R8 `invoke_values` 均于 `NCR_STAGE_PREPARE` 返回 `NCR_UNSUPPORTED`、`steps=0`、`effects=0`，普通控制组持续成功） |
| 独立健全性审计与 4 配置对抗/篡改套（`@borrow-audit`） | 独立全量双配重建（`327/327` 目标、**216/216 CTest**、107 单元、105 对象仅 `ncr_query`）+ 4 配置（Rel/Dbg × opt/noopt × Normal/Stress GC）Wave 6 对抗与篡改套 **100% PASS**：**816/816** 正例位级一致（34 项 C# 14 入口 × 3 输入 × 2 GC × 4 配置）、**24/24** 准备负控拒绝、**48/48** 计划篡改组（52/52 断言）拒绝，0 健全性缺陷 |
| TEST-050 真实 C# 矩阵（同 `final9` SDK，对比 `final8`/`final5`/`final2`/A16） | `trio` 与 `five` 两配一致（`parity=true`，零回退，与 `final8` 逐字节一致）：**1,042/1,436 match**、**394 拒绝**、**84/84 controls**。`five` 余下 394 条中 **344 条（87.3%）为 ADR-0032**（`334` `060039e8` + `10` `WeakReference::.ctor`），常规 CLI/IL/BCL 阻塞为 0，仅余 2 处真实 OS/平台边界共 50 条（`30` `0600402e` `Lock::TryEnterSlow` + `20` `0600058a IL_0049` `Environment::GetEnvironmentVariableCore` -> `Marshal::GetLastPInvokeError`） |
| R8 `surface` 实测（同 `final9` SDK，Release == Debug 零差异，0 `DIFFER`） | **`--extra`：`1,594/2,142 MATCH`（较 `final8` `+68`，较 `final5` `+146`，较 `final2` `+290`，较历史 R8 `+710`），`631` `direct_all_match`（`+30`）**，548 拒绝中 **502 条（91.6%）为 ADR-0032**，仅余 `46` 条非 ADR-0032（`-56`，7 个诊断桶归零）；**`--numeric`：`1,844/3,180 MATCH`（较 `final8` `+47`，较 `final5` `+95`，较 `final2` `+619`），`491` `direct_all_match`（`+20`）**，1,336 拒绝中 `882` 条（66.0%）为 ADR-0032、`454` 条非 ADR-0032（3 个诊断桶归零，`Service use is not authorized` `118 -> 12`）；**合并 `combine.py`：`3,438/5,322 MATCH`（较 `final8` `+115`，较 `final5` `+241`，较 `final2` `+909`），`1,122` `direct_all_match`（`+50` vs `final8`，`+89` vs `final5`，`+269` vs `final2`）**，余下 1,884 条拒绝中 **1,384 条（73.5%）为 ADR-0032**，非 ADR-0032 降至 `500` 条（`-81` vs `final8`） |
| R6 / R7 / R8 / Wasm32 / `release_sdk` 全量 `final9` 复验 | **x64 R6 100% 通过（`@aot-interp`）：** `verify_segments`、`aot/verify`（162 向量 / 22,594 预算截点）、`aot/verify_package`（包 4501，6 方法 / 1,644 证明字）、`static/verify`（76 变异 + `TEST_ACTIVATIONS` 22 方法 / 12,329 字）、`mixed/verify`、`static/verify_borrows`（含 `NCB1` `0u` 终结见证与 `owner`/`readonly_receiver` 篡改）、`static/shapes`（36/36）、`compat/{verify,relink}`（20/20 + Wasm32 布局）、`cost`（`BM-101 101.199 ns/op`，`BM-102 110.200 us`，`BM-103 5.072/9.511 us`，14 项拒检 OK）、`coverage/il`（218/219 执行，0 晚拒，11/40 变异拒绝）及 8 项独立 BCL/委托/VM/运行时脚本全绿。**Wasm32 7/7 100% 通过（`@wasm-verify`）：** Emscripten 3.1.56 `-Wall -Wextra -Werror` 零告警，`verify_wasm_objects`、`verify_wasm`（基础与 `--aot-tool` + `--negative-fx`，Node + Chrome）、`verify_wasm_graph`（**103 单元 / 103 对象 / 5 包文件 / 仅 `ncr_query`**）、`verify_timer_wasm`（Node + Chrome）、`verify_target_layout`（Release + Debug 双通过，win-x64 `105` / wasm32 `108` 证明字）。**x64 R7 100% 通过（`@gc-finalizer`）：** 14/14 套件（`verify_cooperative_aot` 包 7011 / 1,644 字、`verify_thread_static` 17/17、`drain/verify.ps1 -LegacyPrefix` 含 R6 重链 8/8 + `seal_static(7011)` 6/6、`termination`、`vm/lifetime`、`verify_deferred -Repeats 3` 16×3）+ **72/72**（36 D + 36 R）GC/线程/终结 CTest 全通过。**R8 与发行包 100% 通过（`@eh-flow`）：** `test_contract_docs`、`manifest`（172 文件）、`tail`（40/40）、`host_values`（14/14）、`boxing`（210/210 + 310/310）、`integers`（14,352 + `narrow` 696）、`numeric`（4,292 + `tanh` 36）、`value_binding`、`variance -AllowFinalizerGap`（20/20 + 2 预期 ADR-0032）、`pack --stage R8 --aot-tool`（922 文件，17/17 `test_pack`）、`product`（exit 3 / 11 项未闭合，`test_product` 6/6）与 `release_sdk`（`build --aot-tool` + `verify` + 私有符号化 + `test_release_sdk` 9/9）全部零回退通过 |

*附注：* 保留工作区既有的未跟踪文件 `src/interp/内部 header.h`（14 B，SHA-256 `aecb9819eb04bf5ad6cd2535cfac9b1bed5ef7946e551eff2224759862e16294`）未作删除；`git diff --check` 退出 0，0 新增 CRLF。

## 2026-12-31 Wave 5 通用能力深化与全阶段（R5–R8 / Wasm32 / `release_sdk`）同源复验（final8）

Windows x64 工作树作者自检与隔离复跑，MSVC 19.52、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，Wasm32 侧采用 Emscripten 3.1.56 / 10.0.16（`-Wall -Wextra -Werror`）、Node v26.15.1 与 HeadlessChrome/159，默认配置，未改变 EventSource、资源键或系统文化。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final8` 构建、安装带 Calls、AOT 工具与 MSVC 依赖记录的双配置 SDK，并独立执行 `verify_install.py --toolchain msvc --aot-tool`。全部 8 项 Wave 5 通用能力（外加 Wasm32 初始化告警修复、UCRT 内联符号清理及独立全量扫回归捕获的 `NormalFields::spec_table` 推测实例化保护）均经独立只读声音审计确认 SOUND 并通过 520/520 对抗与篡改用例。TASK-071、TASK-077 至 TASK-080 保持 ACTIVE（未获独立接手，ADR-0032 仍为提案，默认 R5 保留 44/232 条 `060039e8` 终结/ETW 拒绝）。

| 实物 | SHA-256 |
| --- | --- |
| 安装联验两份源码清单 `source-{Debug,Release}.json` | `cde589d293aa7c7376baaaa9dcb8999a79097c8d27648ea633554611d2fc2f22` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `bc4eef8523ef28977685886b583e65330652eebfaf61cee31c9411c071037e40` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `63234171e113440ce020a81d6ff023e6a243e05b55cc60cace701fda5ec2358e` |
| 安装公开头 `include/novaclr/api.h` | `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81` |
| Debug / Release 离线工具 `ncr_aot.exe` | `f7a3035acb1c316dfe92a9716d119f7f357453261bfb264c328f4a3d65a860cb` / `fd70ab16be0abd4667f6b5b556990acdd1b8d05ab025951b8013d6e677155486` |
| 默认联验 `installed-joint/installed.json` | `4df30ad98f60f074de8e8077b232f185becdc5319639e27dee24ce90993cc1c3` |
| 默认联验 `installed-joint/obs/rows.csv` | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `95435b77a6bc3f41dc8d58a883606045c8be2478a4b1c5e6ec243d4fa16e6a29` |
| NullableBorrows 优化开 / 关 `Novel.dll` | `f705350e2d38e042d4af7c98107919697e388aef6b03c5c5e601e121cf3d893b` / `740d266c131ea3960273a7e0367e3038bf5aad64e6a890ea53a499355342257c` |
| TwinUse 优化开 / 关 `TwinUse.dll` | `4f25459c0f5936daa8affbdde846c8ed9199c188d00fa97c592fd7997616a708` / `ce8fccae8b3c67ee9847b1def26e99f169fbcb40ee4d540da816aa41e6181822` |
| TEST-050 `trio/summary.json` / `trio-diff-final5` / `trio-diff-a16` | `aad6a2f60a8b36ab78f6440cc507529ba5280591d18ebf553e3901af98ffe8a9` / `35a196a5ded7339655e6713f7b168954632ed8cc6c21a23e339d7f3316a7253b` / `e58c1885f2c0b9c10b20daf9b009e2f65253476b4059195d2e0fe5dd75b90338` |
| TEST-050 `five/summary.json` / `five-diff-final5` / `five-diff-a16` | `ad9d4215a36c60db367376c71ffab6b92008423a2efa776388a19967820e29ef` / `98ed3c790c0755ef5e3f08482fef9d8f4a5c8f3f6257d7a80cd888dd456144ff` / `fff1fc16b1a4d3fa8feced4d4535289997cbe6d7d091bba8e1f762a714ef5f8e` |
| `surface` `--extra` Release / Debug `summary.json` | `23b24a0b4aa8133223d56dfb9374effde471e6c21fe8ec5bf86a38685778f479` / `a05fbc8ecfbcdf70b18e6fb5cd540c0822c1a0d6d387470779a9234bb7360a9b` |
| `surface` `--numeric` Release / Debug `summary.json` | `17633d6794306222d2686b25bd3b46d40f4cd529785fe8982ef1c9e46b709fec` / `f9c12395e23346d9518bda767639e1ca547e7f1cb533d4ee726831e5922c586b` |
| `surface` `combine-{Release,Debug}.json` | `a00626825612526dd1caabdd750243c4f0f48ce980b9c967257e79bf5bd9ce88` / `f097be557227222eb79ac50c399dc0487482525a3e6e58292cc1339b2da8455c` |
| R8 发行包 `NovaCLR-win-x64-Release.zip` / `PrivateSymbols.zip` / `verified.json` | `acbb5645debb147341574b9423c247d52f61460c9608cc3645ea095109e792c2` / `722cbd4abff4927be6cfbe795e02924cfe10eae4316fe2afc17816e34900ffc3` / `0224c0b0ddc1d6a47e8202eb8ba3faffd9468cd9c03721eb3ecf77f277ddcea1` |
| Wasm32 `verify_wasm` `libnovaclr.a` / `verify_timer_wasm` `timer.wasm` | `0c8e83909fb61347aa6d2e58b15d64a3b6b66f60a52e6b58c0b46303294a03aa` / `379332060349c9c19527986fd0da3af8067af153dd4df4e34d8f498b6d67cffe` |
| 成本与 IL 覆盖 `cost/report.json` / `il-managed-{Release,Debug}/summary.json` | `60142c269b55c64f4ebea14ed3c9872cd20f86ab33612793d116d9f3a1b7c0ee` / `4709d4ec22da963a14b5c6497a952badffbebcab7727cba9b30cad9a46e7a8c7` / `d659bf616275a4297300ac6a39f2192fb4df0a5cf1ada6b2399338b77b9ff3a6` |

### Wave 5 通用能力增量（8 项全数通过独立声音审计与 520/520 对抗测试）

- **Wasm32 初始化修复与通用多点 `LocalAllocPlan` + `Numeric::MulOvfUnNativeI32`（`kernel.local_alloc_plan`）：** 在[固定字符串视图](../../src/prepare/pinned_string.cpp)补全 `AbsVal` 显式默认构造消除 Emscripten `-Werror,-Wmissing-field-initializers`；新增[栈分配计划](../../src/prepare/local_alloc.cpp)与[受检数值](../../src/interp/numeric.cpp)中的 `MulOvfUnNativeI32`，在[验证器](../../src/il/verify.cpp)、[借用校验](../../src/il/borrow.cpp)（`Code::Localloc` 标 `frame=true`）、[受检 IR](../../src/ir/checked.h)（有限高度 `meet_fact` 合并 `BelowUnsigned` 与有符号下界）及[调用驱动](../../src/runtime/call_driver.cpp)中统一支持用户 DLL 与 CoreLib 内的多点、含 `.try`（仍拒 handler/filter）的 4 种 Roslyn `stackalloc` 形状与全部 14 种原语/无引用无填充非托管值类型，运行时对 `Span`/`ReadOnlySpan` 强制长度窄化与可写权限检查，全数清零 `Unverified stack allocation element`（194 -> 0）并推进 TEST-050 `G3`/`G4` 越过 `0600058a IL_0006`；同步在[IL 覆盖校验](../../tests/kernel/coverage/il/managed.py)中将已由帧逃逸证明放行的非逃逸 `CopiedBuffer` 改为校验 `encoded`（`DiscardBuffer` 与 `ShortBuffer` 维持 `prepare Unsupported` 拒绝）。
- **通用值类型实例 `out` 局部写摘要：** 在[验证器](../../src/il/verify.cpp)（`apply_output_summary`）与[计划图](../../src/prepare/plan_graph.h)中放行带闭合写入摘要的非构造函数值类型实例方法写入调用者 `out` 局部（校验 `effect.referent == formal.type && effect.consistent()` 及只读/可变接收者守卫），消除 `TryGet*`/`TryFormat`/`TryParse` 值类型助手的保守拒绝。
- **`Unsafe::BitCast<TFrom, TTo>` 同类型恒等与跨类型 `fully_covered()`（`kernel.bit_cast_identity`）：** 在[位转换服务](../../src/bcl/net10/bit_cast.h)、[受限位点](../../src/bcl/net10/restricted_site.cpp)与[受管计划器](../../src/prepare/managed_plan.cpp)中落地认证 4 指令单基本块 `BitCastIdentity` / `BitCastIdentityView`（支持含借用/引用/填充的同类型恒等传递，同时保持逃逸与 `ReadOnlySpan` 只读所有权拒绝）及基于 `ManagedLayout::fully_covered()` 的跨类型无填充位重解释与 `call_driver.cpp` 篡改守卫，全数清零 `BitCast requires ordinary value storage`（144 -> 0）。
- **RuntimeType / Exception / Array 认证投影：** 在[运行时类型视图](../../src/prepare/runtime_type.cpp)与[服务目录](../../src/bcl/net10/service_catalog.cpp)中按 DESIGN-035 补齐 `060005a4`（`Exception::GetMessageFromNativeResources`）、`06000883`（`get_IsActualEnum`）、`06000884`（`get_IsActualInterface`）、`0600026c`（`Array::GetCorElementTypeOfElementType`，含 `callvirt` 精确操作数复核）、`0600026e`（`Array::IsValueOfElementType`）及 `GC::Allocate*` 的 `is_byref_like` 纵深防御；TEST-050 `MixedCases::ScalarProperty` 清除 `060005a4` 进至 `060039e8`（ADR-0032），`surface` 上 4 处目标位点全部归零。
- **Win32 区域整数查询 PAL（`060034b5`）与 UCRT 符号清理：** 在[Windows 区域 PAL](../../src/pal/windows_locale.cpp)与[Windows 区域服务](../../src/bcl/net10/windows_locale_service.cpp)中通过只读托管前缀复制、白名单 `LCTYPE`（强制 `LOCALE_RETURN_NUMBER`）与显式循环/`reserve`+`push_back`（避免引入 UCRT `wmemchr`/`wmemset` 公开 C 符号）落地 `CultureData::GetLocaleInfoExInt`，320/320 实测匹配 Win32 `GetLocaleInfoEx`，TEST-050 `G3`/`G4` 清除 `060034b5`。
- **无符号位运算/取余范围事实、RVA 字节表上界、`SpanLength`、`FactKind::Type` 与推测实例化保护：** 在[流事实](../../src/il/facts.cpp)与[字段事实](../../src/prepare/field_facts.cpp)中新增 `ShrUn`/`And`/`Xor`/`Or`/`RemUn`/`DivUn` `BelowUnsigned` 折叠、不可变 RVA `ReadOnlySpan<byte>` 字节表上界、`SpanLength` 从 RVA 跨度与 `LocalAlloc` 传播、`FactKind::Type` `IsInstance` 折叠、安全的 `String::get_Chars` 正/反向边界循环推理，并以 `NormalFields::spec_table` 封装推测性 `table_.bind_*` 使深度上限回落为 `Unproven{}`（避免 `fold_call` 逃逸 `il_offset == UINT32_MAX`，`verify_countdown.ps1` 双配通过并补入 `framework_facts_test.cpp` 回归用例）。
- **CoreLib 缓冲、枚举装箱与概率字符搜索服务：** 在[数组视图](../../src/bcl/net10/array_view.cpp)、[只读字节](../../src/bcl/net10/readonly_bytes.h)与[受管服务](../../src/bcl/net10/managed_services.cpp)中新增 `RuntimeHelpers::GetElementSize`（`06008116`）、`Buffer::{BlockCopy,GetByte,SetByte}`、`Service::BoxValue`（认证 `06008124` 支撑 `06000535` `Enum::ToObject`）与非分配有界 `Service::ProbabilisticCharSearch`（256 位栈 Bloom 过滤 + 精确 UTF-16 确认，清零 `060019b7`/`060019c3` `String::{IndexOfAny,LastIndexOfAny}`）。
- **Pass-1 签名检查期 ECMA-335 非托管指针修正与测试夹具同步：** 在[转移规则](../../src/il/transfer.cpp)与[验证器](../../src/il/verify.cpp)中修正 `checking_signatures == true` 阶段对死分支未托管指针的误报 `BadImage`，清零 `Incompatible evaluation stack kinds`（26 -> 0）；同步将 [ProofCases.cs](../../tests/kernel/ir/ProofCases.cs) 的不可用哨兵由现已实现的 `Math.Cos` 改为调用用户 `InternalCall` 助手的 `Floating`（`verify_closure.ps1` 双配通过），并在 [trace.cpp](../../tests/kernel/surface/trace.cpp) 中修正 `FieldSpanData`/`InitializeArrayData` 的字段属主核验。

### 同源 `final8` 全阶段验证实测结果（Debug 与 Release 一致，零回退）

| 校验项 | 结果（同源 `final8` SDK，Debug == Release） |
| --- | --- |
| 主构建 CTest、头依赖与归档符号 | 两配置各 **97/97 PASS**（Release `6.41s`，新增 `#92 kernel.local_alloc_plan`、`#96 kernel.bit_cast_identity`），`audit_headers(..., aot_tool=True)` 各 **106 个生产单元**精确传递依赖通过，`audit_archive` 各 **104 个 x64 生产对象、公开 C ABI 仅 `ncr_query`** |
| 隔离安装 `verify_install.py --toolchain msvc --aot-tool` | **退出 0**：隔离两配置各 **97/97 PASS**，归档 **104 个 x64 生产对象**，公开 C ABI 仅 `ncr_query`，R5（11 项夹具驱动）/Windows 区域 PAL/集合/填充/AOT 生成与 **76 项**静态证明篡改及 8 项依赖负控全部通过 |
| 默认 R5 联验 `installed.py` + `--verify` + `test_installed.py` | 采集退出 `3`、只读复算退出 `3`、6 项负控退出 `0`；每配 Fill `72/90`、All `6/6`、Assignment `16/20`，合计 **188/232**，44 条首拒全部指向 `060039e8 IL_0000`（ADR-0032） |
| 附加联验 `extensions.py` | 退出 `1`；参数两配各 **320/320**；`index` 与 `snapshot` 两配各 **4 match**、`26 prepare_rejected`、`4 observation_failed`；`index` 两配全部 60 条非匹配失败令牌 **100% 指向 `060039e8`** |
| `refcheck`（`--rebuild` 与 `--original`） | `test_run.py` **5/5 PASS**；原件与重建两配均 `capture=0, verify=0, require_all=3`：**37 match、8 exception、5 missing、7/7 warm**（`Dict` 保持 `110001e8`） |
| `verify_countdown` / `verify_closure` / `NullableBorrows` / `RefFields` / `byref_errors` / `borrow_queries` / EH / 克隆 / AOT 借用 / 只读签名 / 固定计数 | 两配置全部 **100% PASS**（含 `verify_countdown.ps1` 原子深度拒检、`verify_closure.ps1` 全部 7 项私有驱动与新 `ProofCases.cs`、`byref_errors` 各 600 C11 + 2,400 内部调用、`NullableBorrows` 四组合各 40/40、`RefFields` 各 9/9、`borrow_queries` 各 8/8） |
| 独立只读声音审计与对抗套（`@borrow-audit`） | 8/8 Wave 5 项 + `#313` 清理 + `#331` `spec_table` 修复 **100% SOUND**；4 配置 Wave 5 对抗/篡改/PAL 套 **520/520 PASS（0 失败）** |
| TEST-050 真实 C# 矩阵（同 `final8` SDK，对比 `final5`/`final2`/A16） | `trio` 与 `five` 两配一致（`parity=true`，零回退）：**1,042/1,436 match**、**394 拒绝**、**84/84 controls**。较 `final5`：`trio` 再前移 **20 条**，`five` 再前移 **30 条**（`MixedCases::ScalarProperty` 10 条清除 `060005a4` -> `060039e8`；`G3`/`G4` 20 条连过 `060034b5` 与 `0600058a IL_0006 localloc` -> `0600058a IL_0049` `Environment::GetEnvironmentVariableCore` -> `Marshal::GetLastPInvokeError`）。`five` 余下 394 条中 **344 条（87.3%）为 ADR-0032**，常规 CLI/IL/BCL 阻塞清零，仅余 2 处真实 OS/平台边界共 50 条（`30` `0600402e` `Lock::TryEnterSlow` + `20` `0600058a IL_0049`） |
| R8 `surface` 实测（同 `final8` SDK，Release == Debug 零差异） | **`--extra`：`1,526/2,142 MATCH`（较 `final5` `+78`，较 `final2` `+222`，较历史 R8 `+642`），`601` `direct_all_match`（`+31`）**，仅余 `102` 条非 ADR-0032；**`--numeric`：`1,797/3,180 MATCH`（较 `final5` `+48`，较 `final2` `+572`），`471` `direct_all_match`（`+8`）**；**合并 `combine.py`：`3,323/5,322 MATCH`（较 `final5` `+126`，较 `final2` `+794`），`1,072` `direct_all_match`（`+39` vs `final5`，`+219` vs `final2`）**，余下 1,999 条拒绝中 **1,418 条（70.9%）为 ADR-0032**，非 ADR-0032 降至 `581` 条；Wave 5 全部目标阻塞位点归零 |
| R6 / R7 / R8 / Wasm32 / `release_sdk` 全量 `final8` 复验 | **x64 R6 100% 通过：** `verify_segments`、`verify`、`verify_package`、`static/verify`（76 变异）、`mixed/verify`、`static/verify_borrows`、`static/shapes`（36/36）、`compat/{verify,relink}`（20/20 + Wasm32 布局）、`cost`（`BM-101 137.476 ns/op`，`BM-102 157.950 us`，`BM-103 4.848/10.577 us`，14 项拒检 OK）、`coverage/il`（218/219 执行，0 晚拒，11/40 变异拒绝）。**Wasm32 100% 通过：** Emscripten 3.1.56 `-Wall -Wextra -Werror` 零告警，`verify_wasm_objects`、`verify_wasm`（基础 + `--aot-tool` + `--negative-fx`）、`verify_wasm_graph`（102 单元 / 102 对象 / 仅 `ncr_query`）、`verify_target_layout`（D+R）、`verify_timer_wasm`（Node + Chrome）全通过。**x64 R7 100% 通过：** 14/14 套件（`verify_cooperative_aot`、`verify_thread_static` 17/17、`drain`、`termination`、`vm/lifetime`、`verify_deferred`）+ 19/19 GC/线程/终结 CTest 双配通过。**R8 与发行包 100% 通过：** `release_sdk`（`build --aot-tool` + `verify` + `test_release_sdk.py` 9/9 + 私有符号化）及在同基线 `final7` 扫过的全套独立 R8/BCL/类型/VM/打包回归（`integers` 14,352、`numeric` 4,292、`tanh` 36、`value_binding`、`pack --stage R8 --aot-tool` 17/17、`product` 6/6、`tail` 40/40、`host_values` 14/14、`boxing` 210/210 + 310/310、`narrow` 696、`variance` 20/20、18 项 BCL/委托/VM 与 12 项类型脚本 + 5 项离线验证器）全部零回退通过 |

*附注：* 保留工作区既有的未跟踪文件 `src/interp/内部 header.h` 未作删除。

## 2026-12-30 Wave 4 / 4B 通用能力扩面与 `surface` / TEST-050 复验（final5）

Windows x64 工作树作者自检与隔离复跑，MSVC 19.52、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，默认配置，未改变 EventSource、资源键或系统文化。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final5` 构建、安装带 Calls、AOT 工具与 MSVC 依赖记录的双配置 SDK，并独立执行 `verify_install.py --toolchain msvc --aot-tool`。TASK-071、TASK-077 至 TASK-080 保持 ACTIVE（未获独立接手，ADR-0032 仍为提案，默认 R5 保留 44/232 条 `060039e8` 终结/ETW 拒绝；另记录一处 Wasm32 Emscripten 单文件告警待下一波修复）。

| 实物 | SHA-256 |
| --- | --- |
| 安装联验两份源码清单 `source-{Debug,Release}.json` | `255a14aeb86235d443519dd537075c2729b40e7c50cb0c46879b7fdf8c97c287` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `7ce380fd876f11d595dc4f3c949915f25bbd1f786fb62704300d3fc38e8e018e` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `caea4acb6729657267de0efe212233a5054c1caae8521f65abec0dee74e69618` |
| 安装公开头 `include/novaclr/api.h` | `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81` |
| Debug / Release 离线工具 `ncr_aot.exe` | `c1cd8ae4562093672c7da7b4d51b980c4d92f17302ec343698e772e1d54d8840` / `c117e525fc7b59155c4173c8a4b298ae7749f6958379b0e872554c427a918108` |
| 默认联验 `installed-joint/installed.json` | `71ce0a1875a1f85a5e3f46652af23f1a13aab877108e9b7b7216638c8df4f6c2` |
| 默认联验 `installed-joint/obs/rows.csv` | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `55505672fb12a408f5f20e7f60c9f86a78ac053033bb2ccd7f9588374fe6cbf6` |
| NullableBorrows 优化开 / 关 `Novel.dll` | `f705350e2d38e042d4af7c98107919697e388aef6b03c5c5e601e121cf3d893b` / `740d266c131ea3960273a7e0367e3038bf5aad64e6a890ea53a499355342257c` |
| TwinUse 优化开 / 关 `TwinUse.dll` | `4f25459c0f5936daa8affbdde846c8ed9199c188d00fa97c592fd7997616a708` / `ce8fccae8b3c67ee9847b1def26e99f169fbcb40ee4d540da816aa41e6181822` |
| TEST-050 `trio/summary.json` / `trio-diff-final4` / `trio-diff-a16` | `dbc9576c4d5916ec6a6d41d82f519608f257afa9dd44609b659b0e3843039495` / `7845d06a8fdf7750aefb2aaa0d8ad669bc2d675181f64a4af2c2e9921e954d50` / `31cc308442ae3bd0bdd3262bba60aaa70d6ec42ce0507e6257832c3fc27d0e41` |
| TEST-050 `five/summary.json` / `five-diff-final4` / `five-diff-a16` | `73392c26484abbdce02500d0bfd1d42887ef439c40253893027edfa4c5d613bb` / `1addbb483c95267fcde71bee2256561847def3ea2fa67bc90f2ec8b24941cf93` / `62d6a8e66c78e0ef722990aba961c4ff4d908d9ae3309f16c74f1726c121750a` |
| `surface` `--extra` Release / Debug `summary.json` | `8b90c5275b3c33c519e06fea5e33b8a2f35064034d04d74dc8f7af9b6b34cf44` / `86af1d21238af5670ae53b05495c20736b3d071ad701f9282913c513d86865dc` |
| `surface` `--numeric` Release / Debug `summary.json` | `f22ec211d39b622586dc7035f0e5be7905566d30f615b550c9cdbfc4156968db` / `c759e8e9901bf74dd976231a378c7f8771d6a52402347fde233bc2d2ab3162c8` |
| `surface` `combine-{Release,Debug}.json` | `3dd0b038447b36158079fc0e4cc9077fa1c110c6248c2aa623d63aa6d9adba70` / `c504f97b66331353f2e65daadb91806e9c4c9279ff8714e973fc6046a2b6bfa2` |

### Wave 4 / 4B 通用能力增量（8 项全数通过独立声音审计与 440/440 对抗测试）

- **跨调用 `ReadOnlySpan<T>` 借用返回传播与只读 `MemoryMarshal::GetReference<T>` 消费证明：** 在[受管借用校验](../../src/il/borrow.cpp)、[跨度返回](../../src/bcl/net10/span_return.cpp)、[只读字节](../../src/bcl/net10/readonly_bytes.h)、[混调清单](../../src/aot/mixed_manifest.cpp)及[空地址复核](../../src/prepare/null_borrows.cpp)中支持跨调用 `ReadOnlySpan<T>`/`MemoryMarshal::AsBytes<T>` 值返回借用传播、CoreLib 私有只读引用获取器（128 槽有界前向 CFG 污点证明拒绝一切写/逃逸/间接调用/链式传播）与有符号 `Service::AddBytesNativeInt`；TEST-050 `G3`/`G4` 清除 `06001ae7`（前移至 `060034b5` `CultureData::GetLocaleInfoExInt`），同步解锁 `BitOperations::TrailingZeroCount`、`Char::Is*`、`CharUnicodeInfo` 等。
- **认证 CoreLib `GC::AllocateUninitializedArray` / `GC::AllocateArray`（`06000615`/`06000607`）：** [运行时类型视图](../../src/prepare/runtime_type.cpp)与[调用驱动](../../src/runtime/call_driver.cpp)按 DESIGN-035 §6.5 在不暴露 `RuntimeTypeHandle::ToIntPtr` 或原生指针的前提下投影非固定 1D 向量分配（`pinned: true` 与直接 `ToIntPtr` 保持拒绝）；TEST-050 `MixedCases::ScalarProperty` 清除 `06000615`（前移至 `060005a4` `Exception::GetMessageFromNativeResources`）。
- **固定字符串 `finally`-only EH 支持：** [固定字符串视图](../../src/prepare/pinned_string.cpp)支持 `String::GetNonRandomizedHashCodeOrdinalIgnoreCase` 等仅含 `finally` 块且仅清零固定槽的受保护区间，配合下文只读 `initonly` `ldflda` 使 `refcheck` `Dict` 连过 `110001e6` 与 `0600a4bd` 进至 `110001e8`。
- **ECMA-335 接口与泛型 `Family` 访问、死块 `conv.u`/`0x0f` 与通用只读 `initonly` `ldflda`：** 在[受管计划器](../../src/prepare/managed_plan.cpp)与[验证器](../../src/il/verify.cpp)中补齐接口/泛型/嵌套 `Family` 可见性（清除 `INumberBase::TryConvertTo*` 196 条 `surface` 调用）、仅在折叠死块接受 `ByRef` `conv.u`/`conv.i` 与 `0x0f` 签名描述（清除 `Math::BigMul` 136 条调用），并在[写入摘要](../../src/il/write_summary.h)、[受检 IR](../../src/ir/checked.h)与[槽编码](../../src/interp/slot_code.cpp)中支持 `initonly` 实例字段只读 `ldflda` 与基于闭合 IL 的 `WriteSummary::is_readonly(0)` 非变更值接收者（清除 `DateTimeOffset`/`DateOnly`/`TimeOnly`/`TimeSpan` 与 `OrdinalComparer::GetHashCode` `0600a4bd`；AOT 静态证明变异扩至 76 项）。
- **CoreLib `System.Math`/`MathF` 叶子内建与有界 `BitConverter::To*`（`kernel.math_bitconverter`）：** 新增[数学内建分类](../../src/bcl/net10/math_services.h)与[确定性 IEEE-754 求值](../../src/bcl/net10/math_eval.h)（覆盖 52 个 `Math`/`MathF` 叶子内建，2,912 向量双配位级一致，拒绝裸指针 `ModF`/私有 `SinCos`），并在[只读视图](../../src/bcl/net10/read_view.h)与[调用驱动](../../src/runtime/call_driver.cpp)中为 CoreLib 均匀无填充结构（`Half`/`Int128`/`UInt128`）与紧邻 `ReadUnaligned` 的 `ldelema byte` 接入有界 `Service::ArrayByteSlice`；同步将测试夹具 [ConfigurationCases.cs](../../tests/kernel/bcl/ConfigurationCases.cs) 的不可用哨兵由现已实现的 `Math.Cos` 替换为永久受拒的用户 `[MethodImpl(MethodImplOptions.InternalCall)]`。
- **通用无填充包结构 `Unsafe::As<From, To>` 与安全清零 `Unsafe::SkipInit<T>`：** [托管布局](../../src/types/managed_layout.cpp)新增纯递归区间并集 `fully_covered()`，[类型可赋值性](../../src/types/assignability.cpp)将 `is_byref_like` 与 `core_*_attributes` 改为 `const`-正确，[内联元素投影](../../src/bcl/net10/inline_element.h)与[受管服务](../../src/bcl/net10/managed_services.cpp)落地默认受拒的 `Service::ReinterpretValue`（等宽等对齐、无 GC 引用/借用、完全覆盖，运行时截窗复核）与安全清零的 `Service::SkipInit`，清零 `Decimal::AsMutable`、`DecCalc::VarDecMod` 与 `Unsafe::SkipInit` 阻塞。

### 双配置构建、安装、联验与 R6/R7/R8 实测结果（final5）

| 校验项 | 结果（Debug 与 Release 一致） |
| --- | --- |
| 主构建 CTest 与头依赖 | 两配置各 **95/95 PASS**（Release `5.98s`，新增 `#94 kernel.math_bitconverter`），`audit_headers(..., aot_tool=True)` 各 **105 个生产单元**精确传递依赖通过 |
| 隔离安装 `verify_install.py --toolchain msvc --aot-tool` | **退出 0**：隔离两配置各 **95/95 PASS**，归档 **103 个 x64 生产对象**，公开 C ABI 仅 `ncr_query`，R5（11 项夹具驱动含 `configuration_facts` 与 `static_borrow`）/Windows 区域 PAL/集合/填充/AOT 生成与 **76 项**静态证明篡改及 8 项依赖负控全部通过 |
| 默认 R5 联验 `installed.py` + `--verify` + `test_installed.py` | 采集退出 `3`、只读复算退出 `3`、6 项负控退出 `0`；每配 Fill `72/90`、All `6/6`、Assignment `16/20`，合计 **188/232**，44 条首拒全部指向 `060039e8 IL_0000`（ADR-0032） |
| 附加联验 `extensions.py` | 退出 `1`；参数两配各 **320/320**；`index` 与 `snapshot` 两配各 **4 match**、`26 prepare_rejected`、`4 observation_failed`；`index` 两配全部 60 条非匹配失败令牌 **100% 指向 `060039e8`** |
| `refcheck`（`--rebuild` 与 `--original`） | `test_run.py` **5/5 PASS**；原件与重建两配均 `capture=0, verify=0, require_all=3`：**37 match、8 exception、5 missing、7/7 warm**。`Dict` 连过 `110001e6` 与 `0600a4bd`，首拒前移至 `110001e8`，已在 [run.py](../../tests/kernel/bcl/refcheck/run.py) 同步并仍判 `missing` |
| `NullableBorrows` / `RefFields` / `byref_errors` / `borrow_queries` / EH / 克隆 / AOT 借用 / 只读签名 / 固定计数 | 两配置全部 **100% PASS**（`byref_errors` 各 600 C11 + 2,400 内部调用 OK、`NullableBorrows` 四组合各 40/40、`RefFields` 各 9/9、`borrow_queries` 各 8/8、`readonly_signatures` 35/45 + 10 虚接口拒绝、`pinned_count` `4/2/0` & `5/3/0`） |
| TEST-050 真实 C# 矩阵（同 `final5` SDK，对比 `final4`/`final2`/A16） | `trio` 与 `five` 两配一致（`parity=true`，零回退）：**1,042/1,436 match**、**394 拒绝**、**84/84 controls**。较 `final4`：`trio` 前移 **20 条**，`five` 前移 **30 条**（`G3`/`G4` 20 条清除 `06001ae7` -> `060034b5`；`MixedCases::ScalarProperty` 10 条清除 `06000615` -> `060005a4`）。余下 394 条中 **334 条（84.8%）为 ADR-0032**，仅余 3 处非 ADR-0032 位点共 60 条（`30` `0600402e`、`20` `060034b5`、`10` `060005a4`） |
| R8 `surface` 实测（同 `final5` SDK，Release == Debug 零差异） | **`--extra`：`1,448/2,142 MATCH`（较 `final2` `+144`，较历史 R8 `+564`），`570` `direct_all_match`（`+44`）**；**`--numeric`：`1,749/3,180 MATCH`（较 `final2` `+524`），`463` `direct_all_match`（`+136`）**；**合并 `combine.py`：`3,197/5,322 MATCH`（较 `final2` `+668`），`1,033` `direct_all_match`（`+180`）**，余下 2,125 条拒绝中 **1,476 条（69.5%）为 ADR-0032**，非 ADR-0032 仅余 649 条（较 `final2` 2,103 条压降 69%） |
| R6 与 R7 `final5` 回归复验 | **x64 R6 全部通过：** `aot/verify_package`、`static/verify`（76 变异）、`mixed/verify`、`static/verify_borrows`、`static/shapes`（36/36）、`compat/{verify,relink}`（20/20）、`cost`（`BM-101 138.678 ns/op`，`BM-102 162.150 us`）、`coverage/il`（218/219 执行，0 晚拒）。**x64 R7 全部通过：** 14/14 套件（含 `verify_cooperative_aot`、`verify_thread_static`、`drain`、`termination`、`vm/lifetime`、`verify_deferred`）与 16/16 GC/线程 CTest 零回退。**Wasm32 已知单文件阻塞：** Emscripten 3.1.56 `-Werror,-Wmissing-field-initializers` 在 `src/prepare/pinned_string.cpp` 的 `AbsVal::scale_origins` 处报错（其余 102/103 单元及 `verify_wasm_objects` 编译通过），将在下一波首项修复并重跑 `verify_wasm` / `verify_timer_wasm` / `verify_target_layout` |

*附注：* 保留工作区既有的未跟踪文件 `src/interp/内部 header.h` 未作删除。

## 2026-12-30 R5 非 ADR-0032 缺口收口与 R6/R7/R8 回归复验（final4）

Windows x64 工作树作者自检与隔离复跑，MSVC 19.52、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，默认配置，未改变 EventSource、资源键或系统文化。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final4` 构建、安装带 Calls、AOT 工具与 MSVC 依赖记录的双配置 SDK，并独立执行 `verify_install.py --toolchain msvc --aot-tool`。TASK-071、TASK-077 至 TASK-080 保持 ACTIVE（未获独立接手，ADR-0032 仍为提案，默认 R5 保留 44/232 条 `060039e8` 终结/ETW 拒绝）。

| 实物 | SHA-256 |
| --- | --- |
| 安装联验两份源码清单 `source-{Debug,Release}.json` | `e2423351bef45e1c45b858edb478b1322a8fbc05ea4ac0ccb438557b5c493ed9` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `0cb54719cb7a08b7fe64622b4d44f781d3503b728cc77dd8bdad551f350cf08e` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `9d3eeb98bcb25a52be3b0c13afa78448ceb1503cfcf75c854d8efae4952646aa` |
| 安装公开头 `include/novaclr/api.h` | `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81` |
| Debug / Release 离线工具 `ncr_aot.exe` | `bda4743a2c9722cb50c6267bf7ffd17fbd197194177ca1384d12f9b93d3468a5` / `d363840a2908ad36bb9bcd0ca36357cf9b5987875efc857057e793704eabc40c` |
| 默认联验 `installed-joint/installed.json` | `6e390275064d71bb5364d0e60c48532a73d5e011599ce81c3e079abc8b2021b1` |
| 默认联验 `installed-joint/obs/rows.csv` | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `5158b2815794eb6c88ab752f819c1c18c2005b9d45e50137bd6272cd2f52ca03` |
| NullableBorrows 优化开 / 关 `Novel.dll` | `f705350e2d38e042d4af7c98107919697e388aef6b03c5c5e601e121cf3d893b` / `740d266c131ea3960273a7e0367e3038bf5aad64e6a890ea53a499355342257c` |
| TwinUse 优化开 / 关 `TwinUse.dll` | `4f25459c0f5936daa8affbdde846c8ed9199c188d00fa97c592fd7997616a708` / `ce8fccae8b3c67ee9847b1def26e99f169fbcb40ee4d540da816aa41e6181822` |
| TEST-050 `trio/summary.json` / `trio-diff-final2` / `trio-diff-a16` | `79c08dc2134e0638c0afd29bf345cf8e3427f80927c2ea64ebd13a203fa37322` / `b5f1b81c35f44554fa217f5f9c26889c1e96116b05c9767631861c7835f1df5f` / `ea5e2a815d2d4921989f89ae50b82b8dcc9b3e69d052770f82db65ea0897da78` |
| TEST-050 `five/summary.json` / `five-diff-final2` / `five-diff-a16` | `f73d81f8df54ef8974710a9f3e014959dc439dbd3cb26a9e9fd8d12fc29be7e2` / `940b88c810681b0cf0257ced98ce496149c864ad172ede011c4b54f152f7f9e9` / `9c1b116fa723b446e704ebd3701ffd967a5f07b081aebaaf77efeab3bae50c88` |

### 非 ADR-0032 通用能力增量

- **原版数组初始化、C# 14 RVA 只读跨度与单字符构串：** 在[跨度字段投影](../../src/bcl/net10/field_span.cpp)、[字符串构造证明](../../src/bcl/net10/string_constructor.cpp)与[受管借用校验](../../src/il/borrow.cpp)中接入 `RuntimeHelpers::InitializeArray`（`060080f9`，保留真实帧、`BitConverter::IsLittleEndian` 初始化触发及原版 `SpanHelpers::Memmove` 执行）、C# 14 `params ReadOnlySpan<T>` `ldsflda <HasFieldRVA>; ldc.i4; newobj ReadOnlySpan<T>(void*, int)`（严格认证 `TypeSpec` 元素类型、`ReadOnlySpan<T>` 只读视图、`root.slot < site.source` 及独立 `readonly_static_field` 字段借用回调，避免 `FieldId` 落入 `MethodId` 分类）以及 `String::CreateFromChar` `StoreField` 受控写入；TEST-050 `CSharp14Matrix::NullCondArraysAndExceptions` 实际全量匹配（+10）。
- **C# 14 `allows ref struct` 空检查：** 按 ECMA-335 增补规范在[验证器](../../src/il/verify.cpp)与[转移规则](../../src/il/transfer.cpp)中通过 `il::ManagedInput::is_byref_like` 仅放行同基本块紧邻 `brfalse`/`brtrue` 的 `box <byref-like>`（降为 `Op::Nop` + 已证常量分支，不产生任何装箱对象或 `ManagedOp::Box` 位点，保持 `unbox`/`unbox.any`/`TypedReference` 等拒绝不变），清除 `G3_AllowsRefStructUsingAndNested` 的 `06000040 IL_0025` 阻塞。
- **`SpanHelpers::IndexOf`、`Span<T>::ToString` 与 `Op::AddNativeI32`：** 在[只读视图](../../src/bcl/net10/read_view.h)、[只读字节](../../src/bcl/net10/readonly_bytes.h)、[类型查询](../../src/bcl/net10/type_queries.cpp)与[字段事实](../../src/prepare/field_facts.cpp)中支持 CoreLib 非扩宽只读原语 `Unsafe.As`（运行时强制 `.read_only()`）、`MemoryExtensions` 搜索、`table_backed` `Type::op_Equality` 折叠、无条件目标精确 `sizeof !!T`、`X86IsSupported`/`VectorAcceleration` 零参静态折叠以及跨解释/AOT 后端的 `Op::AddNativeI32`（`kernel.span_search` CTest 覆盖）；`error_behavior` 全部 `COPY_*` 清除 `06001e8a`/`060019b3`，TEST-050 `G5_LockExceptionParity` 清除 `06001eae`。
- **`RuntimeAssembly::get_FullName` 与类字段 `ldflda` 非空传播：** [运行时类型视图](../../src/prepare/runtime_type.cpp)认证 `060085d8`（纯 C++17 `.NET 10.0.14` 逐字一致格式器含 `EscapeString` 与 SHA-1 `PublicKeyToken`，保留 `m_fullname` 托管缓存与 `Interlocked::CompareExchange<string>`），配合 `verify.cpp:845` 类字段 `ldflda` `FactKind::NonNull` 与 `AtomicReferenceView` 非空传播；`error_behavior` 中 `06000850`、`060085d8`、`06001e8a`、`060019b3` 全部归零，余下 60 条非匹配观测全部止于 `060039e8`。
- **有界 `PINNED(BYREF(char))` 字符串固定视图：** 新增[固定字符串视图](../../src/prepare/pinned_string.cpp)（`kernel.pinned_string` CTest），在不改变 `table.locals()`（`pinned_count/verify.ps1` 保持全过）且不暴露原始指针的前提下，以按 IL 偏移限定的 `AddressNull`/`AddressCast`/`AddressScale`/`AddressAdd`/`AddressSub`、`StringTerminatedView`（含末尾 UTF-16 NUL 的只读视图，返回校验仍限 `count * 2`）、`Call StringFill` 与 `CopyBlockUnaligned` 覆盖只读用户/CoreLib `fixed (char* p = s)`、新串写入及 CoreLib 静态原语指针辅助方法。`refcheck` 的 `Dict` 越过 `110001e4`（`String::GetNonRandomizedHashCode`）进至 `110001e6`（`String::GetNonRandomizedHashCodeOrdinalIgnoreCase`，`eh=1`），TEST-050 `G3`/`G4` 越过 `1100034a` 进至 `06001ae7`。全部 5 项增量经独立只读审计通过 376/376 对抗、篡改与 IL 修补用例。

### 双配置构建、安装与联验结果（final4）

| 校验项 | 结果（Debug 与 Release 一致） |
| --- | --- |
| 主构建 CTest 与头依赖 | 两配置各 **94/94 PASS**（Release `4.85s`，新增 `kernel.pinned_string` 与 `kernel.span_search`），`audit_headers(..., aot_tool=True)` 各 **105 个生产单元**精确传递依赖通过 |
| 隔离安装 `verify_install.py --toolchain msvc --aot-tool` | **退出 0**：隔离两配置各 **94/94 PASS**，归档 **103 个 x64 生产对象**，公开 C ABI 仅 `ncr_query`，R5（含 `static_borrow`）/区域/集合/填充/AOT 生成与 74 项静态证明篡改及 8 项依赖负控全部通过 |
| 默认 R5 联验 `installed.py` + `--verify` + `test_installed.py` | 采集退出 `3`、只读复算退出 `3`、6 项负控退出 `0`；每配 Fill `72/90`、All `6/6`、Assignment `16/20`，合计 **188/232**，44 条首拒全部指向 `060039e8 IL_0000`（ADR-0032） |
| 附加联验 `extensions.py` | 退出 `1`；参数两配各 **320/320**；`index` 与 `snapshot` 两配各 **4 match**、`26 prepare_rejected`、`4 observation_failed`；`index` 两配全部 60 条非匹配失败令牌 **100% 指向 `060039e8`**（`06000850`/`060085d8`/`06001e8a`/`060019b3` 均为 `0`） |
| `refcheck`（`--rebuild` 与 `--original`） | `test_run.py` **5/5 PASS**；原件与重建两配均 `capture=0, verify=0, require_all=3`：**37 match、8 exception、5 missing、7/7 warm**。`Dict` 清除 `110001e4`，当前首拒前移至 `110001e6`（`String::GetNonRandomizedHashCodeOrdinalIgnoreCase`），已在 [run.py](../../tests/kernel/bcl/refcheck/run.py) 同步并仍判 `missing` |
| `NullableBorrows` / `RefFields` / `byref_errors` / `borrow_queries` | 四组合 `NullableBorrows` 各 **40/40 PASS**；`RefFields` 各 **9/9 PASS**；`byref_errors` 两配各 **600 C11 + 2,400 内部调用 OK**；`borrow_queries` 两配各 **8/8 PASS** |
| `readonly_signatures` / `pinned_count` / EH / 克隆 / AOT 借用 | 两配置 [readonly_signatures/run.ps1](../../tests/kernel/types/readonly_signatures/run.ps1)（**35/45 C ABI 匹配** + 10 虚接口阶段 8 保守拒绝）、[pinned_count/verify.ps1](../../tests/kernel/types/pinned_count/verify.ps1)（`Scalar 4/2/0`、`Aggregate 5/3/0`）、`verify_required`、`eh_initialization`、`verify_eh`、`verify_clone` 及 [verify_borrows.ps1](../../tests/kernel/static/verify_borrows.ps1) 均 **100% PASS** |
| TEST-050 真实 C# 矩阵（同 `final4` SDK，与 `final2` 及 A16 对比） | `trio` 与 `five` 两配一致（`parity=true`，零回退）：均提升至 **1,042/1,436 match（+10 新增全匹配）**、**394 拒绝**、**84/84 controls**。较 `final2`：`trio` 变化 50 条（`+10 new_match`、`40 moved`），`five` 变化 **80 条**（`+10 new_match`、`70 moved`）；较 A16：`five` 累计变化 **128 条**（`+10 new_match`、`118 moved`）。`five` 余下 394 条中 **334 条（84.8%）为 ADR-0032**（`324` `060039e8` + `10` `WeakReference::.ctor`），仅余 3 处非 ADR-0032 位点共 60 条（`30` `0600402e` `Lock::TryEnterSlow`、`20` `06001ae7` `Number::GetTwoDigitsBytesRef`、`10` `06000615` `GC::AllocateUninitializedArray` QCall） |

### R6 / R7 / R8 回归专项复验

下列跨阶段回归在同一工作树 `final2` 基线上双配置复跑完成（`tail/run.py` 与 `surface/clients.py` 已对齐 `call_driver_test.cpp` 与 Debug STL 宏，并在双配置验证通过；后续结案仍需在最终发布候选上整套重采）：

- **R6 静态包、Wasm32、兼容性、成本与 IL 覆盖：** `compat/{verify,relink}`、`cost`、`coverage/il/{measure,managed}`（**218/219** IL 编码实际执行）及 `targets/verify_{wasm_objects,wasm,wasm_graph,target_layout}` 共 **10/10 套件全部通过，零回退**；另在 `final4` 中通过 `verify_segments.ps1`（`/Od` 与 `/O2`，含 `Op::AddNativeI32` `ncr_mixed_19`）与 `slot_code` 地址编码校验。
- **R7 协作暂停、异步定时器与 Wasm32：** `verify_cooperative_aot`、`verify_timer_wasm`（Node + Chrome）、`verify_thread_static`、`drain`、`termination`、`vm/lifetime`、`verify_deferred`、`cooperative_initializer` 与 16 项 GC/线程 CTest **100% 通过，零回退**。
- **R8 宿主值、表面、装箱、尾调用、数值、方差与发布打包：** 全部 **11/11 套件组 Debug 与 Release 双通过**——`host_values`（14/14）、`surface` `--extra`（**1,304/2,142 MATCH**，较历史 R8 884 净增 +420，`recheck.py` 两配等价）与 `--numeric`（1,225/3,180，`combine.py` 2,529/5,322 MATCH、1,779 selected）、`boxing`（210/210）、`boxing/nullable`（310/310）、`tail`（**40/40**，18 参照，12 变异拒绝）、`integers`（14,352/14,352）与 `narrow`（696）、`numeric` + `tanh`（4,292 + 36）、`variance -AllowFinalizerGap`（20/20 非终结匹配）、`value_binding` 及 `release/test_{check,review,pack,product,release_sdk}.py`（含 `pack.py --stage R8 --aot-tool` 17/17 与 `release_sdk.py` 9/9）。

*附注：* 保留工作区既有的未跟踪文件 `src/interp/内部 header.h` 未作删除。

## 2026-12-30 R5 通用能力深化与安全加固（final2）

Windows x64 工作树作者自检与隔离复跑，MSVC 19.52、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，默认配置，未改变 EventSource、资源键或系统文化。按[双配构建与联验实施单](../tasks/077-r5-closure.md)在 `E:/nova-sw-integrator/final2` 构建、安装带 Calls、AOT 工具与 MSVC 依赖记录的双配置 SDK，并独立执行 `verify_install.py --toolchain msvc --aot-tool`。TASK-071、TASK-077 至 TASK-080 保持 ACTIVE（未获独立接手，默认 R5 仍保留 44/232 条 `060039e8` 终结/ETW 拒绝）。

| 实物 | SHA-256 |
| --- | --- |
| 安装联验两份源码清单 `source-{Debug,Release}.json` | `7e1b333df91b759a1f962c5b7da2c31b0982e90b6cd1545d1108febbdf6e9efc` |
| Debug 安装库 `sdk-Debug/lib/novaclr.lib` | `dd6b59e44aea75100cc3fb460aa875017d82042480b0cc029652d64e0d15ceeb` |
| Release 安装库 `sdk-Release/lib/novaclr.lib` | `dc270937bee948bd8c12b12df5da88cd3e68e663856b35ee5b089a3f2b3eb304` |
| 安装公开头 `include/novaclr/api.h` | `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81` |
| Debug / Release 离线工具 `ncr_aot.exe` | `34881a7b3e05a6bb3b07ed2acffb5aa1e199eba0ff52d0795b9be4d15f7b46bd` / `ca8239d990eb78ffb58a4c71774a71f72aab56dfc4af7155fc36cc4dc8ea3800` |
| 默认联验 `installed-joint/installed.json` | `5b882f20ebf9a8712555fae00e8255b6c753cfdae22cffe48cea46ec4070e5b8` |
| 默认联验 `installed-joint/obs/rows.csv` | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 附加联验 `extra/extensions.json` | `93484f0cbdf9d11a766261b54f3ca98533297bdd60d96eb57266b1b644964b2d` |
| NullableBorrows 优化开 / 关 `Novel.dll` | `f705350e2d38e042d4af7c98107919697e388aef6b03c5c5e601e121cf3d893b` / `740d266c131ea3960273a7e0367e3038bf5aad64e6a890ea53a499355342257c` |
| TwinUse 优化开 / 关 `TwinUse.dll` | `4f25459c0f5936daa8affbdde846c8ed9199c188d00fa97c592fd7997616a708` / `ce8fccae8b3c67ee9847b1def26e99f169fbcb40ee4d540da816aa41e6181822` |
| TEST-050 `trio/summary.json` / `trio-diff/transition.json` | `f429d0b0e9628d78e8f0eec13bd6f24cb77b87d9dcc49b981bb1ef36e29ef315` / `6a3182d1c3c14d4cf5fafb5f341e5c245868df71c06944b2f1e2b4537587ef00` |
| TEST-050 `five/summary.json` / `five-diff/transition.json` | `ad275894beb5d5843e6f3704c37e806c136d1eb0148a59416b80bb5c9c594113` / `82f13b547fb597087fac8be84ad38ab5188d9529274192a7e7b42713e446425b` |

### 通用能力深化与旧特判退役

- **移除两份旧特判头：** 退役并删除 `src/bcl/net10/array_bounds.h`（由[区间与关系界](../../src/il/facts.cpp)及[纯 IL 调用折叠](../../src/prepare/field_facts.cpp)通用替代）与 `src/bcl/net10/receiver_initialization.h`（由[闭合写入摘要](../../src/il/write_summary.cpp)与[双层逻辑赋值守卫](../../src/il/verify.cpp)通用覆盖，含 `ResourceLocator`、`ValueStringBuilder` 等带填充或按引用结构体构造器；两层守卫防止 `ldloc; stloc` 提权、嵌套填充读取及经由 `BitCast`/`CopyBlock`/`ReinterpretByRef`/`WriteUnaligned` 等原生字节操作泄漏未证明填充字节，超 64 层闭合检查保守拒绝）。
- **跨调用虚接收者与受限类型边界：** [分派闭包](../../src/prepare/dispatch_plan.cpp)接入 `ManagedHeap::known_receivers()` 与 `DispatchPlan::supports_receivers()`，并泛化多目标泛型工厂激活（`EqualityComparer<string>`、`HashHelpers::get_Primes` RVA `CreateSpan<T>`、`Math.Sqrt`）。[运行时类型视图](../../src/prepare/runtime_type.cpp)认证 `RuntimeType::get_Cache`（`06000850`）与 `RuntimeTypeHandle::ConstructName`（`06000749`），在保留原始 IL 与受管根的同时隔离私有本地字段；`error_behavior` 全部 68 组中 `06000850` 首拒归零。
- **元数据、布局与 BCL 服务边界：** 扩展 `Vector256<T>`/`Vector512<T>` 定宽向量、`Explicit` 含引用结构体步长对齐、嵌套 `ExportedType` 环校验、`modreq(IsExternalInit)` 与严格 `modopt` 过滤；补齐 B5 `MethodTable` 私有偏移与额外消费者负控；新增多播委托相等/移除、`MemoryMarshal.Read`/`Write`/`TryWrite`、`MemoryExtensions.AsSpan<T>(T[], int)`；新增纯元数据层[生命周期服务清单](../../src/bcl/net10/lifetime_services.cpp)（22 项原语均默认未授权）。
- **TASK-078 `ldflda`、空地址与混调一致性：** 覆盖可空结构体 `ldflda` 投影、直接静态借用返回、`TwinUse` 跨映像同名字段与枚举字段一致复核；修复冷块借用依赖残留（`ColdBorrowCall`）、用户 `ref struct` 默认空字段以及非 CoreLib 直接或经委托调用单块无界 `MemoryMarshal.GetReference<T>(Span<T>)` 的阶段 8 拦截（`SpanGetRefDelegateAreSame` 两配均 `status=8 stage=8 effects=0 steps=0`）。[混调清单](../../src/aot/mixed_manifest.cpp)新增 `0x4e434231`（`NCB1`）证明段覆盖 `field_references` 与 `borrow_calls`。
- **TASK-080 内部终结与弱引用（ADR-0032 仍为提案）：** 在 `PreciseHeap`、`LayoutTable`、`ManagedHeap`、`CallDriver`、`CooperativeDriver` 内部完成显式挂接的终结工作线程、代次排空、抑制/重登记、短/长/依赖弱句柄与异常封域测试（`kernel.managed_driver` 8 组端到端套件通过）；默认配置严格维持终结类与平台事件源拒绝。

### 双配置构建、安装与联验结果

| 校验项 | 结果（Debug 与 Release 一致） |
| --- | --- |
| 主构建 CTest 与头依赖 | 两配置各 **92/92 PASS**（Release `4.69s`），`audit_headers(..., aot_tool=True)` 各 **104 个生产单元**精确传递依赖通过 |
| 隔离安装 `verify_install.py --toolchain msvc --aot-tool` | **退出 0**：隔离两配置各 **92/92 PASS**，归档 **102 个 x64 生产对象**，公开 C ABI 仅 `ncr_query`，R5/区域/集合/填充/AOT 生成与 74 项静态证明篡改及 8 项依赖负控全部通过 |
| 默认 R5 联验 `installed.py` + `--verify` + `test_installed.py` | 采集退出 `3`、只读复算退出 `3`、6 项负控退出 `0`；每配 Fill `72/90`、All `6/6`、Assignment `16/20`，合计 **188/232**，44 条首拒全部指向 `060039e8 IL_0000`（`ArrayPoolEventSource::.cctor` 终结/ETW 依赖） |
| 附加联验 `extensions.py` | 退出 `1`；参数两配各 **320/320**；`index` 与 `snapshot` 均由 `0`/`4` 提升至两配各 **4 match**（`CUSTOM`/`CUSTOM_CAST` 全匹配，+4）、`26 prepare_rejected`、`4 observation_failed`（`COVARIANT`/`PARTIAL` 越过虚分派与 `06000850` 进至 `060085d8`；`COPY_*` 越过 `06000850` 进至 `06001e8a`） |
| `refcheck`（`--rebuild` 与 `--original`） | `test_run.py` **5/5 PASS**；原件与重建两配均 `capture=0, verify=0, require_all=3`：**37 match、8 exception、5 missing、7/7 warm**。`Dict` 越过 `0600a2c7`/`0600a0c6`/`0600a0c7`，当前首拒前移至 `110001e4`（`String::GetNonRandomizedHashCode` `PINNED` 局部，`Modified signature requires additional validation`），已在 [run.py](../../tests/kernel/bcl/refcheck/run.py) 同步新首拒且仍判 `missing` |
| `NullableBorrows` / `RefFields` / `byref_errors` / `borrow_queries` | 四组合 `NullableBorrows` 各 **40/40 PASS**（111 执行含 57 NRE + 9 零步拒绝 + `TwinUse` 正反各 30）；`RefFields` 各 **9/9 PASS**；`byref_errors` 两配各 **600 C11 + 2,400 内部调用 OK**；`borrow_queries` 两配各 **8/8 PASS** |
| EH / 克隆 / AOT 借用混调 | 两配置 `verify_required`、`eh_initialization`、`verify_eh`、`verify_clone` 及 [verify_borrows.ps1](../../tests/kernel/static/verify_borrows.ps1)（11 闭包 × 4 模式 + 压力 GC + 全预算前缀 + `NCB1` 篡改 + C11 `seal_static`）均 **100% PASS** |
| TEST-050 真实 C# 矩阵（与 A16 对比，同 `final2` SDK） | `trio` 与 `five` 两配一致（`parity=true`，零回退）：均 **1,032/1,436 match**、**84/84 controls**；首拒前移 `trio` **28 条**（`060006ce` -> `060039e8`）、`five` **58 条**（`28` `060006ce` + `10` `06007bbf` + `10` `0600194a` -> `060039e8`，`10` `0200058b` -> `06001eae IL_0036`） |

*附注：* `tests/kernel/types/readonly_signatures/run.ps1:57` 仍检查 TASK-078 前的诊断文案 `"Address return requires lifetime proof"`；当前直接与静态接口入口（`ReadDirect`/`ReadStatic`）已实际匹配（35/45），余下 10 条虚接口借用返回以阶段 8 `"Unverified borrowed view"` 保守拒绝。另保留工作区既有的未跟踪文件 `src/interp/内部 header.h` 未作删除。

## 2026-12-30 TASK-078 跨程序集字段身份

Windows x64 工作树作者自检，MSVC 19.52、C++17、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，默认配置。按[双配构建和空地址复验](../tasks/077-r5-closure.md)在 `E:/nova-local078-memberref` 生成带 Calls、AOT 工具与 MSVC 依赖记录的安装物。下表为 SHA-256。

| 实物 | 摘要 |
| --- | --- |
| 安装联验两份 source 清单 | `6d010ca6af3dc053b778f65b604978ce71e6f16a150781d4ff0bc9b7097a6952` |
| Debug 安装库 | `9755c12ddcb22c12821ec35ff636eeaabc71ea4703a84437088d48fb040498d0` |
| Release 安装库 | `28bf9f50aad91d85564efe428cf47df123de69883170d53286bac249a466b4a6` |
| NullableBorrows 优化开 | `b8137d4f8a8c4ccfad9fb4bbd4f1c03477daa1cab7d56215b4084a5572df709d` |
| NullableBorrows 优化关 | `a852e1b11df758a6bb0cbc1dfe4dc6f80d63a1b4cbb16b9e03029df5920e091a` |
| TwinUse 优化开 | `8a5fe0e9113b000e104048e5264356265ec46ab7bcf7f1313bd7a99cbd0f9090` |
| TwinUse 优化关 | `018f4cba280ba2fa7438d7bb03e81a36618f1551a13e64c1be209cdb1dce06ea` |

### 同一输入的前后差异

用下节的 Release 宿主和本节两版 Novel.dll，分别调用 ExternalField、ExternalWrite，输入 13、-9、0。修改前 12 次均为阶段 8、零步零效果的 `Unproven null borrow consumer`，见 `prior+` 与 `prior-`。绑定器已取得闭合字段，原复核却把调用方 MemberRef 与声明方 FieldDef 直接比较，又排除了所有泛型所有者。

本次由[计划](../../src/prepare/call_plan.h)保留原始绑定，[准备与发布](../../src/prepare/null_borrows.cpp)按方法和原始位置复核。Debug、Release 与两种 C# 优化组成四组，证据在 `NullableBorrows-{Release,Debug}{+,-}`。每组 66 次执行与微软参照一致，含 31 次未捕获异常。C11 与压力驱动对齐故障位置和步数，内部驱动确认异常类型。另有 Restricted 三次零步零效果拒绝。

| 入口 | 输入 0 | 输入 13 和 -9 的空引用异常，优化开 / 关 |
| --- | --- | --- |
| ExternalField | 返回 0 | `ldfld`，IL_000c 第 12 步 / IL_000f 第 22 步 |
| ExternalWrite | 写入对象，显式回收一次后读回，返回 53 | `stfld`，IL_0012 第 15 步 / IL_0016 第 26 步，未执行后续回收 |

### 同名字段和不同泛型实例

独立用户程序集 Left 与 Right 由同一源码编译。两者的 `Twins.Cell<T>.Second` 同名、同 FieldDef 行号、同为 Int32。[内部驱动](../../tests/kernel/bcl/null_borrows_test.cpp)核对声明映像随加载次序变化，并确认同一条 MemberRef 分别在 Int32、UInt32 方法环境下绑定到不同闭合所有者。每组正反加载各 12 次与微软参照一致。有效索引时 Left、Unsigned、Right、Plain 依次返回 41、41、59、71。其余输入前三个入口在调用方的字段读指令抛错，Plain 捕获字段写异常后返回 -1。

删除绑定、将操作数与证据一起换成相邻字段、另一泛型实例、同名异映像字段或另一实例表的同号字段，准备复核与发布均拒绝，零步且静态存储不变。另核对只读接收者、对象右值根和预算边界。此组使用内部驱动，未并入 C11 或默认 R5 分母。未扩展字段取址、地址逃逸或受限服务授权。

### 同源联验和隔离复跑

- 主构建两配 CTest 各 90/90，精确头依赖各 103 个单元，归档 101 个内核对象，C 接口仅 `ncr_query`。另按实施单执行 `verify_install.py`，在 `isolated` 重建两配置，各 90/90，移动后外部 C11 调用与依赖负控通过。属于作者隔离复跑，未做独立接手、其他目标或静态混调验收。
- 原件与重建 refcheck 的逐输入表均与上一轮相同。每配 37 个正常返回、8 个真实异常，5 个 Dict 仍缺泛型激活证明，采集和复算退出 0，要求全匹配时退出 3。byref_errors 每配 600 次 C11 和 2,400 次内部调用通过。另验 RefFields、借用查询与初始化异常。
- `installed-joint/installed.json` 的 SHA-256 为 `23846c0cce276a6944778c5c1e37d2130399592a8acaa55cee72561d38a0c05c`。默认 R5 仍为 188/232，采集与复算各退出 3，负控退出 0。44 份拒绝记录均指向 `060039e8 IL_0000` 缺终结服务。附加联验退出 1，每配参数 320/320，index 和 snapshot 各 26 条准备拒绝，前者另有八条观察失败，后者四条观察失败、四条匹配。TASK-071、TASK-078 保持 ACTIVE。

## 2026-12-30 TASK-078 可空结构体地址的字段读写

本轮为工作树作者自检。以 A16 之后已经具备间接访问和异常分派的源码为起点。Windows x64、MSVC 19.52、Ninja、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，使用默认启动配置。按[实施单](../tasks/077-r5-closure.md)带 Calls、AOT 工具和 MSVC 依赖记录重建、安装，外部目录为 `E:/nova-local078-fields`。输入复用已核对的 KernelCases、Probe、Calls。Debug 和 Release 的 CTest 各 90/90。下表使用 SHA-256。

| 实物 | 摘要 |
| --- | --- |
| 首轮安装联验的两份 source 清单 | `2ce06460a7159cf02d8b8d02d50f62fa38df604b99e8ef0ce2abcf57a6b72b59` |
| 补齐依赖声明后两份 source 清单 | `c55c84fbb4db5b60cb83d94cafdcff0bc01312f16ed4e62c09aba58903aa8376` |
| Debug 安装库 | `3069927548328f963aa3f025227955a344065ebe772f08168314d9be6d620a70` |
| Release 安装库 | `f42792cc3aee8277502ff12991f3b29767b2f4e615e09a58acf74b920104e50e` |
| NullableBorrows 优化开 | `135ba1fcadfdb3302cf40419ba121fff0378fafed2c239d73b4da734f3b643a8` |
| NullableBorrows 优化关 | `8bd2410266e925ae40f8c49f18d4d21a5ce19e35a7956b509f18262abd67e696` |

### 字段访问的前后对照

用修改前工作树的 Release 库（`ca81966cf5c64c3ab4a0d375d57c4a1711c1b13e750609d6dc5f49add2c50973`）重链 C11 宿主。用上表两份用户 DLL 分别调用 FieldRead、FieldWrite、FieldObject、FieldCatch，各传 13、-9、0。原始记录在 `prior+` 和 `prior-`，连有效索引 0 都在阶段 8 以 `Unproven null borrow consumer` 拒绝，零步零效果。优化版 FieldRead 的首拒位于 `06000017 IL_0027`。

安装后以[同一脚本](../../tests/kernel/bcl/ref_fields.ps1)运行两种原生配置与两种 C# 优化组合，目录为 `nullable-{Release,Debug}{+,-}`。每组 60 次实际执行与微软参照相符。27 次未捕获空引用异常逐项比对 C11 和压力回收下的位置与步数，异常对象类型由内部驱动确认。另六次准备拒绝分别为 Restricted 和 ExternalField 各三次，后者仍缺跨映像字段复核。更换同类型字段、改用只读接收者、删去对象右值根，均在准备复核和发布时拒绝。正反方法顺序均复核预算边界。

| 入口 | 索引 0 | 索引 13 和 -9 |
| --- | --- | --- |
| FieldRead | 29 | `ldfld` 抛空引用异常，保留先前字段写入 |
| FieldWrite | 43 | `stfld` 抛空引用异常，无目标写入 |
| FieldObject | 47，回收后仍能读回对象 | `stfld` 抛空引用异常，未执行后续显式回收 |
| FieldCatch | 11 | 捕获后返回 100，右侧自增一次，目标字段仍为零 |

### 其他同源回归

原件与重建的 refcheck 采集和复算各退出 0。每份每配分别为 37 次标量匹配、8 次真实空引用异常和 5 次 Dict 准备拒绝。`--require-all` 仍退出 3，首拒为 `0600a2c7 IL_000a`，泛型激活参数未获证明。byref_errors 每配通过 600 次 C11 和 2,400 次内部调用，含默认字段及显式空地址返回、两种优化与回收对照。此处的进展包含本轮开始前工作树已有的修正。

默认安装联验 `installed-joint/installed.json` 的 SHA-256 为 `7931422d75e72219c2f188544a77a468cbd969b33356b90021a67516592da983`。采集和复算各退出 3，六项结果负控通过。两配置各为 Fill 72/90、All 6/6、Assignment 16/20。合计 188/232，逐输入表与 A16 的摘要相同。复查全部 44 份 stderr，首拒仍是 `060039e8 IL_0000` 缺终结服务。公开的 20 条均零步零效果，另外 24 条只有内部诊断。

附加联验 `extra/extensions.json` 退出 1。每配参数 320/320。index 的 34 条中 26 条准备拒绝、8 条观察失败。snapshot 的 34 条中 4 条匹配、26 条准备拒绝、4 条观察失败。两种观察不合并。另验 RefFields 两种优化各九个入口、八个借用查询、初始化异常正反加载和压力回收。未重跑全量 C# 矩阵、静态混调和其他平台，未由独立接手者复跑。TASK-071 与 TASK-078 保持 ACTIVE。

### 安装与依赖审计

首轮隔离安装的 Debug 检查发现 `null_borrows.cpp` 复用了 `managed_plan.h` 中声明的元素类型映射，依赖清单未同步。仅向[该编译单元的清单](../../tests/kernel/dependencies/rules.py)加入这一项。两份联验源码快照逐文件比较，差异只有该测试文件。原安装物的两配置分别通过 103 个编译单元的精确头依赖检查，101 个内核归档对象和两个工具单元分列。C 接口仅有 `ncr_query`。

在 `installed-recheck` 复跑安装联验，`installed.json` 的 SHA-256 为 `ad1e63915b8ac5c234d2d5cdfdb3dd4a9933d91f5f5a45fe60feff7c92edd262`。采集、复算、负控退出码仍为 3、3、0，逐输入表未变。另用实施单的 `verify_install.py` 在 `isolated-recheck` 隔离重建，未启用可选 AOT 工具。两配置各 90/90，移动后由外部 C11 消费，交叉配置被拒绝。

`isolated-recheck.log` 记录隔离安装与依赖负控全部通过，脚本退出 0。另在原工作树执行 `python -B scripts/check_docs.py --all --toolchain msvc`，退出 0。文档与声明检查单列，不抵销安装联验的 44 条拒绝。

## 2026-12-30 同一默认候选 A16

**TASK-071 未通过。** A16 是本节唯一集成来源。Windows x64，MSVC 19.52、C++17、Ninja、SDK 10.0.403，原版 Microsoft.NETCore.App 10.0.14。三件为 System.Private.CoreLib、System.Runtime 和 System.Collections。未更改 EventSource、资源键或系统文化。命令和分工见[实施单](../tasks/077-r5-closure.md)。

| 实物 | SHA-256 |
| --- | --- |
| A16 的 909 行源码清单 | `cf268208af0ac3ff7ad677d684af3979fcd9b896f6caf563fa69753c162bc5fc` |
| Debug 安装库 | `a9ae1128f75a8973df18ee16d4ece91906c72e08a948b054b8769715a42ddbfb` |
| Release 安装库 | `c58c8ed07f6287f05c208d0a0024042f08a0697b0005e30a9525e8c788416c85` |
| 安装头 | `d04a45020b2b841c002b7f6bb17248535984af023d3b354a830e2b129de74a81` |
| 安装联验 installed.json | `54e292367a257df81c22a15b7c2f0fc07703277a9fbc078167900738cf6bba73` |
| 联验 obs/rows.csv | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 联合身份表 cross.json | `bcddc3f674c90e9115d5799055ec36bef141928dee117ec397d931b6ac51ddfc` |

### P0 的原始用户程序集

`out/r5g/bcl/flow/refcheck/Novel.dll` 的 SHA-256 为 `bd98388113faaca273b5b9cf10cb4c901d1274508f8e4057ab8fcb751a9c5f2a`。同目录的原宿主摘要为 `692ec69e283bedf30c1cbd76322cf2df6b8e61381545a6cf63428d7b573761c7`。在独立副本执行 `./test.exe DefaultCase 13`，准确重现状态 8、阶段 9、效果 3、10 步、`06000008 IL_0009`、`null managed address has no storage`。未使用同名源码的 refok 产物。

新旧使用相同 [C11 源码](../../tests/kernel/novel/novel.c)，SHA-256 为 `b1504678ee70b6d1e55410ba330ecc405ab1a2b450e5db07c6be9ff01713ee78`。按 /MDd 和 /MD 分别重链。在 `out/r5g/review/p0` 两目录记录的 Debug 宿主为 `1d8cb510e1147b6e45b2923b0445bd8ab4300befaad02a39f74dd92f3f97c2d6`，Release 宿主为 `b166dd38fb3082bd66b165dee8e2a6bfe343bed519f63719f10efa3f1facf47f`。主控复验结果与独立重链结果一致。以下按每种配置分别记录。

- DefaultCase、Default、Direct、Branch 的 13、-9、0 及 i32 两端共 20/20。另核对每入口顺序 13、-9、13，共 12/12。`DefaultCase` 前两值为 14、-8。两种 C# 优化各九个[扩展入口](../../tests/kernel/bcl/RefFields.cs)与八个借用查询的指定断言均通过。
- 独立静态消费、根方法、被调方法、全选与解释核验了原件 `DefaultCase` 的两条 13 步轨迹，压力模式各 7 次回收。两配置与四种执行合计 192 个严格非空预算前缀、16 个恰好完成的截止点一致。这是 P0 交叉核验，R6 仍需在结案候选重验。
- 每配另 30 个输入仍未通过。Read、Objects、Forward、Dict 各五个以及 BadResult(0)、WrongBranch(0) 在微软进程均有正常值，A16 共 22 次提前拒绝。其余八个输入的微软结果为 NullReferenceException，A16 在返回来源未经证明时拒绝，没有进入解引用。全行为检查退出 3。
- 新的 `Cells.dll` 在普通默认字段上实际读取或写入空地址，A16 有五个输入错误地报告宿主错误，首例 IntRead(0) 为状态 8、阶段 9、57 步。必须由执行端保留已写入的状态并交给原托管异常搜索。提前拒绝与托管异常必须分开验证。

### 默认 R5 的其他观察

| 每种配置 | 结果 |
| --- | --- |
| 构建、安装与归档 | 90/90 项 CTest。100 个生产编译单元及 2 个工具单元依赖已核对，库成员与构建对象逐字一致，C ABI 只有 ncr_query |
| K09、K10 | 原件两顺序各 11/11，Fill(41)=42。扩展 24/30 个完整进程，独立输入 72/90。集合 24/24，另验 Range、Walk 4/4 |
| 传送 | All 6/6，Assignment 16/20。Resize 是其中四条。累计 94/116，两配置 188/232，逐输入表与 A10a 相同 |
| O5、B5 与 P04 | 两批次夹具各 10/10，均有两次轮询。移动、屏障、轮询撤除 6/6，原子服务 8/8，P04 4/4。密集版本额外检查 2,048 个不同引用，首批 2,047 个逐槽正确，末槽仍为 null。两次托管锁操作和四次 VM 锁检查分别归档。尚须补齐私有布局偏移和额外消费者验证 |
| 真实 C# 输入 | 参数 320/320。三件和五件各 1,032/1,436，404 个准备拒绝，84 个控制分别通过。对 A10a 分别有 53 和 63 行换了首拒，新增匹配和回退均为零 |

两配 BadStart、BadCount 各拒 18 行，Mismatch、Reliable 各拒 4 行。44 行均为 `060039e8 IL_0000` 缺终结服务。20 条公开调用观察为阶段 8、零步零效果，另 24 条为内部诊断。此处是准备依赖，不说明默认路径已经运行到构造器。原默认图仍需覆盖资源查询中的同键重入、插值、数组池与事件源。采集及复算各退出 3。三项基础和六项结果负控通过，互换库摘要分别退出 2。

原件目录按仓库根定位。源码为 `out/r5g/budget/A16/tree`，安装为 `out/r5g/review/a16checked/install-{Debug,Release}`。联合记录在 `out/r5g/team/r5_joint`，另查同级的 `csharp_obs`、`static_ref`、`ref_evidence/locked-archival`、`ref_eh/initial`。作者以外的复算使用现有制品，不能替代外部独立接手。

## 2026-12-30 默认配置复核 A10a

A10a 是 [R5 通用能力实施单](../tasks/077-r5-closure.md) 的阶段性集成样本。结论为 **未通过**。代码快照与历史 s16c 不同。下列证据来自同一份源码的两个安装前缀。旧版脚本遇错会提前退出，故同时保存原脚本结果和单输入重放。两者有重叠，不相加。

| 每种配置各自的观测 | 实际结果 |
| --- | --- |
| CTest，含真实跨程序集输入和方法表受限视图 | Debug 和 Release 各 90/90 |
| 原版 11 行，正反装载 | 两顺序各 11/11。Fill(41) 为 42，Dispatch(7) 为 8 |
| K09 扩展 | 24/30 个进程全部匹配。原进程 72 行成功、6 行首拒、12 行未调。逐条独立重放 72/90 |
| K10 集合与补充变体 | 8 个请求各三种模式共 24/24。Range、Walk 共 4/4 |
| 数组传送 | All 6/6，Grow(37) 为 83，Grow(-5) 为 -1。Assignment 原 14 行成功、1 行首拒、5 行未调。独立重放 16/20，含 GrowNested |
| O5、B5 部分样本及 P04 | 1,025 对与 1,024 对两个批量复制各 10/10，均记录两次轮询。三类服务启用与撤除 6/6，四种原子服务另计 8/8，P04 为 4/4 |
| 跨程序集参数 | 320/320。另有字段覆盖和转交拒绝样本，不增加这组分母 |
| TEST-050 三件与五件 | 分别 1,032/1,436 正例匹配，404 准备拒绝，84 个负控单列。较 A9 有 48 条更换首拒，新增成功 0 条 |

两配置单输入表只纳入每配 Fill 90 行、All 6 行、Assignment 20 行。188/232 匹配。每配 BadStart、BadCount 各拒 9 行，Mismatch、Reliable 各拒 2 行。首拒均为 `ArrayPoolEventSource::.cctor` 的 `060039e8 IL_0000`，缺终结器生命周期服务。20 行公开 ABI 均准备零步零效果，另 24 行只保留内部原因和位置。不能推断实际进入构造器。

Windows x64，MSVC 19.52，C++17，SDK 10.0.403，Microsoft.NETCore.App 10.0.14。两个配置均开启静态生成工具和 MSVC 依赖记录。独立 Release 基础库审计 99 个生产单元的头依赖，C API 仅有 `ncr_query`。

| 实物 | SHA-256 |
| --- | --- |
| A10a 源码清单 manifest.csv | `734898cc44437557e3a73b5338259d6fcff4b1686de18aaa66837fa4c085ffa9` |
| Debug 安装库 | `b69c6c98dff3ff8e33488b106ece19e6bbc53ff83b622b3f1f3ab40a9e505c35` |
| Release 安装库 | `5ae01811aa00fc3f3b0e4466a03a2eab1d168d34ec85c4abd82678c82d61a1e9` |
| installed.json | `3cd466016f94f033ba5a76525448eb01197e383d68662e2b82834dc563dc4a74` |
| obs/rows.csv | `646a97c9553fee0a83232d6cc264aafc6ba6d32faaf632fbc7b147978b3e93de` |
| 跨组身份核对 artifact-identity.json | `2de03139a54a9a7f23de5c44c612685f819c754cf4d1c6aaeb845440cd573908` |

快照原件在本地 `out/r5g/budget/A10a`，构建在 `out/r5g/review/a10achecked`，结果在 `out/r5g/product/A10a-bound` 和 `A10a-inspection`。当时以外置目录叠加 [installed.py](../../tests/kernel/r5/installed.py) 等测试脚本，不替换内核。采集与只读复算均退出 3，六个记录反例均被拒绝。换机器时按[实施单](../tasks/077-r5-closure.md)从源重建，单独记录新摘要。构建与脚本作者的复核不能代替独立接手。

这些 O5 输出与轮询计数没有单独证明首批 2,047 个已写引用与末槽空值的中间状态、哈希和锁头的独立性。B5 的已撤服务样本也不覆盖方法表额外消费者和偏移变化的所有组合。两者均保留完整验收要求。

### TEST-080 分层复验

按[弱目标与终结器设计](../design/036-weak-lifetime.md)分别记录。A10a 的默认配置未闭合终结器与平台资源。

| 层次 | 证据与缺口 |
| --- | --- |
| 内部堆与登记 | 用 A10a 两个配置的 `kernel_deferred` 独立重放，每配三个进程，每个进程的 16 项内部观测均与微软参照相符。检查强弱关系、队列保活、复活和登记。由测试直接移交及回执，并未执行托管终结器。 |
| 独立执行 | [等待参照](../../tests/kernel/gc/reference/README.md)在微软 10.0.14 上每组三十个进程，另行复跑每组三个进程，覆盖自等待、子与孙。独立的 A8 内部域实验另有实际托管重登记、抑制和复活的七组输入。A10a 安装物不含该实验，公开调用未通过。 |
| 平台资源 | A10a 在终结对象构造前拒绝。没有提供方登记、回调与关闭的 NovaCLR 成功证据。默认值、冷分支和空事件会话均不解除义务。 |

按[集成实施单](../tasks/077-r5-closure.md)建立构建与变量后执行。第二条命令只观察微软进程，不计作内核的执行结果。

```powershell
foreach ($c in 'Release','Debug') {
    ./tests/kernel/gc/verify_deferred.ps1 -Kernel "$work/build-$c/kernel_deferred.exe" -Dotnet $dn -OutDir "$work/heap-$c" -Repeats 3
}
./tests/kernel/gc/reference/WaitCases.ps1 -Dotnet $dn -OutDir "$work/wait-reference" -Repeats 30
```

## 早期快照 s16c

**结论。** Windows x64 快照 s16c 的 Debug、Release 两套 C11 客户端按正反两种顺序装载程序集，原版 11 行均与独立 .NET 10.0.14 进程一致。`Fill(41)` 得 42，`Dispatch(7)` 得 8。八个集合输入均通过，缺少必需原语时能在执行前拒绝。额外的错范围、扩容和浅复制仍有缺口。**本批不能关闭 TEST-071 全项**，也没有验证 K11 的混合后端。

## 1. 固定修订与实测产物

s16c 是在 [R4 工作树](kernel-r4.md)（基础提交 `0368fc229ddc65b356ed3cb96ae0cfa1dd1f6567`）的来源清单上叠加 R5 改动形成的未提交快照。相对 s16b，唯一生产改动在 `src/bcl/net10/service_catalog.cpp`，另加缺登记回归、验收入口及打包清单。s16c 没有 R6 离线工具和 R7 线程组件。**当前仓库已继续演进**，直接在现有目录复跑得到的是新修订结果。以下源码相对路径、命令和计数均以 s16c 为准，第 7 节另列 s16d 的唯一差异。

按 [R1 的生产输入摘要算法](kernel-r1.md)，`tests/kernel/dependencies/rules.py` 所列 73 个生产单元、84 个头共 157 项。冻结副本、隔离构建和注入负例后恢复的生产文件逐字节一致。

| 本批文件或清单 | SHA-256 |
| --- | --- |
| s16c 生产输入 | `1e5a8bda172c31c381e734b90d84e341eb6eb468646ec994299733e999cfe030` |
| 安装版 api.h | `50a498318439b4d8ebdbd52326f7b7a8ceb3f90478306a1d3a440b628ef0e2e6` |
| Debug novaclr.lib | `5cb7a775b2a8c5f5cfcbb53013cc5f23e631bbb2aa6c69469f416b929508b9e7` |
| Release novaclr.lib | `223a2218d0de33666b0f7f17c8c9a210b53c76455be64166576ee8fcf8e253ac` |
| KernelCases.dll | `8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3` |
| Probe.dll | `414730b3f91719f40df318ca80e2d18c9abe6a8e97d475e565a2ed1c68581c95` |
| CollectionCases.dll | `54ba430654d923059f392100c47818ccc0827ac06f3df0462a394c9e88b0c465` |
| 缺登记专项 Novel.dll | `affcc0e39b5207cd2884f6b1a580d64d1c3e1e022c02833a783eb5cd4069df79` |

复验由集成者在同机新目录完成，包含已安装库、重定位和解包后客户端。尚未由未参与本轮工作的人独立接手。库中的调试路径与归档信息可影响重编摘要，区分新构建与原包核对。手头没有第 6 节所列快照时，不能仅凭 R4 基础提交重建它。

## 2. Windows 复跑与证据分层

沿用 [R3 开发环境](kernel-r3.md)的 Windows x64 MSVC 14.52.37025、PowerShell 7、CMake、Ninja、Python 3.11、.NET SDK 10.0.403 和 win-x64 10.0.14。进入 s16c 源码根或同版包的 `sources` 目录。每轮新建仓外工作目录。命令以同一组变量串起分开执行的步骤。

```powershell
$ErrorActionPreference = 'Stop'
$source = (Get-Location).Path
$work = Join-Path $env:TEMP ('nova-r5-' + [guid]::NewGuid())
$dn = (Get-Command dotnet.exe -CommandType Application).Source
$fx = Join-Path (Split-Path $dn -Parent) 'shared/Microsoft.NETCore.App/10.0.14'
./tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir "$work/fixtures"
$cases = "$work/fixtures/original/KernelCases.dll"
$probe = "$work/fixtures/Probe.dll"
$env:CMAKE_BUILD_PARALLEL_LEVEL = '4'
$verify = "$work/isolated"
python -B -X utf8 -u tests/kernel/verify_install.py --toolchain msvc --out $verify --cases $cases --probe $probe --framework-dir $fx --r5-dotnet $dn
if ($LASTEXITCODE) { throw '安装或隔离验证失败' }
foreach ($c in 'Debug','Release') {
    $p = "$verify/迁移 SDK $c"
    $public = @{ Prefix = $p; Configuration = $c; Dotnet = $dn }
    foreach ($stage in 'R5','R4') {
        ./tests/kernel/framework/run.ps1 @public -Cases $cases -Stage $stage -OutDir "$work/framework-$stage-$c"
    }
    foreach ($stage in 'R3','R4','R5') {
        ./tests/kernel/novel/run.ps1 @public -Case $stage -OutDir "$work/novel-$stage-$c"
    }
    ./tests/kernel/vm/transfer/run.ps1 @public -Case ArrayCopy -OutDir "$work/array-$c"
    ./tests/kernel/vm/verify_eh.ps1 @public -SourceRoot $source -Cases $cases -OutDir "$work/eh-$c"
    ./tests/kernel/termination/verify_termination.ps1 @public -SourceRoot $source -OutDir "$work/termination-$c"
}
```

- **构建与安装。** 无外部 DLL 时 25 项 CTest 通过。加入两份用户输入和四份框架输入后每配置 55 项通过。各库 73 个 x64 对象，C 入口仅 `ncr_query`。11 条拒绝包含不可用扩展、双向运行库错配、两条越层头依赖、私有头与搜索路径、额外 C 符号、离线对象、导出目标及传递链接。恢复后重新核验依赖和外部客户端，验证器退出 0。
- **公开 C11。** `framework-R5-*/forward.stdout` 和 `reverse.stdout` 与同目录 `expected.csv` 一致。顺序为 Clamp 的 0、4、10，Wrap 的 −2147483648，Statics 的 112、324，Interior 的 37，Fill 的 42，Dispatch 的 8，Unwind 的 13、51。另一程序集 Range 输入 8、−3 得 30、19，Walk 输入 4、−3 得 272、202。两配置合计 12 次 framework、novel 和 ArrayCopy 脚本均退出 0。
- **内部观测。** `--r5-dotnet` 在每个配置运行 11 个私有驱动、Windows 区域设置对照、集合轨迹和缺登记验证。私有驱动必须使用与安装库同一修订和运行库配置。微软进程只产生参照，方法进入、装箱、回收和清理次数来自 NovaCLR。以下路径均相对 `$verify`，`<配置>` 取 Debug 或 Release。

## 3. Fill 的执行路径与缺登记反例

`kernel.fill_path` 核对核心库中的 `060002bf` 在 IL_0061 使用 ArrayData、IL_0068 使用 AddNativeInt，`06001e85` 在 IL_000e 继续调用托管体，`06001ebc` 在 IL_0330、IL_0340 各写一次。两配置 `Testing/Temporary/LastTest.log` 中，41、−9、2147483647 分别得到 42、−8、−2147483648，均记录 147 条指令，压力回收分别 0、80、80 次。这组数字仅对应原版长度为二的路径。

**P04 首个反例。** 对修正前的 s16，跳过 `ContainsReferences` 登记，数值与嵌套引用两个入口都实际执行了 `06008134` 的自调用占位体，分别到 1072、1089 步才触发 `frame depth limit`，`status=7 stage=9 effects=3`。s16c 将受信构建中必须有原语的声明与活动登记分开核验。`tests/kernel/fill/verify_capabilities.ps1` 从同版源码编译单独的缺登记对象，核对链接映射和原库摘要。安装版两个入口在输入 7、−3 时均得 14、−6。缺登记版两者均在调用者 `06001ebc IL_0000` 报 `Required CoreLib intrinsic is not bound`，`status=8 stage=8 effects=0 steps=0`。每配置四条断言见 `capabilities-<配置>/results.csv` 与 `omitted-*.stderr`。

额外的 Release 单变量试验沿用同形填充，逐个跳过匹配循环的规则，或在单独副本中把 `vector_accelerated` 设为真并重编全部单元。下表只记录这次诊断，常态回归自动注入的是上文的 `ContainsReferences`。所有拒绝均发生在准备期，副作用和执行步数为零。

| 单独变化 | 纯数值 | 嵌套引用 |
| --- | --- | --- |
| 缺 VectorAcceleration | `06001ebc IL_000a` 拒绝 | 匹配 |
| 缺 ArrayData | `060002bf IL_0061` 拒绝 | 同左 |
| 缺 AddNativeInt | `060002bf IL_0068` 拒绝 | 同左 |
| 启用向量能力 | `06001ebc IL_0040` 拒绝，整数除法需要异常支持 | 匹配 |

向量分支仍缺执行能力。上述试验说明闭合类型会改变所需的原语，不能据此声明支持向量化填充。

## 4. List、接口调用和清理

`collections-<配置>/results.csv` 含 8 个对照。`*.stderr` 记录调用点、接口槽与实际目标，`*.stdout` 分列首次、复用和重新构建。表内为首次执行。三种方式的返回值、MoveNext、Dispose 和装箱计数相同，压力回收次数可以不同。

| 输入 | 结果 | GetEnumerator / Current / MoveNext / Dispose | 枚举器装箱 | 清理 / 处理器 |
| --- | --- | --- | ---: | --- |
| Dispatch(7)、Dispatch(−3) | 8、−2 | 1 / 1 / 2 / 1 | 1 | 1 / 0 |
| Empty(7) | 7 | 1 / 0 / 1 / 1 | 0 | 1 / 0 |
| One(7)、One(−3) | 8、−2 | 1 / 1 / 2 / 1 | 1 | 1 / 0 |
| ListFault(2147483647) | 41 | 1 / 1 / 1 / 1 | 1 | 1 / 1 |
| Alternate(7) | 20809 | 2 / 2 / 4 / 2 | 2 | 2 / 0 |
| CursorFault(2147483647) | 41 | 1 / 1 / 1 / 1 | 0 | 1 / 1 |

Dispatch(7) 中 List.Add 和 Count 各进入一次。IL_003c 的接口槽 `0600a147` 指向 `0600a48f`，实际进入两次。IL_0049 的 `060015a4` 指向 `0600a48e`，进入一次。`kernel.managed_plan` 还要求 MoveNext 在 IL_0008、IL_0013 保留两次字段读取，并在 IL_0018 记录两个版本值都为 1 的相等证明。

独立程序集把元素改成带 `Payload.Link` 引用的 `Packet`。s15 的 Empty、One 两输入及 ListFault 首先在 `060039e8 IL_0000` 遇到终结器生命周期服务缺口。s16c 对已证明稳定的版本保留原枚举路径。`One-7.stderr` 中混合写入 MixedWrite 和二次枚举 Repeated 均在执行前拒绝，首错仍为 `060039e8 IL_0000`。这两项验证旧事实没有被误用，不能算作正确执行变更中的枚举。

## 5. 拒绝时机与尚未闭合的输入

**旧异常路径。** 每配置 `eh-<配置>/comparison.csv` 中 22 行匹配，另验 13 条边界。ResourceFallback 两行和 FillRange 三行仍只有微软结果。首错从 [R4 的记录](kernel-r4.md)中映像 2 的 `06003e36 IL_0001` 间接整数存储不兼容，变为同一映像的 `060039e8 IL_0000`，诊断 `Finalizable object requires lifetime services`。拒绝仍在准备期，未得到应有的托管异常。

**终止请求。** `termination-<配置>/test.log` 中，正常分支得 17，同名用户方法得 7。真正的终止请求到达 `06000551 IL_0018`（日志偏移十进制 24）后拒绝。两配置均为 41 步、0 次处理器、0 次清理，宿主观察到 `status=8 effects=3`，结果哨兵仍为 `0x61626364`。再次调用得到状态 4，关闭与重建均成功。此拒绝发生在执行期，已有副作用。微软工具仅把该夹具编译成库，不运行终止分支。

**范围与复制。** 在上述会话中逐项单独运行，以子进程保留各组失败。两种配置的下列三组均返回非零。分别查 `results.csv`、`Grow.stderr` 和 `Mismatch.stderr`，不能把完成了安装验证等同于通过这些组。

```powershell
foreach ($c in 'Debug','Release') {
    $p = "$verify/迁移 SDK $c"
    pwsh -NoProfile -File ./tests/kernel/fill/run.ps1 -Prefix $p -SourceRoot $source -Configuration $c -Dotnet $dn -OutDir "$work/fill-$c"
    foreach ($group in 'All','Assignment') {
        pwsh -NoProfile -File ./tests/kernel/vm/transfer/run.ps1 -Prefix $p -Configuration $c -Dotnet $dn -Case $group -OutDir "$work/$group-$c"
    }
}
```

- 范围版 Fill 按 ABI、普通内部调用、压力回收三种模式分别观察，30 个方法与模式组合中 21 个匹配。Nested、AtEnd、Empty、Covariant、Exact、Mismatch、Shadow 均通过。Zero 在同一入口连续处理尾后零长度和空数组，BadStart、BadCount 要求验证错范围。三者在三种模式均失败，首错为 `060039e8 IL_0000`。单项 Empty 成功不能推出组合调用成功。
- 数组传送中，CopyReference、CopyData、Up、Down、DownAligned、Partial、InterfaceCast、ResizeReference、ResizeNested 分别以 37 和 −5 匹配。All 首次失败为 Grow，Assignment 首次失败为 Mismatch，均在 `060039e8 IL_0000` 拒绝，零步、零副作用。此处 Mismatch 属于数组传送，与前一组同名输入不同。Assignment 在首错即停，另在其输出目录对同一 `consumer.exe` 分别传 `Reliable 37 -5`、`GrowNested 37 -5`，均在第一个输入遇到相同拒绝。
- 另以独立 C# 14 诊断程序集和 `tests/kernel/novel/novel.c` 检查 O5、B5。普通类调用 MemberwiseClone、整数数组与引用数组调用 Clone、1024 个双引用元素的数组调用 Clone，均在 `060006ec IL_0024` 报 `Unrepresented managed value type`。先取源身份哈希的变体先在 `06008108 IL_0001` 报 `No verified service or managed body`。GetType 比较在 `060006eb IL_0001` 拒绝。最后一次读取与 KeepAlive 之间显式回收的返回值匹配，尚未证明唯一根的寿命。该额外程序集未收入 SDK，以上为当时诊断记录。对象身份、锁状态、分批复制、屏障与轮询撤销反例均不据此放行。

## 6. 安装包与复核

本地未签发的 `r5-9.zip` 共 378 项，包含 361 份来源文件。两套库摘要见第 1 节。包格式和来源摘要可检查内容是否一致，不能证明来源可信。下表的固定值仅适用于本次实物。

| 文件 | SHA-256 |
| --- | --- |
| r5-9.zip | `15fffb0fdf8ac42d551c2337c8af74c9ddb8a41b9924527ba998bed27bb99be5` |
| R5-SHA256SUMS.txt | `527c0248197b6dfe40ba9bb8399ff7fa4b5c418ee3c5a591aaa49a20d7201dee` |
| SHA256SUMS.txt | `159b8f3976a87728cb1fd7e1a9604144a036eb6499c2038534c58c3c690f26c2` |

复验原包时跳过新打包步骤，把 `$zip` 指向已有实物，`$pin` 取上表第一行。下列命令为本地新构建做回读和反例验证，使用从同一快照取得的打包脚本。原包校验、解包、10 项包测试均通过。从解包目录编译的两个 C11 消费者各 1 项通过，包内缺登记专项两配置各 4 项通过。

```powershell
$zip = "$work/r5-9.zip"
python -B tests/kernel/release/pack.py --stage R5 --debug "$verify/迁移 SDK Debug" --release "$verify/迁移 SDK Release" --out $zip
if ($LASTEXITCODE) { throw '打包失败' }
$pin = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
$sdk = "$work/archive"
python -B tests/kernel/release/pack.py --stage R5 --verify $zip --sha256 $pin --extract $sdk
if ($LASTEXITCODE) { throw '验包失败' }
python -B tests/kernel/release/test_pack.py --stage R5 --zip $zip --sha256 $pin
if ($LASTEXITCODE) { throw '包反例失败' }
foreach ($c in 'Debug','Release') {
    $build = "$work/consumer-$c"
    cmake -S "$sdk/consumer" -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$c" -DCMAKE_C_COMPILER=cl "-DCMAKE_PREFIX_PATH=$sdk/$c"
    cmake --build $build
    ctest --test-dir $build --no-tests=error --output-on-failure
    & "$sdk/sources/tests/kernel/fill/verify_capabilities.ps1" -SourceRoot "$sdk/sources" -Prefix "$sdk/$c" -Dotnet $dn -Configuration $c -OutDir "$work/p04-$c"
}
```

## 7. Wasm32 单独判定

使用 Emscripten 3.1.56、Node 26.15.1。`$packs` 为 [R3 第 5 节](kernel-r3.md)所列 Sdk、Python、Cache 三件 10.0.16 工具包的父目录。保留第 2 节的 `$work` 和输入路径。在 s16c 根执行两条命令，第一条预期失败，第二条独立运行。

```powershell
python -B tests/kernel/targets/verify_wasm.py --dotnet $dn --packs $packs --cases $cases --probe $probe --negative-fx $fx --out "$work/wasm-s16c"
python -B tests/kernel/targets/verify_wasm_objects.py --packs $packs --fx $fx --cases $cases --out "$work/objects-s16c"
```

s16c 的完整构建在 `src/runtime/call_driver.cpp:130` 失败。`validate_site` 中的 switch 漏列 ResourceScale、ResourceAdd，触发 `-Werror,-Wswitch`。单独的对象组件试验通过，覆盖内部地址所有者和拒绝 win-x64 输入，未生成可用于本批全库声明的通过结果。

**s16d 差异。** 在 s16c 的独立副本中，仅在同一 switch 的 `case ManagedOp::StaticAddress:` 前插入下列三行，沿用 switch 后原有的 Unsupported 拒绝。生产输入摘要为 `1bac9ae728ee5d325e8b292de07220bff2f161b8671dcae6568d8a0a8b92de92`。

```cpp
    case ManagedOp::ResourceScale:
    case ManagedOp::ResourceAdd:
        break; // No resource execution contract in this profile.
```

在 s16d 根重跑第一条命令，仅将输出改成 `"$work/wasm-s16d"`。Node 通过，Statics 依次为 112、324、112，内存从 16908288 增至 20316160 字节，三次外来框架输入均拒绝。`runtime.wasm` 的 SHA-256 为 `035bfa2c1d65e76a1865f312c013bb2910081c5e47cc70055f223c69c17ce104`。此项只证明 s16d 的受测路径，未实现两个资源操作，未在浏览器运行，也未在 Wasm 上复现 Windows 原版 11 行。
