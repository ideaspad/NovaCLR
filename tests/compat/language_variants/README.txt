TASK-050   C# 14 语义变体

设计
复制 ../csharp14/suite 和只在微软 .NET 运行的 ../csharp14/driver。四份输入都
保留程序集和类型名，每份分别生成 Debug 和 Release。独立核验全部微软参照再
启动 ../language_host/host.c。宿主只读真实 DLL 和方法名，不能看到期望值。

original   未改输入，固定 17 个入口和原始预期。
renamed    重命名入口与部分辅助类型，调整源码顺序。校验旧名查找拒绝、
           MethodDef Token 改变而语义保持。
changed    保留原名，改变常量、输入、分支、事件触发次数和异常捕获返回值。
           每个结果都须改变，独立预期由公式和副作用给出。
combined   同时重命名、重排并改变行为。结果须与 changed 一致。

每份独立比较该 DLL 上的调用阶段、Token、首错、方法名和值。成功项不可退步，
已知不支持与实际执行分列，严格模式拒绝任何未正确执行的入口。SDK 文件式
应用和 C# 13 降级负例仍由 TASK-014 独立验证。这里只有该矩阵的变体，不能据此
宣称历史语言、其他泛型实例和任意用户 DLL 都可执行。

复验
在仓库根使用 Python 3.11+、.NET 10 SDK 与现有 C11 language_host。
需要已按 ../language_host/README.txt 构建的宿主，输出目录须为新路径。

    python -B tests/compat/language_variants/reference.py <new-reference>
    python -B tests/compat/language_variants/test_variants.py
    python -B tests/compat/language_variants/verify.py <language_host.exe> <new-out>
    python -B tests/compat/language_variants/verify.py <language_host.exe> <new-strict> --strict

第一条只跑独立参照。第二条覆盖错值、错 Token、错 IL、旧名错误命中、锚点漂移和
变体覆盖回退。后两条各自构建八份 DLL，在微软 .NET 10 逐例执行两次，逐项比较
手工推导值，核对原版与变体的 SHA-256、MVID、方法顺序和签名后再启动原生进程。
每个 DLL 用独立进程，宿主不接收预期值。--new-run 可在指定目录创建唯一子目录。
CTest 使用 csharp14_variants 和 csharp14_variant_checks，继承 NOVACLR_CSHARP14_STRICT。

从 TASK-014 的 baseline.tsv 读取验收约定。最新 17 项全部标为 pass，两个模式
都不允许拒绝。改名组额外要求原名在 resolve 返回 4，且保留输出哨兵。历史上
只有相同 DLL 的 Token、全名、偏移、阶段、状态 5 和拒绝理由一致才算已知缺口。
同构建中原版能执行而变体拒绝也判回归。任何不符合预期的错误均退出非零。

2026-12-18 Windows x64 隔离复跑
HEAD 3b234c8 加工作区改动，SDK 10.0.403、微软 .NET 10.0.14。Debug 和 Release
指托管输入的配置。验证工具作者用新目录复跑重新链接的 C11 宿主。两次记录中
八组 DLL 的 SHA-256、MVID、独立参照文件摘要、方法 Token 及期望值逐项相同。
每次改名重排均使全部 17 个入口的 Token 改变，改值使全部 17 项结果改变。

当前严格记录为 strict.json 和 matrix.tsv，成功行的空诊断显示为 -。
新宿主 SHA-256 为 575e20f2e17f3fa0ec217a2a53840b99651799a13641633029c47a31aa93bf4e。
采用的 17 项通过基线 SHA-256 为 c9b63af5f6bb049bc0d2a9b25398a6d2bb14fabeb0668d93ed488003df91a7e9。
--strict 退出 0，八份各 17/17，136 次 invoke 全部返回 0 且值与参照一致。
68 次旧名查找都正确拒绝。新增可执行项包括空条件赋值、委托、对象字段、Span
转换及异常捕获。例如事件计数由 111 变为 112，空 Span 的捕获返回值由 41
变为 73，原地复合赋值经别名读回 9 和 -13。此结果限上述样本和宿主。

历史对照为 before-strict.json 与 before-matrix.tsv。旧宿主每份仅 4/17 通过，
共 32 个正确值、104 个已知拒绝、68 次旧名拒绝正确。旧基线默认模式退出 0，
严格模式退出 1。当时 Debug 的 SpanWritable 和 LambdaModifiers 保留引用
局部变量，首错均在 IL_0000。PartialConstructor 改值后实参 8 换成 -16，
ldc.i4.s 比 ldc.i4.8 多一字节，newobj 从 IL_0001 移到 IL_0002。仅旧拒绝
约定使用这些偏移。复跑目录的分组子目录保留 DLL、reference.json、host.tsv
和 matrix.tsv。
