# 开发指南

[工作流程](workflow.md) · [编码与文件规范](coding-style.md) · [Git](git-workflow.md) · [测试](TESTING.md) · [安全](SECURITY.md)

首次接手读[开发入口](START_HERE.md)。现行工作从[分阶段实施单](../tasks/055-single-kernel.md)进入。先核对[宿主函数表](../contracts/ABI.md)，仅用生命周期的程序可继续请求 R0 前缀，执行标量方法和装载框架分别需要 R1 和 R3 前缀。 R6 静态包、R7 定时器和 [R8 多值方法](../contracts/host-values.md)分别按目标头协商。MSVC Debug 的 C++ 消费者使用导入的 CMake 目标，手工链接时配套 `/MDd /D_ITERATOR_DEBUG_LEVEL=0`。C11 仍用 `/MDd`。Release 保持 `/MD`。

## 环境和依赖

`python scripts/check_docs.py --contracts` 检查前八批 BCL 摘要及第九至十三批[增量表](../evidence/runtime-2431.md)。增量检查只读取仓库中的小表，核对摘要清单完整性、任务合计和各批反例。完整的 declarations.csv 只检查清单中是否有一个格式正确的摘要。重新计算该摘要需要另行重放冻结的原始分派与托管轨迹。

| 项目 | 当前用途 | 要求 |
| --- | --- | --- |
| Python | 本地文档检查与向量 | 已验证 3.11，基础模式只用标准库 |
| jsonschema、PyYAML | 数据结构与 OpenAPI 引用检查 | 版本见 [requirements.txt](requirements.txt)，仅开发使用 |
| .NET SDK | 构建微软行为参照 | 10.x，项目指定 net10.0 / C# 14。复现时记录 SDK 与实际运行时 |
| Node.js | [Wasm 入口实验](../research/dhe-experiments.md) | 实测 v26.8.1，仅独立运行该实验时使用 |
| MSVC 或 GCC、G++ | 公开声明与消费方编译检查 | C11 / C++17，MSVC 用 VS 2022 x64 Developer PowerShell，GCC 为检查器默认值 |
| CMake、CTest、Ninja | TASK-066 安装及依赖审计 | CMake ≥ 3.20。Windows x64 使用 dumpbin 或 nm 核对静态库符号 |

在项目根运行。若已经具备上述工具，不必重复安装。PowerShell 独立环境示例使用项目外的专用目录。

```powershell
python --version
dotnet --list-sdks
dotnet --list-runtimes
Get-Command cl,cmake,ninja,dumpbin
python -m venv "$env:TEMP\NovaCLR-docs-venv"
$py = "$env:TEMP\NovaCLR-docs-venv\Scripts\python.exe"
& $py -m pip install -r docs/development/requirements.txt
& $py scripts/check_docs.py --all --toolchain msvc
```

## 原生静态库构建与安装

在 x64 MSVC Developer PowerShell 运行 `python -B tests/kernel/verify_install.py --toolchain msvc`。需要 Python 3.11 以上、支持 /sourceDependencies 的 MSVC、lib、dumpbin、CMake 与 Ninja。此项不运行 dotnet。可加 `--out <仓库外尚不存在的目录>` 保留构建树、编译报告、独立安装包与错误注入样本。默认用临时目录，退出后清理。

[验证器](../../tests/kernel/verify_install.py)先检查完整工作树的默认 Release 目标，再复制显式生产源、头、构建清单及测试到独立目录。在 Debug 和 Release 中分别构建、执行、安装、搬迁并另建 C 项目消费。调用 [MSVC 依赖审计](../../tests/kernel/dependencies/audit.py)检查真实头、静态库来源、符号和最终链接。依赖反例仅修改隔离副本。混用配置、过期标识或错误线程关闭必须拒绝，恢复后重验。

需要保留制品时，在空目录单独配置。以下用 MSVC Debug，构建和安装目录均在新建的临时路径下。每步退出 0 才继续。

```powershell
$work = Join-Path $env:TEMP ("NovaCLR-" + [guid]::NewGuid().ToString("N"))
cmake -S . -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON
cmake --build "$work/build"
ctest --test-dir "$work/build" --output-on-failure --no-tests=error
cmake --install "$work/build" --prefix "$work/install"
dumpbin /linkermember:1 "$work/install/lib/novaclr.lib" | Select-String 'ncr_query'
```

MSVC 和单配置 Ninja 默认将项目头文件列为显式依赖，避免编译器在并行构建时改变输出编码而漏记头文件。使用支持 `/sourceDependencies` 的 MSVC、Python 3.11 以上版本且未指定额外编译器启动程序时，可在上面的配置命令加入 `-DNOVACLR_MSVC_SOURCE_DEPENDENCIES=ON`。转换器按每个对象的编译报告生成 Ninja 依赖文件。修改已有头文件或 `.inc` 只会重编实际依赖它们的对象。切换模式、增删或改名项目头文件、修改转换器时，所选目标按完整头清单重编。缺失或格式异常的依赖报告会使本次编译失败。默认的纯原生构建仍可不安装 Python。

核对 增量依赖时，启用上述精确模式。运行 `ninja -C "$work/build" -t deps`，确认 host 可见公开头与 runtime 门面，实际依赖符合[生产头图](../../tests/kernel/dependencies/rules.py)。中文输出环境不能用 `/showIncludes` 的空记录证明没有依赖。外部 C 工程可加 `-DNOVACLR_CONSUMER_REPORT=ON` 直接读取 consumer-deps.json。

带被测程序集的安装验证需要另提供固定输入。[R3 的第 2 节](../evidence/kernel-r3.md)给出 DLL 生成、`--cases`、`--probe`、`--framework-dir` 及外部调用的复跑命令。CMake 单独构建对应 `NOVACLR_CASES`、`NOVACLR_PROBE` 与 `NOVACLR_FRAMEWORK_DIR`。框架是微软 win-x64 10.0.14 实现目录，不能传 SDK 引用目录。新增语言或框架用例按[联合判据](kernel-validation.md)分别保留参考进程和 NovaCLR 原始输出。

## NY23 历史联合验收

以下联合验收、SDK 扩展与兼容实验只适用于原修订。单内核根构建不再提供这些选项。按历史证据复核时使用对应完整源码及工具链。

在安装 .NET 10.0.10 win-x64 运行时与同版引用包的 x64 Developer PowerShell 使用单独构建目录。以下实验开关默认关闭。只构建纯原生库时设 `-DBUILD_TESTING=OFF`，此时无需 Python 或 dotnet。

```powershell
$joint = Join-Path $env:TEMP ("NovaCLR-joint-" + [guid]::NewGuid().ToString("N"))
cmake -S . -B $joint -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_CORELIB_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_DHE_TESTS=ON -DNOVACLR_AOT_ROOTS=ON -DNOVACLR_AOT_METRICS=ON -DNOVACLR_AOT_REFS=ON
cmake --build $joint --parallel 5
ctest --test-dir $joint --parallel 3 --output-on-failure --no-tests=error
```

每条命令须退出 0。Windows 上若沿用旧构建目录，请先完成一次干净重建。MSVC/Ninja 使用实测包含前缀和显式的项目头依赖，修改头文件可能触发范围较大的重编。CoreLib 用例只接受已锁定字节；其他补丁需单独复核。解释、生成桥和路由均有实际进入次数或调用边断言。基础包调用方只需安装的 `novaclr.h`。使用开发扩展时另含 `novaclr_extensions.h`，见 [SDK 说明](../tasks/010-sdk.md)。

### 跨目标 CoreLib 与独立 SDK

下列命令在上述 x64 开发环境中从仓库根执行。指定单独的新目录。下载器只读取已固定归档及 DLL，离线复验可传入 `--offline` 与已填充的缓存目录。二进制留在仓库外。交叉编译的描述只用于准备目标代码，不能在 x64 本机执行。

```powershell
$work = Join-Path $env:TEMP ("NovaCLR-delivery-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
$wasmCore = Join-Path $work 'System.Private.CoreLib.dll'
python -B tools/corelib/wasm32/fetch.py --cache "$work/cache" --output $wasmCore
if ($LASTEXITCODE) { throw "CoreLib verification failed" }
$joint = Join-Path $work 'joint'
cmake -S . -B $joint -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_CORELIB_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_DHE_TESTS=ON -DNOVACLR_AOT_ROOTS=ON -DNOVACLR_AOT_METRICS=ON -DNOVACLR_AOT_REFS=ON -DNOVACLR_SDK_EXTENSIONS=ON "-DNOVACLR_WASM_CORELIB=$wasmCore"
if ($LASTEXITCODE) { throw "Configuration failed" }
cmake --build $joint --parallel 4
if ($LASTEXITCODE) { throw "Build failed" }
ctest --test-dir $joint --parallel 3 --output-on-failure --no-tests=error
if ($LASTEXITCODE) { throw "Native tests failed" }
```

实际 Wasm 执行须另跑 [Wasm32 验证](../tasks/008-aot.md)。测试清单包含 x64 的离线目标准备和错配拒绝。构建开关不授权再分发外部类库。正式交付须另走[部署规程](../operations/DEPLOYMENT.md)。

## 性能开发入口

按[基准操作手册](benchmark-suite.md)独立采集或离线回放。负载在 [Kernels.cs](../../benchmarks/reference/Kernels.cs)，计时与输出在 [Program.cs](../../benchmarks/reference/Program.cs)，进程管理、独立预期及统计在 [benchmark.py](../../scripts/benchmark.py)。复用开发环境中的 jsonschema。

## 目录与参考实现

- 以[标准程序集](../examples/Probe/Program.cs)及[项目配置](../examples/Probe/Probe.csproj)增加微软参照，避免修改已有基准。加新样例时同步预期。
- [纯 C 上下文样例](../examples/context_consumer.c)用于首轮独立链接，只依赖版本、创建、诊断与销毁。
- [纯 C 调用样例](../examples/consumer.c)展示状态检查和资源回收，当前只用于编译检查。将来实现头文件时把契约迁到实际公开头，不能保留两份独立声明。
- [检查器](../../scripts/check_docs.py)是文档工具入口。[目录责任表](../architecture/modules.md)描述模块边界。实际能力以[任务表](../tasks/TASKS.md)和测试为准。
- 领域用例放在对应测试目录，语料与期望可读可重建。临时输出和外部仓库保存在项目外。不要把研究对象作为未声明依赖。

## 变更前后

先核对最近的 AGENTS.md、相关需求及验收。新增依赖说明授权、目标体积、替代方案、锁定方式和回退。C ABI、数据记录、兼容能力和平台服务分别按其版本规则演进。完成时附命令、环境、失败复现与未执行项。

## NY23 历史兼容性回归

在 x64 Developer PowerShell 中从仓库根执行。沿用上文 .NET 10.0.10 实现包，另安装 10.0.403 SDK 及配套 10.0.14 引用包与实现。构建目录须独立。开启 NOVACLR_COMPAT_TESTS 后会运行真实编译器、独立对照及 C11 消费者，默认构建不强制这些额外依赖。

```powershell
$b = Join-Path $env:TEMP ("novaclr-compat-" + [guid]::NewGuid().ToString("N"))
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON
cmake --build $b --parallel 3
ctest --test-dir $b --output-on-failure -j 2
python -B tests/compat/surface/test_surface.py
python -B tests/compat/coverage/test_coverage.py
python -B tests/compat/il/verify.py
python -B tests/compat/il/verify.py --patch 10.0.14
python -B tests/compat/numeric/verify.py
python -B tests/compat/guid/run.py --runtime 10.0.10
```

检查[第三阶段原版标量与异常](../evidence/bcl-phase3.md)时，补建非默认的审计与边界测试目标。以下命令使用上面新建的 Release 目录。保留首错时的输出目录，重试另选新目录。

```powershell
$fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
$p = "$b/tests/compat/priority"
cmake --build $b --parallel 3 --target bcl_audit_host bcl_limits bcl_scalar_limits bcl_linked_services bcl_linked_mutations bcl_core_signature bcl_core_field_data bcl_linked_span bcl_decimal_mutations bcl_scale_mutations
python -B tests/compat/bcl_audit/phase3.py --hosts $p --runtime $fx --out "$b/phase3"
python -B tests/compat/bcl_audit/value_cases.py --hosts $p --runtime $fx --out "$b/values"
python -B tests/compat/bcl_audit/mixed_roots.py --hosts $p --runtime $fx --out "$b/mixed"
python -B tests/compat/bcl_audit/signed_cases.py --hosts $p --runtime $fx --out "$b/signed" --phase removed
python -B tests/compat/bcl_audit/verify.py --hosts $p --out "$b/audit"
```

完整构建、原版调用与缺件恢复见[第八批复验](../evidence/bcl-signed.md)。测浮点位模式时，向量边缘、内联及反射常量驱动也须按实际调用显式装载同补丁的转发与实现映像。先验证映像摘要，缺件不回填旧 C++ 实现。

### SDK 冷构建与超时

在工作区根目录执行下列检查。前两条只模拟子进程，第三条在 x64 MSVC 开发环境中实际打包、重新消费、拒绝异常组件并回滚。

```powershell
python -B tests/sdk/test_build_timeouts.py -v
python -B tests/sdk/test_package_timeout.py -v
python -B tests/sdk/verify_package.py --output "$b/sdk-rollback"
```

`$b` 为已存在的仓库外工作目录，`sdk-rollback` 子目录必须尚不存在。三条命令均应退出 0。配置、编译和安装分别限 240、900 和 240 秒，超时停止后续阶段。正常打包与 Stock 自动打包的整包进程各限 1,800 秒，包括编译前后的操作。单独验包和已有目录拒绝仍限 900 秒。只消费既有安装目录和包时，Stock 不构建包，C11 进程另限 60 秒。这些上限用于停止失去响应的子进程，不能作为构建耗时或性能基线。

### 联合构建和语言回归

完整联合构建沿用上文 SDK 和跨目标命令，另加 `-DNOVACLR_COMPAT_TESTS=ON`。回归模式要求原有通过项继续正确并精确匹配已知拒绝或变为正确结果。在已有构建复查完整语言执行使用以下命令。新构建默认开启严格模式，原始 17 项和 8 份变体共 136 项均应零拒绝并退出 0。原始矩阵见 `tests/compat/language_host/runs` 中的 matrix.tsv。正式兼容验收需要严格模式成功并补齐完整清单。

```powershell
cmake -S . -B $b -DNOVACLR_CSHARP14_STRICT=ON
cmake --build $b --parallel 5
ctest --test-dir $b -R 'csharp14_|typed_|compat_instances|compat_vectors|field_data' --output-on-failure
$root = Join-Path $env:TEMP ([guid]::NewGuid().ToString('N'))
cmake --install $b --prefix "$root/sdk"
python -B tests/compat/typed_sdk/run.py --install "$root/sdk" --output "$root/check"
```

[API 清点](../../tools/compat/surface/README.txt)按公开直接声明去重。[IL 清点](../../tools/compat/il/README.txt)只统计语法解码，解释器仍需核对元数据、类型、调用与语义。两者均不能代替行为测试。

### 已安装的包和向量宽度

基础 SDK 的 CMake 消费者用 `find_package(NovaCLR CONFIG REQUIRED)`，链接 `NovaCLR::novaclr`。安装示例见[独立宿主](../../tests/host/cmake_consumer/CMakeLists.txt)。准备好同一配置的可信安装目录和标量 Probe.dll 后，可跳过重新制包，在 x64 Developer PowerShell 中执行下列命令。三个输入参数必须同时提供。省略这三项会重新构建并分别验证两种配置。

```powershell
python -B tests/host/verify_install.py --toolchain msvc --install "$root/sdk" --config Release --probe "$probe"
python -B tools/sdk/local_sdk.py verify "$package" --sha256 "$digest" --cpp
```

第二行另需 [本地 SDK](../tasks/010-sdk.md) 生成的包及其独立记录的摘要。`--cpp` 在原有 C11 样例之外，用 C++17 重编并执行相同的标量和批量宿主。包验证与普通 CMake 安装是两项独立检查。

默认构建使用 128 位的 `System.Numerics.Vector<T>` 配置，Int32 每向量 4 项。在支持 AVX2 的 Windows x64 上，MSVC 可在独立构建目录显式加 `-DNOVACLR_NUMERICS_AVX2=ON`，改为 256 位，Int32 每向量 8 项。该目标要求部署机器支持 AVX2，构建时选择宽度，未做运行时自动切换。静态库、审计宿主和测试必须采用相同配置。单条加法及分组溢出有不同可观察结果，比较时分别使用同宽度的软件或硬件参照。加载依赖、正式回放和仍未覆盖的输入见[联合构建记录](../evidence/runtime-joint.md)。

### 增量兼容验证

兼容性构建开启 `BUILD_TESTING`、`NOVACLR_COMPAT_TESTS` 及 `NOVACLR_CSHARP14_STRICT` 后，先构建再运行。下列命令使用上文生成的安装目录。prepare 调用独立微软参照，replay 核对摘要后只编译并运行安装树的 C11 消费者，目录必须是新的。

```powershell
ctest --test-dir $b -R 'statics|static_refs|struct_exec|boxed_dispatch|typed_interfaces|typed_constrained|array_ops|span_slice|dynamic_string|virtual_delegates|typed_handlers|csharp_language_history|managed_value_layout|managed_generic_constraints|number_exec|sizeof_exec|volatile_exec|calendar_exec|block_exec|typedref_exec|typed_calli_exec|wide_struct|linq_exec|module_init|generic_owner_exec|generic_static_exec|struct_array_exec|fnptr_local|compat_linked|managed_gc_|managed_reflection_|tasks_differential' --output-on-failure --no-tests=error
python -B tests/compat/typed_sdk/extra.py prepare "$root/fixtures"
python -B tests/compat/typed_sdk/extra.py replay --fixtures "$root/fixtures" --install "$root/sdk" --output "$root/replay"
python -B tests/compat/typed_sdk/values.py prepare "$root/value-inputs"
python -B tests/compat/typed_sdk/values.py replay --fixtures "$root/value-inputs" --install "$root/sdk" --output "$root/value-results"
python -B tests/compat/typed_sdk/suites.py --install "$root/sdk" --output "$root/live-suites" --jobs 3
```

更新夹具或 C11 消费代码后必须重新准备参照。两条 replay 命令可用 `--fixtures-sha256` 核对各自 prepare 给出的独立摘要。suites.py 另需 .NET 10 现场生成参照，当前有 23 个专项。回放解压包时用 `--package` 和独立记录的 `--sha256` 替代 `--install`。详见[安装与开发包回放](../../tests/compat/typed_sdk/README.txt)。

[指令访问审查](../../tests/compat/typed_decode/README.txt)需要独立构建目录，只在副本上插桩。不要把其独立工程当作根工程子目录。计数反映指定 DLL 和入口的真实访问，不能直接折算为 BCL 兼容率。

### Windows 与 Node 的相同输入验证

在已安装 .NET 10.0.10、10.0.14、SDK 10.0.403 和 Node 的 x64 开发环境运行。使用与 [Wasm32 验证](../tasks/008-aot.md)相同的 Emscripten 3.1.56 工具包。先按上文创建 Windows Release 安装树。下面的两个输出路径须不存在。

```powershell
$packs = Join-Path $env:ProgramFiles 'dotnet/packs'
python -B tests/gc/wasm.py "$root/gc-wasm" --packs $packs --pins
python -B tests/compat/typed_sdk/wasm.py --install "$root/sdk" --out "$root/wasm32" --packs $packs --jobs 3
```

运行后独立记录 summary.json 的 SHA-256。按[复验说明](../../tests/compat/typed_sdk/README.txt)核对源文件、两份库与逐项输入输出。此脚本不生成 AOT 包，使用 Node 的结果只适用于所测 Wasm32 环境。
