# LeanCLR 四分支源码对比

[文档索引](../README.md) · 2026-12-17 · [上游分支列表](https://github.com/focus-creative-games/leanclr/branches)

**本文的四个分支均属于 LeanCLR。NovaCLR 只适配 .NET 10 BCL。** Mono 相关源码仅供研究通用运行时机制，不进入 NovaCLR 的兼容计划。

主对照选 `coreclr-minimal`，研究如何让自有 VM 运行面向 .NET 10 编译的 DLL。第二对照为 `coreclr-full`，研究原生线程、跨线程根和增量回收。两条 Mono 分支用于理解这些机制哪些可以脱离 BCL 单独实现。

本次通过 Git 获取四个分支头，静态核对 CMake、公开头、VM、GC、适配代码和测试注册。链接固定到提交。没有运行 LeanCLR，文中的上游结果和测试名称不代表本地通过。

托管基准和 GC 资源用例的实现与取舍见[基准方法复核](benchmark-methods.md)。

## 1. 四条线的真实差别

| 分支与提交 | 类库与执行配置 | 对 NovaCLR 有用的证据 |
| --- | --- | --- |
| [mono-minimal · 65fd1e0](https://github.com/focus-creative-games/leanclr/tree/65fd1e0672653f5b961e1f357c40347b9f512fc9) | Mono BCL，精简、单线程，默认标记清扫 | 单独读 IL 转换、解释帧、调用桥与类型系统。提供剥离 BCL 细节后的参照 |
| [mono-full · 55373f4](https://github.com/focus-creative-games/leanclr/tree/55373f47b308fb9fda112a81150fc93909ff3916) | Mono BCL，协作式多线程试用，具备增量收集入口 | 学习宿主线程进出、执行权交接、别名冲突处理及回收时如何让出执行权 |
| [coreclr-minimal · 910ad31](https://github.com/focus-creative-games/leanclr/tree/910ad3105696efad09dfc27da1e8683efd3b5233) | 选择 `CORECLR_NET10` 适配层，单线程精简能力 | 研究 CoreLib 内部布局、调用注册、句柄、反射、位宽校验与不支持 API 的明确拒绝 |
| [coreclr-full · d9e9873](https://github.com/focus-creative-games/leanclr/tree/d9e9873d665512d1d5c70760976ebcfe6748d596) | Full 要求 .NET 10 BCL 和原生宿主，配置开启原生线程。同树保留 Minimal | 研究执行调度、线程栈根、增量 GC、事件与系统服务。不能把 Full 原生能力外推至 Wasm |

**三个容易读错的地方**

1. [默认 README](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/README.md) 仍称 `coreclr-full` 未创建。[Full F0 文档](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/docs/coreclr-full-f0.md)记录的是双配置仍为单线程的早期基线。该分支头的 [CMake](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/CMakeLists.txt) 和 [线程实现](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/bcl/coreclr-net10/thread_workers.cpp) 已向前演进。早期性能表不能用来说明当前多线程表现。
2. 分支、预设与最终编译选项需要分别记录。`mono-minimal` 分支也含名为 `mono-full` 的[预设](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/CMakePresets.json)。在该提交切换预设不会引入另一条分支独有的实现。`coreclr-full` 的 [Full 预设](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/CMakePresets.json) 继承 Minimal，再选 `LEANCLR_EXECUTION_PROFILE=FULL`。
3. `coreclr-*` 表示在 LeanCLR 自有 VM 上适配 .NET 10 基础类库。该名称本身不能证明采用微软 RyuJIT、分代 GC 或已兼容整个 `Microsoft.NETCore.App`。见[上游运行时契约](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/docs/net10-runtime-contract.md)。

## 2. 沿具体调用链阅读

### coreclr-minimal · 第一个要解决的是 CoreLib 契约

先看 [CoreLib 获取脚本](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/scripts/dotnet10/fetch-corelib.py) 和 [构建预设](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/CMakePresets.json)。脚本默认版本 10.0.8，区分 win-x86 与 win-x64。上游历史 Wasm 测试使用 32 位输入，不能据此把任意同位宽的系统包视作通用实现。

顺着 [corlib.cpp](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/bcl/coreclr-net10/corlib.cpp) 的 `verify_integrity_of_corlib_classes` 查看 [managed_layouts.h](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/bcl/coreclr-net10/managed_layouts.h) 与 [注册入口](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/src/runtime/bcl/coreclr-net10/registrations.cpp)。例如 TypedReference 的内部字段和异常对象的引用字段，在原生写入前必须与托管布局一致。

**NovaCLR 措施**　生成版本化内部调用清单，以完整签名绑定。为位宽、程序集身份、字段偏移、缺失绑定各建一个失败用例。上游[阶段报告](https://github.com/focus-creative-games/leanclr/blob/910ad3105696efad09dfc27da1e8683efd3b5233/docs/coreclr-net10-development-status.md)里 434/459 是特定历史用例集合。98/98 属另一套 AOT 验收。两者不能换算成框架 API 覆盖率。

### coreclr-full · 并发与增量收集必须一起验证

[执行权管理](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/vm/execution.h) 对请求排队，跟踪读写、接收对象集合和图访问，允许满足条件的工作重叠。[公开接口](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/public/leanclr.h) 区分线程附着、进入执行、离开执行和分离。线程已经附着时仍可能没有访问托管堆的权利。

[VM GC 入口](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/vm/gc.cpp) 在 Full 与标记清扫配置下调用 [incremental.inc](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/runtime/gc/mark_sweep/incremental.inc)。其中有临时空间预算、重新标记、弱句柄处理与回退计数。源码能证明有增量路径，默认是否启用、单次实际暂停上限、压力下回退比例仍需运行确认。

**NovaCLR 措施**　参考[原生测试注册表](https://github.com/focus-creative-games/leanclr/blob/d9e9873d665512d1d5c70760976ebcfe6748d596/src/tests/net10-contracts/CMakeLists.txt) 中的 `net10-execution`、`net10-worker-stack-root`、`net10-host-threads`、`net10-incremental`。优先建立四类独立测试，覆盖同一对象读写冲突、工作线程唯一活根、宿主阻塞与关闭、极小临时预算下回收正确性。

### mono-minimal · 提取与类库无关的机制

沿[解释器目录](https://github.com/focus-creative-games/leanclr/tree/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/runtime/interp)走读基本块切分、转换、编码、解释与帧管理。对照 [AOT 规划器](https://github.com/focus-creative-games/leanclr/tree/65fd1e0672653f5b961e1f357c40347b9f512fc9/src/leanaot/LeanAOT.GenerationPlan)和[异常接管设计](https://github.com/focus-creative-games/leanclr/blob/65fd1e0672653f5b961e1f357c40347b9f512fc9/docs/performance/aot-generic-eh.md)，观察何时可编译、何时需要回退。

**NovaCLR 措施**　对同一条 IL 保存 token、偏移、IR、解释结果、可编译性和拒绝原因。先支持方法入口选择执行后端，延后方法中途的异常接管，避免重复可见副作用。

### mono-full · 研究宿主和调度边界

[执行与 GC 契约](https://github.com/focus-creative-games/leanclr/blob/55373f47b308fb9fda112a81150fc93909ff3916/docs/mono-full-execution.md)明确要求宿主在等待前离开执行，重新进入后才可访问堆。跨等待保留对象需使用根句柄。可并行的特定循环与仍需独占的分配、通用 VM 服务要分开测。[VM GC](https://github.com/focus-creative-games/leanclr/blob/55373f47b308fb9fda112a81150fc93909ff3916/src/runtime/vm/gc.cpp) 同样存在增量入口。

**NovaCLR 措施**　先验证单所有者线程，再按独立能力增加外部线程注册和协作暂停。将互不相交对象、共享只读、共享写入、持续分配四种负载分开，避免把独立数组循环的加速比推广到所有程序。

## 3. 可复核的分支差异

下表为本次 `git diff --shortstat A B -- src/runtime` 的结果，限定运行时目录，比较两端树快照。包含生成文件及其他同期变化，不能作为质量、工作量或完成度排名。

| A → B | 变化文件 | 新增行 | 删除行 |
| --- | ---: | ---: | ---: |
| mono-minimal → coreclr-minimal | 293 | 52,085 | 131 |
| mono-minimal → mono-full | 87 | 20,944 | 7,277 |
| coreclr-minimal → coreclr-full | 78 | 6,626 | 539 |

在独立研究目录复核，先确认上方链接中的完整提交仍可取得。若远端分支已移动，使用完整提交，避免把新结果写回本次快照。

```powershell
git clone --bare --no-tags https://github.com/focus-creative-games/leanclr.git leanclr-research.git
git -C leanclr-research.git branch -v
git -C leanclr-research.git diff --shortstat 910ad3105696efad09dfc27da1e8683efd3b5233 d9e9873d665512d1d5c70760976ebcfe6748d596 -- src/runtime
git -C leanclr-research.git show d9e9873d665512d1d5c70760976ebcfe6748d596:src/tests/net10-contracts/CMakeLists.txt
```

**结论**　NovaCLR 以 .NET 10 BCL 为固定目标，按执行后端、线程、回收和宿主服务描述同一内核的能力。先交付可独立验证的 .NET 10 子集，再扩展能力。[兼容矩阵](../product/compatibility.md)负责记录具体方法与证据。

## 2026-12-26 补充 · 方法如何执行

本节单独记录官方产品说明与 NovaCLR 工作区的对照，前文仍以固定提交为准。根据 [LeanCLR 介绍](https://doc.leanclr.com/docs/intro/)及 [LeanAOT 概述](https://doc.leanclr.com/docs/aot/overview/)，发布时可将选中方法生成 C++ 并链接，其他方法由 IR 解释器执行，运行时无需 JIT。[工具说明](https://doc.leanclr.com/docs/aot/leanaot-tool/)区分社区版和商业版可提前编译的范围。社区版对泛型方法及包含异常处理区的方法仍有 AOT 限制。[官方兼容性说明](https://doc.leanclr.com/docs/intro/compatibility/)将 Standard 的 CoreCLR 分支标为开发中。各分支、版本、目标和验收结果需要分别看待。

NovaCLR 的[执行决策](../adr/0005-execution.md)同样选择解释与选择性 AOT，后端在方法入口选定。两项问题分别核验。第一项是实际来源，区分原版 IL、运行时服务和存量手写替代。第二项是原版方法体由哪个后端执行。把官方 IL 生成 C++ 后编译仍可属于原版执行，条件是有方法身份、生成来源及实际进入编译代码的证据。

| NovaCLR 调用方式 | 可观察行为与边界 |
| --- | --- |
| [基础 C ABI](../../src/host/invoke.cpp) | 普通调用默认解释。简单整数方法可以使用寄存器 IR，宽标量、引用或异常等需要类型化执行。执行开始前完成解析和验证，不能在已有写入后换实现重试 |
| [内部逐方法桥](../../tests/aot/bridge_test.cpp) | Top 调 Scale 再调 Divide，三个方法各选解释或编译，共八种配置。测试检查正常值、除零位置和副作用次数。只代表受限标量实验 |
| [可选 SDK AOT 入口](../../tools/sdk/extensions/extensions.cpp) | 调用前要求全部可达槽有编译入口，缺件返回 5。公开基础入口尚未自动选用内部混调 |
| [跨程序集方法](../design/014-bcl-execution.md) | 本批从调用者进入原版 CoreLib 的路径使用解释执行。[编译桥](../../src/aot/bridge.cpp)保留跨程序集限制，尚需单独证明泛型上下文、活根、异常搜索和回调经过编译边界时一致 |

以上为架构和验收范围对照。没有在同一机器、应用、目标和配置上运行两套 VM，不能据此比较速度、内存或包体。
