# 调研复核与选型依据

[文档索引](../README.md) · 复核日期 2026-12-17

本页保留早期技术选型的证据。NovaCLR 已确定独立开发，外部运行时只用于研究和对照。

原建议中最值得保留的是统一业务输入、批量调用、区分热点与动态规则，以及用长帧判断收益。需要调整的是选型顺序。先确定发布环境、允许加载的代码和所需类库，再比较同端实现。原文把宿主、运行时、编译器和发布方式放在一张星级表中，容易把可以组合的工具当成互斥的候选。

## 1. 十项候选分别解决什么问题

许可列记录上游项目的公开声明。实际引入时还要锁定提交、工具、随包基础类库（BCL）、第三方源文件和生成物，逐项保存许可及声明。此表不构成具体产品的分发审查。

| 项目与来源 | 公开许可线索 | 对 NovaCLR 的用途与取舍 |
| --- | --- | --- |
| [LeanCLR 固定源码](https://github.com/focus-creative-games/leanclr/tree/65fd1e0672653f5b961e1f357c40347b9f512fc9) | [MIT](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/LICENSE) | 首要对标对象。以 `coreclr-minimal` 验证 .NET 10，以 `coreclr-full` 对照扩展能力 |
| [CoreCLR](https://github.com/dotnet/runtime/tree/main/src/coreclr) | [MIT](https://github.com/dotnet/runtime/blob/main/LICENSE.TXT) | 离线语义参照，允许 JIT 的原生开发宿主候选。固定预热与[分层编译、动态 PGO 配置](https://learn.microsoft.com/en-us/dotnet/core/runtime-config/compilation) |
| [NativeAOT](https://learn.microsoft.com/en-us/dotnet/core/deploying/native-aot/) | 同属 dotnet/runtime | 原生固定代码发布候选。测裁剪、反射根、结构体泛型实例和产物体积，单独检查目标平台支持 |
| [HybridCLR](https://github.com/focus-creative-games/hybridclr) | 公开仓库 MIT | 适合研究 IL2CPP 环境下的桥接、指令特化与值类型操作。独立 C++ 宿主缺少 IL2CPP 对象模型，[DHE 和程序集重载分属不同商业版](https://www.hybridclr.cn/docs/9.x/business/intro) |
| [Mono 历史仓库](https://github.com/mono/mono) | [主体 MIT，含其他条款](https://github.com/mono/mono/blob/main/LICENSE) | 研究解释器和嵌入历史。现代 .NET WebAssembly 实验单独锁 SDK 与工作负载，避免用旧 Mono 数据推算 |
| [ILRuntime](https://github.com/Ourpalm/ILRuntime) | [MIT，另列依赖](https://github.com/Ourpalm/ILRuntime/blob/master/License.md) | 研究托管层实现 IL 解释、绑定和跨域调用。需要已有托管环境，无法单独充当 C++ 宿主的底层 CLR |
| [Coral](https://github.com/StudioCherno/Coral) | MIT | CoreCLR 嵌入封装参考。比较绑定代码量、生命周期和诊断，性能归属底层运行时与封装开销 |
| [IL2C](https://github.com/kekyo/IL2C) | Apache-2.0 | 研究 IL 降低到 C 的过程。接入前须以实际泛型、异常与运行时辅助函数样例验证覆盖 |
| [nanoFramework](https://github.com/nanoframework/nf-interpreter) | MIT | 研究受限内存下的执行和部署。目标类库与资源约束不同，不纳入首轮游戏性能排名 |
| [bflat](https://github.com/bflattened/bflat) | AGPL-3.0 | 精简编译与运行库研究。先分清工具、引用、链接与随包内容，首轮不依赖其代码 |

**原表漏掉的浏览器对照**　使用官方 [.NET WebAssembly 工具链](https://learn.microsoft.com/en-us/aspnet/core/blazor/webassembly-build-tools-and-aot?view=aspnetcore-10.0) 分别发布解释与 `RunAOTCompilation=true` 配置。先验证独立浏览器负载，再验证[原生依赖链接方式](https://learn.microsoft.com/en-us/aspnet/core/blazor/webassembly-native-dependencies?view=aspnetcore-10.0)。若只能由 .NET 侧拥有入口，必须额外报告主循环改造、重复运行库、数据拷贝和 JS 往返，不能把独立算例成绩当成嵌入结果。

## 2. 对四个关键推断的修订

### 2.1　LeanCLR 与 LeanAOT 要按具体提交评估

原调研的 Mono 研究基点为 `mono-minimal@65fd1e0`，完整 SHA 为 `65fd1e0672653f5b961e1f357c40347b9f512fc9`。该版本只代表 Mono 精简配置。后续以[四分支源码对比](../research/leanclr.md)为准，两个 Full 分支已有线程和增量回收代码。

* [该版 README](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/README.md) 将宿主配置列为单线程，描述精确全量标记清扫。`full`、`minimal` 和 BCL 名称不能证明线程安全。旧分支的兼容率也不能转用到本次配置。
* [启动样例](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/samples/startup/README.md) 要求 BCL 匹配适配层和目标指针宽度。Wasm32 与 Android arm64 分开出清单。把 CoreLib 加载成功、业务方法可调用、长时稳定分成三个验收项。
* [官方版本表](https://doc.leanclr.com/docs/aot/community-vs-commercial/) 将泛型、含异常处理区域的方法和 extern 列为社区版 AOT 限制。而公开源码已有[封闭泛型发现](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/leanaot/LeanAOT.GenerationPlan/Manifest.Generics.cs)与[异常回退判定](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/leanaot/LeanAOT.GenerationPlan/AotExceptionPolicy.cs)。[异常接管说明](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/docs/performance/aot-generic-eh.md)描述了部分正常路径编译、异常时转交解释器的策略。源码存在、工具发布内容、授权范围、目标端实际命中分别取证。
* `extern` 没有普通 IL 方法体。分别记录调用点是否编译、包装函数是否生成、原生符号是否注册和实际返回值。不可把包装成功算作方法体 AOT，也不能假设未绑定时有可解释的实现。
* README 的体积数字没有覆盖本项目宿主、BCL、元数据、规则和胶水代码。按同构建参数的完整下载增量验收。

### 2.2　CoreCLR 与 NativeAOT 可以共享源码，各自拥有运行时

[原生宿主教程](https://learn.microsoft.com/en-us/dotnet/core/tutorials/netcore-hosting) 中 `nethost/hostfxr` 针对依赖已安装框架的部署。原生宿主通过运行时委托进入静态托管入口。[NativeAOT 库](https://learn.microsoft.com/en-us/dotnet/core/deploying/native-aot/libraries) 可用带入口名的 `UnmanagedCallersOnly` 导出 C 函数，官方支持共享库且不支持卸载。硬切换版本采用进程重启或完整重启应用。

NativeAOT 仍有托管堆和 GC。[官方限制](https://learn.microsoft.com/en-us/dotnet/core/deploying/native-aot/#limitations-of-native-aot-deployment)包括无法动态装载程序集和运行时生成代码。结构体泛型的提前实例化可能增加体积。CoreCLR 的[可回收 AssemblyLoadContext](https://learn.microsoft.com/en-us/dotnet/standard/assembly/unloadability) 也依赖所有外部根与执行栈释放。两种构建共享测试向量和字节协议，禁止互传对象地址、异常、委托或运行时句柄。

### 2.3　移动工作负载的配置不能外推到任意游戏宿主

[.NET 11 移动代码生成文档](https://learn.microsoft.com/en-us/dotnet/core/compatibility/maui/11/mobile-code-generation) 描述 Android Release 的 R2R + JIT 与 Apple Release 的 R2R + 解释器，并单列实验性的 Android NativeAOT。R2R 可保留 IL 与元数据，部署模型有别于 NativeAOT。该页面没有证明 C++ Android 壳可直接复用同一初始化路径。即便 [GDK.NET 指南](https://learn.microsoft.com/en-us/gaming/gdk/docs/gdk-dev/pc-dev/tutorials/get-started-with-custom-engine/gc-get-started-dotnet?view=gdk-2610) 适用于对应主机，也不能据此选择 Web 发布后端。

### 2.4　实现 GC 的前置工作应提前

[CoreCLR GC 与执行引擎接口](https://github.com/dotnet/runtime/blob/v10.0.0/src/coreclr/gc/gcinterface.ee.h) 包含 `SuspendEE` 与 `GcScanRoots`。自研解释器如果已允许持有引用，就必须有可枚举的根和安全点。等 AOT 完成再补，会改变栈帧布局、异常路径与生成代码。建议提前固定根协议，P5 再扩展回收策略和线程协作。详见[内核与内存设计](../architecture/ARCHITECTURE.md)。

## 3. 原文性能数据核算

| 来源 | 可复核结果 | 可据此安排的实验 |
| --- | --- | --- |
| [Unity 6.7 Alpha 社区帖 #92](https://discussions.unity.com/t/unity-6-7-alpha-is-now-available/1724012/92) | 路径追踪中位耗时，IL2CPP / CoreCLR 单线程 `15862.338 / 8775.239 ≈ 1.81`，多线程 `1350.007 / 758.274 ≈ 1.78`。作者说明 Mono 减少预热且校验和不同 | 单独安排纯算术与数组负载，固定迭代、预热和结果校验。无渲染、交互与长尾结论 |
| [HybridCLR 9.x 性能页](https://www.hybridclr.cn/docs/9.x/basic/performance) | 厂商在 OnePlus 9R 上按操作给出社区解释器耗时与 AOT 耗时之比 4.1–90 | 分别测数值循环、虚调用、值类型、跨界和异常。禁止直接取区间中点估算业务 |

例如某段逻辑占串行 CPU 时间的 10%，即使它提速 1.8 倍，其余不变时总加速也只有 `1 / (0.9 + 0.1 / 1.8) ≈ 1.047` 倍。是否影响呈现帧率还取决于 GPU、等待和刷新率。立项依据应为[独立同负载实验](../development/benchmarks.md)。

## 4. 可追踪的源码阅读顺序

1. [ECMA-335](https://ecma-international.org/publications-and-standards/standards/ecma-335/) 第 I、II、III 部分分别查执行模型、元数据和 CIL。每次扩展子集都增加正反例。
2. [LeanCLR 公共头](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/public/leanclr.h) → [元数据](https://github.com/focus-creative-games/leanclr/tree/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/metadata) 中的 `pe_image_reader.cpp`、`cli_image.cpp` → [VM](https://github.com/focus-creative-games/leanclr/tree/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/vm) 中的 `class.cpp`、`generic_method.cpp`。记录程序集所有权、方法解析与失败诊断。
3. [解释器目录](https://github.com/focus-creative-games/leanclr/tree/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/interp) 依次查看 `basic_block_splitter.cpp`、`transformer.cpp`、`transformer_encode.cpp`、`interpreter.cpp`、`machine_state.cpp`。跟踪同一方法的分支合流、寄存器位置与异常现场。
4. [VM 的 GC 入口](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/vm/gc.cpp) → [收集器配置](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/gc/garbage_collector.h) → [AOT 根生成](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/leanaot/LeanAOT.ToCpp/MethodWriterBase.GcRoots.cs)。为静态字段、解释栈、AOT 局部量和宿主句柄分别设计强制回收测试。
