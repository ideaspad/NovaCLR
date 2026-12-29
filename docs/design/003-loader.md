# DESIGN-003 PE 与 CLI 解析

[REQ-003](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-003](../domain/business-rules.md) · P1

在[原版 BCL 第一阶段](../evidence/bcl-phase1.md)中，签名解析器允许 PTR 后的 TypedReference，仍将其排除在标量执行范围外。对 RVA 为零的静态方法，加载器按 CustomAttribute 的父方法、构造函数所属类型和程序集、UnsafeAccessorKind 签名及特性数据识别受支持的声明。仅 CoreLib 的已识别身份允许使用本地构造函数。合法无体声明不生成可执行入口，普通方法缺体继续返回 3。此处不解析访问器目标。

## 1. 需求背景

标准 DLL 需要按真实表结构定位方法。

## 2. 目标

从字节解析类型与签名，无路径或 token 特判。

## 3. 非目标

不实现通用程序集探测、动态加载或执行整个 Main。

## 4. 当前基础

[映像解析](../../src/metadata/image.cpp)组合受检节映射、表与签名。[宿主](../../src/host/loader.cpp)经[注册表](../../src/vm/registry.cpp)发布只读结果。

按 [TASK-003 实施单](../tasks/003-loader.md)复验 DLL 输入释放、静态 i32 签名、重载和失效句柄。取得方法句柄后，可达 IL 的控制流与栈验证由[解释器](004-interpreter.md)负责。

## 5. 总体设计

分离结构校验、模块发布与方法解析。先验证容器，再按需要解码入口。

## 6. 详细设计

- **数据模型**　只读映像保存节映射、堆切片、表行数、索引宽度及方法区间。偏移用剩余长度校验。
- **接口**　`novaclr_load` 复制后校验，`novaclr_resolve` 按完整签名查找。
- **流程和状态**　验证 PE → CLI 头 → 流 → 表宽 → 受检索引 → MethodDef → 方法头与代码范围。
- **失败、提交与并发**　失败丢弃临时表。无匹配返回 4，非法结构返回 3。上下文就绪时在所有者线程发布。

[方法身份实验](../research/dhe-experiments.md)表明 Token 只能结合所属模块解释。解析记录保留原始行号、IL 偏移和完整签名所指向的作用域，方便后续跨构建重绑定。不在 M1 引入补丁逻辑。

### 从 TASK-002 接手

- 先复跑[上下文 H08](../tasks/002-context.md)，核对 `novaclr_load` 与 `novaclr_resolve` 复用上下文资格、线程、诊断和输出提交逻辑。第一条正例建立成功加载、释放原始字节、解析 Clamp、销毁的链，暂不调用方法。
- 用 [Probe 工程](../examples/Probe/Probe.csproj) 和[源码](../examples/Probe/Program.cs)在独立目录按 Release 构建。`--probe` 会自动清理临时目录，需保存 DLL 时使用[兼容计划中的手工构建](../product/compatibility.md)。保留 SDK、哈希和方法体位置。
- 输入空指针或零长度返回 2。结构损坏返回 3。签名有效但无匹配返回 4。失败时输出哨兵保持原值，已加载的有效映像仍能解析。方法体不在当前可执行子集与映像损坏分别记录。
- 交给 TASK-004 的是由上下文持有的只读映像、受检方法体范围、声明签名和 IL 偏移。不要暴露被释放的宿主指针。[加载测试](../../tests/metadata/loader_consumer.c)只引用六个公开符号，不调用 `novaclr_invoke_i32`。

## 7. 影响范围

src/metadata、src/vm 与测试映像。VM 不依赖文件系统路径。

## 8. 风险与应对

错误的 RVA 映射和堆宽会定位到错误方法，使用不同规模和同名重载映像交叉检查。

## 9. 测试方案

[TEST-003](../development/acceptance.md)　截断映像返回 3，错误签名返回 4，不出现新可用句柄。按[测试规范](../development/TESTING.md)保存失败样本。

## 10. 迁移与回滚

清空未发布的解析结果。缓存升级后从原 DLL 重建。

## 11. 实施顺序

[TASK-003](../tasks/TASKS.md)　实现有界视图与节映射 → 解码元数据与签名 → 对照方法体并验证拒绝路径。

## 12. 验收

给定输入包含重载和未使用的类库方法，加载、释放输入并解析 Probe.Clamp 的完整签名，要求成功取得正确句柄且无需执行 Main。
