# 原版 BCL 第三阶段增量 · Decimal 按值调用与私有构造器

2026-12-26 在 Windows x64 上用 MSVC 19.44、.NET SDK 10.0.403 和 10.0.14 实现包核验。基线为 [48 个基础标量](bcl-phase3.md)的结果。本页冻结其后的第一批值类型证据，范围为 Math.Abs(decimal)、Decimal.Abs(decimal)、Decimal.CopySign(decimal, decimal) 的普通静态调用。

## 改动与对照

- 调用者和被调方法各自按所在映像解析签名。一个 VALUETYPE 在应用 DLL 可以是 TypeRef，在 CoreLib 里是 TypeDef。沿 AssemblyRef 与转发链定位唯一定义，逐个核实参数和结果。调用方和目标的原始编码可以不同，同名、同 RID 或同字节不能单独授权。外部任意引用参数仍拒绝。
- [调用图](../../src/vm/typed/linked_scalar.cpp)核对 Decimal 的实际字段、布局、基类和私有构造器。每个 Decimal 值由本次执行持有，按值传递。取参地址只在有效帧中解析，构造器在独立槽中先复制，再更新符号字段，正常返回时交付结果。保留全部 96 位有效数字、缩放位与正负零。未修改 C ABI。
- [35 次原版进入和对应的 35 次返回](bcl-values/priority-managed.tsv)来自 15 个直接调用、5 次内层 Decimal.Abs 和 15 次私有构造器。每处 newobj 都有单独的托管帧。未将构造器算作服务或新公开声明。两处手写处理分支和三处签名的匹配已撤销，历史分派子号 0x12 和 0x2A 留空。
- 在保留旧绑定的版本先验证优先选择，再从同一源码撤销分派。相同的两个宿主角色各自执行主组 7,114 个入口、35,570 行。删除前后审计和普通输出一致，分派表和托管事件流逐字节相同。独立工作目录重新编译测试 DLL、扫描程序集并用撤销后的宿主完整采集，重建的主组、[汇总](bcl-values/summary.json)与六份完整报表均命中已审查摘要。另见[输入和报表 SHA-256](bcl-values/inputs.sha256)。

## 正负例

[位模式差分](bcl-values/sign.tsv)每台宿主直调 60 行、通过独立 DLL 60 行，分别核对 280 和 400 条事件。另有 5 组各 60 行覆盖直接缺件、缺中间 DLL、仅有中间 DLL 和分别缺少框架依赖。删除后每组预期状态 5、输出哨兵不变，无执行事件。旧版的直接缺件曾被手写分派接管。详见[逐组日志](bcl-values/sign.log.txt)。

[身份与恢复](bcl-values/identity.tsv)每台宿主 55 行。10 行进入 CoreLib 的 Abs 链，10 行执行应用库 Bridge.Select（含恢复），35 行拒绝。包含同名影子类型、错误版本、签名两端分别改变返回或参数、外部引用参数及恢复原始输入。另有[内部计划检查](bcl-values/sign-mutations.log.txt)，用 12 个包装入口核对四个方法，68 处变异均拒绝且保留原始方法和位置。错误用例不执行被修改的计划。

## 汇总与限制

[三处变更](bcl-values/changes.csv)都属于 TASK-034。主组在本批观察到 78 个原版声明、20,016 个原生声明，其中 16 个相交，另有 34,524 个来源未知。按互斥类别相加为 54,602 个声明。[按任务拆分](bcl-values/by-task.csv)和[分派位置](bcl-values/handlers.txt)可追溯至完整台账。13,216 个待复核托管候选中，[10,885 个非泛型声明](bcl-values/candidate-instances.txt)展开成 31,516 个唯一静态实例。其余泛型、继承和动态调用仍要补证。

[这一批的调用统计](bcl-values/linked.json)含 55 条旧标量返回、323 次带类型的正常根返回和 12 次根异常退出。五批[冻结回放](bcl-values/frozen.log.txt)均通过。作者自检、独立目录复跑与静态回放分别记录，未据此认定独立接手、发布资格、任意值类型、静态字段、AOT 或 Web 后端已经通过。

## 复验

使用[第三阶段](bcl-phase3.md)相同的根目录、工具链和 `$b`、`$p`、`$a`、`$fx` 变量。在同一工作区编译两个宿主与变异测试。每个输出目录使用未占用的新路径。历史捕获用 verify.py 的 --replay 和对应 --ref，当前宿主用 --hosts。若后续迁移改变主组摘要，按相应批次对照，保留本页的历史锁定值。

```powershell
cmake --build $b --parallel 3 --target priority_plain bcl_audit_host bcl_decimal_mutations
python -B "$a/decimal_cases.py" --hosts $p --runtime $fx --phase removed --out "$b/sign"
python -B "$a/decimal_identity.py" --hosts $p --runtime $fx --phase removed --out "$b/sign-identity"
& "$p/bcl_decimal_mutations.exe" $fx "$b/sign"
python -B "$a/test_value_returns.py"
```

阶段参数只改变测试断言。`baseline` 供迁移前的宿主，`prefer` 供旧绑定仍在且原版优先的宿主，`removed` 供移除后的宿主。前两组必须使用保留的对应构建。以当前宿主重新执行时，不允许临时打开已撤销的 VM 分派。
