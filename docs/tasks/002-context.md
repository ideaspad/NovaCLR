# TASK-002 · 交付第一个可链接的 NovaCLR 上下文

[任务状态](TASKS.md) · [REQ-002](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-002](../domain/business-rules.md) · [DESIGN-002](../design/002-host.md) · [TEST-002](../development/acceptance.md)

## 目标与边界

原生开发者交付一个能让独立 C11 程序完成版本查询、创建、诊断和销毁的 C++17 库。首批只验收 [ABI v1](../contracts/ABI.md) 的四个上下文符号。首个验证目标选择 Windows x64、CMake、Ninja 和 GCC/G++，便于复用当前环境。下列目标名和输出约定是供首次建库使用的实施建议，采用等价构建方案时同步更新命令和证据。

**本轮不做** PE 加载、方法解析、IL 执行、AOT、GC、DHE、引擎集成或 SDK 发布。不用假成功实现其余三个接口。[完整调用样例](../examples/consumer.c)需要 TASK-003/004，不能作为本任务的独立链接入口。

## 前置与现场

无 NovaCLR 代码依赖。遵守[根指令](../../AGENTS.md)、[内核](../../src/AGENTS.md)、[宿主](../../src/host/AGENTS.md)与[测试](../../tests/AGENTS.md)目录约束。核对[编码规范](../development/coding-style.md)中的 C ABI、诊断、句柄和并发要求。先看[当前交接](HANDOFF.md)和已有修改。以本次设计状态为例，根 CMakeLists.txt、宿主实现和原生测试目标均待创建，已存在的是声明和消费样例。如果现场已有实现，先运行已有测试再决定缺什么。

以下命令现在就能在仓库根的 PowerShell 下执行。每条原生命令须检查退出码，非零时先保留诊断。工具安装与 Python 依赖见[环境指南](../development/DEVELOPMENT.md)。

```powershell
if (Test-Path -LiteralPath .git) { git status --short --branch }
Get-Command python,cmake,ctest,ninja,gcc,g++,nm -ErrorAction Stop
gcc -dumpmachine
python scripts/check_docs.py --native
Test-Path -LiteralPath ./CMakeLists.txt
```

本机期望 GCC 目标为 `x86_64-w64-mingw32`。`--native` 应通过声明检查。最后一行在尚未建库时输出 False，已经建库时应按现场查找目标。微软 .NET、Node 和游戏引擎均不参与原生库的四符号测试。

## 文件与契约

| 路径 | 动作 | 职责与限制 |
| --- | --- | --- |
| [docs/contracts/novaclr.h](../contracts/novaclr.h) | 使用现有声明 | 首次建库直接复用，安装时复制。不另写第二套声明。若迁移公开头，统一改引用、文档和检查器 |
| [docs/examples/context_consumer.c](../examples/context_consumer.c) | 已有外部正反例 | C11 编译，四个外部符号。不要通过引入私有头获取内部状态 |
| `CMakeLists.txt` | 新建或扩展 | 启用 C11、C++17 和 CTest。建议库目标 novaclr，安装公开头及可链接库 |
| `src/host/context.cpp`、`src/host/diagnostic.cpp` | 新建或等价拆分 | ABI 边界、句柄代次、状态与线程校验、线程局部诊断，异常不得越过 C 边界 |
| `tests/host/` | 新建 | 生命周期、错误容量、错误线程、并发与执行态测试。内部测试不能增加面向宿主的测试专用 ABI |
| [开发指南](../development/DEVELOPMENT.md)、[验收](../development/acceptance.md)、[交接](HANDOFF.md) | 完成时更新 | 将下方计划命令替换为实际验证的构建、安装、测试和清理路径 |

诊断缓冲区、错误优先级与所有权以 [ABI 契约](../contracts/ABI.md)为准，状态码见[错误表](../contracts/error-codes.md)。具体锁、内部分层和代次编码可自行选择。必须保证同时创建不会发布两个上下文，旧句柄不能误销毁新实例。外部只拿非零整数句柄，不暴露地址。

## 实施顺序

1. 先让[上下文样例](../examples/context_consumer.c)独立编译。只生成对象文件可确认声明，未提供运行库时不能链接四个符号。将这一步与后续实际运行分开记录。
2. 建立库、安装和 CTest 目标。实现 ABI 版本查询与诊断，先验证 H01，再实现创建失败分支并验证 H02。输入先验证，失败不提交普通输出。
3. 实现空闲 → 已创建 → 已关闭的实例生命周期。记录创建线程和有效代次，销毁时撤销资格，复用槽位不能复用旧身份。通过 H03–H05。
4. 通过内部状态测试驱动执行中销毁拒绝，使用线程同步而非等待固定时间验证 H06、H07。线程局部诊断不得相互覆盖。
5. 安装到干净目录，从源树外构建消费者并通过 H08。把真实命令和结果交给下一人。真实托管调用中的重入留给 TASK-004 联验，不能把该项写成已验证。

## 验收与失败

| 编号 | 输入与动作 | 可观察结果 |
| --- | --- | --- |
| H01 | 新线程查版本和诊断 | 返回版本 1，无诊断时 N=1，输出空串 |
| H02 | 错 ABI 创建，随后查长、给 N−1、恰好 N、重复读取，并传空 needed | 创建返回 1，句柄哨兵不变。查长返回 0，短缓冲返回 9 且内容不变，恰好容量含末尾零。空 needed 返回 2，原诊断仍在 |
| H03 | 空输出指针、正常创建、重复创建 | 依次为 2、0、8。只写第一次成功的非零句柄，原上下文可用 |
| H04 | 销毁零句柄、正常销毁、重复销毁 | 依次为 2、0、2 |
| H05 | 重建后用旧句柄销毁，再销毁新实例 | 新旧句柄不同，旧返回 2，新返回 0。内部测试覆盖代次耗尽后退役 |
| H06 | 所有者持有有效实例，工作线程尝试销毁，随后所有者销毁 | 工作线程返回 8，错误只属于该线程。原所有者可销毁。另用内部执行态验证拒绝销毁且不改状态 |
| H07 | 两线程同时创建，成功方先不销毁，等待双方完成创建 | 恰有一次成功，另一方返回 8 且输出不变。成功方在所属线程释放 |
| H08 | 在干净目录只凭公开头和制品编译、链接及运行上下文样例 | 退出 0，输出 `TASK-002 context smoke OK`，不依赖源树头、外部 VM 或引擎 |

消费样例只覆盖一部分接口断言。H02 的精确短一字节、H05 的代次耗尽、H06/H07 等由新增的原生测试补齐。不要把样例退出 0 当作覆盖所有测试。

## 复验命令

**现在可跑**　生成独立 C 对象并检查引用的外部符号。使用临时目录，路径可含空格。`nm` 在本机由 GCC 工具链提供。

```powershell
$work = Join-Path $env:TEMP ("novaclr-context-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
gcc -std=c11 -Wall -Wextra -Werror -I docs/contracts -c docs/examples/context_consumer.c -o "$work/context.o"
nm -u "$work/context.o" | Select-String 'novaclr_'
```

输出应只有 `novaclr_abi_version`、`novaclr_create`、`novaclr_diagnostic`、`novaclr_destroy` 四个 NovaCLR 符号。此时它们仍待链接。

**实现后再跑**　以下以首轮静态库和单配置 Ninja 为例。计划输出 `include/novaclr.h` 和 `lib/libnovaclr.a`。当前仓库未提供该库。若选用动态库或不同工具链，需记录等价的安装与运行时查找路径并复验。

```powershell
cmake -S . -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -DBUILD_TESTING=ON
cmake --build "$work/build"
ctest --test-dir "$work/build" --output-on-failure --no-tests=error
cmake --install "$work/build" --prefix "$work/install"
Copy-Item -LiteralPath docs/examples/context_consumer.c -Destination "$work/context_consumer.c"
Push-Location -LiteralPath $work
try {
    gcc -std=c11 -Wall -Wextra -Werror -I install/include -c context_consumer.c -o external.o
    if ($LASTEXITCODE -ne 0) { throw 'C compile failed' }
    g++ external.o install/lib/libnovaclr.a -o context_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Link failed' }
    & ./context_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Context smoke failed' }
} finally {
    Pop-Location
}
python scripts/check_docs.py --all
git diff --check
```

C 文件由 gcc 按 C11 编译，g++ 仅用于链接 C++ 运行库。另用独立的新目录和 Release 配置重跑，确保断言不会随优化消失。工具缺失、未生成测试或链接失败分别记录，不能按通过处理。

## 交付与撤回

交付记录包含源码修订及未提交变动、工具链、构建类型、实际目标、H01–H08 对照、CTest 日志、独立消费输出和未覆盖内容。没有链接和执行证据时不能勾选 TASK-002 完成。失败时保留首次失败输入与命令，隔离本轮构建目录，撤回本轮引入的问题，保留其他人的修改。不要覆盖已知可用安装。

通过后将上下文校验、只在成功时提交输出、诊断及所有权规则交给 [TASK-003 加载器](../design/003-loader.md)。接手人员首先用真实 Probe.dll 建立加载、释放输入、解析完整签名的测试。同步[任务表](TASKS.md)和[交接](HANDOFF.md)。
