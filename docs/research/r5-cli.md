# R5 再审查：从合法 CIL 到可执行方法

## 结论与适用范围

2026-12-30。基线为 [preview-02 的 Windows x64 原版输入和安装库](../evidence/kernel-r8.md)，不含后续隔离增量。保留单一内核、唯一 C 入口 `ncr_query`、微软 .NET 10 原版 IL、受检表示与统一 VM 帧。改变一项关键责任分配。**普通托管方法的写入、返回借用和可能副作用，由方法体、闭合类型和所有合法控制流共同决定。** 只有运行时必须提供的服务、框架私有布局和获准的内建操作才需要按受信身份适配。两类证据相互独立。

[R5 实施顺序](../tasks/077-r5-closure.md)以 [ADR-0029](../adr/0029-call-obligations.md)、[ADR-0030](../adr/0030-cli-summaries.md) 和 [ADR-0031](../adr/0031-runtime-boundaries.md) 为准。下文是研究依据，不授予额外执行能力。

## 1. 从调用者能观察的结果反推约束

给定同一封闭输入和初始状态，宿主可以区分返回、托管异常、执行前拒绝、运行中止。程序还能观察写入次序、对象同一性、初始化、筛选和清理顺序。另一个线程、回调与 GC 可以观察保活与交付时机。只比较最终整数会把这几种路径混在一起。

1. 若把未被选择的所有实现都准备成可执行代码，合法的接口调用会承担整个类库的依赖与资源消耗。若把所有失败都推迟到执行，固定缺件就可能晚于用户的第一次写入。需要分别回答“指令是否合法”“目标是否确定”“执行该边还缺什么”。
2. 仅凭一个形参被标记为 out，无法知道未知 DLL 是否先读取地址、只写某个字段、在一个分支早退或把借用交给另一个对象。仅凭某次测试没有进入冷分支也无法证明分支不可达。
3. 任何允许改写、延后和省去物理工作的条件，必须能够在调用者替换、程序集重排、后端切换、GC 和异常时重新验证。找不到证明时保留真实操作，若原操作也无法执行，按相应阶段报告失败。

## 2. 基线及可反驳的假设

在 preview-02 的仓库源副本中，`src/prepare/managed_plan.cpp` SHA-256 为 `7d10dfd158752082ee035624b5f5b37c141b9a6ad64795d41d60b5671fc5605d`，1,435 行，直接包含 26 个 net10 头。1087 行附近将配置、整数解析、Span、资源、字典的判定写入一个 `writes_last_argument`。原 `src/bcl/net10/configuration_facts.cpp` 摘要为 `dd46a6d501f54b367343ccecf3d83f316f0866b60dd8e54705c79a59318ee5a2`，156 行起 `integer_parser_writes_out` 依赖解析器及其调用者的定义标记、方法规格、位置和方法体形状。原 `src/il/verify.cpp` 消费这个布尔量时只考虑栈顶的最后一个 byref 实参。实参顺序变化、等价的另一段用户 IL、多个 out 或一项别名均需要更一般的证明。

```powershell
# 以对应版本 sources 为当前目录。$log 指向 TEST-050 三件组 Release/observations.jsonl
$p = 'src/prepare/managed_plan.cpp'
Get-FileHash $p,src/bcl/net10/configuration_facts.cpp,$log
(Get-Content $p).Count
(Select-String '^#include "bcl/net10/' -Path $p).Count
$sites = Select-String -Path src/bcl/net10/*.cpp,src/bcl/net10/*.h -Pattern '0x06[0-9a-fA-F]{6}' -AllMatches
($sites | Group-Object Path).Count
$sites.Count
@($sites.Matches).Count
$rows = Get-Content $log | ConvertFrom-Json
$rows | Group-Object verdict | Select-Object Count,Name
$refused = @($rows | Where-Object verdict -eq rejected)
$refused | Group-Object phase,steps,effects,health,disposition | Select-Object Count,Name
$refused | Group-Object diagnostic | Sort-Object Count -Descending | Select-Object Count,Name
$refused | Group-Object failure_image,token,il | Sort-Object Count -Descending | Select-Object -First 12 Count,Name
```

22 个文件、159 行、179 次文本匹配。数字包含必要的元数据认证及测试线索。删除所有常量会损坏服务身份检查。衡量改进用“新增独立用户 DLL 能否不改适配层运行”“改变实参、位置和控制流时能否保留正确答案及拒绝”，行数只用于定位。

三件组 Release 原始 JSONL 摘要为 `10282b4df61f0258f9faa917aef8f1dd36f93f0f43704307c2799b05ac729183`，复跑命令见 [R8 证据第 4 节](../evidence/kernel-r8.md)。1,436 个正例中 944 匹配，492 拒绝，另有 84 个负控。492 条均为阶段 8、零步、零效果、健康和处置各为 1。诊断分母按请求计数，同一根因会影响许多请求。

| 首拒类别 | 条数 | 先区分什么 |
| --- | ---: | --- |
| 未授权服务 | 226 | 其中 146 条落在 CoreLib `06003a16 IL_0028`。查明为什么需要该边、内建定义和真实值来源。不能按次数直接授权 |
| 未找到程序集身份 | 60 | 区分缺输入、转发错误、版本和目标不匹配。AssemblyRef 不按 MethodDef 解码 |
| 签名修饰符 | 58 | 准确保留原始修饰位置、参数和返回值，区分匹配条件与可执行语义 |
| 继承布局 | 30 | 父类有效载荷、尾部填充、对齐和 GC 图各自核验 |
| 委托私有存储 | 28 | 真实目标、绑定形态、接收者、调用列表和对象所有权 |
| byref-like 返回 | 20 | 所有者、存储区域、权限和返回路径 |
| 未初始化局部地址 | 20 | 写前读取、完整写入、异常出口和别名 |
| RVA | 15 | 真实字段、只读窗口、生命周期和元素布局 |
| 字段存储、字符串构造、字符串只读源、数组元素类型 | 10 + 10 + 10 + 5 | 借用、发布与名义元素类型分别举证 |

同一输入前后逐行对照。拒绝位置从 A 移到 B，只能证明已通过 A。错误映像、标记种类、IL 偏移和物理文件偏移分别保存，不能假设它们都指向同一方法体。新增隔离合并实验还在 88 个 Release CTest 中失败一项，`kernel.dictionary_borrow` 于 `0600a331 IL_000e` 报 `Unverified optional span reference`。不把该版本的成功数并入基线。

## 3. 从规范到两个运行时

规范依据为 [ECMA-335 第六版](https://ecma-international.org/publications-and-standards/standards/ecma-335/) 的 I.8、I.12、II.15、II.22、III.1.8、III.2 与 III.3，[.NET CLI 增补](https://github.com/dotnet/runtime/blob/v10.0.14/docs/design/specs/Ecma-335-Augments.md)以及 [C# 变量与确定赋值](https://learn.microsoft.com/en-us/dotnet/csharp/language-reference/language-specification/variables)。参数属性与签名修饰符地位不同。C# 编译器允许调用者在正常返回后视 out 为已赋值，任意 CLI 映像仍须独立验证。验证器必须处理控制流合并、异常区域、前缀和位置的类型一致性。CLI 的合法性、规范定义的可验证性和本产品已支持的操作分别判定。

源码复核固定为 LeanCLR CoreCLR Minimal [f8cd639e0d871f851b5481a8755dece3aa661716](https://github.com/focus-creative-games/leanclr/tree/f8cd639e0d871f851b5481a8755dece3aa661716) 和 dotnet/runtime [v10.0.14](https://github.com/dotnet/runtime/tree/v10.0.14)。下表链接直接指向该修订的函数。仅作源码比较，未以 LeanCLR 执行本地样例。微软进程只产生独立参照。ILVerify 是独立验证工具，不能等同于 CoreCLR 所有执行模式的准入行为。

| 问题 | LeanCLR 源码观察 | CoreCLR 源码观察 | NovaCLR 取舍与证伪点 |
| --- | --- | --- | --- |
| 准备时机 | [进入解释帧](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/machine_state.cpp#L325-L374)按方法取得解释产物。[转换器](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/transformer.cpp#L3190-L3222)将调用变成具体操作 | [入口准备](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/prestub.cpp#L2134-L2230)和[元数据令牌解析](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/jitinterface.cpp#L855-L966)有各自的时机和上下文 | 分离可证明的固定目标、运行时选择和发射。用“先写再调用缺件”反驳无条件延迟方案 |
| 栈类型、写入和返回 | [调用操作选择](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/transformer.cpp#L1132-L1207)区分方法、内建和构造。此处没有给出未知用户方法正常出口的写入证明 | [ILVerify 调用检查](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/tools/ILVerification/ILImporter.Verify.cs#L1539-L1638)、[返回和合流](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/tools/ILVerification/ILImporter.Verify.cs#L1865-L2015)对签名、位置、借用和栈状态分层处理 | 从闭合 IL 求摘要，跨调用消费。不能以一个元数据位、调用者 Token 或直接复制某工具的返回假设替代。测试写前读、两出口只写一路和异常中读取 |
| 类型、布局和递归 | [闭合类驻留](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/generic_class.cpp#L36-L66)与[字段尺寸及布局](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/metadata/layout.cpp#L13-L139)分工 | [完成依赖](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/methodtable.cpp#L4434-L4585)、[实例布局](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/methodtablebuilder.cpp#L8129-L8210)与[显式布局的 GC 图](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/methodtablebuilder.cpp#L9375-L9422)各有检查 | 精确实例、存储、访问路径和初始化分别发布。用递归接口缺约束、布局重叠、同宽签名和跨目标偏移证伪 |
| 调用和委托 | [约束调用](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/interp/transformer.cpp#L1367-L1418)和[实际槽查找](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/vm/method.cpp#L83-L171)处理解引用、装箱和接口变体 | [调用信息](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/jitinterface.cpp#L4919-L5082)、[虚调用解析](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/virtualcallstub.cpp#L1843-L1919)和[委托绑定](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/comdelegate.cpp#L996-L1110)保留不同责任 | 绑定返回声明、接收动作、候选与尚未满足的条件。不可按首次命中的实现推断永远写入。用同站点 A、B、A 与异常中断多播验证 |
| 服务和恢复 | [CoreLib 适配注册](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/bcl/coreclr-net10/registrations.cpp#L22-L54)和[预生成模块登记](https://github.com/focus-creative-games/leanclr/blob/f8cd639e0d871f851b5481a8755dece3aa661716/src/runtime/metadata/aot_module.cpp#L20-L48)将运行时入口独立列出 | [FCall](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/ecall.cpp#L292-L351)、[QCall 表](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/qcallentrypoints.cpp#L75-L115)、[异常分派](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/exceptionhandling.cpp#L550-L657)与[制品修正](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/readytoruninfo.cpp#L1252-L1262)职责分离 | 登记、使用资格、实际进入和完成四份证据。仅在专用边界验证操作形态。两后端共享同一解释，不允许漏依赖、首错后回退或重复计费 |

## 4. 三个真实路径如何裁决

- [Array.Fill](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Array.cs#L1486-L1524) 先比较起点和剩余容量，再决定是否逐元素存储。必须保留无符号边界、前一个检查支配后一个减法以及数组协变。空范围可以不写，非法起点即使计数为零也要抛出正确异常。简单按长度消除整个调用会丢失该异常。
- [List 的容量变更](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Collections/Generic/List.cs#L97-L128) 中读到同一接收者的正数长度才复制。通用关系事实可在无别名写入、无未知调用、无并发改写的区间内复用。再插入可能写入该字段的用户调用就必须放弃该结论。只认方法名或同一字段令牌会错误地合并两个对象。
- [SharedArrayPool.Rent](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Buffers/SharedArrayPool.cs#L27-L92) 涉及事件源、线程静态、弱关系、数组身份和 [Unsafe 的原生语义](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Runtime/CompilerServices/Unsafe.cs#L52-L94)。需要分别验证资源异常支路为何可达和实际数组转换的所有者。改变事件源或[资源路径](https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/SR.cs#L19-L105)会改变程序观察。只有默认配置的真实对照计入 R5，修改配置的差分仅用于定位。

## 5. 可选方案与代价

整图穷举在开放接收者和递增泛型处失去界限。逐帧首次触达才验证破坏固定缺件的零效果承诺。按实现版本维护普通方法的特例表无法迁移到改写的用户 DLL。选用有界的声明验证、单调的跨方法摘要和显式运行时守卫。付出的成本为固定点迭代、证明存储和根图精化。记录每轮方法数、工作量、峰值内存、首次与暖调用、守卫未命中和真实执行次数。达到上限必须区分预算失败和语义不支持。没有排除错误的证据就暂缓相关能力，不以默认配置之外的成功代替。
