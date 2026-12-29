# 跨程序集运行时增量与复验

## 2026-12-27 · M 至 O 联合集成

基线为 F:\NovaCLR 工作树在 acceptedL 的快照。构建区 F:\nclr-build\cx32a 的 stageM.sha256 与 acceptedL.sha256 一致，均为 3,423 个文件。主开发者独占主树和共享构建。M-owners.txt 记载 32 岗的职责，Mset.txt 为合入来源，m38 和 m39 是原有人员追加的复核。M11 中断，未使用其文件。各岗以 acceptedL 源码和 frozenL 二进制进行局部作者验证，结果见各目录 result.txt。主开发者负责窄整数、求和实验接线、公共源码三方合并、回归修复、证据及复跑。所有实际测试均使用 Windows x64、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。原版程序集取自本机 dotnet/shared/Microsoft.NETCore.App/10.0.14，编译器为 MSVC 19.44 Release。Node Wasm32 单列。

### 运行时变化与首个差异

| 任务 | 旧行为与本次修正 | 复验范围 |
| --- | --- | --- |
| 024 | 原先拒绝带单个 Unicode 日历或数字系统扩展的受限区域标签。修复含区域和可选变体的父级回退。补同名多版本流、加载回调中抛出与恢复 | 资源 920 项，流隔离新增 60 行，回调保活扩至 200 行。未实现所有 CultureInfo 规范 |
| 025 | 单映像 ISet、IReadOnlySet 嵌套继承约束原返回 5。修复约束匹配，核对跨库实参位置与转发 | 新增 1,620 组中 141 接受、1,479 拒绝。跨库增加 60 组，验证元数据闭合 |
| 026 | 同名枚举在两个叶程序集都位于 TypeDef 02000005，验证不能跨映像混用。异常清理中仅有内部地址存活 | 新增单次 40、批次 4、错身份拒绝 4。异常帧 90 行。未证明移动回收 |
| 027 | 三层递归初始化后重抛既有内部异常时返回 0，参照为 56。按首次所属类型和链深复用原因对象 | 312 调用、460 行、40 个预期异常、6 次预算拒绝。泛型宽字段 135 行。持久异常快照仍不保留完整数据和聚合子列表 |
| 028 | byte? 和 sbyte? 旧库每宿主 385 行中 360 行状态 5，首个 USignature(0)。增加标签 4、5 的独立身份，构造与默认值分别截断并符号或零扩展。保留 char? 两项拒绝 | M 两宿主各 385/385，16 位回归各 355/355。仍使用受限 Nullable 内建。含引用结构体 3,456 行。只读 Decimal 字段和数组元素合流 IL_004C 的 10 行误拒恢复，混合 30 行、拒绝 10 行、590 个托管事件 |
| 029 | 两级静态默认接口原样转发和闭合实例 U4 参数。ClosedBoth(int.MinValue) 在 IL_000F 状态 5，参照 2477 | 普通接口 295 调用，约束泛型 210 项。按 MemberRef 和原始声明区分实例。局部实例 U4 形参也可出现在普通实例方法。结果检查使用投影 I32 槽，不能据此证明原始返回一定为 Int32 |
| 030 | 按实际处理区包含关系找到内层 finally，修复 IL_004E 的合法 endfinally 被拒 | 15 个筛选和展开用例。跨库多重清理 10 条路径，123 条托管、40 条分派事件 |
| 031 | 扩展既有数组服务支持负下界多维克隆与跨帧清空。只读整数列表视图按分配标识和版本判断失效，覆盖容量 4→8→4 | 结构体及矩阵 3,800 行，1,002 次预期异常。列表借用只限同步操作，不能把旧视图当作任意托管引用 |
| 036 | 补 sbyte[]、uint[] 构造与查询同宽整数数组的反射身份。追加 GC 漏根修正 | 隔离和加载各 405 行匹配、10 行拒绝。数组的普通指令与泛型集合仍需逐项验证 |

### 两个集成回归

1. N 普通和审计宿主在固定组的 ArrayCases.CloneAndInitialize 全部 5 行状态 3。首项输入 0 应为 427，IL_0044 比较源数组和克隆对象时验证失败。增加多维克隆后 Int32[] 结果被过早擦除。仅对已知精确向量接收者保留原类型，其他秩仍走受检转换。原失败流保存在 n32。O 的 gatesO/clone.log 首先单独复验原 5 行。
2. 独立复核发现 uint[] 分配于受管堆，但执行栈扫描缺少对应类型。N 的 UIntCollect 在 IL_0012 取长度时报 invalid invocation reference，5 行失败，其他 20 行通过。补上 U32Array 根收集。sbyte[] 仍在调用期字节池，不当作堆引用。O 在[专项测试](../../tests/compat/bcl_audit/array_gc.py)以及 m39/tmp/baseline2 同一 DLL 上两宿主各 25/25。

### 原版 Sum 隔离执行

从 System.Linq 0600010D 开始，实际解码并执行 06000112 的非空快路径、06000062 TryGetSpan、06000113 跨度分支与 06000114 向量方法。标量 IL_00D1 对应 2B000013，声明为 INumberBase 的 0600327C。[微软接口映射](../../tests/compat/bcl_audit/create_map.py)与受约束委托确认 Int32 的物理实现 060016B0。[同型转换](../../tests/compat/bcl_audit/create_i32.h)每次执行 24 条 IL，含两次 GetTypeFromHandle 和一次 op_Equality。物理实现由锁定映像的测试适配绑定，未提供通用泛型数学调用服务。

短输入 272 组，154 正常、118 溢出。与原有 676 组拼接得到 948 组。跨度、模拟数组来源、列表三条路径在加速和软件模式分别核对 948 行。列表用真实 IntLists 存储和只读借用读取，首次把抛错的 setter 误判为可写导致拒绝，修正后见 vn2.log。另一类来源 948 行均在原版枚举回退入口停止，不算求和值。实验以虚拟来源标识替代托管对象的完整类型发现，内建跨度和向量操作受限。没有运行枚举循环和完整的托管溢出展开。公开 Sum 的默认差异、原生来源和门槛保持不变。

### 原版枚举分支的追加复验

写回工作树后，在同一 frozenO 库上保留 other 模式的 948 个停止断言，另增 enumerate 模式。原版 06000112 从 IL_001B 继续运行，IL_0028 获取测试枚举器，IL_0051 前移，IL_0031 读元素。循环、转换、受检累加和正常离开均来自微软方法体。用解码得到的唯一 finally 处理区 IL_005A 至 IL_0064，正常离开或 IL_0044 的受检调用溢出均执行 IL_005E 的 Dispose。异常只记录偏移并经过该清理区，未分配托管异常对象。

对照端 [SumEnumerator.cs](../../tests/compat/bcl_audit/SumEnumerator.cs) 包装独立的 IEnumerable，阻止数组和列表快路径。两端分别记录结果、获取、移动、取值、清理次数。构建区 enumO1 的 enumerate-oracle.tsv 和 enumerate-actual.tsv 逐行一致。正常 582 行、溢出 366 行，各获取和清理一次，无向量读取。测试端直接适配枚举接口，尚无生产解释器通用的接口绑定和异常传播。该实验不计入公开执行。

### O 复跑入口

主树相对 acceptedL 的运行时变化涉及 19 个文件，与 stageM 逐文件核对一致。两次数组修复后重新链接 Release，按名称选择的 CTest 含所需夹具共 98/98 通过，耗时 485.33 秒，包含 L 的全部 92 个名称。日志为 testsO.log。[实际测试清单](runtime-2431-ctest.txt)按名称排序。该配置共注册 243 项，本轮没有重跑完整集合。主树独立安装 Debug 和 Release 各通过 29 项及四个 C11 消费者，日志为 installO.log。复跑使用 CMake 4.5.1，在仓库根执行以下命令。

~~~powershell
$b = "$env:TEMP/novaclr-o-$([guid]::NewGuid())"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_CSHARP14_STRICT=ON
cmake --build $b --parallel 8
cmake --build $b --target priority_plain bcl_audit_host bcl_core_signature
ctest --test-dir $b --tests-from-file "$PWD/docs/evidence/runtime-2431-ctest.txt" -j 5 --no-tests=error --output-on-failure
python -B tests/host/verify_install.py --toolchain msvc
python -B scripts/check_docs.py --all --toolchain msvc
~~~

以下命令从 F:\NovaCLR 的 x64 Developer PowerShell 运行。使用带 AVX2 的 Windows x64，Python 3.11 以上、MSVC、Ninja、.NET 10.0.403 和 Node。原始产物见 gatesO、publicO、o32、ledgerO3。frozenO 的普通宿主用同一构建的 consumer.c.obj 重新链接，完整构建见 relO.log。O 之前的 N 按旧编号选择了 92 个测试，新增测试导致编号变动，不能用 N 的通过代替 O 的按名称选择。

~~~powershell
$r = 'F:\nclr-build\cx32a'
$p = "$r\frozenO"
$fx = "$env:ProgramFiles\dotnet\shared\Microsoft.NETCore.App\10.0.14"
$a = 'tests/compat/bcl_audit'
$d = "$env:TEMP\nclr-$([guid]::NewGuid())"
New-Item -ItemType Directory $d | Out-Null
python -B "$a/array_gc.py" --hosts $p --out "$d/gc"
python -B "$a/nullable_narrow.py" --hosts $p --out "$d/bytes" --bytes --edges
python -B "$a/bigmul_cases.py" --phase signed --hosts $p --runtime $fx --out "$d/signed"
python -B "$a/vector_il.py" --build $p --runtime $fx --out "$d/vector"
python -B tests/aot/checked/verify.py $PWD "$r/relM/tools/aot" "$p/novaclr.lib" "$d/checked"
cl /nologo /std:c++17 /MD /utf-8 /O2 /W4 /WX /EHsc /Isrc /Idocs/contracts /Fo"$d/e.obj" /Fe"$d/e.exe" "$a/sum_entry.cpp" "$p/novaclr.lib"
python -B "$a/sum_cases.py" --hosts $p --runtime $fx --out "$d/base"
python -B "$a/sum_threshold.py" --hosts $p --runtime $fx --out "$d/sweep" --entry "$d/e.exe" --width 8
python -B "$a/sum_trace.py" --base "$d/base" --sweep "$d/sweep" --width 8 --runtime $fx --hosts $p --out "$d/trace"
~~~

公开 Sum 的前两项对照退出 1，默认组分别 9/60 和 6/660 行差异。长度 32 的 ArrayCancel 输入 Int32.MaxValue，硬件结果为 Int32.MaxValue，软件和 NovaCLR 均抛 OverflowException。轨迹核对退出 0 仅说明成功重现上述差异。完整和缺件两组都只有原生来源。

[第十四批原始复核](bcl-signed-bigmul/README.txt)覆盖两宿主各 7,114 入口、35,570 行。系统数学类的有符号重载进入 CoreLib 的 0600063B，整型类的同名方法维持原生。另行六种加载专项 630 行，250 匹配、380 按预期拒绝，390 个托管事件。完整载入 105/105。受检整数 AOT 在 x64 和 Node Wasm32 各通过 680 项，含 337 次溢出，范围限单映像。

新增的 O 专项输出见 extraO。签名工具检查 12 个辅助方法和 19 个重新载入的变异。两宿主各通过 385 行 8 位、355 行 16 位可空整数。异常清理、Decimal 混合地址、字段构造、数组反射、字符空白、接口映射与静态 IL 清单均已复跑。slotsO 在同一继承链检查 14 个映射、84 个调用、5 个未支持形状、2 个非法输入，普通和审计宿主各 60 行。create_checked_test 和 create_spec 只验元数据。create_i32 对同型转换执行正负输入及 5 个拒绝对照。

原 test_sum_trace.py 固定 L 宿主和调用方摘要，给它 O 的 publicO 会报 wrong L public capture。现按版本同时锁定公开摘要及两份固定组轨迹。以下两组均通过，另将 O 与 l32 拼接时按预期拒绝。两组均观察到 Enumerable 90 次、ParallelEnumerable 70 次及其他 85 次共用原生处理，70 个交换对照均拒绝。合成的原版路径只用于检验审计器。

~~~powershell
python -B "$a/test_sum_trace.py" --public "$r/publicL" --priority "$r/l32"
python -B "$a/test_sum_trace.py" --baseline O --public "$r/publicO" --priority "$r/o32"
python -B "$a/virtual_slots.py" --native "$r/relM/tests/compat/typed_dispatch/compat_typed_dispatch.exe" --hosts $p --out "$d/slots"
foreach ($test in 'filter_order','gettype_vectors','decimal_mixed','ctor_fields','foreign_cleanup','char_whitespace') {
    python -B "$a/$test.py" --hosts $p --runtime $fx --out "$d/$test"
}
foreach ($src in 'tests/metadata/create_checked_test.cpp',"$a/create_i32.cpp","$a/create_spec.cpp") {
    $f = [System.IO.Path]::GetFileNameWithoutExtension($src)
    cl /nologo /std:c++17 /MD /utf-8 /O2 /W4 /WX /EHsc /Isrc /Idocs/contracts /Fo"$d/$f.obj" /Fe"$d/$f.exe" $src "$p/novaclr.lib"
}
& "$d/create_checked_test.exe" "$fx/System.Private.CoreLib.dll"
& "$d/create_i32.exe" "$fx/System.Private.CoreLib.dll"
& "$d/create_spec.exe" "$fx/System.Linq.dll" "$fx/System.Runtime.dll" "$fx/System.Private.CoreLib.dll"
~~~

## 2026-12-27 · L 可空窄整数

最终安装复验使用主树运行 `python -B tests/host/verify_install.py --toolchain msvc`。installL.log 记录 Debug 和 Release 各 29/29 通过，并各由四个独立 C11 消费者完成上下文、加载、标量和批量调用。docsL.log 记录全量文档与契约检查，未执行实时性能采集。

K 的主树已复制到构建区 acceptedK，3,423 个文件内容一致。随后 stageJ 与 relJ 增量构建至 L，库和宿主在 frozenL。transferL.log 列出主开发者写回的 8 个文件。[窄整数脚本](../../tests/compat/bcl_audit/nullable_narrow.py)由 k17 的独立差分生成器整理而来。只使用微软 DLL 生成预期值，两台 NovaCLR 宿主均独立加载并运行同一份调用方。

- K 首个 USignature(0) 期望 -9，实际为状态 5，输出哨兵未改。各 305 行仅 25 个对照通过。额外诊断见[技术债](../tasks/TECH_DEBT.md)。
- L 用相同 Narrow.dll 重放，SHA-256 为 a2a9fe168ed454fa94f847de2b47ff08ea8363ddffee5d2b1f604d1c57de9b52。两宿主各 61 方法、305 行全部通过。新增 10 种方法后为 71 方法、355 行，包含原输入。受检转换捕获溢出 HResult -2146233066、异号错箱捕获 -2147467262、空值读取捕获 -2146233079。另验默认值与装箱后的精确类型。
- [签名和箱类型](../../src/vm/typed/numeric_query.h)区分 0x06、0x07 和 0x09，栈上传 I32。构造与默认值对 16 位载荷分别符号扩展和零扩展。验证器检查完整类型，装拆箱使用现有存储服务。没有扩展数值 LINQ 重载，没有声明原版 Nullable 方法执行。BufferSlots 核验三种类型双向关系，保留 byte? 的形参和 TypeSpec 拒绝，合计 10 个正向签名、17 个拒绝。
- L 的 shapeL.log 为 5/5。replayL.log 记录固定主组双宿主各 7,114 入口、35,570 行，六份输出与第十三批完全一致。没有新增或重分类 BCL 主组声明。
- L 的 testsL.log 同一轮 92/92。使用下节三条 CTest 命令覆盖的测试编号并集。signatureL.log 记录从 relJ 显式重建的 bcl_core_signature 通过 12 个注册辅助方法、19 个变异拒绝及额外边界。frozenL 仅取两个宿主和库，目录中先前复制的签名工具不作为本版证据。
- 反例将扩展表副本 UCheckedOverflow(-1) 的异常码从 -2146233066 改为 -2146233065。两个宿主都报告预期与实际差 1 并退出 1，恢复原表后均退出 0。原始数据在构建区 gatesL2/edges。第一次主树调度未设置脚本路径和编译环境，gatesL 留有启动错误，gatesL2 已在开发环境重跑。
- gatesL2 的 x64 与 Node Wasm32 受检算术各 176 项通过，含 60 次溢出，范围仍为单映像标量。向量内层与跨度分支亦复跑通过。publicL 下公开 Sum 首组与扫描组仍分别退出 1，默认差异为 9 与 6，托管 Sum 调用为零。以上均不构成对全量 242 项或全部后端的验证。

从 F:\NovaCLR 的 VS 2022 x64 Developer PowerShell 重放，SDK 10.0.403 与 .NET 10.0.14。K 反例只用于复现，当前验收要求 L 退出 0。K 与 L 共用 relJ 路径，目前该目录仅用于 L。若独立重建，使用下节配置并替换宿主路径。

```powershell
$r = 'F:\nclr-build\cx32a'
$a = 'tests/compat/bcl_audit'
$d = Join-Path $env:TEMP ([guid]::NewGuid().ToString())
python -B "$a/nullable_narrow.py" --hosts "$r/frozenK" --out "$d/before"
python -B "$a/nullable_narrow.py" --hosts "$r/frozenL" --out "$d/after"
python -B "$a/nullable_narrow.py" --hosts "$r/frozenL" --out "$d/edges" --edges
ctest --test-dir "$r/relJ" -j 3 -V --no-tests=error -R '^(compat_typed_shapes|compat_typed_routes|compat_boxing|compat_linq_exec)$'
```

## 2026-12-27 · 第十三批后的第二次联合修正

工作树为 F:\NovaCLR。构建区 $r 为 F:\nclr-build\cx32a。J01 至 J32 分目录开发，J25 中断，未纳入。J14 复验并追加 i14，J08 和 J09 又交付 k08、k09。主开发者在 stageJ 合入共享文件，包括 execute.cpp、verify.cpp、statics/consumer.c、接口夹具，另写向量实验和签名回归。以 stageJ.sha256 的原始清单检查目的文件后写回 103 个源码和测试文件，其中 src 18 个。二次逐文件比对差异 0。随后主树另从 k17 的生成器整理可空窄整数差分脚本。Jset.txt 和 transferK.log 记录归属与文件名单。frozenJ 为加入 J03 以前的二进制，frozenK 含 J03。以下不把作者局部重链视为全套回归。

### TASK-024 至 TASK-031 的变化

| 范围 | 复现与修正 | 验证边界 |
| --- | --- | --- |
| 024 | 旧库拒绝合法多变体区域名。区域后允许至多四个不同变体。AssemblyLoad 回调保留接收者、流和参数，仅在外层允许时推进回收可见边界 | 文化名称作者差分 736 项。嵌套加载时原先两方法共 10 行状态 5，作者双宿主从 180/190 到 190/190，K 的 load_context_retention 亦通过 190 行。DynamicInvoke 外层仍拒绝 |
| 025 | 同映像闭合的嵌套比较器经接口继承时不再误拒。新增本地静态 MethodSpec 解析辅助，限制非泛型宿主、最多两个 Int32 方法实参并检查所有者、约束和可见性 | 比较器新增 2,835 组，177 接受、2,658 拒绝。MethodSpec 辅助由诊断调用，未通用化跨映像泛型执行 |
| 026 | 跨库传递同宽异名枚举和三层 ref、in、out 别名，校验错签名 | 作者差分 160 行、114 次拒绝。K 重跑 typed_linked_frames 与 typed_linked_byref。未测 Wasm 别名 |
| 027 | 嵌套类型初始化失败时保留正确异常包装与根引用。原 Cycle.Pair(0) 得 8，参照得 9 | K 的静态初始化 4 轮、280 调用、404 行、40 次预期异常。另有泛型静态上下文销毁重建两轮共 226 行。未测并发 |
| 028 | 支持 uint? 拆装箱及与 ulong? 的部分提升运算。Decimal 数组只读元素可沿已有字段接收者路径执行 CompareTo、Equals | 装箱 1,173 行。嵌套结构体 3,168 行。双宿主数组各 50 行从全部拒绝变为匹配，各 734 个托管事件。仅支持受检单次借用 |
| 029 | 同模块一级泛型子接口原样转发可用静态默认体。实例分派按闭合 MemberRef 区分目标，覆盖 IChannel&lt;int&gt; | 普通接口 65 映射、280 调用，受约束泛型 194 项、传播 6 项。闭合 uint 实调仍拒绝。检查的是投影后 I32 槽，不能推断所有原始签名或多级重映射 |
| 030 | 跨库 finally 抛出与异常替换、筛选和原重抛联合检查 | 双宿主各 5 个新增路径及原 5 个重抛。未测混合后端 |
| 031 | 同映像非入口静态方法可传入和返回 System.Array，复用现有秩和元素判定 | 二维、三维非零下界、别名和 GC 前后读写合计 3,500 行，923 次预期异常。未证明单一内部根可保活 |

后续子集包括委托退订与重入快照、整数列表枚举跨 30 次回收、受限只读列表视图和 short[]、ushort[] 反射身份。列表视图只覆盖有效长度，一次操作后必须重取。反射隔离及加载两种模式各 275 行匹配、10 行按预期拒绝。九个 Char.IsAscii 谓词已走原版 IL，补 520 行差分和缺件拒绝，未重复计迁移。

### Sum 的公开路径与隔离实验

固定组仍为 7,114 入口。K 双宿主各 35,570 行，replayK.log 的两份结果、两份错误输出、分派及托管轨迹与第十三批逐文件相同。目标 Enumerable.Sum(IEnumerable&lt;int&gt;) 在 14 个入口中出现 18 个已执行站点，共 90 次调用。同一个原生处理器另有 ParallelEnumerable 的 70 次，迁移必须按声明区分。未调整[声明分类](bcl-hex/by-task.csv)或分母。

[元数据清单](../../tests/compat/bcl_audit/sum_il.py)核对 61 个闭合方法、193 个元数据位点。[入口检查](../../tests/compat/bcl_audit/sum_entry.cpp)从调用方 MemberRef 定位 0600010D，闭合到 06000112 的 TryGetSpan 和跨度调用，以及 06000113 IL_0099 的 06000114。此处只核对声明。公开路径的默认两组仍分别差 9/60、6/660，软件模式差异均为零。[轨迹检查](../../tests/compat/bcl_audit/sum_trace.py)在完整和缺 System.Linq 两种输入下均只观察到原生调用，托管 Sum 为零。

[隔离执行](../../tests/compat/bcl_audit/vector_il.cpp)由 [Python 驱动](../../tests/compat/bcl_audit/vector_il.py)核验实际加载与被测两份微软映像的 SHA-256。微软端只生成参照，C++ 子进程只接收长度、数值和映像位置。NovaCLR 解码器读取原始指令，测试专用栈执行限定的跨度和向量方法，按固定映像解析受限内建，向量算术使用 AVX2。Int32 的受检加法、零和最小值由 NovaCLR 标量解释器执行 CoreLib 原版方法。第一次在长度 33 尾部遇到混合原生整数和 I4 的栈类型错误，按符号扩展修正。

- 实验加速策略为八通道。跨度方法 06000113 在长度 0 至 31 到达标量块，另 676 组经原版分支进入 06000114。与直接进入内层的每一行结果、溢出点和读取次数一致。229 组正常值、447 组溢出类别均与 .NET 10.0.14 默认结果相符。微软两种硬件策略之间有 251 组结果不同。
- 探针内部记录 IL_011B、01A9、01CB、01F8 分别出现 273、30、26、118 次。站点仅为内部计数。向量溢出停在验证过的 ThrowHelper 边，未构造或展开托管异常。另验证预算耗尽和六个输入拒绝。
- 按未加速策略，708 组全部停在标量块 IL_00A9。未执行该块的 CreateChecked 泛型调用。未执行 06000112 的枚举、TryGetSpan 和 finally。探针中的类型句柄、同型跨度转换、装拆箱及向量操作仅为实验适配。没有更改公开硬件策略、ABI、生产分派或既有失败判据。

### 联合验证与复跑命令

J 首轮 testsJ.log 为 66/67。首次拒绝断言失效出现在 BufferSlots，旧测试仍把 uint? 作为未支持形状。现检查方法形参和 TypeSpec 精确为 NullableNumeric 标签 9，与 int? 双向不可赋值，另将 ushort? 用作两处拒绝输入。保留 17 个拒绝判定，正向签名由 8 增至 9。K 的 testsK.log 为 70/70，shapesK.log 为 3/3，moreK.log 为 29/29，按测试编号去重共 92 项。未把 G 的 242/242 归给 K。K 在主树追加的单映像受检算术复跑使用 relJ 工具和 frozenK 库，x64 和 Node Wasm32 各 176 项，含 60 次溢出，解释与 AOT 合计 704 次调用。两端轨迹一致，未验证浏览器和跨库向量 AOT。

主树运行 `python -B tests/host/verify_install.py --toolchain msvc`。installK.log 记录 Debug 和 Release 各 29/29 安装测试与四个外部 C11 消费者通过。另一个独立 CMake 样例仅在 H 做过作者验证，J13 复制的安装脚本曾在构建区 relH/install_local_manifest.txt 留下临时安装路径。保留现场，不复用该清单。

在 F:\NovaCLR 的 VS 2022 x64 Developer PowerShell 中运行。需要 CMake、Ninja、SDK 10.0.403、Microsoft.NETCore.App 10.0.14 Windows x64 实现包。向量实验另需 AVX2。先复用构建区 K 核对，换版必须同时重建库、宿主和探针，输出目录每次新建。独立重建时将 $b 指向新目录，用以下配置，改用新产物复制到的空目录作为 $p。主组输入需沿用原始 Priority.dll 和 cases.tsv。

```powershell
$r = 'F:\nclr-build\cx32a'
$b = "$r\relJ"
$p = "$r\frozenK"
$fx = "$env:ProgramFiles\dotnet\shared\Microsoft.NETCore.App\10.0.14"
$a = 'tests/compat/bcl_audit'
$d = Join-Path $env:TEMP ([guid]::NewGuid().ToString())
New-Item -ItemType Directory $d
# 仅需重建时，取消下五行注释
# $b = "$d\build"
# cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_CSHARP14_STRICT=ON
# cmake --build $b --parallel 8
# cmake --build $b --parallel 4 --target priority_plain bcl_audit_host bcl_core_signature
# $p = "$d\hosts"; New-Item -ItemType Directory $p; Copy-Item "$b\novaclr.lib","$b\tests\compat\priority\priority_plain.exe","$b\tests\compat\priority\bcl_audit_host.exe","$b\tests\compat\priority\bcl_core_signature.exe" $p
ctest --test-dir $b -j 5 --no-tests=error --output-on-failure -R 'loading|load_context|typed_linked|typed_interfaces|typed_constrained|managed_generic_constraints|compat_statics|compat_generic_static_exec|compat_ref_struct_exec|compat_boxing|compat_struct_array_exec|compat_delegate_snapshot|compat_array_storage|compat_priority_index|compat_linq_exec|compat_aot_test|typed_frame|compat_typed_routes|compat_typed_signatures|compat_array_ops'
ctest --test-dir $b --no-tests=error -V -R '^(compat_typed_shapes|compat_typed_routes)$'
ctest --test-dir $b -j 4 --no-tests=error --output-on-failure -R '^(compat_generic_.*|compat_numeric_test|compat_typed_delegates|typed_storage.*|compat_priority_(narrow_slots|span_refs|delegate_refs|decimal_operator_refs|object_refs|hardware|assembly_bytes|value_refs)|compat_number_exec_statics|compat_static_refs|compat_typed_negative.*|compat_struct_exec|compat_typed_handlers|compat_typed_module|compat_typed_decode|compat_typed_signatures|compat_typed_shapes|compat_typed_routes|compat_typed_interfaces)$'
python -B "$a/priority_sum.py" --inputs "$r/a32/tmp/prior" --capture "$r/k32"
python -B "$a/test_priority_sum.py" -v
python -B "$a/sum_il.py" --out "$d/il"
python -B "$a/vector_il.py" --build $p --runtime $fx --out "$d/vec"
cl /nologo /std:c++17 /MD /utf-8 /O2 /W4 /WX /EHsc /Isrc /Idocs/contracts /Fo"$d/e.obj" /Fe"$d/e.exe" "$a/sum_entry.cpp" "$p/novaclr.lib"
# 两项默认门槛均应保留真实退出码，当前均为 1
python -B "$a/sum_cases.py" --hosts $p --runtime $fx --out "$d/base"
python -B "$a/sum_threshold.py" --hosts $p --runtime $fx --out "$d/sweep" --entry "$d/e.exe" --width 8
python -B "$a/sum_trace.py" --base "$d/base" --sweep "$d/sweep" --width 8 --runtime $fx --hosts $p --out "$d/trace"
foreach ($t in 'decimal_array','decimal_field','gettype_vectors','foreign_cleanup','list_gc','char_ascii_masks') {
    python -B "$a/$t.py" --hosts $p --runtime $fx --out "$d/$t"
}
python -B tests/compat/number_slots/verify.py --hosts $p --out "$d/slots"
python -B tests/aot/checked/verify.py $PWD "$b/tools/aot" "$p/novaclr.lib" "$d/checked"
```

重算固定主组时执行以下命令。对照 k32 下 plain.log、audit.log、plain.err、audit.err、audit.tsv 和 managed.tsv 的 SHA-256。离线 priority_sum.py 本身不重跑双宿主。

```powershell
python -B -c "import sys; from pathlib import Path; sys.path.insert(0,'tests/compat/bcl_audit'); from test_priority_transitions import run_hosts; run_hosts(*map(Path,sys.argv[1:]))" "$r/a32/tmp/prior" $p $fx "$d/fixed"
```

## 第一次集成及历次复跑

2026-12-27 · Windows x64 · [任务表](../tasks/TASKS.md) · [交接](../tasks/HANDOFF.md) · [原版 IL 设计](../design/014-bcl-execution.md)

源码在 F:\NovaCLR，基于 3b234c8 的未提交工作树，单独检出提交无法重建。基线是 F:\nclr-build\cx32a\base 的 3,302 个文件。旧 t2431_cx\dev 只有两份接口样本、两份 Span 解析文件和一段未实现的说明有差异。复用了样本及解析思路，保留当前工作树的 stream_contexts 记录。主开发者负责公共源码、CMake、验收和文档，32 个隔离目录 a01 至 a32 分别提供增量。

使用 MSVC x64 19.44.35229、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。参照由微软运行时产生，普通与审计宿主链接 NovaCLR。第八批[声明归属](bcl-signed.md)保留原有输入和分母。专项数字不能直接叠加到第八批的 89 个有原版证据的声明上。

## 首次差异及隔离复验

下表为各模块作者重编改动单元并链接同一 Release 基线库的差分结果。集成构建另行判定。

| 任务与复跑目标 | 修复前 | 修复后及边界 |
| --- | --- | --- |
| 024 [身份和转发](../../tests/compat/loading/README.txt) | 同一已共享 LoopB 第二次显式授权返回 4。多跳转发到授权平台叶被误判为环 | 核对同一实例的 20、22。另一实例和严格策略仍拒绝。只有身份授权时不能取得实际类型 |
| 024 [可回收上下文](../../tests/compat/context_retention/README.txt) | 原样本 95/130。SelfSubscription(0) 为 5 | 分离映像与上下文寿命，补基类参数投影和卸载后的自订阅。扩展后 140/140，仍缺多对象事件环和终结器竞态 |
| 024、025 [闭合声明](../../tests/compat/loading/methodspec/verify.py) | Array.Empty&lt;int&gt; 的 0x2B000001 被当作非法 MemberRef，状态 2 | 两种顺序共 8 个绑定与微软反射一致，目标 0x060002BC。保存所属映像、代次和闭合实参。未执行该方法体 |
| 025 [集合实例](../../tests/compat/bcl_audit/collection_instances.py) | 静态查找不接受实例声明 | 两种 List.Add、Dictionary.Add、List.Count、ConvertAll 共 5 个闭合声明。撤销旧 Add 后 Resize(0) 的 IL_0012 仍报 5，构造类型的接收者尚不支持 |
| 025、026 [泛型执行](../../tests/compat/generic_exec/README.txt)与[跨库帧](../../tests/compat/linked_frames/README.txt) | 5 个数组闭合入口拒绝。Widths(7) 在外部 IL_0001 返回 5 | byte、char、string、object 数组泛型对照 414 行。闭合类型及方法变量的 sizeof 得到 1965，三库 150 行 |
| 026、031 [只读借用](../../tests/compat/linked_byref/README.txt) | LocationAlias(7) 在 IL_0009 返回 5 | 保留返回元数据行和 RequiresLocationAttribute 方向，得到 642。120 次单次、15 批、82 次拒绝与恢复 |
| 027 [泛型静态字段](../../tests/compat/generic_static_exec/README.txt) | Slot 静态构造器 IL_0029 拒绝 Int64 | 闭合类型及字段定义持久键覆盖直接和间接访问。30 入口 62 行含 4 次预期异常。线程静态及并发初始化仍待验证 |
| 027 [初始化](../../tests/compat/statics/consumer.c)与[实例字段](../../tests/compat/instances/verify.py) | Deferred.Pure(6) 提前触发初始化异常。Inherited 拒绝本机整数字段 | BeforeFieldInit 按字段访问触发，268 行含 40 次预期异常。继承字段差分 132 行 |
| 028 [嵌套值字段](../../tests/compat/ref_struct_exec/README.txt)与[装箱](../../tests/compat/boxing/README.txt) | ReadAlias(1,1) 的 IL_001D、IsDateTime 的 IL_0001 均拒绝 | 引用字段别名和读写 2,160 行，装箱类型与可空转换 897 行。未证明一般跨帧内部地址逃逸安全 |
| 029 [接口分派](../../tests/compat/interfaces/README.txt) | 无关 IEquatable 槽干扰 Callback。StaticPair 拒绝受约束静态调用 | 显式槽共存与本地静态抽象接口组合实测 90 正常、6 异常。菱形重绑定另测 43 个映射和 185 次调用，未覆盖通用变体 |
| 030 [外部筛选器](../../tests/compat/bcl_audit/foreign_filter.py) | Entry.Blocked 在 IL_000D 返回 5 | 两个程序集的 0x0100000E 分别代表 OverflowException 和 DivideByZeroException，55 行覆盖匹配、未命中、自抛、重抛和恢复 |
| 031 [矩阵取址](../../tests/compat/struct_array_exec/README.txt) | MatrixAddress(1,1) 的 IL_001D 返回 5 | Int32 二、三维数组的 Address、别名、非零下界和 GC 后写回，2,200 行含 443 次预期异常 |

## 泛型候选口径

[泛型站点工具](../../tools/compat/bcl_audit/generic_sites.py)把第八批清单的 2,331 个候选与 8,844 个调用位置交叉核验。2,261 个声明观察到闭合实参，其中 1,553 个有直接闭合位置。另 70 个仅有开放位置，同入口 MethodSpec 可投影 128 个可能实例，均涉及接口或虚分派。没有由此推断它们进入过原版 IL。第八批清单重放件 SHA-256 为 40137f84d05ea362deecc51ebe0fb4da646a3a69ae258e16e9e3c5f39b5d7cf0。

## 集成后原版路径

Release 普通宿主和审计宿主均通过优先组 7,114 个入口、35,570 行。对比本次工作树基线的 2,912,342 行分派，72 个根在 87 个位置共改变 3,417 次直接调用。本次基线与第八批的原生操作子号另有 60 行差异，均位于 AssemblyContext 和 AppDomain，未混入迁移数字。原版优先与撤销版审计分派 SHA-256 同为 5453ab2d4570e7cffe0ff8c63eb834bda6617a382536816f1999d40b69700cd9，托管事件同为 204b131f4a5deb3719134477fe0e4ca3c2f6c64a8802ac054add6cc2a2a1eb32。

| 目标 | 优先组迁移次数 | 撤销版专项实测 |
| --- | ---: | --- |
| Single 和 Double 各八个分类方法 | 2,907 | 每个宿主成功 2,400 行、预期拒绝 2,400 行。涵盖 IsFinite、IsInfinity、IsPositive、IsPositiveInfinity、IsNegativeInfinity、IsNormal、IsSubnormal 和 IsRealNumber |
| Decimal.op_LessThan、op_GreaterThan | 10 | 直接和跨库包装各 300 行，22,408 个事件。含恢复共成功 610 行、拒绝 385 行。同句柄 C11 另测 24 次成功、72 次拒绝和 1 个失效句柄 |
| Math.BigMul(UInt64, UInt64, out UInt64) | 5 | 核验目标 0600063E、能力服务和原版软件路径 06000699。两种装载次序各 60 行成功及 300 个事件，三种缺件各 60 行拒绝。保留有符号重载 |
| ReadOnlySpan&lt;Int32&gt;.get_Item | 495 | Int32 和 UInt32 专项 35 次进入 06001CD9，32 次返回、3 次越界展开。另测 15 次拒绝及 15 次恢复。优先组其他实参仍有 3,913 次原生直调 |

原有托管调用树保持一致。事件从 26,338 增至 40,517，增加 6,081 对进入与返回及 2,017 次服务。CreateSpan 的静态数据投影、Unsafe.Add 和 Unsafe.BitCast 等服务均未计作对应方法的原版执行。撤销的旧入口限两个 Decimal 比较、十六个浮点分类和一个无符号乘法签名。跨度索引仍有部分原生绑定。

## 集成复跑

在仓库根的 x64 Developer PowerShell 中，按[开发指南](../development/DEVELOPMENT.md)准备 Python 依赖和 10.0.14 实现包。已运行的本地目录为 F:\nclr-build\cx32a\rel 和同级 final。运行期间勿同时重链这两台宿主。

```powershell
$b = Join-Path $env:TEMP ("nova-2431-" + [guid]::NewGuid())
$fx = "$env:ProgramFiles\dotnet\shared\Microsoft.NETCore.App\10.0.14"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DNOVACLR_AOT_TESTS=ON -DNOVACLR_CSHARP14_STRICT=ON
cmake --build $b --parallel 6 --target all bcl_audit_host
$p = "$b\tests\compat\priority"
$a = "tests/compat/bcl_audit"
python -B "$a/collection_instances.py" --build $b --runtime $fx --out "$b/collections"
foreach ($case in "foreign_filter","span_item_cases","classification_cases") {
    python -B "$a/$case.py" --hosts $p --runtime $fx --out "$b/$case"
    if ($LASTEXITCODE) { throw $case }
}
python -B "$a/bigmul_out.py" --hosts $p --runtime $fx --out "$b/multiply" --phase removed
cl.exe /nologo /std:c11 /utf-8 /W4 /WX /O2 /MD /Idocs/contracts /Fo"$b/recovery.obj" /Fe"$b/recovery.exe" "$a/decimal_recovery.c" "$b/novaclr.lib"
python -B "$a/decimal_compare.py" --hosts $p --runtime $fx --out "$b/compare" --recovery "$b/recovery.exe"
ctest --test-dir $b --output-on-failure --no-tests=error -j 3
```

## 第二轮隔离结果与集成判定

第一轮的[第九批明细](bcl-transitions/README.txt)按映像和 MethodDef 对 54,602 项重算。只观察到原版、混合、只观察到原生、未知分别为 104、1、19,973、34,524。含原版的声明从 89 增至 105。20 个直调迁移声明中，3 个先前已有原版嵌套调用，另一个只读跨度声明仍有原生实例。第九批使用固定输入，第十批与扩展主组需各自保留输入摘要。

下表来自隔离作者复跑。目录相对于 F:\nclr-build\cx32a，bNN/result.txt 记录命令及首次差异。来源和功能分别验收。

| 任务 | 复现和变化 | 已核对的范围 |
| --- | --- | --- |
| 024 | 同名多版本加载顺序有 33 行差异。修复后按绑定顺序核对。可回收上下文增加多对象事件环 | a01/tmp/order 共 250 行及相邻 300 行，b03 共 145 行 |
| 025 | 短整型数组保留元素有符号性。泛型约束区分一维向量与非向量单向兼容 | b06 共 28 入口 504 行，b07 共 5,184 组 |
| 026 | 外部闭合方法支持本机整数及当前映像内整数枚举的 sizeof。跨两层转发 UInt32 借用 | b10 两组各 150 行，b11 共 130 行及 90 次拒绝 |
| 027 | 三层继承的本机字段隔离，UInt64 泛型静态字段，循环初始化失败类型名 | b13 共 156 行，b14 共 75 行，b15 共 312 行。完整内部异常图尚未持久化 |
| 028 | 同映像、同投影且签名完全相同的引用字段地址合流。可空 Int64、Single、Double 装箱还原 | b16 新增 432 行及异类型拒绝，b17 共 1,012 行 |
| 029 | 装箱回调与无关显式槽共存。本地闭合泛型接口静态抽象分派 | b19、b20、b21 分组测量。三者同时合入后应核对 146 次正常返回及 6 次传播 |
| 030、031 | 外部筛选器与清理顺序、异常替换，矩阵构造支持显式下界 | b23 新增 20 行，b24 共 2,500 行。矩阵构造属于运行时服务 |
| 032、033 | 加载完整依赖后 String.Length 进入原版字段读取，ReadOnlySpan&lt;char&gt; 索引进入原版，GC 枚举委托数组活跃槽 | b05 的 15 行有 12 次原版进入，b25 索引共 32 次进入含 9 次展开，b22 快照 15 行 |
| 034 | 撤销 24 个整数奇偶和符号判断、12 个 Char 谓词、6 个 Decimal 静态关系签名的原生入口 | b09、a27/tmp/char、b18 分别有 240、3,600、1,800 次目标进入与对应返回。不可累加到第九批声明账 |
| 034 | BigMul 输出形参与两层转发，浮点分类同句柄补载 | b02/variants 新增 80 行，UInt64 数组另有 40 行仍拒绝。b30 同句柄成功 4,800 次、拒绝 7,200 次及过期 480 次 |
| 036、039 | 数组对象类型与元素类型共用映射，IEnumerable&lt;int&gt; 在本地方法间传递 | b26 锁定探针 75/105 至 95/105，b29 传递新增 45 行。Sum 仍走原生且默认硬件对照有 9 行溢出差异 |

b12 的[原生堆压力回放](../../tests/gc/lifetime_soak.py)在 rel 库上分别测全量和增量收集 524,288 轮。每模式累计分配 70,934,069,248 字节，每轮结束存活载荷为零。第 1,024 轮至末尾进程私有提交各增加 24 和 48 KiB。仅限受控原生堆和终结领取，不能推断长时无泄漏或性能优劣。复跑 `python -B tests/gc/lifetime_soak.py tests/gc/lifetime-soak-20261227.jsonl`。

首轮联合配置 joint 的 CoreLib、DHE、SDK 等 53 项通过。兼容配置 rel 出现加载、内建函数、类型及异常检查失败。以 Leaf.Evaluate 为例，歧义拒绝后对已登记映像中本地入口调用报状态 6、inconsistent verified frame。根因在 IR 验证后改变 linked。仅在未解析到外部边且没有上下文钩子时允许普通本地图，封存后再改标志仍必须拒绝。隔离重链原输入验证身份 928/928、双进程两代和内建调用 1,792 行。当前实现改在 IR 封存时一次决定链接状态。

## 联合复核与回归定位

主树为 F:\NovaCLR。a、b、c 子目录记录分工和原始增量，集成的事实来源为当前源文件。第二轮复查使用 rel2，锁定第三版二进制在 frozen3，源码快照在 waveC 和 waveC.sha256。构建产物不随仓库提交。重建时使用上文的 Release 配置，额外编译 `bcl_core_signature` 与 `bcl_linked_span`。第三版运行时已含以下修复。

- 空的程序集序列作为 LINQ 源时，复用正常的 `ArgumentNullException` 构造，保留参数名 source。旧结果 `SuspendedViews(int.MinValue)` 为 -2147483633，应为 -2147483393。三条路径原件、重建和相邻变体各 128 行通过隔离实测。
- 本机整数实例字段可以把可写权限收紧到只读，写入时拒绝。反向改变声明的只读权限在取址处拒绝。分别检查 nint 和 nuint 的标签。原第 153 项在 IL_0002 提前拒绝，修复后在预定的 IL_0009 拒绝非法写入。
- 合成受管引用签名的逃逸反例先检查原声明冲突，再分离测试副本的签名。类型单测区分已合法的本机整数和数组替换，以及仍须拒绝的错误实参。保留原变异计数。
- 第二版冻结主组只有 StringViews 与 WhiteSpace 的 10 行失败。StringViews(0) 应为 226486，在 IL_00D1 得到状态 3。只读内存转跨度时不能复制源字符串的附加身份。原内存继续保留该身份。修正后两宿主重跑同一个 DLL 的 MemoryMoreCases 各 40 行通过，新增含孤立代理项和切片的专项共 45 行。
- String.Length 与 List&lt;Int32&gt;.Count 共用受检接收者和按指令区分的空检查。匹配 System.Collections 与 CoreLib 的列表专项按两种顺序各 20 行，每序 35 次 getter 进入及返回。撤销 Add 后保留 10 行控制，另 15 行拒绝。未为列表构造和 Add 声称原版命中。
- 独立编译的签名矩阵原先漏计了 SByte.IsNegative，更新后逐个匹配 73 个标量声明、10 个内部助手并拒绝 15 个变异。另核验跨度 72 条断言及 5 个闭合集合声明。

首轮 rel 全量运行 227/241，后半程有新测试读取旧二进制的情况。第二轮 rel2 选取 16 项通过 15 项，仅剩编入空序列修复前的第 91 项。安装脚本第一次在工作树变动期间通过，两种配置之间有 32 份文件变化，不作为同版验收。后续安装必须使用同一份源码快照。

### 补充复跑

沿用上文变量，输出目录应为空。来源统计沿用各批锁定输入。委托快照从独立测试入口执行，不并入主组。

```powershell
cmake --build $b --parallel 3 --target bcl_core_signature bcl_linked_span
foreach ($probe in 'bcl_core_signature','bcl_linked_span') {
    & "$p/$probe.exe" "$fx/System.Private.CoreLib.dll"
    if ($LASTEXITCODE) { throw $probe }
}
foreach ($case in 'string_length','list_count','integer_predicates','decimal_relations','char_span_cases','bigmul_slots','handler_order','char_cases') {
    python -B "$a/$case.py" --hosts $p --runtime $fx --out "$b/$case"
    if ($LASTEXITCODE) { throw $case }
}
python -B "$a/sequence_slots.py" --hosts $p --out "$b/sequence_slots"
foreach ($name in 'bigmul','classification') {
    cl.exe /nologo /std:c11 /utf-8 /W4 /WX /O2 /MD /Idocs/contracts /Fo"$b/$name.obj" /Fe"$b/$name.exe" "$a/${name}_recovery.c" "$b/novaclr.lib"
    if ($LASTEXITCODE) { throw $name }
}
& "$b/bigmul.exe" "$b/multiply/caller/bin/Release/net10.0/BigMulOut.dll" "$fx/System.Runtime.dll" "$fx/System.Private.CoreLib.dll" "$b/multiply/oracle.tsv" "$b/multiply/sites.tsv"
python -B "$a/classification_cases.py" --hosts $p --runtime $fx --out "$b/classification_handles" --recovery "$b/classification.exe"
python -B tests/host/verify_install.py --toolchain msvc
```

## 冻结输入的来源变化

[第十批小表与复跑说明](bcl-widths/README.txt)沿用 7,114 个入口、35,570 行固定输入。第三版普通与审计宿主均逐行通过。与第九批的 2,912,342 条分派相比，44 个声明在 1,156 个位置有 285,957 次直调进入原版，涉及 1,859 个入口。包括整数 120 次、Decimal 70 次、Char 553 次、String.Length 283,371 次及只读字符跨度 Item 1,843 次。新增 1,169 次嵌套进入。既有托管调用树及其余分派逐行一致。此处未加载 System.Collections，亦未加入新委托样本。

| 互斥来源 | 接手时第八批 | 第九批 | 第十批 |
| --- | ---: | ---: | ---: |
| 仅原版 | 85 | 104 | 147 |
| 同时观察到原版和原生 | 4 | 1 | 1 |
| 仅原生 | 19,989 | 19,973 | 19,930 |
| 未知 | 34,524 | 34,524 | 34,524 |
| 合计 | 54,602 | 54,602 | 54,602 |

有原版执行证据的声明从 89 到 148。一个混合声明为 ReadOnlySpan&lt;T&gt;.Item，其他闭合实参还有 2,070 次原生直调。直接用例索引 30,434 和非常量缺项 18,591 沿用原始输入。撤销的原生入口按精确签名共 61 个，包含 16 个浮点分类、24 个整数谓词、12 个字符谓词、8 个 Decimal 静态操作及一个 Math.BigMul。保留的无依赖实例绑定、服务、跨库辅助调用和其他闭合类型不能计入撤销数。

### 安装和后端

锁定 waveC 的 3,345 个输入文件后在该目录执行 `python -B tests/host/verify_install.py --toolchain msvc`，Debug 与 Release 各 29/29 项及各 4/4 个独立 C11 消费者通过，见同级 installC.log。额外编译的 core_signature.cpp 签名矩阵和后补账本工具分别验证，未计入该安装轮次。

Wasm 专项见 c31/result.txt 和 c31/modules.json。使用 Node v26.13.0、SDK 内 Emscripten 3.1.56 包，-O0 和 -O2 各执行一个标量 AOT 模块及四个 GC、固定相关模块。核对 4 个表槽、8 种路由和相关 45 个源码及测试文件摘要。实跑使用隔离复制的生成器，随后重新链接的生成器对相同 Scalar.dll 生成的两个目标源码逐字节相同，未对第二个生成器重复执行全组。不能据此认定整个 VM、浏览器、DHE 或跨库 BCL 已通过 Wasm32。

```powershell
$tools = "$b/tools/aot"
$packs = "$env:ProgramFiles/dotnet/packs"
python -B tests/aot/wasm.py "$tools/novaclr_aotc.exe" "$tools/aot_test/fixture/bin/Release/net10.0/Scalar.dll" "$b/wasm-aot" --packs $packs
python -B tests/gc/wasm.py "$b/wasm-gc" --packs $packs --pins
```

## 后续增量与专项审计

当前工作树只允许按已核对的文件增量合并。d02、d11、d18 和 d28 以 waveC 为输入。stageD 为单独的集成源码，relD 为干净的 MSVC Release 构建目录，frozenD 保留同次编译的两个宿主、静态库和签名检查器。d23、d27 和 d30 更新旧版取证脚本。源码版本和证据不能跨目录随意配对。

- TASK-026、031 的普通跨库借用扩展到 Int64 和 UInt64 帧槽。签名保持 0x0A、0x0B 的区别，间接访问保留只读性和输出赋值检查。旧版 WideSigned(7)、WideUnsigned(7) 在 IL_0016 拒绝，新子集对照为 -207326770、2007265730。普通跨库引用仍不允许任意数组或对象内部地址。
- TASK-031、034 的 UInt64 数组使用独立元素身份。传给原版 Math.BigMul 的可写位置携带数组 ID、有效长度和下标。重新核对所有者与范围再写回。原有 80 行加上 40 行数组调用，两种加载顺序各 120 行。不能由此推断通用引用返回或异步保活。
- TASK-028、034 的 Decimal.CompareTo(decimal)、Equals(decimal) 取已初始化局部或值参数的只读地址。执行 0600039F、060003A2 并在 IL_0003 调入 VarDecCmp。两个旧原生候选已撤销。对象重载、数组和字段接收者、装箱及 callvirt 不在本组证明范围。
- TASK-039 的 List&lt;Int32&gt;.Capacity 不通过逻辑元素数推断。列表存储区持有完整数组和独立的有效前缀。原版 0600A443 的 ldfld 允许当前帧紧邻的 ldlen 读取槽数，不开放该内部借用逃逸。未显式提供外观程序集的兼容路径另计。构造、扩容、Add 未迁移。
- TASK-033 的 DelegateSnapshot 曾加入 Priority 顶层，使原始输入摘要检查提前拒绝。已移到独立 [CTest](../../tests/compat/priority/delegate_snapshot/verify.py)，保留三个入口及全部 15 行，分别执行微软参照、普通和跟踪宿主。历史主组保持 7,114 个入口。原始索引测试 16 项和独立用例均已复跑。
- 旧 Clamp 捕获有 200 个主根。原版 String.Length 新增 110 个独立根及 220 条事件，原有 7,376 条不变。检查器逐位置核对。异常组 570 行、29 个拒绝变异，历史版本使用显式 `--legacy-length`。原 BigMul 审计在迁移 UInt64 输出重载前使用 `--phase original`，当前 `--phase removed` 核对原版入口、BMI2 能力服务、软件分支和返回。保持其他重载的原生分派检查。

在上文基础上补跑，第三版的 40 行拒绝断言只适用于当时的 bigmul_slots.py。当前版要求数组结果符合完整的 128 位乘积。

```powershell
foreach ($case in 'decimal_receiver','list_capacity') {
    python -B "$a/$case.py" --hosts $p --runtime $fx --out "$b/$case"
    if ($LASTEXITCODE) { throw $case }
}
ctest --test-dir $b -R 'typed_linked_byref|linked_signature_test|managed_linked_locals|compat_array_storage|compat_priority_index|compat_delegate_snapshot|typed_constrained' --no-tests=error --output-on-failure
```

### 第十一批和第十二批的分派对账

第十一批第一次检查 7,114 个入口时，普通和审计宿主在 Collections26Cases 的 CollectionErrors、CollectionItems、CrossSequence 分别有 5、5、4 行错误。包装器每次调用后把有效长度覆盖为数组长度。只允许列表变更更新有效前缀后，双宿主先后各通过 90 行集合、1,305 行相邻回归和固定的 35,570 行。relD 第一次 CTest 选择 23 项，有上述错误和一项形状检查错误。修正版的 8 项选择包含 compat_priority，全部通过。第二个错误来自 ProjectionSlots.BadArray 的旧拒绝断言，现对同一签名检查 UInt64 和 Int64 的独立槽，并保留 Double 数组拒绝。在相同 Shapes.dll 下新断言通过且该组仍检出 11 个拒绝。

| 固定主组的互斥来源 | 仅原生 | 仅原版 | 混合 | 未知 |
| --- | ---: | ---: | ---: | ---: |
| [第十一批](bcl-receivers/README.txt) | 19,928 | 149 | 1 | 34,524 |
| [第十二批](bcl-indexing/README.txt) | 19,916 | 159 | 4 | 34,523 |

分母均为 54,602 个声明。第十一批 2,912,342 条分派中两个 Decimal 实例入口各 5 次直调改变，新增 149 次嵌套进入。额外显式装载 System.Collections 的 11 个入口、55 行只计子组。85 次容量读取进入原版，90 次 Count 仍为原版，5 次设置和 50 次 Add 保持原生。

第十二批的 stageF 与 relF 对应 frozenF 双宿主。普通与审计各通过 35,570 行。较上批改变 308 个物理位置、1,414 个入口的 258,155 次直调。String.get_Chars 使用帧内只读 UTF-16 地址，原版索引判断成功后才请求 Unsafe.Add&lt;char&gt; 服务，主组有 258,115 次进入返回。专项 30 行包括 16 次正常、9 次原版越界和 5 次调用方空引用。无依赖的实例路径仍单列。其余 40 次直调来自八个定宽整数类型的 IsPow2，全部进入原版 BitOperations.IsPow2。三个内层重载另有原生直调，UInt32 的原版嵌套调用消除一个来源未知项。相对第八批共撤销 71 个精确签名的原生替代。Int32 的重叠 IR 路径也已移除，同一声明只计一次。

首次生成 AOT 兼容集在 06000028 的 IL_0001 因移除 Int32.IsPow2 绑定而失败。迁移清单与 CMake 数量断言同步后，[完整分组](../../tests/compat/aot/README.txt)保留 50 个方法、22,134 行。relF 实测单映像 AOT 38 个方法、11,408 行、2,224 个异常、43,540 次预算中断、304 次清单拒绝。跨库组逐方法要求单映像拒绝，随后用解释器执行 12 个方法、10,726 行，含 3,186 个异常和 48,515 次预算中断。迁移的 31 行不计入 AOT。未测性能。

在上文定义的构建目录和实现目录下复验。第十二批由 casesF/status.txt 记录 9 个专项的退出码。一次完整重放需要固定输入和摘要，见两张来源表的随附说明。

```powershell
python -B "$a/test_priority_receivers.py"
python -B "$a/test_priority_indexing.py"
python -B "$a/integer_predicates.py" --hosts $p --runtime $fx --out "$b/pow2" --phase removed --pow2
foreach ($case in 'string_chars','gettype_vectors') {
    python -B "$a/$case.py" --hosts $p --runtime $fx --out "$b/$case"
    if ($LASTEXITCODE) { throw $case }
}
ctest --test-dir $b -R '^compat_aot_test$' -V --no-tests=error
```

## 联合构建与专项覆盖

第十二批对应 stageF。stageG 从该版本继续合并，运行时统一重编译，尤其不能混用 LinkedArguments 和初始化缓存布局变更之前的调用方。冲突集中在 execute.cpp、dispatch.cpp、interfaces_test.cpp、verify.cpp 和 linked_scalar.cpp。分别保留初始化失败原因、事件根、Decimal 字段、接口继承和闭合映射、字符与委托跨度的确定赋值、实例字段的受检借用。

以下为 Windows x64 作者隔离差分的覆盖范围。独立测试的行数不加进主组声明数。以[任务表](../tasks/TASKS.md)为整体验收状态。

| 任务 | 运行时行为和实测 | 边界 |
| --- | --- | --- |
| 024 | 资源流与事件快照合并 36 个入口、180 行。回调内退订、再收集后，通知仍持有快照与参数。文化回退从拒绝区域后的合法变体扩展至 483 项 | 单个变体。未覆盖完整全球化和并发卸载 |
| 025 | 泛型约束追加 500 组，86 接受、414 拒绝。验证 IEnumerator 的继承和引用协变 | 约束成立不能证明接口目标已执行 |
| 026 | 三个程序集的泛型类型与泛型方法传入宽窄不同的枚举。Widths(7) 两种顺序分别得到 16429、35117，错误底层字段仍拒绝 | 枚举由目标程序集定义 |
| 027 | 泛型静态 Single、Double 及 !n 浮点字段 46 个入口、96 行。初始化失败后循环读取内部原因，Cycle.Cause(0) 从 -1 修正为 -2147352562 | 原因链有节点和文本上限，未覆盖完整堆栈和引用同一性 |
| 028 | Nullable&lt;UInt64&gt; 新增 69 行，累计 1,081 行。三级含引用值复制共 2,880 行。普通类 Decimal 实例字段经别名改写和 GC 后实测 40 行、734 条托管事件 | 静态 Decimal 字段和缺件各 5 行拒绝 |
| 029 | 多层接口继承实测 53 对映射、230 次调用。另查两种闭合接口 11 对映射。静态虚方法默认体和显式实现覆盖 178 次泛型调用与 6 次异常传递 | 额外 11 对只查目标。框架 128 个实见闭合引用映到微软参照 105 个 MethodDef，NovaCLR 849 次仍为原生 |
| 030 | [跨库重抛](../../tests/compat/bcl_audit/foreign_rethrow.py)新增 5 行、35 条托管事件和 10 条分派，删除与重复变异 90 次均拒绝 | 直接比较异常引用始于调用方筛选器 |
| 031 | 三维非零下界扩展至 3,000 行，330 行预期异常。Span 与 ReadOnlySpan 的字符接收者局部从 70/85 至 85/85。76 次原版索引中 21 次越界 | 另 9 行在切片时已经抛出 |
| 033、035、036 | 委托快照独立测试扩到 25 行。分代对象图补充跨代存活、弱引用和增量期间失去末根。数组反射两种依赖配置均从 175/185 至 185/185 | 另保留 10 行拒绝。反射可赋值查询不改变有符号和无符号元素存储身份 |

### 第十三批与限制

[第十三批变化](bcl-hex/README.txt)对照 frozenF 与 frozenG，同一主组的两个宿主各通过 35,570 行。2,912,342 条分派中只改变 150 次。Char.IsAsciiHexDigit、IsAsciiHexDigitUpper、IsAsciiHexDigitLower 三个绑定已经撤销，主组各 50 次进入原版，且各自通过 IL_0001 进入对应的 HexConverter 方法。内部辅助方法不属于公开声明分母。

| 仅原生 | 仅原版 | 混合 | 未知 | 总数 |
| ---: | ---: | ---: | ---: | ---: |
| 19,913 | 162 | 4 | 34,523 | 54,602 |

自第八批后按签名撤销 74 个原生替代。不能将 74 与观察到的 166 个原版声明相加。第十二批与第十三批的紧凑表已从主树复核，完整重放读取相应输入和依赖。源代码快照 stageG、编译目录 relG、双宿主 frozenG 都在构建区。第十二批 21 项 CTest 选择通过。第十三批 84 个公开目标签名、12 个内部辅助方法和 19 个变异拒绝均通过。独立 C11 同句柄补载 Decimal 实例 3,240 次成功、5,040 次预期拒绝、240 个过期句柄，Char 十六进制方法 864 次成功、1,440 次预期拒绝、48 个过期句柄。

以下命令沿用上文路径。编译 C11 验证器时使用相同版本的静态库。

```powershell
python -B "$a/test_priority_hex.py"
foreach ($case in 'decimal_field','foreign_rethrow','char_cases','char_span_cases') {
    python -B "$a/$case.py" --hosts $p --runtime $fx --out "$b/verify-$case"
    if ($LASTEXITCODE) { throw $case }
}
foreach ($name in 'char_hex','decimal_receiver') {
    cl.exe /nologo /std:c11 /utf-8 /W4 /WX /O2 /MD /Idocs/contracts /Fo"$b/$name.obj" /Fe"$b/$name.exe" "$a/$($name)_recovery.c" "$b/novaclr.lib"
    if ($LASTEXITCODE) { throw $name }
}
python -B "$a/char_hex_recovery.py" --host "$b/char_hex.exe" --runtime $fx --cases "$b/verify-char_cases"
python -B "$a/decimal_receiver_recovery.py" --hosts $p --runtime $fx --recovery "$b/decimal_receiver.exe" --out "$b/recovery-decimal"
```

[长度扫描](../../tests/compat/bcl_audit/sum_threshold.py)在 frozenG 以默认门槛退出 1。660 行全部为原生 Sum，长度 32 有 6 行与默认硬件参照不符。实际输入和结果见[技术债](../tasks/TECH_DEBT.md)。解析到 System.Linq 的方法声明不能证明执行。

## 第十三批后的合并复核

stageH 在 stageG 之后修复三个问题。测试针对合并版重新构建，仍限 MSVC x64 Release。

1. 外层与内层静态构造器先后写入 3 和 4。内层异常原因缓存达到节点或文本预算后，外层未记住拒绝，连续调用把记录从 34 改成 343、3433。现在保存共享的拒绝记录，状态 7 不变，六次调用均得到 34，缓存用量不增长。常规 C11 宿主 260 次调用、348 行、40 个预期异常。
2. 无接收者的派生接口曾使闭合的 UInt32 接口映射失败。另一个接收者只增加无关的本地接口链就会使 StaticThird(int.MinValue) 以状态 5 拒绝，参考值为 -2147483635。现在按接收者可达的接口闭包核验。普通映射 53 对、230 次调用，泛型正常调用 178 次和异常传递 6 次，另有 11 对只核对映射。
3. 只读字符跨度别名在 IL_0065 的 ldobj 防御性复制被拒绝。对实际 TypeSpec 复用接收者检查，保留来源和只读性。委托快照扩到 6 个入口、30 行，同帧还包含可写及只读字符跨度、GC 与 finally。

初次构建遗漏委托测试依赖的 compat_priority，三项通过，一项未运行。补齐后 hFinal.log 记录四项均通过，原始输入和拒绝断言全部保留。

```powershell
cmake --build $b --parallel 5 --target priority_plain compat_priority compat_statics novaclr_interfaces_test novaclr_constrained_test
ctest --test-dir $b -R '^(compat_statics|typed_interfaces|typed_constrained|compat_delegate_snapshot)$' -V --no-tests=error
```

在 stageH 对相同的 Priority.dll 和 cases.tsv 调用 test_priority_transitions.run_hosts。frozenH 双宿主分别通过 7,114 个入口、35,570 行。两份输出、两份错误流及分派和托管轨迹与 frozenG 逐文件 SHA-256 相同。见构建区 replayH.log 和 h32。第十三批的声明账因此沿用。下列摘要用于核对本机产物，重新构建可以生成不同的二进制。

| 文件 | SHA-256 |
| --- | --- |
| priority_plain.exe | `0f729a0dbb43320657d32a3a6c57b6f07c040b747c478050acbd32fd9a025f34` |
| bcl_audit_host.exe | `7eb5100bab8bb2fb007d8af2b192b5b7d9ed17cc550c33a523c91517c8be2a02` |
| audit.tsv | `fa054ed88fd916eb85d7c8820804294e50cde2feba6fe2b7303d17e12a8b724d` |
| managed.tsv | `9a6adff6671f2f41f1eac9a9eea478ce45aa8001acb097a0167f076b5b9ee475` |

脚本自检在主工作树运行。前八批校验 summary.json。第九至十三批用各自的小表与显式测试套件核对任务合计。隔离副本去掉一个清单项、重复清单项、改坏摘要格式、改动 changes.csv 均被拒绝。第九批另用原始捕获重放 2,912,342 条分派，核验 3,417 次变化。小表校验本身不会启动虚拟机。

stageH 重新从独立目录运行 `python -B tests/host/verify_install.py --toolchain msvc`。installH.log 记录两种配置分别安装和独立链接的结果。四个外部消费者分别验证上下文、加载、标量和批量调用。

| Windows x64 配置 | 安装用 CTest | 外部 C11 | Clamp 额外输入 |
| --- | ---: | ---: | --- |
| Debug | 29/29 | 4/4 | 边界 49 组，固定种子 256 对 |
| Release | 29/29 | 4/4 | 边界 49 组，固定种子 256 对 |

### 联合回归的版本边界

- stageG 的 MSVC Release 从独立目录完整构建。运行 `ctest --test-dir $b -j 4 --no-tests=error --output-on-failure`，testsG.log 记录同一轮 242/242 通过，耗时 1,397.80 秒。这是测试耗时，不能用于比较 VM 性能。
- stageH 在此之后修改三个运行时单元、夹具和静态初始化测试。上面的四项 CTest、双宿主主组与两种安装配置使用 stageH。没有把前一版的 242 项归为 stageH 全套复跑。
- 跨后端复验使用 relG 的生成器及 Scalar.dll、stageH 源码、frozenH 静态库和 Node Wasm32。43 个标量框架及 AOT 输入在两版一致。x64 与两版 Wasm32 均核对 8 种混合调用组合、异常、预算、回退与循环。单映像生成器对 Int32.IsPow2 的直接及嵌套调用在两端均拒绝，不生成文件。BitOperations.IsPow2(UInt32) 的 8 个输入在两端均与微软参照一致，每次 AOT 调用核对一次命中。见构建区 h31/result.txt、h31/tmp/status.log 与 h31/tmp/powcase/check.log。这里没有运行跨库原版 IsPow2 的 AOT，也未覆盖三个带类型执行单元的 Wasm32 行为。
