# TASK-005 · CoreLib 引导、字段与绑定

P2 · net10 适配层维护者 · [任务状态](TASKS.md) · [REQ-005](../product/PRD.md) · [ADR-0002](../adr/0002-net10.md) · [BR-005](../domain/business-rules.md) · [DESIGN-005](../design/005-corelib.md) · [TEST-005](../development/acceptance.md)

## 目标与边界

先给 TASK-006 提供可复验的 Windows x64 类型与引用槽描述，再与执行层验证 C03。精确匹配一个 .NET 10 实现，引用程序集只作反例。验证绑定描述不授予执行任意 BCL 成员的能力。范围外有完整类库、原生 ReadyToRun 执行、跨补丁兼容、布局迁移和跨目标复用。

## 前置与现场

从仓库根运行 `python scripts/check_docs.py`，预期退出 0 并报告 `Docs OK`。遵循[内核](../../src/AGENTS.md)、[适配层](../../src/bcl/net10/AGENTS.md)和[测试](../../tests/AGENTS.md)指令。确认 [TASK-003](003-loader.md) 的 PE、Tables 和 Image 已有源文件。独立布局测试还需要 [GC](../design/006-gc.md) 的 Heap、Frame 以及[参考样例](../examples/Probe/Program.cs)。TASK-004 的调用与执行栈进入 C03 联验。

按[开发指南](../development/DEVELOPMENT.md)准备 Python、x64 MSVC 与 .NET 10 SDK。安装与 SDK 10.0.302 配套的 Microsoft.NETCore.App 10.0.10 win-x64 运行时和同补丁参考包。脚本在 PATH 中 dotnet 所在目录查找 shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll 和 packs/Microsoft.NETCore.App.Ref/10.0.10/ref/net10.0/System.Runtime.dll。缺件时中止测试。源码快照起点为 `3b234c8` 加同轮未提交文件。

## 文件与契约

- [CoreLib](../../src/bcl/net10/corelib.h) 由 VM 所有者在执行前独占调用。activate 只在调用期间借用不可变字节，先验目标、目录和[摘要](../../src/base/sha256.cpp)，再用 [PE 与元数据](../../src/bcl/net10/corelib.cpp) 逐项核对。成功发布只读内建描述。失败后保持原状态，调用方必须检查本次返回值。解析异常携带文件偏移，分配失败交由外层转译。
- 锁定 16,033,576 字节，SHA-256 为 `76a49f17e83f613bc8a5b55fc98830b764e7838265aacbdbcc8f46707f80a3c9`，MVID 为 `6f2a68df-033f-46e3-8d3a-5043489dbfb7`。程序集版本 10.0.0.0 不区分维护补丁。散列只验证一致性，输入来源由宿主保证。
- [业务类型](../../src/bcl/net10/class_layout.cpp) 接收已验证的 Image 和完整 TypeDef token。基类限定 System.Runtime 10.0.0.0、公钥标记 b03f5f7f11d50a3a、无区域性的 System.Object 引用。仅支持直接派生的顶层、非泛型、无初始化器的自动布局类型和普通 i32、object 实例字段。按声明顺序自然对齐，偏移从 GC 负载起算，引用槽为 8 字节。保留 MVID、程序集、类型、基类、位宽、大小、对齐、字段、引用图和初始化信息。布局由 NovaCLR 定义，未借用微软 VM 对象头。
- 只读绑定按声明类型、名称、完整 MethodDef 签名匹配。Object 的无参构造函数必须仅含 ret。Math.Floor 的 double 重载用于校验 InternalCall 目录。ReadOnlySpan 的 byref 需要栈上的所属对象根，禁止作为普通堆引用解释。C04 额外依赖 TASK-007 的闭合类型和成员引用检查。无公开 ABI 改动。

## 实施顺序

1. 初始快照缺少 CoreLib 入口，引用头时无法编译。先通过独立 PEReader 检查安装包的模块、基类、实例字段、签名和 Object 构造体。
2. 验证 SHA-256 标准向量、实现字节和类型目录。错误目标、缺失成员和错位布局必须在发布前返回。
3. TASK-003 提供表读取，按业务 TypeDef 生成自有布局。TASK-006 以该布局验证根存活、写入保护和清扫。
4. [执行层](../../src/vm/objects/execute.cpp) 解析真实 newobj、dup、构造链、属性与字段访问。C03 覆盖负值、区间内和上限外值及更改 setter 常量的变体。独立字段读写不能替代这一步。

## 验收与失败

| 用例 | 断言 |
| --- | --- |
| B01 摘要与来源 | 空串、abc、56 字节和百万字节标准摘要正确。实现尾部翻转一位、截断、引用程序集均返回 Identity，32 位返回 Target |
| B02 身份与布局 | 同名 OperatingSystem 错基类返回 Identity，错字段、偏移或缺字段返回 Field，引用槽从 16 改为 8 返回 ReferenceMap，初始化状态变化返回 Initializer |
| B03 绑定与恢复 | 缺 InternalCall、错构造签名返回 Binding。失败时无新类型或绑定。恢复正确包后能区分重载和声明类型，随后失败不会销毁已验证目录 |
| B04 业务类与根 | 错 token、未激活时保留输出哨兵。Meter 仅含一个 i32 槽，偏移 0。改原始字段签名为 object 后变为 8 字节、偏移 0 有引用槽，拒绝旧布局。改 AssemblyRef 公钥标记返回 Identity。压力分配后仍能读回写入值，OperatingSystem 仅通过引用槽保活 Version，引用位置拒绝整数写入，撤销帧后全部释放 |
| B05 C03 | [对象测试](../../tests/objects/object_test.cpp) 在原生执行层调用 [ViaField](../examples/Probe/Program.cs)，输入 -2、4、11 得 0、4、10，setter 上限改为 6 后 11 得 6。每次各分配、基类构造、标量调用、写、读一次。至少 6 次全量回收后弹栈，再收集归零。损坏 getter 字段或构造链须在分配前返回 3。12 步预算应在 Clamp 返回 7，清帧后仍能成功执行 |

## 复验命令

在根目录的 x64 Developer PowerShell 执行以下命令。

```powershell
python tests/bcl/verify_corelib.py
```

[脚本](../../tests/bcl/verify_corelib.py) 在新目录编译参考 DLL、C++17 [布局测试](../../tests/bcl/corelib_test.cpp)与对象测试，不调用参考程序。打印三个输入摘要，出错退出非零并保留临时目录。成功应退出 0 并显示 `TASK-005 hash, CoreLib, layout and GC checks OK` 和 `TASK-005/006 C03 object execution OK`。

2026-12-18 作者自检，Windows x64，MSVC 19.44.35229，C++17，/O2 /DNDEBUG /W4 /WX，.NET SDK 10.0.403 编译 net10.0、C# 14 的 Release 输入。首次编译遇到 C2660，PeView::method_body 新增异常类型表计数。补传 TypeRef、TypeDef、TypeSpec 数量后 B01–B04 通过。对象执行维护者单独链接验证 B05 后，上述脚本在新目录联跑 B01–B05 退出 0，两个 OK 均出现。使用的 Probe SHA-256 为 `e54e82e91e92b82bd44d361655c24d67360954b2e771307cb942cdb5e97f41d2`，引用程序集 SHA-256 为 `11e8fdc3cc3833689890cb3b1147b255dba12f53a88736bc0c9bf45afdb8ba11`。未进行独立接手抽验。

## 交付与撤回

随运行库交付适配层、散列实现与上述测试源码。接手者先复跑脚本，再检查 C03 和 TASK-007 共享的类库身份匹配。对象执行仅在内部接口验证，未覆盖通用虚派发、对象控制流、公开 ABI 或跨平台。回滚时停用该补丁的类型与绑定，销毁相关上下文，在干净构建目录恢复配套的实现和测试。共用散列由元数据和 AOT 消费，保留其他任务的调用依赖。
