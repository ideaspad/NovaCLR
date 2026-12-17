# 方法差分与 Wasm 入口实验记录

2026-12-17 · Windows x64 · [调研与取舍](dhe-review.md) · [实施设计](../design/012-dhe.md) · [验收](../development/acceptance.md)

附件给出了 Tick → Damage → Armor 的业务向量，只有文字随本次请求送达。原文指向另一环境的 demo.html 与 dhe-lab.zip，本次没有取得其文件，不能验证原型源码、浏览器交互、后端计数或其 DLL 导入器。以下是工作区内独立编写的两个实验。两项均未启动 NovaCLR。

## 复现

从仓库根执行。第一个实验使用 Python 标准库调用 .NET 10 SDK，第二个仅需带 WebAssembly 的 Node.js。两项可单独运行，不修改现有基准和 ABI。

```powershell
python docs/examples/DheStudy/run.py
node docs/examples/DheStudy/table.mjs
```

| 实验 | 输入与实施 | 可观察断言 |
| --- | --- | --- |
| .NET | [驱动](../examples/DheStudy/run.py)分别构建四份同名 [Rules](../examples/DheStudy/Variant/Rules.cs)，[读取程序](../examples/DheStudy/Program.cs)检查方法体，在隔离的 AssemblyLoadContext 中调用 | 每个版本对闭区间 −500…500 的 1,001 个输入与代数期望比对，并断言原始 Token、字节与被调方之间的关系 |
| Wasm | [表项实验](../examples/DheStudy/table.mjs)构造并验证一个小型 Wasm 模块，两个 Tick 分别直接调用和经表调用 | 3 个阶段各 1,001 个输入，同时核对两条路径。追加错误签名检查和恢复检查 |

## 实验一 · 哪些差分会出错

SDK 10.0.302，微软 .NET 10.0.10，Release，net10.0，C# 14。四个库与检查程序均在独立临时目录构建，结束后清理。读取器只认本例的 9 字节 Damage 指令形状，检查后按模块解析 call 的 MethodDef。实际输出如下。

| 变体 | Damage Token | Damage 指令字节 | call 解析目标 | Tick(10) |
| --- | --- | --- | --- | ---: |
| BASE | 0x06000002 | 02185A28030000062A | Armor | 18 |
| MOVE | 0x06000003 | 02185A28010000062A | Armor | 18 |
| MULTIPLY | 0x06000002 | 02195A28030000062A | Armor | 28 |
| REBIND | 0x06000002 | 02185A28030000062A | Other | 28 |

- **误报**　MOVE 只把 Armor 移到前面，Damage 本身和调用目标的行号都改变。逐字节比较会扩大重编译集合。对本例重新绑定后，逻辑仍为 `2p − 2`。
- **漏报**　REBIND 改调 Other，同时调整方法顺序。`0x06000003` 在 BASE 指 Armor，在 REBIND 指 Other。直接比较原始指令或其摘要会错复用旧代码。新逻辑为 `2p + 8`。
- **偶然一致**　MULTIPLY 的逻辑为 `3p − 2`，恰好在 10 时与 REBIND 同为 28。在 0 时分别为 −2 和 8，单点结果甚至不能确认补丁改对了函数。
- **判定**　四份程序集共 4,004 个输入检查通过。该结果支持“解析引用后再比较”的设计。实验没有通用签名规范化器、内联依赖分析或运行中热替换。方法名索引只适用于本例无重载的类型。

## 实验二 · 更新表项究竟改变了什么

Node.js v26.8.1。模块有一个可写 funcref 槽、两份预编写的 Damage、一个 Armor、一个直接和一个间接 Tick，以及错误签名函数。两份实现都在同一模块中。入口切换仅通过 JS WebAssembly.Table.set 完成。

| 阶段 | 间接 Tick(10) | 直接 Tick(10) | 观察 |
| --- | ---: | ---: | --- |
| 绑定原实现 | 18 | 18 | 共同初值 |
| 指向三倍实现 | 28 | 18 | 直接调用仍命中旧实现 |
| 还原表项 | 18 | 18 | 只恢复后续路由 |
| 改放无参返回 i32 的函数 | 调用陷阱 | 未改动 | 写表成功，按 i32 → i32 间接调用时抛 WebAssembly.RuntimeError |
| 恢复原实现 | 18 | 未改动 | 恢复后可调用 |

**判定**　两条路径的 6,006 次主断言、签名陷阱与恢复断言通过。能写入 funcref 表不足以证明其满足调用点类型。发布前需由受信构建清单和实际桥注册信息交叉校验签名。直接调用、内联和缓存原函数的委托需要分别处理。

**限制**　这里没有 CIL → Wasm 编译器或解释器。两项实验之间没有 DLL 导入链，也没有执行器计数。Node 结果不能推导浏览器加载、Wasm32 CoreLib、设备内存和 Emscripten 发布优化后的表现。第一个实验使用微软编译器产物，SDK 改变指令形状时应复核字节和预期，禁止放宽校验让样本自动通过。

## 对 NovaCLR 的回归要求

待 P4 接入时保留四个样本和输入范围。另增加仅变 EH 区域、同名重载、闭合泛型、内联过的调用方、已缓存委托、多方法里一个不兼容等用例。核心断言是每次调用的实际后端、版本、调用次数、返回值和异常副作用同时正确。正式指标见[专项计划](../development/benchmark-cases.md)。
