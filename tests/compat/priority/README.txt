TASK-024 至 TASK-033 · Windows x64 公开宿主差分

在 MSVC x64 开发者环境使用根工程 Release 联合配置，命令见
docs/development/DEVELOPMENT.md。$b 为启用 BUILD_TESTING 和 NOVACLR_COMPAT_TESTS
的外部构建目录。准备 .NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。
从仓库根开始，输出目录必须尚不存在。

verify.py 从同一 Microsoft.NETCore.App 10.0.14 目录显式加载以下 16 个文件。
可传 --dependency <Microsoft.VisualBasic.Core.dll 完整路径> 指定安装目录。
路径由测试宿主提供，运行库不搜索文件。缺件或重复身份不得悄悄退到已撤销的绑定。

    priority_plain.exe --load Microsoft.VisualBasic.Core.dll --load System.Runtime.dll --load System.Private.CoreLib.dll --load System.Memory.dll --load System.Text.Encodings.Web.dll --load System.Text.Json.dll --load System.Threading.Thread.dll --load System.Linq.Expressions.dll --load System.Diagnostics.Tracing.dll --load System.Runtime.InteropServices.dll --load System.Reflection.Metadata.dll --load System.Collections.dll --load System.Linq.dll --load System.Threading.dll --load System.Numerics.Vectors.dll --load System.Runtime.Intrinsics.dll Priority.dll cases.tsv
    priority_verify.exe --priority Priority.dll Microsoft.VisualBasic.Core.dll System.Runtime.dll System.Private.CoreLib.dll System.Memory.dll System.Text.Encodings.Web.dll System.Text.Json.dll System.Threading.Thread.dll System.Linq.Expressions.dll System.Diagnostics.Tracing.dll System.Runtime.InteropServices.dll System.Reflection.Metadata.dll System.Collections.dll System.Linq.dll System.Threading.dll System.Numerics.Vectors.dll System.Runtime.Intrinsics.dll

    cmake --build $b --parallel 5 --target compat_priority priority_plain priority_verify
    $p = "$b/tests/compat/priority"
    $runs = Join-Path $env:TEMP ("nclr-priority-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --verifier "$p/priority_verify.exe" --output $runs
    cmake --build $b --parallel 5 --target compat_rune_roundtrip typed_storage_stale
    ctest --test-dir $b -R "^(compat_priority.*|compat_rune_roundtrip|typed_storage_stale)$" --output-on-failure

System.Linq.dll 的 Sum 和 Min 调用还需两个向量转发程序集。缺少其中之一时，
相应的托管调用必须在执行前拒绝。旧的十四件归档仍按原清单回放。

复验 ContextLockCases 时复用上一步生成的 Priority.dll 和 cases.tsv。
原六个依赖和完整清单缺少 Thread 转发程序集时都应在执行前拒绝。
补齐转发程序集、完整加载、反序加载时，三种宿主须一致，审计须记录原版线程属性 IL。

    cmake --build $b --target priority_plain compat_priority bcl_audit_host
    python -B tests/compat/priority/verify_thread_context.py --hosts $p --fixture $runs --out "$runs-thread"
    python -B tests/compat/typed_sdk/test_priority_browser.py

单独核验 JSON 登记与同句柄补件时，$fx 指向上述实现目录。先构建同批宿主，
然后运行原输入、无登记、部分登记、批量原位重试与 JsonSegmentCases。

    cmake --build $b --target priority_plain bcl_audit_host bcl_json_skip_recovery
    python -B tests/compat/bcl_audit/json_iteration.py --hosts $p --runtime $fx --out "$runs-json" --recovery "$p/bcl_json_skip_recovery.exe"

离线检查可运行 python -B tests/compat/priority/test_trace_images.py。单文件采集器
direct_cases.py 保留历史三件套的六列默认值。用 --implementation 文件名 SHA256 逐项追加
默认值以外的实现程序集，保持上列顺序。配对时按 typed_sdk/priority_framework.py 的
目标清单验证摘要。旧归档仍按原始依赖和顺序回放。
七列采集保留所有框架事件的原始顺序，归档回放时按原参数和摘要核对。

每步检查退出码 0。失败时保留新目录，先检查首个 token、IL、诊断、结果以及
写入哨兵。重编依赖发生变更的 C++ 文件、静态库和使用它的宿主后另开目录。
只有可信测试输入才可交给外部命令和微软运行时。

输入和判据

Priority.csproj 只取本目录一级 C# 文件。oracle/Program.cs 以 .NET 10.0.14
在 InvariantCulture 下逐个调用公开 *Cases 类型的所有公开静态方法，参数为
0、1、-1、Int32.MinValue、Int32.MaxValue。输出 cases.tsv，逐行记录类型、
方法和五个参考整数。公开静态类缺少 Cases 后缀时拒绝生成清单。任何未处理异常均失败。捕获异常的入口通过返回值核对
匹配到的处理程序及选定的状态。输出 exceptions=0 只表示没有异常逃逸到宿主。

priority_verify 仅验证计划和变异拒绝。随后两个 C11 宿主均从同一标准 DLL
执行，只经公共 ABI 传入 Int32。普通宿主使用原库。插桩宿主只为执行器定义
NOVACLR_PRIORITY_TRACE。compat_priority 另启用 NOVACLR_PRIORITY_IMAGE_TRACE，
执行时在所有 --load 前加 --trace-images 即可逐行记录调用方映像。默认仍输出六列。
verify.py 比较两端完整输出，保留七列 raw-images.tsv，第七列为调用方 DLL 的
SHA-256 小写十六进制摘要。逐行取前六列生成 raw.tsv，次数和顺序不变。
只把 Priority.dll 的 IL 站点写入原六列 trace.tsv，框架 IL 站点写入 framework.tsv，
服务事件写入 services.tsv。后两张表保留第七列。分别按调用方映像、入口、方法令牌
和偏移去重。同站点一次指令与一次服务分别保留。未知映像、输入变化或同类事件
的操作码或令牌不一致均失败。插桩回调不进入普通安装库，不修改公共 ABI。

成员证据使用 tools/compat/coverage/README.txt 的 priority.py 和预检步骤。
从入口实际命中、调用方元数据、偏移和原始指令反解到完整声明，需要与公开
或受保护清单精确匹配。禁止从源码提及、未执行路径、静态引用数量、参考
运行成功或签名绑定成功推断托管覆盖。C# 可能将 ReferenceEquals 降为 ceq。
delegate_refs、native_ops、object_refs 与 tools/compat/coverage/span_refs.py 使用
独立可重建映像。原生整数运算符与 Object.ReferenceEquals 采用显式成员引用，
防止仅凭算术指令或 ceq 判定成员调用。另见 ../typed_sdk/priority-wasm.txt。

独立局部量测试使用无 conv.* 的标准 IL，避免编译器提前窄化掩盖槽位错误。

    python -B tests/compat/priority/narrow/verify_slots.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

narrow/Program.cs 创建 DLL 后由微软运行时读回执行。两个宿主分别复用此 DLL
和五行 TSV。Boolean 以低 8 位保存，不能归一化成 0 或 1。Char 和 UInt16
取低 16 位，Int16 读取时符号扩展，UInt32 保留全部位。5 个入口共 25 行，
不计入成员覆盖。

独立组合测试

    python -B tests/compat/priority/combinations/verify_mixed.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

C# 14 的扩展属性和方法、field、分部构造器、空条件赋值、委托、数组到跨度
转换与大小端、Rune、StringBuilder 和元组相互调用。每个配置独立编译并在
.NET 10.0.14 上执行，同配置两个宿主必须逐项匹配，Debug 与 Release 参照
必须逐字节一致。两配置各 10 个入口、50 组调用。原始 TupleAndRange 在
IL_0024 被拒。允许已校验的整数 ValueTuple 按值返回后，ReturnedRest 又在
IL_0014 被拒。限定 Rest.Item1 的可写视图并保留完整的外层元组后重跑通过。
必须保留原副本，另一副本写第八项时不得清空其他项。

async_cases/README.txt 另述同步回调、异常和真实异步调用的拒绝与恢复。
../rune_roundtrip 和 ../typed_storage/stale.cpp 是原生组件压力测试。
这些测试均不增加主组声明数。

2026-12-18 作者复跑

Windows x64 MSVC 19.44 Release，SHA-256
    Priority.dll  c622eabca34a7353151ee806638ee1709ab8918ced01755222ebffbff093420d
    cases.tsv     591b2c83260138ccdd3e6bc190b33e3be8862734ef70bb403cc437a539461330

1164 个入口、5820 行全部匹配，验证器拒绝 109 类内建变异和 5 种句柄替换。
验证器检查的 1165 个方法比宿主多一个嵌套类型的 NamedDelegateCases+Base::Compute。
只按实际执行的公开入口统计。宿主末行打印尝试总数，须同时确认退出码为零
且逐项 PASS 与微软参照的入口和输入相符。
旧批次另将本地异常两层构造器的 ldarg.2 分别替换为 ldnull 或 ldarg.1，四次均被拒绝。
旧执行器在数组重复键排序、八元组、类型句柄和字符局部量校验上出现差异。
后续遇到本地异常基类传参在 IL_001D 被拒及 InvalidComparison 在 IL_0000
被拒。检查完整构造链并投影 System.Runtime 的 StringComparison 枚举局部量
后，独立重链和 CMake 宿主均在相同输入上通过。继续接入字段引用、字符串、
Rune、二进制读写和异常后，首轮 497 个入口中有 46 个失败。修订签名、局部量
存取、可写引用和绑定校验后使用最终映像从头复验。逐站点结果见
../coverage/priority-sites.csv，输入和执行文件摘要见 ../coverage/priority-summary.json。

范围

* TypedReference 目前只处理指向 Int32 的有效引用，按类型身份核对哈希关系。
  支持本地类公开实例字段及从装箱结构体开始的嵌套值类型 FieldInfo[] 路径。
  普通类内嵌结构体和 BindingFlags 重载未覆盖。对象克隆只验证选定布局。
* 同步终结覆盖复活、继承、重新登记和抑制。部分回调和对象图仍拒绝收集。
  Action 和 Func 的泛型实参限 Int32、String、Object 及已支持的本地类。
  开放实例限非虚方法，本地接收者需通过签名校验。
* Tuple 及 ValueTuple 长链转换限定 Int32。tuple_refs 生成直接调用重写的
  51 个入口。value_refs、text_refs 和 memory_refs 另核对 16、9 和 12 个目标。
  泛型布局、自定义比较器和未覆盖的别名切片均有限制。
  对象数组参加 GC 根枚举，多维数组只验证零下界二维、三维 Int32。
  assembly_bytes 验证字节加载及事件。native_null 独立检查指针转换及拒绝。
* 反序列化测试覆盖 48 个受保护的框架基类构造，限同一异常类型的受控往返。
  本地异常需逐层按序转发全部参数，无字段或额外行为。消息按英文环境核对。
  部分 ThrowIf 验证参数名、实际值和格式化消息。AggregateException 可接收
  异常数组，未实现任意可枚举输入。取消令牌限默认状态和布尔构造。
* BinaryPrimitives 覆盖大小端、切片和短缓冲区。含 Half 和 128 位读写。
  Rune 已验证 UTF-8 和 UTF-16 编解码，以及字符跨度枚举和写入。
* Unicode 分类采用 Unicode 16，大小写固定为本机 ICU 64.2 数据。只测已绑定
  的序号比较及忽略大小写行为。平台默认换行在 Windows 和 Wasm32 分别核对。
  不变文化比较、搜索和替换仅覆盖可打印 ASCII，规范化限 ASCII。
  ReadOnlySpan<object> 与 ReadOnlySpan<string> 只覆盖对应数组的只读视图。
  组合格式仅核对空提供器、受限整数和对象输入。按名称建立委托使用同一
  映像中的已规划 ASCII 方法名和精确签名。未支持任意动态重写、区域性和泛型闭合。

独立复验下列九个显式组。按完整声明和目标调用位置核对，不能把辅助调用也
算作直接覆盖。随机哈希比较限进程内关系。

    python -B tests/compat/priority/tuple_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/value_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/text_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/memory_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

    python -B tests/compat/priority/dynamic_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/exception_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/attribute_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

    python -B tests/compat/priority/binder_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

    python -B tests/compat/priority/search_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

dynamic_refs、exception_refs、attribute_refs 和 binder_refs 分别核对 26、4、2、1 个直接目标。
search_refs 为 ContainsAny 和 IndexOfAny 各发出一个可写 Span<char> 的精确签名，
核对 50 条轨迹中的 10 条目标调用。C# 主组的 Writable 绑定只读形参，不替代本组。
binder_refs 直接调用 DynamicMetaObjectBinder.Bind 的重写，只覆盖单参数 Int32 转换。
ArgIterator 核对默认实例、空句柄和本地静态 Int32 方法的活动变参帧，
另见 vararg_frames/README.txt。StrongBox 仅验证 Int32 及 IStrongBox 装箱路径。
MemoryPinCases 检查切片地址关系、释放和跨 GC 保活。指针只供身份与空值比较。
MemoryManager 和外部固定句柄仍不支持。跨度枚举器核对 Int32 读写与复制。
SearchValues 仅验证字符集合和序号比较的字符串集合。SpanAction 及
ReadOnlySpanAction 的同步路径只验证选定的元素和状态，异步拒绝路径单列。
域的监控测试只比较累计量增长和大数组保活。自身统计限托管载荷。

指针字符串只允许受检栈块，sbyte 限 ASCII。VB 后期绑定只接受选定的数组、字符串、字段和
参数布局。FallbackInvokeDefault1 仅比较无效调用。程序集枚举只暴露本运行时
管理的映像，默认基目录不映射宿主文件系统。字符大小写和区域比较仍有限制。

单独验证直接引用重写方法的 MemberRef 及其调用位置。

    python -B tests/compat/priority/domain_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

DomainRefs 直接引用 AppDomain 和 AssemblyLoadContext 重写的 ToString。
.15 两宿主在 IL_0005 拒绝，.16 起两宿主均通过 10 行直接调用与
10 行 Object.ToString 对照。公开常量的内联值对照见
literals/README.txt，独立元数据访问及拒绝记录见 literal_access/README.txt。

dev.20261218.16 在双宿主各通过 1235 个入口、6175 行，验证器拒绝 115 类内建变异与
5 种句柄替换。domain_refs、base_refs、delegate_protected 复核非普通 C# 调用路径。
literal_access 验证优先组 46 个字段，catalog_access 覆盖整个 Int32 枚举与 Char 目录。
两组均保留常量字段在成员清单的直接访问缺项。见各子目录 README.txt。

dev.20261218.17 在两宿主各通过 1374 个入口、6870 行。验证器另检查
NamedDelegateCases+Base::Compute 和 HelperPlatform::Dynamic，拒绝 128 类内建
变异及 5 种句柄替换。动态代码功能标记单独检查，微软运行时返回 3，NovaCLR 返回 0。
该差异未计入通过行。额外的独立调用按下面两条命令重建。

    python -B tests/compat/priority/delegate_protected/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/date_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

前一组区分合法受保护调用、无权访问、混合入口和序列化对照，后一组验证
DateTimeConstantAttribute.Value 的直接读取。async_cases 记录 Task 终态行为。
范围限受检的参数和实例形态。TimeSpan、Decimal、Convert、List<int>、Uri、表达式树
和常量读取的边界分别见对应 *17.cs。URI 测试不执行网络请求。

dev.20261218.18 两宿主各通过 1469 个入口、7345 行。验证器检查 1471 个方法，
拒绝 131 类内建变异及 5 种句柄替换。另按 async_cases/README.txt 核对终态
延续及内联数组调用，.18 的 Suspend 仍应拒绝。日期常量只读字段可作为实例
方法接收者，构造写入须在验证阶段拒绝。TimeSpan、Decimal 和 DateTime 的
数值与格式化范围分别见 Time18.cs、Decimal18.cs 和 DateTime18.cs。

合同通知单独验证。仅在 contract_refs/README.txt 指定的锁定环境中，由
verify.py 驱动独立参照子进程，禁止将其合并到默认的 Priority.dll。没有
监听器或监听器不抛出异常的路径只在 NovaCLR 上验证，使用以下命令。

    python -B tests/compat/priority/contract_rejection/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

每个宿主应有 10 次状态 5 和 10 次恢复。拒绝路径不计入成员命中。

dev.20261218.19 对异步状态机增加两个独立复验入口。第一条使用与早期版本相同的
AsyncCases.dll，--b18 用于历史拒绝复验。第二条核对深链实际调用次数和退出状态。

    python -B tests/compat/priority/async_cases/verify_async.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/async_depth/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

挂起与恢复限定一次调用内，任务通过 TaskCompletionSource<int> 显式完成。
不支持的阻塞读取和未完成退出仍必须拒绝。十进制字段通过
decimal_refs/verify.py 加载五个有存储的静态只读字段，按完整键去重。
这些字段与 literal_access 中无静态存储的公开常量分开统计。

另用 wide_catalog/verify.py 从 Microsoft.NETCore.App.Ref 10.0.14 读取全部公开
Int64、UInt64 和对应枚举常量。在 .19 两个宿主各执行 700 行反射和对照，
345 行加载异常，实际轨迹 2780 行。见 wide_catalog/README.txt 与 summary19.json。

dev.20261218.20 的独立测试

    python -B tests/compat/priority/literal_info/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/literal_access/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --storage
    python -B tests/compat/priority/decimal_operator_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/platform_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"
    python -B tests/compat/priority/async_depth/verify_join.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

以上命令均可增加 --output 新目录留存。字段属性组对 46 项逐一检查
GetValue(null)、装箱身份、Attributes、IsStatic、IsLiteral 和 IsInitOnly。
另用普通只读字段确认当前拒绝范围。各端 1380 个常量结果、5 次拒绝和 5 次恢复。
取地址和写入组分别捕获 230 次 MissingFieldException，另行保留旧 ldsfld 组。
在旧 .19 宿主上取地址与写入均为状态 5，不能把旧拒绝计为捕获成功。
另外两组直接引用探针覆盖 9 个 Decimal 声明和 8 个平台及版本声明，须与主组去重。

TaskJoin20、JoinDepth20 和 JoinRoots20 覆盖未完成 Task<int> 的组合、异步等待、
重复输入、回收、结果顺序和失败传播。PendingJoins 的十次未完成退出仅验证
NovaCLR 的拒绝策略，未按二进制返回值计入主组。ByteLocals20 保留了首次
窄整数失败时的签名和 IL 形状，另在 typed_signatures 中验证窄整数局部写入。
三角和对数样本的量化结果只适用于所选输入，不能用于断言浮点末位一致。

dev.20261218.21 的主组有 1975 个入口，每端 9875 个输入。在根目录使用同一
Release 构建的两个宿主，另行逐字段核对 10.0.14 公开常量。$native 和 $plain
分别是 compat_priority.exe 与 priority_plain.exe 的路径。$surface 是相同版本
的声明清单目录。$inline 与 $reflect 要指向不同的新目录。

    python -B tests/compat/priority/literals/verify.py --native $native --plain $plain --surface $surface --output $inline
    python -B tests/compat/priority/all_literals/verify.py --native $native --plain $plain --output $reflect
    python -B tests/compat/priority/all_literals/replay.py --run $reflect --inline $inline --mutations

每步都应退出 0。前两步各自生成清单和程序集，执行微软参照和 NovaCLR 两端。
第三步只读本地证据，核对宿主摘要、程序集简名与类型及字段的唯一交集，按
参考方法 IL 还原每个调用站点、输入、顺序和次数。参考包身份由清单摘要固定。
5,577 个字段应全部匹配，59 批、每端 27,885 个输入及 838,720 条反射轨迹。
--mutations 另行拒绝十类归档变异，包括重算校验值后的调用乱序。
全量生成和执行作为单独验收，未包含在 CTest 中。结果见 all_literals/summary21.json。
常量不增加直接访问索引。对优先组的三个访问操作另见 literal_access/storage-fields21.csv。

区分已验证的字面量与其他直接缺项

使用前述相同构建的 $reflect 和 $inline，$gate 指向 10.0.14 成员预检输出，
$split 必须为新目录。不要将不同版本的宿主混在同一组中。

    python -B tests/compat/priority/all_literals/test_partition.py
    python -B tests/compat/priority/all_literals/partition.py --run $reflect --inline $inline --worklist $gate --output $split

首步运行四个分组测试。第二步核对清单、双宿主内联与反射结果，用完整程序集
身份、属主、字段名、字段签名和可见性取交集。枚举使用声明的枚举类型，不能
按底层整数类型或属主类型代替。constants.csv 保留原始缺项并附上两种测试入口，
other.csv 保留其余缺项，summary.json 按 TASK-024 至 TASK-051 分列。只用于
安排开发，不更改预检、授予直接调用计数或判断任务完成。当前脚本要求这版
清单仍把全部公开字面量列为直接缺项，否则在写出结果前报告不一致。
同一份 .21 预检分别配对 .21 和 .22 的测试产物，见 all_literals/partition21.json
及 partition22.json。后者复用 .21 的直接索引基准，不代表 .22 的全量索引重建。

dev.20261218.23 与 .24 的能力查询和字段验证

    python -B tests/compat/priority/hardware/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output "$runs-hardware"
    python -B tests/compat/priority/missing_literal/verify.py $p --identity "$p/priority_literal_identity.exe" --output "$runs-signatures"

第一条保留 .NET 默认进程和 DOTNET_EnableHWIntrinsic=0 子进程两组结果。
与软件路径对照 95 个 ISA 能力标志及固定宽度向量查询。核对 18 个入口、
90 行输入、1055 条调用轨迹。再改坏顶层类型、嵌套类型、程序集名称和向量
泛型类型，两个宿主各应拒绝 20 行，跟踪宿主不得留下执行轨迹。
第二条包含同名字段错签名、栈类型校验、恢复和 46 项全量检查。
两条命令从 .24 起都由 CTest 运行。全量 5577 个字段仍需另行执行。

.23 主组 2193 个入口、10965 行输入。.24 主组 2453 个入口、12265 行输入。
调试旧的二参数 Uri 构造时同时复跑 NamedDelegateCases.Overloads，
该用例同名方法扫描可触发 UriRelativeCases.Combine。只运行 Network24Cases
或把新增用例编成单独程序集不能检出该回归。复验须保留整套 Priority.dll。

dev.20261218.25 回归范围

从首段的完整联合命令开始，固定 .NET 10.0.14。新增 16 个夹具、256 个入口，
其中 255 个入口首次用旧宿主复跑时失败。Path 切片是已有行为的回归。
最终使用整套 DLL 验证 2709 个入口和 13545 行输入，另由 priority_verify
检查 2712 个方法、149 类绑定变异和 5 类句柄替换。

先用 --priority 检查实际程序集，再跑普通和追踪两套宿主。首轮可链接版本
的 9 个失败入口覆盖下列四个问题，使用相同的 .NET 参照重跑。

  Attributes25Cases.Compare_1 通过 ValidationAttribute 基类调用虚属性。
  Exception25Cases 的 License、LicenseCatch、SecurityText 使用受限的 Type 参数。
  Network25Cases 的 Dns、Number、Parse、Replace 读取 EndPoint 声明的属性。
  StackQueue25Cases.CrossCopy 检查用另一种集合构造后的顺序和容量。

签名游标的回归在 ../typed_verify/verify_test.cpp 中。使用旧头文件时，
失败的多字节参数探测会破坏下一次匹配。完整验证器还要保留 TaskAwaiter
编号 6 的自赋值、向编号 3 赋值时的类型失败和编号 7 在建槽前的拒绝。
开发安装需另跑 Debug 和 Release，避免仅在关闭优化时才触发的 /WX 警告。

TASK-034 直接调用的失败复现（.25）

从 tools/compat/coverage/README.txt 的 .25 预检取得原始 members.csv，不能用已分组的 other.csv 代替。
在仓库根目录运行，输出目录须为新目录。

python -B tests/compat/priority/hardware/test_isa.py
python -B tests/compat/priority/hardware/isa.py --members <gate>/members.csv --output <new-dir> --plain <priority_plain.exe> --native <compat_priority.exe>

首条命令检查参数解码、清单身份、失败记录的完整性和错位。
第二条命令依据清单固定摘要生成直接调用，使用 Calls.cs 检查每个入口的程序集、类型、方法、签名和 IL 位置。
范围是 Arm、X86、Wasm 的公开静态方法，排除带指针和引用的签名。部分实验性和过时 API 仅在生成的参照项目中关闭对应诊断。
在 Windows x64 的 .NET 10.0.14 进程中设置 DOTNET_EnableHWIntrinsic=0，并逐个确认指令集不可用。
参数使用对应类型的默认值。五个 Int32 输入用于区分正常返回与捕获 PlatformNotSupportedException 两种控制流。
不验证寄存器值、向量运算结果或硬件支持。两套 NovaCLR 宿主使用同一 DLL 和 reference.out。
results.csv 保存入口、方法令牌、调用点和两端各自的拒绝位置。若仍有未匹配入口，命令返回 1。
.25 的 hardware/isa25.json 记录了这次失败。它既不更新成员索引，也不计入主组通过数。

dev.20261218.26 核对顺序

先执行开头的主组命令，运行前确保输出目录尚不存在。主组包括 14 份新夹具，
涵盖日期偏移解析、NFloat、集合、完成源和等待、特性、文本、网络、XML 配置、
进程配置、IO 选项、异常转发、系统颜色和 IL 指令描述符。
以 .NET 10.0.14 的相同 DLL 与 TSV 核对两个宿主。不得将离线参考执行计入宿主通过数。

独立核对指令元数据与调用时的异常路径，以下命令在仓库根目录执行。
各命令中的输出目录均应新建，未指定输出时由检查器按其约定保留临时结果。

    python -B tests/compat/priority/opcode_data/generate.py --output <opcode-work> --native <compat_priority.exe> --plain <priority_plain.exe>
    python -B tests/compat/priority/hardware/execution/verify.py --output <isa-exec-work> --native <compat_priority.exe> --plain <priority_plain.exe>
    python -B tests/compat/priority/hardware/catalog.py --results <isa25-results.csv> --compiler msvc

在 MSVC x64 开发环境下用上轮 hardware/isa.py 的 results.csv 校验指令集表。
新环境可从 hardware/README.txt 的签名清单及生成器重建测试。
先读该说明再运行 isa_direct.py。该组对照关闭硬件加速后的 .NET 10.0.14 控制流。
检查原始轨迹时，每个入口五次调用须有同一个调用点和签名。另用以下命令检查槽类型与令牌拒绝。

    <priority_verify.exe> --isa <isa-work>/priority/Isa.dll

遇到受保护的异常基类构造要区分直接调用和验证过的派生类构造链。
WaitAll 的空数组实参在负超时前触发 ArgumentNullException。
默认 OpCode 的名称是 null，值与 Nop 比较相等，Size 仍为 0。
SystemColors 更换调色板的状态应在销毁映像时释放。
这些行为均有对应夹具，不能以聚合通过率取代单项检查。

dev.20261218.27 复跑要点

在仓库根目录用 .NET 10.0.14 复核标准命令及数据字段的只读表。

    python -B tests/compat/priority/command_data/generate.py
    python -B tests/compat/priority/data_fields/generate.py

再运行主组 verify.py 和 CTest 的 compat_priority_static_bytes。核对命令组 Guid、标识值及重复加载的引用身份。静态字节区只支持受检的只读访问。

dev.20261218.28 复跑要点

Kind 与 Builtin 的存储宽度有变化，先全量重编。先核对生成文件，再按 hardware/execution/README.txt 运行软件向量与异常两组用例。

    python -B tests/compat/priority/hardware/vector28.py --check
    python -B tests/compat/priority/hardware/execution/vector_edges.py --native <compat_priority.exe> --plain <priority_plain.exe>
    python -B tests/compat/priority/hardware/execution/vector_nan.py --native <compat_priority.exe> --plain <priority_plain.exe> --output <new-dir>

使用 .NET 10.0.14 软件路径作为浮点结果参照。另用主组验证短静态字符数组、异步取消、数值解析、XML 映射、诊断特性、网络值对象和命令标识。用例覆盖不等于整类实现。

C# 14 与读取器释放的组合复验

在 MSVC x64 Release 下全量重编静态库、普通宿主、插桩宿主及验证器。使用新的输出目录。

    python -B tests/compat/priority/language28/check.py --native <compat_priority.exe> --plain <priority_plain.exe> --output <work>

脚本用 .NET 10.0.14 分别构建开启与关闭优化的两份程序集，要求二进制不同、每份
11 个入口的所有结果相同，并逐行核对两套 NovaCLR 宿主。保留每个程序集、参照表、
原始轨迹和去重轨迹。检查扩展属性读取向量、空条件赋值及复合赋值的右侧副作用、
field 支持的属性、静态字符数组到只读跨度的转换、using 正常退出与异常退出。
读取器在退出后必须拒绝继续读取。这里不增加任何主组直接索引。
接口释放另接受经过验证的 Stream 和 MemoryStream。独立池必须区分流和读取器的句柄。

dev.20261218.29 复跑要点

先按本页开头的命令从干净构建目录重建。比对内存流窗口、工厂构造、公历周数、
比较器与异常路径。Microsoft.NETCore.App 必须是 10.0.14。

使用 unicodedata 16.0.0 的 Python 将规范化数据输出到新文件。

    python -B tests/compat/priority/normalization29/generate.py $out
    if ((Get-FileHash $out).Hash -ne (Get-FileHash src/vm/typed/normalization_data.inc).Hash) { throw 'Unicode data mismatch' }

指针重载的独立命令和边界见 hardware/README.txt。旧的 7258 项禁用加速分组仍单独运行。
主组用例和两组指令集异常入口均不能用来推断真实硬件上的计算结果。

dev.20261218.29-follow 独立复验

先全量重编库和三个宿主。主组保持 3805 个入口，另在新输出目录分别运行以下两个脚本。

    python -B tests/compat/priority/language28/check.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $freshLanguage
    python -B tests/compat/priority/runtime30/check.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $freshRuntime

前者要求两个优化配置各有 11 个入口且输出一致。后者先以两个宿主分别检查
35 行拒绝与结果哨兵，然后运行 8 个方法和内存入口，并用单独模块确认递归
及重复初始化只执行一次。只在 NovaCLR 上执行负例，微软运行时仅用于正常输入。
不要在主组或 SDK 正式证据中复用这些独立组的索引。

跟进组的 CTest 入口

ctest --test-dir "$b" -C Release --no-tests=error --output-on-failure -R "^compat_priority_(language28|runtime30)$"

两个组不传 --output 时使用不同的临时目录，通过后自动清理，失败时保留输入。

dev.20261220.31 联合差分

主项目现在直接编译 288 个 C# 文件，共 3921 个入口。先按前文生成两个宿主及 priority_verify。以下输出路径均须不存在，参数 $p 指向构建目录下的 tests/compat/priority。

    python -B tests/compat/priority/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --verifier "$p/priority_verify.exe" --output $fresh31
    python -B tests/compat/priority/expansion31/check.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $freshExpansion
    ctest --test-dir "$b" -C Release --output-on-failure --no-tests=error -R "^compat_priority_(expansion31|language28|runtime30)$"

扩展脚本从主项目选取 18 个 *31.cs 和 Runtime30.cs，校验 19 个类型各自入口数，共 116 个入口、580 行。输入、输出和轨迹在 results 下，参考项目独立放在 project 下。它们已含在主组内，不另加索引。单独的 runtime30 组引用同一份 Runtime30.cs。保留越界、外部模块和无效句柄拒绝检查。

dev.20261220.31 的 C# 14 组合组

沿用上面的 language28/check.py 命令。现在同时编译 Combined.cs、Streams.cs 和 Cross31.cs。开启和关闭优化分别为 14 个入口、70 行。比较操作结果及入口列表，两个 DLL 必须不同。复核同步流包装器共享位置、条件属性赋值、部分读后异常释放，以及经 GC 后从类型关联内存复制回数组。该组单独验收，不计入主组的新增声明。

dev.20261220.32.1 的 Windows 复跑

使用 .NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14、C# 14，构建为 Windows x64 Release。沿用前文的 CMake 构建目录 $b 和两个宿主目录 $p。$newRun、$guard 和 $literalFields 分别为尚未创建的独立路径。

    python -B tests/compat/priority/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --verifier "$p/priority_verify.exe" --output $newRun
    python -B tests/compat/priority/taskexec_rejection/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $guard
    python -B tests/compat/priority/literal_fields/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $literalFields --jobs 2
    ctest --test-dir "$b" -C Release --output-on-failure --no-tests=error -R "^compat_priority(_index)?$"

顶层 440 个 C# 文件编入同一 DLL，含 152 个本批文件，共 7114 个入口。每个入口使用 0、1、-1、Int32.MinValue、Int32.MaxValue 五个输入。参考程序按夹具分组在独立进程内执行，避免相邻组的对象存活状态影响 GC 对照。比较两套 NovaCLR 宿主各自的完整返回值、异常与入口顺序。主测试进程允许 1500 秒，每个子进程限 600 秒。出错时保留新目录中的 DLL、cases.tsv、raw.tsv 和已生成的 trace.tsv，先复现首次差异。

按 literal_fields/README.txt 核验全部 5577 个常量的取址、读取和写入，核对 summary32.json 与 audit32.json 的批次数、宿主和字段清单。已验证的常量行为单独归档。仍缺直接执行索引的字段不从缺口清单删除。日历规则生成与数据范围见 calendar_rules/README.txt。
