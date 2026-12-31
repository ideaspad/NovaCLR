TEST-051 · Windows x64 指令编码分母与候选解释器运行记录

前置
使用 Python 3.11+、PowerShell 7、x64 MSVC 开发环境和独立 .NET SDK 10.0.403。
必须给出本次候选 novaclr.lib 及构建它的同一修订私有头。工具直接链接候选，
内部结构无跨版本 ABI 保证。默认从当前仓库 src 读取，源快照单独存放时增加
--source <含 src 的快照根>。Debug 库增加 --debug。仅支持 win-x64 10.0.14。
临时目录在输出目录的同级。以下是从仓库根对独立 Release 构建的示例。

    $dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
    $fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
    $work = Join-Path $env:TEMP ('nova-051-' + [guid]::NewGuid())
    cmake -S . -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
    cmake --build "$work/build" --target novaclr
    ./tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir "$work/ref"
    python -B tests/kernel/coverage/il/measure.py --runtime $fx --fixtures "$work/ref" --candidate "$work/build/novaclr.lib" --out "$work/report"
    python -B tests/kernel/coverage/il/test_measure.py "$work/report"

用未创建的目录重新执行 measure.py，增加 --require-complete 时有未执行编码即退出 3。
普通模式退出 0 只表示本轮核对成功。变更输入、缺件、计数不一致、载体结果或路径错误
均停止。不要合并不同候选或目标的行。变更补丁、编码目录或发布目标时重新建立基线。

分母与输出
1. Catalog.cs 在独立微软进程读取 System.Reflection.Emit.OpCodes 的公开编码，
   排除 Nternal 保留码。另加入 ECMA-335 第六版 III.2.2 中的 FE19 no.。
   依据 https://ecma-international.org/publications-and-standards/standards/ecma-335/
   和 https://github.com/dotnet/runtime/blob/v10.0.14/src/libraries/System.Private.CoreLib/src/System/Reflection/Emit/OpCodes.cs 。
   每个原始二进制编码一行。短长形式和宏分列，同码别名只计一次。219 个编码只定义
   指令表分母，没有穷举操作数、类型参数、前缀组合、异常路径或平台语义。
2. 按 tests/compat/il/win-x64-10.0.14.json 的摘要锁住实现 DLL 集合。
   微软 PEReader 和 tools/compat/il/Inventory.cs 对真实 IL 重新静态计数，只使用
   encoding、count、methods 和方法体总数。历史解释器分类不参与。微软进程不运行
   这些方法。候选独立解码同一批方法体，按原字节和前缀偏移逐编码核对计数。
3. opcodes.csv 的 frameworkMethods、frameworkOccurrences 是静态出现数。
   decodedFramework 只证明候选解码器在这些方法体中识别的数量。decodedShape
   是独立的编码边界检查，允许令牌和操作数占位，绝不提交这些字节作语义验证或执行。
4. checkedSites 按成功载体的实际受检 IR 位置计数。executedEvents 只计结果和
   位置检查通过后候选槽位解释器实际计费的原始 IL 事件。dllEvents 来自锁定的
   KernelCases.dll 与 Probe.dll。含同 Token 跨程序集 Clamp、Wrap、重复调用
   Statics 和两个闭合泛型 Bump 的真实栈事件。standaloneEvents 来自手写合法
   标量 IL 方法体，直接走候选验证、槽位编码与执行，跳过 PE 装载和公开 C 宿主。
   两种事件不代表框架方法已经执行。某次运行中的分支未命中位置绝不能计作执行。
   unsupportedAtSite 仅记有效载体的明确拒绝点。NOT_EXECUTED 可能是尚未试过，
   不能单凭此列判定运行时不支持该指令。
5. observed.tsv 保存原始静态解码结果、每个载体的 IR 偏移和实际执行轨迹，
   closed 与 invoke 记录保留闭合方法 ID、Token 和跨帧顺序。cases.json 保留输入、
   原 IL、分阶段位置、结果或首错。summary.json 保留目标、候选及输入摘要和缺项。
   test_measure.py 在该输出的内存副本定点破坏计数、路径、来源及结果并重放原件。
   出现异常请先核对 SDK、DLL 及候选摘要，从首个错误载体重建。不会自动回退或重试。

范围
这组试验仅覆盖解释分母和实测子集。没有 AOT、跨后端、所有合法类型组合、内部调用
绑定、动态依赖、优化开关或原生替代审计。任何结果都不能单独通过 TEST-051 或发布门禁。

具备托管计划的候选
在同样的 MSVC 环境下使用上文 $fx、$work 及参考夹具，新建一份合并观测。

    python -B tests/kernel/coverage/il/managed.py --runtime $fx --fixtures "$work/ref" --candidate "$work/build/novaclr.lib" --out "$work/managed" --require-complete
    python -B tests/kernel/coverage/il/test_measure.py "$work/managed/scalar"
    python -B tests/kernel/coverage/il/test_managed.py "$work/managed"

managed.py 会以同一库及头文件重新跑 measure.py，输出保存在 scalar 子目录。若单独指定
--source 或 --debug，两个阶段均使用同一设置。合并阶段与标量阶段均需通过重放测试。
--require-complete 遇到未执行编码或执行阶段拒绝时返回 3。普通采集不会把能力缺口
当作工具故障。候选崩溃、错值、轨迹缺失、真实 DLL 内容与声明不符均使观测失败。

bodies.py 为初次标量测量中缺少的 136 项逐项设计独立方法。ManagedFixtures.cs 只生成
和读回 Coverage.dll，生成器使用 .NET 元数据 API 填入独立类型、字段、签名、字符串、
局部变量和异常表。136 个 Coverage.Probes.M<编码> 方法接收整数 7。arglist 位于其
包装器调用的 vararg 方法。受保护的空引用 throw、嵌套 rethrow、过滤器和清理各有
正常整数返回路径。可从 methods.tsv 的 IL、局部签名和附加节重建输入。generated.tsv
记录 PEReader 读回的 Token、方法体、局部签名与异常条款数。此处没有让微软运行时
执行这些用例，也没有独立证明所有未通过方法符合验证规则。部分合法 CLI 用法要求
不可验证的内存操作，均限定在本地测试载体。负证只能归因到经观察的具体输入与位置。

managed.cpp 通过 FrameworkInput 核验原版 CoreLib、Runtime、Collections，分别为
KernelCases 与 Coverage 构造绑定域。每次入口重新创建类型、布局、堆与静态存储。
依次经 plan_managed、compile_calls 和 invoke_calls 取证。额外实测原版 Interior、
Fill、Dispatch 与两条 Unwind 路径。所有进入计划的托管方法按实际图像和 MethodDef
用 PEReader 回查方法体。结果只证明内部解释器路径，不等于公开宿主或产品支持。

合并 opcodes.csv 中 scalarEvents 包括整个标量阶段，originalEvents 只计本轮追加的
KernelCases 图像事件，generatedEvents 为 Coverage 图像，frameworkEvents 来自核验
后的框架图像。managedChecked 记录实际产出的计划位置，包括后续编码或调用被拒的
方法。仅正常返回、结果与轨迹校验均通过才可贡献 totalEvents。候选保留计费位置而将
类型查询或条件分支改写为 Nop、常量或无条件跳转时，事件单列 projectedEvents，
不抵扣原始操作缺口。前缀与其主操作共享执行位置，编码分列。累计真实步数要排除
前缀重复计数，再加回被投影的位置。此处没有覆盖所有可能的优化变换。

probe 单列该编码的定向载体结论，和跨载体总计独立。RETURNED 表示命中目标位置且
返回预期值。UNSUPPORTED_AT_TARGET 要求首错为 Unsupported，图像、Token、IL 偏移
均与目标一致。前缀与主操作共用位置时仍需结合 reason 判定。DEPENDENCY_OR_OTHER
涵盖前置构造失败、无精确位置或其他依赖被拒。BAD_IMAGE_REVIEW 需复核输入和解析器。
LATE_REJECTION 表示已进入调用后才被拒绝，部分事件不计覆盖。4294967295 为未知位置。
按 summary.json 的 groups 分组排查，并从 cases.json、observed.tsv 读取失败阶段、
原始诊断、入口与方法级轨迹。重放突变涵盖错误图像和 Token、前缀中间落点、异常路径、
缺失或伪造事件、首错前执行及错值。汇总行或样本缺失均不能据此缩小 219 项原始分母。

同编码的操作数差异和隔离证据
保留 136 个主入口和严格 219 行目录，追加以下五个实际调用入口。原有的主入口即使
失败也留在 probe 和 reason 中，alternative 与 altReason 单列变体。两种形态都须
执行至目标位置并返回正确整数才可计入各自事件，不能把一类操作数外推至另一类。
- M52Byte 对 Byte 局部使用 stind.i1 并读回，主入口使用 SByte。间接与向量的基础
  载体也会消费加载值、读回写入值，引用使用空值比较，数值经 conv.i4 返回。
- M5BFloat、M5DFloat 对浮点数执行 div、rem，M5ENative 对零扩展的本机整数用
  已证非零的除数执行 rem.un。三个原始 i32 探针保留。
- M29Indirect 以返回 native int 的真实辅助方法提供 Identity 的方法地址，父方法中
  的 calli 可在准备阶段独立于 ldftn 被检查。实际执行必须成功跑完整个调用图。
- isolated 单独把 Indirect、TypedValue、TypedKind 和 Varargs 交给候选做闭合、
  准备与编码，区分 calli、refanyval、refanytype、arglist 与生产输入值的操作。
  这些方法没有由宿主伪造函数指针、TypedReference 或变长参数列表。即使 encoded
  也不计任何真实执行事件。若在签名阶段拒绝，不能判断后续指令是否已有实现。

summary.json 的 generated 和 groups 只统计 136 个原始入口，alternatives 和 isolated
分别保存变体与独立准备结论。原始计费总数另有标量阶段的 executedEvents 和合并阶段的
managedEvents，其中后者包含 projectedEvents。重放时故意更改入口令牌、隔离阶段、
函数地址生产者、读回值和结果。未返回值的变体不会产生可供突变的假结果。

控制转移证据
本版本的转移观测需要具有 CallStatus.jumps、tail_calls、breaks 的同修订候选头及库。
observed.tsv 中 transfers 记录三个计数和峰值深度。M01 只验证无调试器下的 break
继续语义。M27 和 MFE14 要求深度为 1，转移计数与实际形式相符，且下游 Identity
必须按正确令牌执行完两条指令。MFE14 源字节仍要求紧随 ret，但它不会在转移后执行。
篡改深度、移除计数、替换下游路径均应使重放失败。无独立运行的 no. 仍留在未执行
编码中，其三个掩码的同补丁目标差异见 tests/kernel/tail/README.txt。

虚方法委托
MFE07 使用 Derived 实例、dup、ldvirtftn Box.Value、newobj Func<int> 和 callvirt Invoke。
要求实际取址、构造和调用保留，Invoke 后进入 Derived.Value 两条指令并返回 12。
若错选 Box.Value 会返回 7。重放拒绝篡改返回值、擦除取址或提前执行目标。
原独立取址后 pop 的输入保存在 DiscardPointer，仅测准备阶段，拒绝不证明该 IL 非法。
StaticSlot 故意把静态方法传给 ldvirtftn，须在该指令的准备阶段拒绝。
两条隔离路径均无执行事件。计数仍由原观察器按实际方法和 IL 偏移产生。

受限栈分配
MFE0F 在 IL_0003 分配 26 字节，执行原版 Span<char>(void*, 13) 构造器与 Length，
再加输入 7 得 20。local-bytes 记录实际峰值，原始步数与计数只来自原方法逐步回放。
重放检查两次托管进入的身份、逐条位置、顺序及结果。DiscardBuffer 保留原先分配后
直接 pop 的载体，ShortBuffer 少一个字节，CopiedBuffer 复制局部。三者必须在
localloc 预检时拒绝，不计执行。它们记录当前支持范围，不能据此推断微软拒绝。

额外的 frame_windows.ps1 在 MSVC x64 开发环境执行。传入同修订 -Source 源码根、
-Candidate 静态库、-Runtime 微软 10.0.14 目录、-Out 新目录与 -Configuration。
用实际 C# 程序独立对照 Byte、Char、父子帧同时占用、连续两次调用、异常撤帧后复用。
对活动预算少一个字节的两个控制，失败应定位到真实 FE0F 并保留已执行步数。
目前用户方法只准初始化的单一窗口、直线无 EH、固定有符号长度及专用局部。
该局部只准以 ldloca 调用同一闭合的 Length，运行中保持帧代次与原构造器检查；
机器地址、跨调用导出、任意元素访问、动态尺寸与裸指针操作均未据此开放。

有序静态引用发布
MFE13 构造 Box 并写入参数加一，将引用用 volatile.stsfld 写入带
modreq(IsVolatile) 的静态字段。此时没有局部或求值栈副本。执行原版 GC.Collect()
后再以 volatile.ldsfld 读取引用并返回 Box 中的值。输入 7 应返回 8。
collections 依次记录实际显式回收次数、静态写和堆写标记，不另算 IL 事件。
重放要求两处有序访问、字段读写与回收调用都保留，逐项核验中间两层框架方法轨迹。
两个 volatile. 与其操作共享偏移，每次访问只收一步。此证据覆盖单执行者下的引用
发布和跨回收读取，不能由此推出跨线程竞争下的可见性。OrderedIndirect 保留旧的
volatile.ldobj 路径，单列准备结果。OrderedReturn 必须在非法前缀处被拒绝。
