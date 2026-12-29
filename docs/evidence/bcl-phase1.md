# 原版 BCL 迁移第一阶段

2026-12-21，Windows x64，MSVC 19.44，Release，Python 3.14，SDK 10.0.403，Microsoft.NETCore.App 10.0.14。作者自检与同作者隔离复跑。使用 3b234c8 上的完整本地工作区，未发布。关联 [ADR-0008](../adr/0008-bcl-il.md)、[实施单](../tasks/054-bcl-audit.md)、[初次审计](bcl-054.md)、[验证记录](../tasks/verification.md)。

## 结果

从 [VB 签名表](../../src/vm/typed/basic_value.inc)删除三个 Int32 重载的绑定。其他数值宽度和字符串重载仍共用处理逻辑。原业务程序集 Priority.dll 的 SHA256 与迁移前相同。C11 宿主在同一上下文显式加载 Microsoft.VisualBasic.Core.dll，NovaCLR 自行验证、解释微软方法体。五组输入全部与独立参照一致。见[输入](bcl-phase1/one.tsv)、[调用轨迹](bcl-phase1/external.tsv)、[输入摘要](bcl-phase1/inputs.sha256)。

| 调用方 Basic29Cases.Widthint，060001F9 | 目标 | 原版 MethodDef | 成功返回 |
| --- | --- | --- | ---: |
| IL_0003 | Strings.Len(Int32) | 060006D1 | 5 |
| IL_0046 | Conversion.Fix(Int32) | 060004D1 | 5 |
| IL_0050 | Conversion.Int(Int32) | 060004D8 | 5 |

追踪中的 20000 为十六进制事件码，在外部解释器成功返回后写入。上一条 call 记录调用者和 MemberRef。使用[审计工具](../../tools/compat/bcl_audit/report.py)核对调用点、声明、映像摘要和目标方法。常规主组轨迹未增加事件。[审计摘要](bcl-phase1/summary.json)与[当前分派位置](bcl-phase1/handlers.txt)单独归档。

| 同一统计范围 | 迁移前 | 迁移后 |
| --- | ---: | ---: |
| 独立装载成功的微软托管 DLL | 166 | 172 |
| 主组命中 C++ 的声明 | 20,073 | 20,070 |
| 直接宿主确认的三个 VB 原版声明 | 3 | 3 |
| 三个 VB 声明中主组仍命中 C++ 的数量 | 3 | 0 |
| 普通方法与构造函数迁移候选 | 13,267 | 13,264 |
| 来源未知 | 34,529 | 34,529 |

主组 7,114 个入口，每个五次，普通宿主、常规跟踪宿主与审计宿主均通过差分。按[非泛型入口展开](bcl-phase1/candidate-instances.txt)的 10,933 个候选对应 31,563 个静态实例，另有 2,331 个入口待补具体泛型实参。表中保留首次审计的分母和代表入口。额外的 [CoreLib Math.Sign 直接调用](bcl-phase1/sign.tsv)五次通过，未将其计入主组迁移。

## 实现与边界

- [签名解析](../../src/metadata/signature.cpp)接受 PTR 后的 TypedReference，仍拒绝截断和非法数组元素。指针不进入公开标量签名。
- [无体声明检查](../../src/metadata/unsafe_accessor.h)识别当前版本的 UnsafeAccessorAttribute、构造签名、枚举类型、目标方法标志和特性数据。仅作元数据保留，尚不执行访问器。第一轮失败的六个 DLL 均越过首错，[172 个装载结果](bcl-phase1/loads.csv)中的 resolve 状态 4 来自刻意查询不存在的类型。
- [受检计划](../../src/vm/typed/plan.cpp)在现有绑定未命中时尝试静态 call。以同上下文的完整程序集身份匹配唯一映像，再查公开顶层类型、公开静态方法及原始签名。程序集身份匹配不等于制品真实性验证，受信来源及版本由宿主控制。未搜索文件系统，未更改 ABI。
- 当前接入常规 Int32 返回值和最多 32 个 Int32 参数。仅允许单函数、最多 4,096 字节 IL、无需其他调用或静态字段访问的受检标量程序。每份计划最多 128 个外部目标。需要异常翻译、显式类型初始化、模块初始化、泛型或实例调用的路径未接入。BeforeFieldInit 类型允许在没有静态字段访问的路径延后初始化。
- [验证器](../../src/vm/typed/verify.cpp)检查调用形状及求值栈。[执行器](../../src/vm/typed/execute.cpp)将剩余步数和深度传给标量解释器，成功才压入返回值。失败不重跑。独立双参数样例在预算 9 时拒绝、10 时成功，深度 1 时拒绝，保留失败输出。补载和重复加载后用同一调用者句柄重新验证。
- 缺少依赖、加载无关 DLL、同身份重复、错版本、参数类型错误、私有方法和显式初始化器均按预期拒绝。特性名、枚举名及序列化数据损坏均被装载器拒绝。另有 [18 项装载、标量、解释器与宿主测试](bcl-phase1/ctest.log.txt)通过。

## 复验

在 MSVC x64 Developer PowerShell 从仓库根执行。每步检查退出码 0。目录必须全新。各阶段的负例由脚本核对预期错误，勿直接将负例程序的非零退出当作脚本失败。

```powershell
$b = Join-Path $env:TEMP ("nova-phase1-" + [guid]::NewGuid())
$p = "$b/tests/compat/priority"
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build $b --parallel 6 --target priority_plain compat_priority bcl_audit_host priority_verify signature_test
& "$b/signature_test.exe"
python -B tests/compat/bcl_audit/verify.py --hosts $p --out "$b/run"
python -B tests/compat/bcl_audit/migration.py --hosts $p --priority "$b/run/capture/priority" --out "$b/migration"
python -B tests/compat/bcl_audit/external_cases.py --host "$p/priority_plain.exe" --out "$b/independent"
python -B tests/compat/bcl_audit/effects.py --hosts $p --out "$b/effects"
cl /nologo /W4 /WX /O2 /MD /EHsc /utf-8 /std:c++17 /Isrc /Idocs/contracts tests/compat/bcl_audit/limits.cpp "$b/novaclr.lib" "/Fo:$b/limits.obj" "/Fe:$b/limits.exe"
& "$b/limits.exe" "$b/independent/caller/bin/Release/net10.0/App.dll" "$b/independent/valid/bin/Release/net10.0/Numbers.dll"
```

本批分步运行主组编译与微软参照、普通及跟踪宿主、审计宿主、装载探针和 [--replay](../../tests/compat/bcl_audit/verify.py)。复用锁定的静态扫描和专项输入，主组重新编译后的 DLL 和输入摘要一致。以上 --hosts 提供组合入口。可分别检查[迁移断言](../../tests/compat/bcl_audit/migration.py)、[独立程序集](../../tests/compat/bcl_audit/external_cases.py)和[预算断言](../../tests/compat/bcl_audit/limits.cpp)。

下一批先核对已有原生绑定与原版方法的选择优先级。以 Math.Sign(Int32) 为候选，必须取得业务调用方轨迹后才能撤销对应替代。不得从装载成功推断其余方法已经可执行。AOT、Wasm32、独立接手及性能验收仍未进行。
