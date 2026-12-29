# 装载、签名与受检调用帧复验

[TASK-024 至 TASK-026](../tasks/TASKS.md) · [设计](../design/013-compatibility.md) · [方法契约](../contracts/method-routing.md) · [验收集](../development/acceptance.md)

## 复跑入口

从包含本页、生产源码、测试生成器与根 CMake 文件的同一工作区快照开始。开发起点为 `3b234c8`，单独检出该提交不能复现本轮。Windows x64 采用 MSVC 19.44、C++17、Ninja、Python 3.14.6、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。另按[开发指南](../development/DEVELOPMENT.md)准备锁定的 10.0.10 实现与引用包。微软进程用于编译和生成参照，C11 进程链接 NovaCLR 静态库并加载相同输入。

在仓库根目录的 x64 Developer PowerShell 中执行。每步退出码都要为 0。重建时不要把另一个目录的内部头文件与已有静态库混用。复跑前查看 `ctest -N` 列出的测试，避免把选择器只匹配到一项当成完整复验。

```powershell
$b = Join-Path $env:TEMP ("NovaCLR-frames-" + [guid]::NewGuid())
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_CSHARP14_STRICT=ON
cmake --build $b --parallel 6
ctest --test-dir $b -N
ctest --test-dir $b -R 'assembly_|loading_|load_context|compat_linked' --no-tests=error --output-on-failure
ctest --test-dir $b -R 'method_signature|method_identity|linked_signature|managed_.*(constraint|type_spec|linked_locals)|compat_generic|typed_signatures' --no-tests=error --output-on-failure
ctest --test-dir $b -R 'typed_|program_test|compat_ir_test|stack_types_test|wide_integer_differential|csharp14_|frame_layout|generic_storage|managed_reflection_invoke' --no-tests=error --output-on-failure
```

每个筛选器可能重复带入共用的生成器。按测试名去重，禁止相加。完整兼容回归另用 `ctest --test-dir $b -j 3 --no-tests=error --output-on-failure`。目录外安装、旧归档回放与资料检查见[交接](../tasks/HANDOFF.md)。如需追查具体失败，用 `ctest --test-dir $b -V -R '^测试名$'` 获取命令，再按对应 README 在新目录保存 DLL、参照、错误文本及原始输出。

## TASK-024 · 确定加载代次

| 可观察行为 | 原始问题与复验 |
| --- | --- |
| [共享依赖](../../tests/compat/loading/shared/README.txt) | 解析器可提供已有定义。借用方沿提供方原始闭包查询类型和静态状态。189 行泛型记录包含 9 条身份、154 次成功、10 次缺方法、10 次约束失败和 6 次溢出。异常类别取自独立 CLR 调用，期望偏移由方法体字节核对。 |
| [嵌套转发](../../tests/compat/loading/nested/README.txt) | 旧实现只核验外层类型，目标缺内层仍会装入。现在本地与共享路径均在发布前拒绝，原上下文可用完整输入重试。 |
| [生命周期与卫星资源](../../tests/compat/loading/lifetime/README.txt) | 旧共享路径能读到借用方未获授权的卫星。预装时借用被拒绝，后补时原闭包仍可用，未授权的读取、回退与缓存命中均拒绝。获得授权后读到 fr。 |
| [并行内部上下文](../../tests/compat/loading/parallel/README.txt) | 36 个装载代，18 对被调方法在两个线程同时活动。核对 260 次直接和 260 次跨库调用。各线程独占自己的上下文，跨线程重入、过期句柄与缺件不得触发方法入口。 |
| [公开 ABI 隔离](../../tests/compat/context_isolation/README.txt) | 两个 C11 进程各两代。60 个单次结果和 60 个批量结果一致。旧库把 8 次算术溢出的来源错记为 Root，修改后指向 Leaf 的 IL_0002 或 IL_0003，保留 Root 调用点及批次行。公开 v1 保持每进程一个活动上下文。 |
| [真实平台声明](../../tests/compat/exitcode_binding/README.txt) | 两份调用方的 IL_0009 用不同 MemberRef 指向 `Environment.get_ExitCode`。共比较 8 处真实调用位置，转发落在各自装载的 CoreLib。未执行访问器，实际进程状态由 TASK-048 验收。 |

[公开装载与资源](../../tests/compat/loaded_resources/README.txt)在入口和提供方嵌入同名资源。最初直接调用返回 19，入口资源长度 4，动态查询却进入缺件分支。现在先只装入口，再补低版、正确版本或重复定义，最后销毁重载。检查接收者的声明引用、清单名称、原始流和资源管理器。八组装载快照共 595 次观察、119 批。另有 3 个过期句柄及 5 组错误清单。缺失目录和目录字段矛盾须分别判定。

[登记与名称](../../tests/compat/registered_identity/README.txt)使用原版 System.Runtime 和 CoreLib。三个入口的 58 个方法依显式策略核对 928 行，其中 352 行成功、492 行未找到、84 行歧义。登记与流装载组合在 12 个场景下另有 162 项单次或批量判据。双重登记时有 32 项策略不同，微软进程使用已选定义，NovaCLR 保留宿主登记的歧义并拒绝冲突。不得把这 32 项算成相同的运行时行为。

[流装载](../../tests/compat/stream_contexts/README.txt)对照两个同名同版本、资源内容不同的标准 DLL。旧版只符合 10/125 行，接入流和资源后仍有 15 行不符。修复资源流跨帧返回及可回收映像的计费后，25 个入口共 125 行与微软参照相同。Churn 首个输入在同次调用中循环装载 288 次，定期回收，再装一次。单列实时限额测试，微软进程最终保留 260 个实例，NovaCLR 到第 256 个仍成功，第 257 至 260 个返回 7 且不改输出。后者是本机限额。

```powershell
$plain = Join-Path $b 'tests/compat/priority/priority_plain.exe'
$streams = Join-Path $b 'retained-streams'
python -B tests/compat/stream_contexts/verify.py --native $plain --output $streams
python -B tests/compat/stream_contexts/live_limit.py --native $plain --inputs $streams --output "$streams-limit"
```

包装器由 [ResourceLifetime](../../tests/compat/loaded_resources/ResourceLifetime.cs) 验证。旧宿主能读出内容，但九组共 45 行在持有期间均少计一个程序集。沿读取器的实际底层流跟踪，区分已关闭的读取器、仍能读缓存的资源集与实际存活的来源后，45 行符合各自的参照。回收只在明确的托管收集时观察，不推断进程内存已经返还。

## TASK-025 · 分开核对解码、定位与闭合

默认 CTest 覆盖真实夹具和 CoreLib 的方法定义。下列额外命令逐一处理整个实现目录与引用目录，需要新的输出路径。

```powershell
$ref = Join-Path $env:ProgramFiles 'dotnet/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$exe = Join-Path $b 'tests/compat/method_signatures/method_signatures_test.exe'
python -B tests/compat/method_signatures/verify.py --native $exe --framework --refs $ref --out "$b/signature-rows"
```

[五表差分](../../tests/compat/method_signatures/README.txt)的独立 Release 复跑核对 172 个实现程序集的 243,469 行、167 个引用程序集的 62,024 行、两个夹具的 86 行，共 305,579 行。13 个无 CLI 元数据的组件单列。逐模块检查原文件摘要、MVID、Token、位置和有序类型树。方法解码器必须拒绝字段和局部签名，局部变量随后交给独立的局部签名语法。这个计数不包含任何方法体执行证明。

- [重载与身份](../../tests/compat/method_identity/README.txt)与反射对照 140 个位置，含 10 个缺失重载和 1 个约束拒绝。两份同名、同长度、同 MVID、内容不同的模块分别选择 06000001 和 06000002。将其中一份误用于另一目录要拒绝，原目录仍可查。
- [跨模块声明投影](../../tests/compat/method_identity/README.txt)用三个程序集另查 10 个命中和 1 个缺失。沿每层基类保留实参表达式，投影到最初的引用类型时仍能识别具名节点来自哪个模块。只把 `Holder<R>` 换成 `Holder<L>` 后，主表仍可逐行相同，独立的来源断言在 MSVC Release、Debug 和 Wasm32 Node 上都能发现错误。还原后均成功。Wasm32 初次复跑因测试夹具的多份表布局耗尽默认 64 KiB 栈，改由夹具持有堆上的布局，保留默认栈和栈检查。
- [声明作用域](../../tests/compat/member_scopes/README.txt)复现了本地和外部类型开放签名相同而选择错误的问题。核对 18 项只读查询，提供方卸载和同一 DLL 重载后重查，已复制的描述仍有效。
- [跨库约束](../../tests/compat/linked_constraints/README.txt)首次 1,956 项中 138 项接受、1,818 项拒绝。替换同身份但约束不同的映像后另测 12 项。转发与加载域另有 18 项。直接绑定与目录绑定重用相同输入，不能重复计数。重复一行、改成未知方法、换错调用 Token 均要使验证失败。
- [继承与泛型](../../tests/compat/constraints/README.txt)用四个映像对照 16 处调用，两种绑定入口分别检查普通版与仅替换中间层的严格版。普通版 26 次接受、6 次拒绝，严格版 12 次接受、20 次拒绝。缺少最终定义、只有索引或重复登记的 96 次均返回 4。即使最终声明擦除了某个实参，仍检查中间声明及其开放变量的约束。两个位置当前都传 int，不能用 `IComparable<!1>` 替代 `IComparable<!0>` 的保证。闭合结果随同一批输入在 Wasm32 上另验，不据此推断托管方法体已执行。
- [实际继承调用](../../tests/compat/loading/inherited/generics/README.txt)在普通、严格、重载普通三轮各检查 14 个入口 × 5 个输入。内部加载器 50 次成功、160 次预期拒绝，公开 ABI 110 次成功、100 次预期拒绝。公开路径多支持闭合后的标量声明，两端都拒绝未授权的自定义类型实参。再加一个外层程序集，九个入口共 45 次调用与微软结果一致。缺基类、基类过旧与中间约束不符共 27 次应定位到实际调用者。两种可补载的情形另查原句柄的 18 次恢复。
- [两组泛型实参](../../tests/compat/type_spec/linked_locals/README.txt)分别用 Release 和 Debug 托管输入核对 4 组实例中的 16 和 20 个局部，覆盖 14 种标量。先拒绝缺件，再补载并复用原句柄。闭合参数的符号或宽度不匹配时不得发布目标。

## TASK-026 · 受检图如何被执行

| 入口 | 核验内容 |
| --- | --- |
| [标量 IR](../../tests/ir/program_test.cpp) | 位图边界、65535 号局部、switch、迟到的合流边、跨方法隔离、工作量限额与重复传播。局部未赋值返回 5，预算超额返回 7。 |
| [布局与 AOT 桥](../../tests/compat/frame_layout/README.txt) | 同时缩小栈容量和寄存器总量、交换同内容映像或伪造初始化边均在执行前拒绝。22 个错误帧、7 张错误图和 4 个过期槽。四种路由合计 704 次预算截断、32 次深度停止、32 次正常或异常终点。 |
| [方法内标量存储](../../tests/compat/generic_storage/README.txt) | 50 个入口，各 15 个输入。覆盖实参进入、starg、stloc、返回和静态槽隔离。Boolean 按低 8 位保存，带符号窄整数在加载时符号扩展。 |
| [三程序集调用](../../tests/compat/linked_frames/README.txt) | 14 个入口，140 行，15 批。缺件、低版本、重复及错签名保留哨兵。此前 9 组拒绝错误地报告外层 IL_0000，修正后定位到 Relay 或 Forward 的 IL_0004。未处理溢出同时保留发起调用和 Guard 的真实抛出位置。 |
| [类型化帧](../../tests/compat/typed_frames/README.txt) | Windows x64 分项核对 15 个入口、50 张帧图、120 行结果。四种宽数值地址只有在来源已赋值且元素相同的情况下才可合流。实时上下文枚举和数组快照经相同接口传入后仍要有不同的观测。IntPtr 构造、Add、Zero、DivRem 等绑定的结果在帧图保留本机整数标记，ToInt64 继续为定宽整数。 |
| [根与挂起栈](../../tests/compat/frame_roots/README.txt) | 16 个入口、80 行。分别从参数、局部、聚合和内部地址追踪保活，复核可回收的弱引用。替换同形方法、错误映像或移除图时，在方法入口返回 3。另测异常筛选器运行时的两份求值栈。 |
| [跨库托管引用](../../tests/compat/linked_byref/README.txt) | 11 个入口的 110 行分别通过内部受检执行和 C11 单次、批量核对。14 批含重叠输入输出与失败后缀重试。另有 76 次缺件、歧义、错签名及返回引用拒绝。22 个验证反例分别检查单次、批量和合法邻居。方向取自目标声明的参数标记和只读特性，按所有正常返回路径证明 out 赋值。 |
| [反射调用](../../tests/compat/reflection/README.txt) | 旧反射入口在验证后遗漏帧图，`Hidden<Int32>` 到执行器时被拒绝。保存原声明与闭合实参对应的图后，1,984 次核对包括 1,932 次普通结果、32 次异常和 20 次参数个数错误。另有 18 个直接拒绝检查。 |

三程序集借用测试的前十个入口核对 19 个外部方法图、34 处交接和 328 个指令位置。另一次 `FilterRoot` 用四个本地与两个外部方法核对 131 个位置，其中七个位于清理区。调用方只留数组元素地址跨过两层调用。筛选器内触发回收，仍能看见叶方法先前写入的值，展开后可见 finally 再加 5，退出被测帧后弱引用失效。十个输入中一次正常返回，八次接受筛选器，一次进入备用处理器。以上是同组输入的内部观测，不额外累计执行行数。

## 证据边界与恢复

上面列出的分项结果来自开发期自检及隔离复跑。筛选器执行 GC、签名程序集动态查询及最新三方约束以统一复验为准。不同构建配置或变更中的头文件不可交叉链接。源文件变动后从新目录重建，出现首错时保留 DLL 和原输出，改用同一输入先重放，再完整生成一次。回滚时同步还原调用者、声明解析、帧描述和验证器，重新生成内部对象，不改此前 BCL 的冻结记录。

API 仍为八个基础 C 入口。当前标量宿主不导出对象、指针或任意签名。已解析的函数指针、泛型声明和平台方法需要单独的调用许可。跨程序集 AOT、整个 BCL 的执行、全量全球化以及任意托管对象图的可收集卸载均不能由这些测试推出。
