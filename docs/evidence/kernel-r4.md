# R4 虚分派、跨帧异常与失败初始化复验

2026-12-30（UTC+8） · [REQ-070](../product/PRD.md) · [TASK-070](../tasks/TASKS.md) · [TEST-070](../development/acceptance.md) · [R4.1、R4.2](../tasks/055-single-kernel.md) · [K05、K08 和跨帧见证](../development/kernel-validation.md)

**结论。** 本批 Windows x64 候选在同一接口调用点按实际接收者执行不同方法。上层筛选能在下层清理前观察写入，初始化失败在销毁执行码后仍保留同一异常对象。异常专项与独立微软进程比对 22 行相同。另有 5 行仅取得微软结果，NovaCLR 在准备阶段拒绝。下文按验收项区分外部行为、私有驱动和开放问题。

## 1. 修订与首个失败

基础提交 `0368fc229ddc65b356ed3cb96ae0cfa1dd1f6567` 加 R4 未提交工作树。按 [R1 算法](kernel-r1.md)核对 [48 个生产单元及其头](../../tests/kernel/dependencies/rules.py)，共 102 项，工作树与 iso4-final 隔离树摘要均为 `ca2ae33500ce6470e74ae4bbe4beb6bace0c8454f161c5cdb5b617dcccfc8074`。公开头及 KernelCases、Novel 和受信框架输入沿用 [R3 记录](kernel-r3.md)。

| 本批直接安装库与专项输入 | SHA-256 |
| --- | --- |
| Debug novaclr.lib | `8e0924d835c842170d588d3e0cb33da45a092361e8738bf8cfb3ec83c45f90e2` |
| Release novaclr.lib | `f10708ecd13eace31aa6e0f95ae7922b94721a8d3e1ca1db994f396eb6ccc37c` |
| DispatchCases.dll | `e7b81e000a6b052d34c1e68ed16a8eea1cbefe3c11315072928e18e6b7e087b1` |
| CrossFrame.dll | `8ab719db5c960f6986e5e50a845896b3717e3069bccf651c5c6e689e61ed6939` |
| InitializerCases.dll | `5d6a723c2ea830a1454a64e35147f533b5fec6d3a4dcd56ba06ee06437264a1c` |

**先复现继承错误。** 两配置初轮的 extra-*-initial/closures/dispatch.log 在 Token 06000006 报 `Default dispatch requires a verified instance hierarchy`。[Inherited](../../tests/kernel/types/DispatchCases.cs) 新声明 IInherited，所需 Read(int) 已由本映像中的 Base 公开实现。缺少框架授权时原路径过早拒绝。[分派修正](../../src/types/dispatch_map.cpp)允许沿本地 TypeDef 基类查找具体实现，仍要求默认接口候选具备已验证层次。修正前后四份 DispatchCases.dll 摘要相同。重编后 extra-*-local 两配置均为 `Dispatch binding OK`、`Dispatch plan OK`。历史首次失败来自当时日志，单用已修正的库只能复验后者。

## 2. 复验命令与证据层级

使用 [R3 第 2 节](kernel-r3.md)的 Windows x64 开发环境和完整命令，换用本批源树和空目录。保留 `$work`、`$cases` 和两个安装前缀。该组命令已运行 `framework/run.ps1 -Stage R4`，其余专项从同一仓库根追加。

```powershell
$source = (Get-Location).Path
foreach ($c in 'Debug','Release') {
    $p = "$work/install-$c"
    ./tests/kernel/novel/run.ps1 -Prefix $p -Configuration $c -Dotnet dotnet -Case R4 -OutDir "$work/search-$c"
    ./tests/kernel/types/verify_closure.ps1 -Prefix $p -SourceRoot $source -Configuration $c -Cases $cases -Dotnet dotnet -OutDir "$work/closures-$c"
    ./tests/kernel/vm/verify_eh.ps1 -Prefix $p -SourceRoot $source -Configuration $c -Cases $cases -Dotnet dotnet -OutDir "$work/eh-$c"
    ./tests/kernel/vm/transfer/run.ps1 -Prefix $p -Configuration $c -Dotnet dotnet -Case ArrayCopy -OutDir "$work/transfer-$c"
}
```

- **集成者隔离复跑。** iso4-final.log 记录无外部输入 22 项，加入两份用户 DLL 和四份框架输入后 Debug、Release 各 49 项，移位安装外部消费者均通过。两库各 48 个生产对象，C 入口只有 ncr_query，错误配置和依赖负例命中并恢复。该证据未达到无先验上下文的独立接手。
- **外部 C11。** accept-final 两配置下 framework、novel-R4 和额外 transfer 的 commands.jsonl、stdout、stderr 记录实际输入与进程结果。微软进程只提供参照。两种装载次序的 Unwind 均为 13、51。[另一程序集](../../tests/kernel/novel/Novel.cs)的 Alternate 在一个 Via 内依次用 Raise、Lower、Raise，输入 6、−3 得 2333、1334。Search 输入 3、最大正数、−2 得 17、123、12。另以 37、−5 输入 CopyReference 得 44、2，CopyData 得 51、9。
- **内部驱动。** [分派](../../tests/kernel/types/verify_closure.ps1)和[异常](../../tests/kernel/vm/verify_eh.ps1)使用同修订的私有头。closures/inputs.csv、eh/inputs.csv 与各配置外部驱动使用相同库摘要。核对 dispatch-input/microsoft.log、dispatch_plan.log、eh/comparison.csv 与 eh/native 下各日志。专项计数不属于公开表。

## 3. 接收者与失败时机

[计划测试](../../tests/kernel/types/dispatch_plan_test.cpp)按调用者、IL、声明和接收者核对目标并检查方法实际进入。Pair(7) 中 Last 通过 ILeft 进入 Derived.Read，Base 进入 Base.Read，合计 18。Hidden 引入的新槽不能替换基槽。没有列入计划的 Hidden 作为接收者在本调用点报 Unsupported，保留调用者映像、Token、IL。Explicit(7) 经 IRight 进入 Base 的显式实现，得 9。Constrained(7) 借用 Counter，原值变为 7。Separate(7) 只修改箱内副本，得 8。Null(7) 先求值使参数变为 8，再捕获空引用异常，不进入实际实现。

[替换接口程序集](../../tests/kernel/types/dispatch_inputs.ps1)前，Forward、Reverse、Removed 输入 7 分别得 9、9、8。替换后微软在写入标记后分别抛出两次 AmbiguousImplementationException 和一次 EntryPointNotFoundException。NovaCLR 在准备时分别以默认实现歧义或缺失、重新抽象为由拒绝，错误落在用户调用点。此处只证明没有误选目标，异常种类、时机和前序写入尚未等价。

## 4. 搜索、清理与恢复

[真实跨帧输入](../../tests/kernel/vm/CrossFrame.cs)中 Below 写 1，外层 Inspect 在回收前读到 1 并追加 2，下层 finally 追加 3，匹配和后备处理器分别追加 4、5。筛选中自身溢出时仍走原异常的后备处理器。两配置的[执行断言](../../tests/kernel/vm/exception_driver_test.cpp)与观测如下。

| 输入 | 结果 | 筛选 / 清理 / 处理器 | 显式 / 压力回收 |
| --- | ---: | --- | --- |
| Unwind(1) | 13 | 0 / 1 / 0 | 0 / 10 |
| Unwind(Int32.MaxValue) | 51 | 1 / 1 / 1 | 0 / 14 |
| CrossFrame.Search(1) | 1234 | 1 / 1 / 1 | 1 / 20 |
| CrossFrame.Search(0) | 1235 | 1 / 1 / 1 | 1 / 20 |
| CrossFrame.Search(Int32.MaxValue) | 1235 | 1 / 1 / 1 | 1 / 19 |

Unhandled(Int32.MaxValue) 在内部调用中报告 ManagedException，位置为映像 1 的 Below 中原 add.ovf。一次清理、零处理器，域可复用。LastTrace 为 13，再调用 Unhandled(41) 返回 42。[异常状态机](../../tests/kernel/vm/exception_test.cpp)另核筛选、清理、退帧、捕获顺序、替代异常和嵌套筛选。构造帧中只由异常驱动持根，嵌套抛出前、清理中、退帧后标记数依次为 1、2、1，重抛仍指向原对象。

## 5. 初始化失败与验证拒绝

[用户初始化器](../../tests/kernel/vm/InitializerCases.cs)自增一次、写入 7、递归读取本类型，再因溢出执行 finally，将顺序改为 2。[驱动](../../tests/kernel/vm/initializer_driver_test.cpp)每次调用后销毁计划和程序。首读与回收后再读均为 172，分别清理 1、0 次。原版 TypeName、InnerException、HResult 读取方法实际进入。无活动帧时包装、内部 OverflowException 和名称共 3 个对象。直接再读定位 .cctor 的 IL_0029，经 Escape 访问定位调用方 IL_0001，均未重启。外层 Enclosing 失败后保留相同内层包装，共 5 个对象，连续两次为 1172。

[异常区验证](../../tests/kernel/il/eh_verify_test.cpp)拒绝跨边跳入保护区中部、跳入处理器、从清理区非法跳出和错误的 endfilter 栈类型。eh/comparison.csv 的 22 项匹配包含异常 7、初始化 5、字面量和异常属性 10。ResourceFallback 的两行、FillRange 的三行标为 UnsupportedAtPreparation。每个入口只记录一次准备拒绝，首错均为映像 2、Token 06003e36、Enter 的 IL_0001，`Incompatible indirect integer storage`。这些行不计入结果匹配或 R5 验收。

## 6. TEST-070 补验与边界

首次集成记录未直接统计 Touch，也未核对虚分派驱逐后的轨迹。专项测试作者以第 2 节同参数追加双配置复跑，核对 inputs.csv 的库摘要。用含 exception_public.c 和分派驱逐断言的测试源复验。两配置的 dispatch_plan.log 摘要均为 `00ccbfcca98183c36b8eb71eb469b1663631b8facb7e8e62aad00453067bc68f`，boundaries.log 均为 `cf9010b86f645866a987933d38e465e019b181bbf58f3791acd57de290cdd9b8`。后者有 13 行独立断言，不计入 22 行微软对照。

- **第 1 项。** 销毁临时计划和执行码后重建，两轮 Pair 的 06000028 IL_0002 由声明 06000001 依次进入 0600000B、06000008。Explicit 的 0600002C IL_0006 由 06000002 进入 06000009。Constrained 的 0600002E IL_0002 由 06000001 进入 0600001A。输入 7 分别得 18、9、7。另一路经 ncr_query，保留原句柄，每轮以 7 首次调用，再以 −2 命中同一份缓存，后三个结果依次为 0、0、−2，再通过内部观测接口驱逐。累计发布与命中均从 3 增至 6，每轮驱逐后条目和保留字节均为 0，结果一致。上述目标 Token 来自私有轨迹。
- **第 2 项。** 两路 Unwind 各进入 Touch 一次。溢出时按 Touch、筛选、catch、外层 finally 执行。跨帧三路均按 Below、筛选、Inspect、下层 finally、上层处理器执行。仅使用安装头的 C17 消费单元 exception_public.c链接到专项驱动。未处理异常的公开调用返回 12，执行阶段 9，Below 为 06000001 IL_0008，16 步，效果 3，输出保持 0x61626364。快照仍允许继续，LastTrace 返回 13，原方法句柄重用得 42。
- **第 3 项。** 第 5 节的 172、1172 和嵌套对象图分别验证重编前后的递归读取、失败身份与回收。
- **第 4 项。** 把 Unwind 的 leave.s 改成非法跳出、把 catch 入口对象写入整数槽、从入口跳入保护区中部，分别在 IL_000D、IL_0029、IL_0000 报状态 5、准备阶段 8，0 步、0 效果，输出哨兵未变，随后 Clamp(4) 仍为 4。另在 Unwind 的 IL_0007 和 Touch 的 IL_000E 分别耗尽预算或注入计费前内部错误。各自仅执行前 3、10 步，域故障，筛选、处理器与清理次数均为 0。

上述结论限定在所列解释路径。混调、并发、全部资源依赖、任意开放分派及完整接口兼容性另验。

## 7. 合入复跑、归档与其他目标

补入驱逐、受保护区域中止和纯 C 异常消费者后，重复第 2 节在两配置均通过。三项计划第一轮发布 3、命中 3、驱逐 3，存量及字节均归零。第二轮累计发布 6、命中 6，又驱逐 3。公开未处理异常为状态 12、执行阶段 9、Token 06000001、IL_0008、16 步、效果 3，结果仍为十六进制 61626364。三份破坏异常区的用例均在准备阶段 8 返回 5，零步、零效果，保留同一哨兵。另见 [R3 第 4 节的跨补丁控制](kernel-r3.md)。

本地 `NovaCLR-R4-win-x64-msvc.zip` 为未发布的开发包。共 258 个文件，241 个在 sources 下。SHA-256 为 `701430b0eab1bcdda79407c22a4155d0183124da0c3c4d4d76788c5304db044d`，源清单 R4-SHA256SUMS.txt 的 SHA-256 为 `806beeb1905fc6f5ae322f26c0c36c3a4ea3bd1e3b1bf1afc79a613aee21186d`。包内清单只能核对一致性，外部摘要需独立保存。没有附带微软实现程序集。用同批安装目录打包并解开，9 项包装测试通过，涵盖缺件、混合安装、篡改、重打包及禁止覆盖。验证现有实物时只运行以下读取和提取步骤，输出目录须为新目录。

```powershell
$zip = 'out/NovaCLR-R4-win-x64-msvc.zip'
$pin = '701430b0eab1bcdda79407c22a4155d0183124da0c3c4d4d76788c5304db044d'
python -B tests/kernel/release/pack.py --stage R4 --verify $zip --sha256 $pin --extract "$work/archive"
if ($LASTEXITCODE) { throw 'R4 archive rejected' }
python -B tests/kernel/release/test_pack.py --stage R4 --zip $zip --sha256 $pin
if ($LASTEXITCODE) { throw 'R4 package controls failed' }
```

**Wasm32 常规构建。** 沿用 [R3 第 5 节](kernel-r3.md)的两条复验命令。Emscripten 3.1.56、Release，48 个生产与 8 个组件源逐件核对，runtime.wasm SHA-256 为 `735b356b7bacba160f69849575dcef227eefbdd4f8630b68d988989ca4737a18`。Node、Chrome 和 Edge 都通过标量与静态字段检查、增长内存后的视图失效、别名与唯一根试验。Windows x64 的三个实现文件均在 Load 被拒绝，零步、无效果，随后 Clamp(19) 为 10。另在 Node 上拒绝同补丁微软源码本地构建的三件开发输入。

**独立研发观察。** 使用另一组只允许指定 VMR 10.0.14-dev 字节的本地实验构建，在以上三宿主分别运行未插桩、跟踪及逐站压力收集版本。Unwind(1)、Unwind(Int32.MaxValue)、Unwind(1) 分别为 13、51、13。跟踪为 23、34、23 步，筛选和处理均为 0、1、0，清理各一次。压力模式另收集 10、14、10 次，退出时存活为零。实验二进制与源码增量未随 Windows SDK 交付，不能用该包复现此项。生产包来源要求见 [ADR-0008](../adr/0008-bcl-il.md)，这些结果不计入浏览器正式 BCL 或产品验收。

**归档隔离重建。** 另一位参与后续线程测试的开发者仅取上述 ZIP 与外部工具链。解包后验证 257 个文件摘要和 241 个来源摘要，按包内说明构建两个 C11 客户端并从 sources 重建。默认配置 22 项，带固定输入 Debug 和 Release 各 49 项，11 条预期拒绝及恢复均通过。两配置共复跑 16 轮额外脚本。21 个 CMake 和 Ninja 文件未引入原工作树，22 份额外驱动的项目依赖均在隔离目录。此轮为同机隔离复验，未产生第三方批准。
