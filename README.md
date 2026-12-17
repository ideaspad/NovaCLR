# NovaCLR

面向游戏和其他原生宿主的独立、可嵌入式 .NET 运行时项目。只走 **.NET 10 BCL / C# 14** 技术路线。以微软 .NET 10 为行为参照，以 LeanCLR 为工程对照。NovaEngine 通过 SDK 独立接入。Git 分支按开发需要管理。

**当前可运行的是微软 .NET 参考样例、性能基准和文档检查。** 尚无 NovaCLR 运行时、可链接的原生库或已发布的 SDK。首个里程碑 M1 是用自研加载器和解释器从标准 DLL 中解析并执行 `Probe.Clamp`，在独立 C 宿主复现 `0、4、10`，错误输入得到可定位的诊断。

## 从这里开始

| 目的 | 入口 |
| --- | --- |
| AI 接手或继续上次开发 | [AGENTS.md](AGENTS.md) · [当前任务](docs/tasks/TASKS.md) · [交接](docs/tasks/HANDOFF.md) |
| 了解目标与范围 | [产品需求](docs/product/PRD.md) · [研发路线](docs/product/ROADMAP.md) · [兼容目标](docs/product/compatibility.md) |
| 设计与实现 | [系统架构](docs/architecture/ARCHITECTURE.md) · [C ABI 草案](docs/contracts/ABI.md) · [开发指南](docs/development/DEVELOPMENT.md) |
| 跑性能基准 | [操作手册](docs/development/benchmark-suite.md) · [负载清单](docs/development/benchmark-cases.md) · [微软参考组实测](docs/evidence/benchmark-20261217/report.md) |
| 找某项约束、证据或历史调研 | [完整文档目录](docs/README.md) · [追踪矩阵](docs/tasks/TRACEABILITY.md) · [变更记录](CHANGELOG.md) |

## 本地复核

在仓库根目录执行。基础检查只需 Python 3.11。完整检查另需 .NET 10 SDK、GCC/G++ 及两项 Python 依赖，安装方式见[环境指南](docs/development/DEVELOPMENT.md)。

```powershell
python scripts/check_docs.py
python scripts/check_docs.py --all
```

第一条检查链接、目录、编号和追踪关系。第二条还会回放基准归档、校验数据契约、编译检查 C/C++ 声明、执行微软 .NET 参考样例和引擎协议向量。检查通过只能说明这些资料一致，运行时验收另见[测试规范](docs/development/TESTING.md)。

## 项目边界

只适配 .NET 10 基础类库，不实现 Mono 或其他 BCL 的切换与回退。执行器、AOT、GC 和线程在同一内核中逐步演进。对标项目的不同分支仅用于[外部研究](docs/research/leanclr.md)。[NovaEngine 适配器](docs/integrations/novaengine.md)与[游戏验收](docs/integrations/novaengine-validation.md)独立维护，游戏状态、帧预算及恢复策略由宿主拥有。
