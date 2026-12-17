# 开发指南

[工作流程](workflow.md) · [编码与文件规范](coding-style.md) · [Git](git-workflow.md) · [测试](TESTING.md) · [安全](SECURITY.md)

首次接手读[开发入口](START_HERE.md)。首个原生任务按[实施单](../tasks/002-context.md)取用四符号样例。当前可编译对象文件，后续才可链接运行库。

## 环境和依赖

| 项目 | 当前用途 | 要求 |
| --- | --- | --- |
| Python | 本地文档检查与向量 | 已验证 3.11，基础模式只用标准库 |
| jsonschema、PyYAML | 数据结构与 OpenAPI 引用检查 | 版本见 [requirements.txt](requirements.txt)，仅开发使用 |
| .NET SDK | 构建微软行为参照 | 10.x，项目指定 net10.0 / C# 14。复现时记录 SDK 与实际运行时 |
| Node.js | [Wasm 入口实验](../research/dhe-experiments.md) | 实测 v26.8.1，仅独立运行该实验时使用 |
| GCC、G++ | 公开声明与消费方编译检查 | C11 / C++17，命令可在 PATH 中解析 |
| CMake、CTest、Ninja、GCC/G++、nm | TASK-002 本机复验方案 | C++17 和 CMake 已选定。首轮建议 Windows x64、Ninja 与 MinGW-w64，nm 核对符号。暂未提供根构建入口 |

在项目根运行。若已经具备上述工具，不必重复安装。PowerShell 独立环境示例使用项目外的专用目录。

```powershell
python --version
dotnet --list-sdks
dotnet --list-runtimes
Get-Command gcc,g++
python -m venv "$env:TEMP\NovaCLR-docs-venv"
$py = "$env:TEMP\NovaCLR-docs-venv\Scripts\python.exe"
& $py -m pip install -r docs/development/requirements.txt
& $py scripts/check_docs.py --all
```

目前没有 NovaCLR 启动、原生库链接或运行时单测命令。不要以系统 dotnet 成功代替自主内核。TASK-002 加入构建后同步提供干净目录构建、类型检查、单测、完整调用与清理方法。

## 性能开发入口

按[基准操作手册](benchmark-suite.md)独立采集或离线回放。负载在 [Kernels.cs](../../benchmarks/reference/Kernels.cs)，计时与输出在 [Program.cs](../../benchmarks/reference/Program.cs)，进程管理、独立预期及统计在 [benchmark.py](../../scripts/benchmark.py)。复用开发环境中的 jsonschema。

## 目录与参考实现

- 以[标准程序集](../examples/Probe/Program.cs)及[项目配置](../examples/Probe/Probe.csproj)增加微软参照，避免修改已有基准。加新样例时同步预期。
- [纯 C 上下文样例](../examples/context_consumer.c)用于首轮独立链接，只依赖版本、创建、诊断与销毁。
- [纯 C 调用样例](../examples/consumer.c)展示状态检查和资源回收，当前只用于编译检查。将来实现头文件时把契约迁到实际公开头，不能保留两份独立声明。
- [检查器](../../scripts/check_docs.py)是文档工具入口。[目录责任表](../architecture/modules.md)描述拟建源码模块，当前不存在获认可的 VM 实现。
- 领域用例放在对应测试目录，语料与期望可读可重建。临时输出和外部仓库保存在项目外。不要把研究对象作为未声明依赖。

## 变更前后

先核对最近的 AGENTS.md、相关需求及验收。新增依赖说明授权、目标体积、替代方案、锁定方式和回退。C ABI、数据记录、兼容能力和平台服务分别按其版本规则演进。完成时附命令、环境、失败复现与未执行项。
