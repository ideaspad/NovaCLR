# TASK-009 · 协作线程与全量回收联验

P5，由 VM 调度与 GC 维护者联验。[状态](TASKS.md) · [REQ-009](../product/PRD.md) · [ADR-0006](../adr/0006-gc.md) · [BR-009](../domain/business-rules.md) · [DESIGN-009](../design/009-threads.md) · [TEST-009](../development/acceptance.md)

## 目标与边界

在内部 C++17 组件中让工作线程发布根、让出执行权、协作暂停并排空。对象仅由等待线程保活时仍能完成一次真实全量回收。公开 C ABI 和首版宿主只允许所有者调用的约束保持不变。本轮不开放托管并行执行或修改方法路由。

## 前置与现场

仓库根先运行 `python scripts/check_docs.py`。起点 3b234c8 加工作区未提交修改，作者自检退出 0，报告 Docs OK。核对[内核约束](../../src/AGENTS.md)和[测试约束](../../tests/AGENTS.md)。起点尚无线程组件，首个测试单独编译退出 1，C1083 缺 threading/coordinator.h。复验需包含下列新文件及 TASK-006 的 [heap.h](../../src/gc/heap.h) 与 [heap.cpp](../../src/gc/heap.cpp)。仅检出起点无法联验。

## 文件与契约

新增 [coordinator.h](../../src/threading/coordinator.h) 和 [coordinator.cpp](../../src/threading/coordinator.cpp)，内部接口不映射公开状态码。

- 建立者负责收集与关闭。线程局部身份与附着代次均单调分配，耗尽抛出 overflow_error。attach 成功才发布票据。每线程每组仅一张有效票据，同线程在 Idle 才能 detach。
- enter 获得一次调用的权限。调度器允许多读或独占写，has_access 供调用点检查。现有堆要求**任何堆访问均使用独占权**，共享读只验证调度权限。调度器不能拦截绕过它的直接堆调用。
- yield 复制当前调用所有活跃帧的强根并释放权限。resume 成功按原模式恢复，冲突时保持等待和原根。leave 表示全部帧已退出，恢复 Idle。手工 attach 的调用方负责异常展开与分离。
- 线程最外层也可用 ScopedAttachment，在任何调用帧之前构造并检查 status，由它负责分离。调用未退出就返回或 C++ 异常跨过作用域时，先展开内层帧，再记录退出、解除根并启动排空。last_abnormal_exit 提供累计次数、最近的票据、退出状态、已发布根数量和异常展开标志，不保留对象。未使用作用域或 OS 强制终止而跳过析构时无法自动分离，须停止交付，禁止复用身份清理。
- collect 在非执行态发起，等待每个运行线程经 safepoint 发布根并暂停、让出或退出。统一互斥锁保护线程表和暂停，暂停禁止新执行，唤醒完成前保留暂停者权限。宿主等待和同步回调均在锁外。回调仅借用本次根快照。回调失败、抛出或快照分配异常均解除暂停，异常原样上传。不得依赖暂停恢复回滚已发生的堆修改。
- close 有附着者时返回 Conflict 并进入排空，此后拒绝 attach 和新 enter，原调用仍可 resume。所有线程分离后由所有者再次 close。调用方负责 join，确认没有并发调用再析构。

## 实施顺序

先在 [coordinator_test.cpp](../../tests/threading/coordinator_test.cpp) 建立未附着访问被拒、失败输出保持的断言，再实现附着、权限与关闭。通过 promise 控制暂停与写冲突。最后由 TASK-006 的真实堆验证唯一根和释放。

## 验收与失败

| 输入和操作 | 预期 |
| --- | --- |
| 未附着、借用别人的票据、重复分离、过期票据 | 无权限或 Invalid，重复附着不改写输出 37 |
| 已有写者再申请读或写，已有读者再申请读或写 | 前两项 Conflict，后两项依次 Ok 和 Conflict，释放后可重试 |
| 工作线程持唯一根让出，清空原临时槽，所有者启动全量回收并请求关闭 | 无根对照被清除，存活数 1。等待时无访问权，关闭冲突，新附着返回 Closing 且保留 43。恢复后读回 719，退出分离后再收集存活数 0，关闭成功 |
| 运行线程尚未到达安全点，随后允许轮询 | 首次零等待返回 Timeout，收集器调用次数为零。再次收集可见等待与暂停两处合计 3 个根，暂停中恢复被拒 |
| 收集回调返回 false 或抛出测试异常 | 前者 CollectionFailed，后者传出原异常，等待根不丢失，可恢复并正常关闭 |
| 作用域提前返回，或等待时宿主异常展开 | 前者记录 Running、未展开、0 个已发布根，后者记录 Waiting、展开、1 个已发布根。完成分离后均可关闭 |
| 已执行 MULTIPLY 后尝试发布 BASE，等待线程在 GC 回调期间尝试恢复 | 原路由拒绝重新发布，未排空前句柄有效，恢复被拒后等待根仍保活。关闭后旧句柄失效 |

任何悬挂、提前销毁或误回收均停止交付。保留首个失败行、同步步骤、线程状态及超时信息。

## 复验命令

在仓库根的 x64 Developer PowerShell 运行。独立编译只需要下列三个翻译单元。

```powershell
$root = (Get-Location).Path
$work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("novaclr009-" + [guid]::NewGuid()))
$sources = @("$root/src/threading/coordinator.cpp", "$root/src/gc/heap.cpp", "$root/tests/threading/coordinator_test.cpp")
Push-Location $work
try {
    cl /std:c++17 /EHsc /W4 /WX /Od /MDd "/I$root/src" $sources /Fe:thread_debug.exe
    if ($LASTEXITCODE) { throw "debug compile" }
    .\thread_debug.exe
    if ($LASTEXITCODE) { throw "debug test" }
    cl /std:c++17 /EHsc /W4 /WX /O2 /DNDEBUG "/I$root/src" $sources /Fe:thread_release.exe
    if ($LASTEXITCODE) { throw "release compile" }
    .\thread_release.exe
    if ($LASTEXITCODE) { throw "release test" }
} finally {
    Pop-Location
}
```

2026-12-18 作者自检，Windows x64、MSVC 19.44.35229，初版两种编译配置均输出 `TEST-009 OK` 并退出 0。另以 Python subprocess 连续启动优化程序 100 次，单进程限时 20 秒，全部返回 0。原生案例检查在发行构建中保留。

加入退出诊断时，并行增量构建首次在第 48 行 `group.attach(owner) == Status::Ok` 失败。调用方对象生成于 06:16:48，早于协调器类布局修改 06:18:13，实现对象生成于 06:18:24。该混合构建不能用于验收。按上面优化配置重编所有三个翻译单元后保留原断言通过，追加 10 次进程复跑均通过。修改内部对象布局时一并重编所有按值持有它的调用方，旧静态库和新头文件不可混用。旧目录运行 `ninja -C $tree -t deps CMakeFiles/coordinator_test.dir/tests/threading/coordinator_test.cpp.obj` 记录了 0 个依赖，无法可靠感知头文件修改。在中文 MSVC 上使用[根构建](../../CMakeLists.txt)的依赖前缀修正后，从新目录配置和构建，确认依赖中包含 coordinator.h。

### 与真实启动路由联验

在 x64 Developer PowerShell 中准备 .NET 10 SDK、Python 3.11 或以上、CMake、Ninja。[DHE 测试目录](../../tests/dhe/CMakeLists.txt)引入[线程联验目标](../../tests/threading/dhe.cmake)，共用 BASE 生成的 AOT 入口和测试 DLL。仅在启用 DHE 试验时注册。以下命令限定三个目标及其依赖。

```powershell
$tree = Join-Path $env:TEMP ("novaclr009-dhe-" + [guid]::NewGuid())
cmake -S . -B $tree -G Ninja -DCMAKE_BUILD_TYPE=Debug -DNOVACLR_DHE_TESTS=ON
cmake --build $tree --target novaclr_thread_dhe_test coordinator_test novaclr_dhe_test -j 3
ctest --test-dir $tree -R 'dhe|coordinator' --output-on-failure -V
```

作者在已有 DHE Ninja Debug 目录重新配置并按目标构建，coordinator_test、dhe_routing 和 thread_dhe 共 3/3 通过，退出 0。[联验用例](../../tests/threading/dhe_test.cpp)使用[真实 Session](../../src/vm/routing/session.cpp)和[分析器](../../tools/dhe/analyze.cpp)。MULTIPLY 的 Tick(10) 为 28，进入顺序为 Tick 编译入口、Damage 解释入口、Armor 编译入口。随后所有者重新发布基线报 `publication closed`，其他线程报 `wrong owner`。再次执行原句柄仍为 28。工作线程将该值存入仅由自己保活的堆对象，GC 回调中协调恢复请求并核对 Conflict。排空时允许原调用恢复并读回 28，再次等待中抛出宿主异常。退出诊断保留一个根的数量，下一次回收存活数归零。测试宿主只在协调器关闭成功后关闭 Session，旧句柄此时报告 `stale handle`。

### BM-502 原生组件诊断

[负载](../../tests/threading/benchmark.cpp)只测 C++ 协调器与全量堆，不经过 DLL、C ABI 或微软参考执行器。依据[对标规程](../development/benchmarks.md)，独立运行 7 个进程，每轮按 37 加轮号的种子交错 4 类负载和 1、2、4 个工作线程。每组总量在线程间均分，每次授权处理 64 项。所有工作线程在半程让出并等宿主恢复。收集时逐个核对每个线程独有的根及内容，分离后回收至 0 个存活对象。不启用 LTO、增量或跟踪。

| 分组 | 一项操作 | 默认每组操作数 | 独立校验 |
| --- | --- | --- | --- |
| private | 将低八位索引异或 37 后加到私有计数 | 33,554,432 | 每 256 项是 0 到 255 的排列，总和 4,278,190,080 |
| read | 在共享只读表查同一值，计入私有和 | 33,554,432 | 同上 |
| write | 独占写权限下更新共享计数 | 33,554,432 | 同上 |
| allocate | 独占分配 4 字节有效载荷 | 524,288 | 返回非空的次数等于总量 |

墙钟用 steady_clock 从全部工作线程附着后开始，到全部 join 结束。包含发令、授权、让出、等待、全量回收、强根读回与分离。初始分配、建线程、最终销毁验证和输出在计时外。acquire_ns 为所有线程申请权限到成功的累计时长，含检查、失败重试及主动让出 CPU，可大于墙钟。stopped_ns 只覆盖所有工作线程已停后到发出恢复信号前的收集与核对，排除集合和唤醒，不能推断精确 GC 暂停分位数。cpu_ns 为 Windows GetProcessTimes 内核和用户时间增量，底层计数粒度约 15.625 ms。每组一轮只有一次全停事件。

在上述 x64 开发环境保留 `$root`、`$sources` 和 `$work` 后运行。原始 CSV 按独立路径新建。复现短组时给可执行程序和回放脚本各追加 `--short`，不得混合两档工作量。

```powershell
Push-Location $work
try {
    $benchSources = @($sources[0], $sources[1], "$root/tests/threading/benchmark.cpp")
    cl /std:c++17 /EHsc /W4 /WX /O2 /DNDEBUG "/I$root/src" $benchSources /Fe:novaclr_thread_bench.exe
    if ($LASTEXITCODE) { throw "benchmark compile" }
    $csv = Join-Path $work ("BM502-" + [guid]::NewGuid() + ".csv")
    "round,case,workers,ops,checksum,wall_ns,acquire_ns,stopped_ns,cpu_ns" | Set-Content -Encoding ascii $csv
    foreach ($round in 1..7) {
        .\novaclr_thread_bench.exe $round | Add-Content -Encoding ascii $csv
        if ($LASTEXITCODE) { throw "benchmark round $round" }
    }
    python -B "$root/tests/threading/report.py" $csv
    if ($LASTEXITCODE) { throw "replay" }
} finally {
    Pop-Location
}
```

### BM-502 复验结果

2026-12-18 作者自检，Windows 10.0.19045 x64、i9-13900K、32 逻辑处理器、MSVC 19.44.35229，工作区存在其他构建，未控制温度、供电与频率。两档各 84 批全部正常退出，计数、唯一根、最终回收及排空断言通过。未执行托管 DLL 或跨后端比较。

- [首轮原始数据](../../tests/threading/bm502-short.csv)每组 65,536 次，63 批不足 1 ms，68 批 CPU 增量为零，无法据此评估 CPU。程序 SHA-256 为 `27C380B9CA604C818FDCDAA9705174A3B9F3D529A4894EABAD8E1E1AADE8DBCC`。
- [放大量原始数据](../../tests/threading/bm502.csv)消除了上述两类样本，程序 SHA-256 为 `F2C63634FFD9F6059DDC7E5DDE17D25D9F659E53C3B56FE48AAD533689839676`。下表仅取放大量。时间列为各 7 轮中位数，单位 ms。加速比先按轮计算同组单线程墙钟除以当前线程数的墙钟，再取中位数，相对 MAD 依据这些比值计算。

| 组别 | 线程 | 墙钟 | 累计授权 | 已全停区间 | CPU | 加速比 | 相对 MAD |
| --- | --- | --- | --- | --- | --- | --- | --- |
| private | 1 | 65.436 | 12.868 | 0.0052 | 62.500 | 1.000 | 0.0% |
| private | 2 | 84.035 | 46.424 | 0.0059 | 171.875 | 0.761 | 4.1% |
| private | 4 | 117.423 | 161.251 | 0.0051 | 437.500 | 0.560 | 2.5% |
| read | 1 | 71.104 | 13.418 | 0.0056 | 62.500 | 1.000 | 0.0% |
| read | 2 | 89.666 | 52.815 | 0.0057 | 156.250 | 0.837 | 10.6% |
| read | 4 | 129.355 | 174.533 | 0.0061 | 453.125 | 0.536 | 9.5% |
| write | 1 | 69.358 | 12.801 | 0.0050 | 78.125 | 1.000 | 0.0% |
| write | 2 | 120.879 | 138.982 | 0.0055 | 218.750 | 0.622 | 8.9% |
| write | 4 | 262.086 | 807.841 | 0.0049 | 984.375 | 0.287 | 5.8% |
| allocate | 1 | 208.256 | 0.257 | 44.1960 | 218.750 | 1.000 | 0.0% |
| allocate | 2 | 206.846 | 145.082 | 41.0009 | 343.750 | 0.899 | 2.8% |
| allocate | 4 | 227.205 | 451.091 | 42.4674 | 656.250 | 0.839 | 8.9% |

多线程组未观察到配对中位数加速。4 线程写入累计申请时间最高，包含冲突重试，不能直接归因于某一把锁。5 个配置的比值相对 MAD 超过 5%，需在控制后台负载后复测。保留单线程路径，不能外推为实际帧率或正式发布结论。

在仓库根运行[回放检查](../../tests/threading/report.py)。两条命令均返回 0，互换工作量参数均被拒绝。回放复核样本完整性、工作量、校验和与计时边界。根存活和退出验证依赖重新运行原生程序。

```powershell
python -B tests/threading/report.py tests/threading/bm502.csv
python -B tests/threading/report.py tests/threading/bm502-short.csv --short
```

## 交付与撤回

下游 VM 先复跑上述用例，再接入真实帧安全点、宿主权限检查和关闭顺序。线程与帧根由 C++ 测试驱动，DHE 只在所有者执行，未开放多线程托管入口。这里仅通过协调器触发全量回收，不启用堆内压力分配回收。增量组合另见 [TASK-006 的线程根用例](../../tests/gc/thread_roots_test.cpp)，每片必须在暂停内向 step_with_roots 传入根快照。保留单线程对照，按 [BM-502](../development/benchmark-cases.md) 独立复测。回退时停止新入口，排空后重启单线程配置，移除本组件测试接线。未独立验证。
