# ADR-0033 确定性纯软件 SIMD 与 System.Numerics 数值语义

## 状态

Accepted

2027-01-01 项目负责人基于同源冻结基线 **`b428688`**（`final15b`）正式批准采纳本决策（**Option A**）：在 Windows x64 与 Wasm32 单内核上，为 `System.Runtime.Intrinsics.Vector64<T>`、`System.Runtime.Intrinsics.Vector128<T>` 以及 `System.Numerics` 向量、矩阵、四元数与平面类型实现确定性、IEEE-754 逐位一致的纯软件数值语义。`Vector64/128/256/512.IsHardwareAccelerated` 与 CPU 指令集 `IsSupported` 探针严格维持 **`false`**；公开 C ABI（[include/novaclr/api.h](../../include/novaclr/api.h)，`af03ea36...`）零变更，唯一导出仍为 `ncr_query`；零 OS 依赖；全部目标类型均为普通非终结非托管值类型，与 R0 至 R9 及 R6 静态 AOT（子方案 B-1 `protocol = 3` / `NCB1` `0u`）完全兼容。

## 日期

2027-01-01

## 背景

在 Wave 12 同源冻结基线 `b428688`（`final15b`，[R5–R9 同源基线](../evidence/kernel-r5.md)）上，三批 `surface` 差分已达 `4,348 / 8,170 MATCH`（`1,480` 个 `direct_all_match`）。余下 `1,100` 条非 ADR-0032 拒绝中，最大通用数值阻塞簇（417+ 条调用，包括 `0600562E`/`5095`/`5096`/`562D`/`5093`/`5094`/`507D`/`2DC8`/`146B` 等）集中于 CoreLib 的 `Vector64<T>`、`Vector128<T>` 与 `System.Numerics`（`Vector2`、`Vector3`、`Vector4`、`Quaternion`、`Plane`、`Matrix3x2`、`Matrix4x4`）内建操作。

在 .NET 10.0.14 实现中，上述类型的大多数算法已作为原版托管 IL 编写于 `System.Private.CoreLib`，仅在标量元素构造、按通道算术、比较、位操作、重解释及向量几何变换边界依赖运行时 `[Intrinsic]` 语义。当前单内核尚未对这些内建提供纯软件语义，且固定向量布局与堆对齐仍存在 `pointer_bytes == 8` 与 `alignment <= 8` 的保守限制，导致 Windows x64 与 Wasm32 均在准备期拒绝。与此同时，历史兼容研究分支的向量尝试（见 [DESIGN-013](../design/013-compatibility.md)）明确不承诺跨平台逐位一致，亦不能作为单内核授权依据。

## 决策目标

1. **确定性与跨目标逐位一致**：同一受检程序集在 Windows x64（Debug/Release）与 Wasm32（Node/Chrome）上产生逐位相同的 IEEE-754 与整数通道结果，与 .NET 10.0.14 参照（软件回退语义）严格对齐。
2. **严格遵守原版 IL 与服务边界**：继续遵循 [ADR-0008](0008-bcl-il.md) 与 [ADR-0031](0031-runtime-boundaries.md)，普通托管逻辑保留原版 IL，仅在真实 `[Intrinsic]` 边界提供经认证的纯软件服务，严禁借放宽通用 `ReinterpretByRef`/`ReadonlyBytes` 或篡改硬件探针绕过约束。
3. **零 ABI 破坏与零 OS 依赖**：保持 [include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）与唯一公开导出 `ncr_query` 100% 不变；不引入任何平台系统调用、硬件指令集检测或隐式线程/终结能力。
4. **R0–R9 与 R6 静态 AOT 一体化**：所涉类型均为普通非终结非托管值类型，统一适用于 R0 至 R9（`seal`、`seal_static`、`seal_profile`），维持 R6 子方案 B-1 非终结见证与步数/预算计量不变。

## 备选方案

1. **维持现状（拒绝所有 SIMD 与 `System.Numerics` 向量内建）**：零实现成本，但使游戏宿主高频使用的 `Vector2`/`Vector3`/`Vector4`/`Quaternion`/`Plane`/`Matrix3x2`/`Matrix4x4` 及 CoreLib `Vector64<T>`/`Vector128<T>` 数值路径长期阻塞，无法回应 [REQ-034](../product/PRD.md) 与 `surface` 417+ 条纯数值缺口。
2. **直接发射目标硬件 SIMD 指令（SSE/AVX/AVX-512/Wasm SIMD128）并开放 `IsHardwareAccelerated = true`**：引入多套平台代码生成后端、运行时 CPUID 探测、硬件 FMA/NaN/FTZ 跨架构分歧以及 `SpanHelpers` 向量搜索分支激活，显著扩大验证与安全面，违背“正确性先于速度、跨目标可复现”原则。
3. **采纳确定性纯软件 SIMD 语义（Option A）**：保持 `IsHardwareAccelerated == false` 与 CPU ISA `IsSupported == false`，为 `Vector64<T>`、`Vector128<T>` 及 `System.Numerics` 向量/矩阵/四元数/平面提供按通道定义的确定性 IEEE-754 纯软件实现，统一复用 [FloatingEnvironment](../../src/base/floating.h) 隔离宿主 MXCSR 状态，并保持双目标布局、步数预算、GC 根与 R6 静态 AOT 一致。

## 最终决策

采纳第三项（**Option A**），自基线 **`b428688`**（`final15b`）起在单内核中实施以下约束：

1. **覆盖范围与闭合类型白名单**：覆盖 `System.Runtime.Intrinsics.Vector64<T>`（8 字节）、`System.Runtime.Intrinsics.Vector128<T>`（16 字节）以及 `System.Numerics` 的 `Vector2`（8 字节）、`Vector3`（12 字节）、`Vector4`（16 字节）、`Quaternion`（16 字节）、`Plane`（16 字节）、`Matrix3x2`（24 字节）、`Matrix4x4`（64 字节）。`Vector64<T>` 与 `Vector128<T>` 的闭合元素类型 `T` 严格限定为 .NET 10.0.14 `IsSupported` 的 12 种基元非托管类型（`byte`、`sbyte`、`short`、`ushort`、`int`、`uint`、`long`、`ulong`、`nint`、`nuint`、`float`、`double`）；严格拒绝任何引用类型、函数指针或含函数指针结构体（`0x1b`）、非托管指针（`0x0f`）、`ByRefLike`、`bool`、`char`、`decimal`、未单独验证的 `Half` 及任意用户自定义结构体。
2. **硬件加速探针严格维持 `false`**：`Vector64.IsHardwareAccelerated`、`Vector128.IsHardwareAccelerated`、`Vector256.IsHardwareAccelerated`、`Vector512.IsHardwareAccelerated`、`Vector.IsHardwareAccelerated` 与全部平台 ISA（`X86.*`、`Arm.*`、`Wasm.*`）的 `IsSupported` 探针在类型查询、常量折叠、只读跨度分析与运行期执行中一律保持 **`false`**（`0`），绝不隐式激活 `SpanHelpers` 硬件 SIMD 捷径或平台专属内建。
3. **确定性 IEEE-754 纯软件语义与 MXCSR 隔离**：所有浮点通道运算必须在 x64 侧由 [FloatingEnvironment](../../src/base/floating.h) 包裹（强制标准 IEEE-754 MXCSR `0x1f80u`：舍入到最近偶数、禁用 FTZ/DAZ、屏蔽浮点异常，并在退出前恢复宿主原 MXCSR），在 Windows x64 与 Wasm32 上采用统一的纯软件 IEEE-754 规则处理 `NaN`、`-0.0`、`+0.0`、`Min`/`Max`、`Sqrt`、`Fma`、舍入与整数回绕/饱和/移位，确保双目标逐位一致并与 .NET 10.0.14 参照一致。
4. **跨目标布局、对齐与内存边界安全**：Windows x64（`{8, 8}`）与 Wasm32（`{4, 8}`）须分别对照 .NET 10.0.14 对应位宽参照核验 `Vector64<T>`、`Vector128<T>`、`System.Numerics` 结构体、数组元素步长、装箱载荷及作为类/结构体字段的布局与对齐，消除 `pointer_bytes == 8` 与 `alignment <= 8` 的无效硬阻断而不破坏堆块与局部槽对齐不变量。`Vector3`（12 字节）与 `Vector128<float>`（16 字节）之间的转换（如 `AsVector128`/`AsVector128Unsafe`）必须严格只读/只写 12 字节并对第 4 通道填零（`0.0f`），绝不对 12 字节存储越界读取 16 字节。
5. **受检 `ByRef` 访问与反篡改不变量**：任何涉及 `ByRef` 的向量加载或存储服务（如 `Load`/`Store`/`LoadUnsafe`/`StoreUnsafe`）必须完整校验字节窗口边界（8 或 16 字节）、写权限（绝不绕过 `readonly_byref` 或 `ReadOnlySpan<T>`），并拒绝含托管引用、含函数指针、零暂存窗口或原始字节重解释的目标存储。严禁为支持向量转换而放宽通用 `ReinterpretByRef`、`ReadonlyBytes` 或泛型 `MemoryMarshal.Cast`。所有新增向量服务必须登记到受认证服务目录、`!plan.instances` 拒绝表与发布期 `service_available` 二次校验中，保持原始步数扣费与预算中断语义。
6. **零 ABI 变更、零 OS 依赖与 R6 静态 AOT 兼容**：保持 [include/novaclr/api.h](../../include/novaclr/api.h)（`af03ea36...`）逐字节不变、公开导出仅 `ncr_query`、不新增链接依赖（`Threads::Threads;bcrypt` 不变、Wasm32 零额外导入）。因所有目标类型均为不含托管引用且非终结的值类型，可直接工作于 R0 至 R9 全部宿主模式及 R6 静态 AOT（保持 `protocol = 3`、`NCB1` `0u` 非终结见证与 `ncr_aot.exe` 子方案 B-1 不变）。
7. **显式排除项**：本决策不批准硬件 SIMD 指令发射、不批准 `Vector256<T>`/`Vector512<T>` 算术扩展（保留既有 `IsHardwareAccelerated == false` / `IsSupported` / `Count` 语义）、不批准平台 ISA 内建、不批准原始非托管指针（`T*`）重载，亦不放宽 R0–R8、R9、`ADR-0032`、`PinningRequired`、`ComInteropRequired` 或 `0x0600058A` 环境变量的既有封闭边界。

## 决策理由

游戏与通用数值代码对 `System.Numerics` 与 `Vector64<T>`/`Vector128<T>` 有刚性需求，但跨平台确定性与可审安全性优先于硬件向量吞吐。通过保持 `IsHardwareAccelerated == false` 并以纯软件 IEEE-754 通道实现受认证内建，既可直接以原版 `.NET 10.0.14` IL 打通核心向量/矩阵/四元数运算与大量 `surface` 数值声明，又避免引入 CPU 特性分歧、隐式 `SpanHelpers` 捷径或 ABI/AOT 破坏。

## 正面影响

- Windows x64 与 Wasm32 共用同一套可审计纯软件向量实现，保证跨平台逐位一致与宿主 MXCSR 无污染。
- 全部向量与几何类型为普通非终结值类型，天然兼容解释器、R6 静态 AOT、精准 GC、R7 协作暂停与 R9 受控配置，无需修改 `api.h` 或新增外部依赖。
- 可使用独立 `.NET 10.0.14` 差分用例、边界/只读/函数指针负控与双目标对齐检查逐项取证。

## 负面影响

- 纯软件按通道执行的性能低于原生硬件 SIMD 指令；不得据此向宿主宣称硬件向量加速性能。
- 需同步维护 `Vector128<T>` 在 Win-x64 与 Wasm32 上的对齐、装箱与数组载荷一致性，以及所有新增向量内建的静态/发布期双重认证与反篡改测试。

## 适用范围

适用于单内核 Windows x64 与 Wasm32 目标的 R0 至 R9 全部宿主模式与 R6 静态 AOT（解释与混调）。不改变 R0–R8 与 R9 之间的权限隔离，不改变既有 `api.h` 契约。

## 重新评估条件

当未来需要开放 `IsHardwareAccelerated = true`、引入平台硬件 SIMD 代码生成（SSE/AVX/AVX-512/Wasm SIMD128）、支持 `Vector256<T>`/`Vector512<T>` 算术、引入原始非托管指针 `T*` 向量重载，或允许跨架构放宽逐位一致保证时，必须另立新 ADR 重新评审并补齐跨平台差分与安全证据，不得突破本决策第 1 至 7 条边界。

## 关联文档

[REQ-034](../product/PRD.md) · [BR-034](../domain/business-rules.md) · [ADR-0008](0008-bcl-il.md) · [ADR-0018](0018-managed-memory.md) · [ADR-0024](0024-static-aot.md) · [ADR-0028](0028-target-execution.md) · [ADR-0031](0031-runtime-boundaries.md) · [DESIGN-013](../design/013-compatibility.md) · [DESIGN-032](../design/032-target-execution.md) · [DESIGN-035](../design/035-runtime-boundaries.md) · [FloatingEnvironment](../../src/base/floating.h) · [公开头](../../include/novaclr/api.h) · [TASK-034](../tasks/TASKS.md) · [TEST-034](../development/acceptance.md) · [R5–R9 同源基线](../evidence/kernel-r5.md)
