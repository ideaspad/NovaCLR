# TASK-004 · 从受检方法到独立 C 宿主的标量结果

P1 · 宿主、IR、解释器和测试维护者 · [任务状态](TASKS.md) · [REQ-004](../product/PRD.md) · [ADR-0005](../adr/0005-execution.md) · [BR-004](../domain/business-rules.md) · [DESIGN-004](../design/004-interpreter.md) · [TEST-004](../development/acceptance.md)

## 目标与边界

[M1](../product/features/m1.md) 的 C01 要求 Windows x64 的独立 C11 宿主释放 DLL 输入后，仍能通过 `novaclr_invoke_i32` 执行 `Probe.Clamp`。P1 的 C02 增加同模块静态调用、实参传递和实际绑定检查。两项分别记录。编译示例和独立读取元数据可使用 .NET 10 SDK，执行阶段由 NovaCLR 自行完成。这里不执行整个 Main，也不要求对象分配、泛型、异常区域、AOT 或在线替换。

## 前置与现场

从仓库根检查 `git status --short --branch`、[交接](HANDOFF.md)和[开发环境](../development/DEVELOPMENT.md)。遵循[根目录](../../AGENTS.md)、[内核](../../src/AGENTS.md)、[宿主](../../src/host/AGENTS.md)、[解释器](../../src/interp/AGENTS.md)和[测试](../../tests/AGENTS.md)指令。使用 PowerShell 7、Python 3.11、.NET 10 SDK、CMake、Ninja 和 MSVC x64 开发环境。

```powershell
python scripts/check_docs.py --probe
if ($LASTEXITCODE -ne 0) { throw 'Probe reference failed' }
```

[TASK-001](TASKS.md) 的微软参考输出应为 0、4、10、10、0、7。记录 SDK 和 DLL 摘要。再按下文运行 `loader_consumer`、`identity_test` 和 `invalid_image_test`，复查 [TASK-003](003-loader.md) 的所有权、重载、方法体范围及损坏映像拒绝。缺 SDK 时不能重制 DLL。缺加载器时先修复前置，合成 IL 测试不能代替真实输入。

## 文件与契约

| 负责人和入口 | 输入、约束与输出 |
| --- | --- |
| 宿主 · [公开头](../contracts/novaclr.h)、[调用入口](../../src/host/invoke.cpp) | 沿用 [ABI v1](../contracts/ABI.md)。所有者线程在 Ready 状态传入同代方法句柄、借用的 i32 区、个数和可写结果。只有零参数可传空参数区。检查签名，持有执行权直至退出，仅在成功时写一次结果。 |
| IR · [数据结构](../../src/ir/program.h)、[编译器](../../src/ir/program.cpp) | 从映像读取声明与方法体，解码指令边界，按下一条指令计算相对分支，传播块入口栈，检查可达调用图。寄存器存放参数、局部量和求值槽。每条指令保存原始方法内 IL 字节偏移，Call 另存原始 Token 与目标函数索引。 |
| 解释器 · [选项与结果](../../src/interp/execute.h)、[执行循环](../../src/interp/execute.cpp) | 只消费受检程序。嵌套帧共享指令预算，首错保留方法、偏移、已执行步数和原因。内部观察器借用调用期间的数据，不能从公开头取得 VM 指针。 |
| 生命周期 · [上下文](../../src/host/context.cpp)、[调用缓存](../../src/host/invoke.h) | 首次调用完成验证后按方法句柄缓存程序。程序借用只读元数据。销毁先清缓存再撤销底层映像，重建后拒绝旧句柄。 |

## 实施顺序

1. 先用[纯 C 程序](../../tests/scalar/scalar_consumer.c)检查七个符号。若链接的是 TASK-003 六符号库，预期只缺 `novaclr_invoke_i32`。有效调用以外先断言错误参数返回 2，保留结果哨兵。
2. 用 [program_test](../../tests/ir/program_test.cpp) 固定合法块边界、合流和非法目标的首错。先以 `Optimization::None` 生成寄存器 IR，按[设计中的 C01 分支表](../design/004-interpreter.md)核对有符号比较和返回。禁止按方法名或固定字节返回答案。
3. 接通执行权、调用缓存、预算、诊断与失败恢复，再扩展到 C02。用 [invoke_test](../../tests/host/invoke_test.cpp) 在真实帧内测试重入。按[方法契约](../contracts/method-routing.md)核对原始调用边与实际被调者，再分别开启两项优化。
4. 通过 C01 后单列 BM-101。P1 补 BM-102 和 BM-103。功能断言失败时先停下采集，保留首差异。

## 验收与失败

| 编号与输入 | 必须观察到的结果 |
| --- | --- |
| C01 · `scalar_consumer`、`scalar_before`、`scalar_after`、`scalar_renamed` | 原版及两个重载顺序精确解析二参 Clamp，改名版用 Rebound。输入 (−1,10)、(4,10)、(11,10) 得 0、4、10。另测 7×7 边界和种子 `0x4e434c52` 的 256 对数，与按 [Probe 源码](../examples/Probe/Program.cs)独立写出的 C 函数逐项比较。两数为负时先返回 0。 |
| C02 · 同组 DLL | `ViaExtension(12)` 得 10。原版预期沿 `Probe.ViaExtension → Limits.get_Capped → Probe.Clamp` 调用，改名版末端指向 Rebound。另用[映像副本](../../tests/scalar/scalar_rejection_test.cpp)修改下界为 3、上界为 7 并翻转分支，输入 2、4、8 应分别得 3、4、7。数值、帧深度与绑定证据分开核对。 |
| 重入 · `invoke_test` | 在 `on_enter` 中再次 invoke 和 destroy 均返回 8，内层哨兵 456 不变。至少进入三帧，外层正常返回 10。将预算调为 1 返回 7，恢复默认后调用仍得 10，复用同一受检程序，关闭后缓存消失。 |
| 拒绝 · `scalar_rejection_test`、`program_test` | 分支进操作数或越过末尾返回 3，定位 IL_0001。栈高度合流不一致返回 3，定位 IL_0004。合法但未支持的 ldnull 返回 5。错误线程返回 8。错误个数、种类、过期句柄返回 2。可写结果保留原值，失败诊断含可确定的模块、方法、原始偏移和原因。重复同一坏体首错一致，原 Clamp 仍可用。 |
| 预算与优化 · [execute_test](../../tests/interp/execute_test.cpp) | 默认预算 1,000,000 步，深度上限 64，入口算一层。原始指令执行前扣预算，消除操作留下的 Nop 仍计步。对 None、CopyPropagation、RedundantConstants 三种模式分别执行三层合成调用。预算 0–15 返回 7 并核对停止方法和偏移，16 步可得 10。除零和有符号除法溢出返回 6，保留叶方法 IL_0006。死循环和递归达到上限后退出。 |
| 绑定 · [binding_test](../../tests/metadata/binding_test.cpp) | 从 [Rules 源码](../examples/DheStudy/Variant/Rules.cs)构建 BASE、MOVE、MULTIPLY、REBIND。三种 IR 模式各测 −500 至 500，逐边核对 Tick 的 IL_0001、Damage 的 IL_0003、模块、原始 Token 与实际目标。MOVE 重排后 Damage 仍调 Armor。REBIND 的 Damage 原始 IL 与 BASE 相同，实际改调 Other。Tick(10) 依次得 18、18、28、28，Tick(0) 依次得 −2、−2、−2、8。 |
| 绑定失败 · 同组 Rules.dll | 把 Damage 的被调 MethodDef 行号清零，编译应返回错误 3，定位 Damage 的 IL_0003。合法版本把共享预算从 0 调至 13，每次都应在对应原始指令前返回 7，14 步才正常完成。深度上限降至 2 时应在第 6 步后停在 Damage 的调用点。 |

按[错误码](../contracts/error-codes.md)判定每次调用。发现错误绑定、输出被提前修改、失去首错、预算绕过或执行后未释放执行权时停止交付。已发生的外部副作用不能靠重跑撤销。

## 复验命令

下列是验收步骤，实测状态查[验证记录](verification.md)。在仓库根的 x64 Developer PowerShell 分离构建目录，保留 CTest 日志。CTest 自动运行 `make_fixtures` 和 `make_bindings`，输入在构建目录的 `fixtures` 与 `bindings` 下。

```powershell
$build = Join-Path $env:TEMP ("novaclr-p1-" + [guid]::NewGuid().ToString('N'))
cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
cmake --build $build --parallel 5
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
ctest --test-dir $build --no-tests=error --output-on-failure -R '^(loader_consumer|identity_test|invalid_image_test|program_test|execute_test|invoke_test|scalar_.*|binding_test)$'
if ($LASTEXITCODE -ne 0) { throw 'Scalar acceptance failed' }
python -B tests/host/verify_install.py --toolchain msvc
if ($LASTEXITCODE -ne 0) { throw 'External consumers failed' }
python scripts/check_docs.py --all --toolchain msvc
if ($LASTEXITCODE -ne 0) { throw 'Contract checks failed' }
```

要求各命令退出 0。查看 `$build/Testing/Temporary/LastTest.log`，核对测试清单，不能仅凭筛选后有一个测试通过判定全部通过。[安装复验](../../tests/host/verify_install.py)另建 Debug、Release，运行全量 CTest 和目录外三个 C11 消费者。原版标量程序预期输出 `TASK-004 NovaCLR Clamp C01=0,4,10 C02=10 edges=49 seed=0x4e434c52 pairs=256 OK`。

基准另用 Windows x64 MSVC Release 环境，安装 Python 的 jsonschema。按[负载](../development/benchmark-cases.md)和[操作手册](../development/benchmark-suite.md)以稳定匿名主机标签保存新文件。采集前确认[原生入口](../../benchmarks/native/run.py)、[原生 Schema](../contracts/native-benchmark.schema.json)、[IR 测量程序](../../tests/benchmark_native/ir_metrics.cpp)和[拒绝脚本](../../tests/benchmark_native/rejections.py)齐全。

```powershell
$report = Join-Path $env:TEMP ("novaclr-native-" + [guid]::NewGuid().ToString('N') + ".json")
python -B benchmarks/native/run.py collect --host lab01 --out $report
if ($LASTEXITCODE -ne 0) { throw 'Collection failed' }
python -B benchmarks/native/run.py verify $report
if ($LASTEXITCODE -ne 0) { throw 'Replay failed' }
python -B tests/benchmark_native/rejections.py $report
if ($LASTEXITCODE -ne 0) { throw 'Rejection checks failed' }
```

- BM-101 每组 7 轮，每轮预检后再计时 65,536 次。分别报告空壳、同签名 C 函数和已解析解释入口的 ns/调用。逐项结果与校验和均须正确。
- BM-102 同 DLL 启动 10 个新进程。核对两次调用为 4、10，按毫秒列出创建、加载、解析、首次和再次调用，另列峰值工作集。磁盘缓存未受控。
- BM-103 生成的 Work 语料含各 128 个短方法与分支密集方法。7 轮中逐方法核对返回值、原始 IL 偏移、块数及缓存命中。分列首次与重复解析、验证和 IR 转换合计、首次与重复调用的微秒/方法，并列 IR 字节。

三项须通过原始数据回放与拒绝测试。[微软参考格式](../contracts/benchmark.md)仅用于旧套件。这里的诊断不能支持跨后端排名或实际游戏帧率结论。

## 交付与撤回

保留修订及未提交差异、工具版本、输入哈希、两种配置的日志、失败复现、原生 JSON 与回放结果。分别标注作者自检、隔离复跑、独立接手及未测平台。按[交接模板](../templates/handoff-template.md)同步任务、验收与交接。下游先复跑 C01、C02 和非法合流，再以已核对的只读方法、签名、偏移与调用边接入 TASK-005 或 TASK-008。出现回退先隔离构建与安装产物，销毁上下文使缓存失效。仅优化错误时切回 None 并重测，基础语义错误时撤回配套实现和安装包，保留失败证据与其他人的改动。
