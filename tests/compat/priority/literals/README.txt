C# 14 公共常量的编译和执行对照

从仓库根目录执行。按 tools/compat/coverage/README.txt 准备 .NET 10.0.14
的 surface 目录，在 x64 开发环境构建 compat_priority、priority_plain。
下面的 $p 指向两个宿主所在目录，$surface 指向包含 surface.jsonl 的目录。

    $d = Join-Path $env:TEMP ("literal-check-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/literals/verify.py --surface $surface --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $d

双精度常量使用 BitConverter.DoubleToUInt64Bits 读取位模式。两个宿主都要通过
--load 显式加载 System.Runtime.dll 和 System.Private.CoreLib.dll。脚本默认取
dotnet 所在目录下的 shared/Microsoft.NETCore.App/10.0.14，也可在命令后加
--runtime $fx 指定这两个实现文件的目录。脚本按 docs/evidence/bcl-phase3/inputs.sha256
核对文件，缺件或摘要错配时终止。summary.json 的 dependencies 记录本批摘要。
以前归档的结果仍对应当时的宿主和绑定。该命令只验证当前 Windows x64 两个宿主。

脚本先核对固定清单的 SHA-256，再按 FieldAttributes.Public 和 Literal 生成
C# 14 源文件与 fields.tsv。只使用受信任的 10.0.14 包。编译器可能报告
过时和平台限定 API 警告，完整记录见输出目录 Inline.log。未读取或调用这些
字段所对应的宿主平台服务。脚本不加载未知清单。

Oracle 通过反射读取微软运行时 GetRawConstantValue 值，解析 DLL 方法体，
检查操作数长度和允许的调用。任何字段操作码均拒绝。整数、字符和枚举
分别验证低位与高位，浮点数核对位模式，字符串核对基于 UTF-16 单元的
31 倍滚动校验和，null 使用独立分支。字符串校验和相同不能证明逐字符相同。
输入固定为 0、1、-1、Int32.MinValue、Int32.MaxValue。先在 10.0.14 下逐项
比较托管结果和独立推导值，再将同一 DLL、cases.tsv 交给两个 NovaCLR 宿主。
要求退出码为零、所有 PASS 按顺序出现、行数准确、没有未处理异常。失败时
保留输出目录，通过日志中的 F 编号在 fields.tsv 查回完整声明。

2026-12-18，dev.20261218.13 的 Windows x64 复跑见 summary.json，独立的
Windows 与 Node Wasm32 重放见 pair.json。每端共 5577 个公开常量和 27885 行。
这些入口验证编译器内联值，不能证明 ldsfld、访问控制、反射或类型初始化。
不向 evidence.csv 添加成员命中，不抵扣 preflight 缺项。独立复验只需要本页
命令，单独重放不计入 CTest 汇总。

对照仍然开放的成员清单时，使用本轮生成的 $d 和成员预检目录 $worklist。

    python -B tests/compat/priority/literals/reconcile.py --surface $surface --run $d --worklist $worklist

逐个比对程序集完整身份、类型名、字段名和签名。统计带有内联探针且直接访问
仍缺证据的字段，direct_credits_added 固定为 0。字段表、参照输入、DLL、
宿主输出和成员清单均需通过摘要或完整内容检查。

dev.20261218.14 的同批主机重放见 summary14.json 和 pair14.json。编译后的
Inline.dll 和 cases.tsv 与上批逐字节相同。成员清单与完整字段身份的复核见
worklist14.json，其中 TASK-024、032、033 分别有 18、11、17 个公开常量
仍保留为直接字段缺项。负例分别截短字段表、输入表、DLL 及两份宿主输出，
五次均被拒绝。

dev.20261218.15 的同批主机重放见 summary15.json 和 pair15.json。编译后的
Inline.dll 和 cases.tsv 与上批逐字节相同。成员清单与完整字段身份的复核见
worklist15.json，其中 TASK-024、032、033 分别有 18、11、17 个公开常量
仍保留为直接字段缺项。反射元数据读取和强制发出 ldsfld 的结果应分别核对，
见 ../literal_access/README.txt。

dev.20261218.16 的同批主机重放见 summary16.json 和 pair16.json。编译后的
Inline.dll 和 cases.tsv 与 .15 逐字节相同。成员清单与完整字段身份的复核见
worklist16.json，其中 TASK-024、032、033 分别有 18、11、17 个公开常量
仍保留为直接字段缺项。反射元数据读取和强制发出 ldsfld 的结果应分别核对，
见 ../literal_access/README.txt。

dev.20261218.17 的同批主机重放见 summary17.json 和 pair17.json。编译后的
Inline.dll 和 cases.tsv 与 .16 逐字节相同。成员清单与完整字段身份的复核见
worklist17.json，其中 TASK-024、032、033 分别有 18、11、17 个公开常量
仍保留为直接字段缺项。反射元数据读取和强制发出 ldsfld 的结果应分别核对，
见 ../literal_access/README.txt。

dev.20261218.18 的同批主机重放见 summary18.json 和 pair18.json。编译后的
Inline.dll 和 cases.tsv 与 .17 逐字节相同。成员清单与完整字段身份的复核见
worklist18.json，其中 TASK-024、032、033 分别有 18、11、18 个公开常量
仍保留为直接字段缺项。反射元数据读取和强制发出 ldsfld 的结果应分别核对，
见 ../literal_access/README.txt。

dev.20261218.19 的同批主机重放见 summary19.json 和 pair19.json。编译后的
Inline.dll 和 cases.tsv 与 .18 逐字节相同。成员清单与完整字段身份的复核见
worklist19.json，其中 TASK-024、032、033 分别有 18、11、17 个公开常量
仍保留为直接字段缺项。反射元数据读取和强制发出 ldsfld 的结果应分别核对，
见 ../literal_access/README.txt。

dev.20261218.20 的同批主机重放见 summary20.json 和 pair20.json。编译后的
Inline.dll 和 cases.tsv 与 .19 逐字节相同。成员清单与完整字段身份的复核见
worklist20.json，其中 TASK-024、032、033 分别有 18、11、17 个公开常量
仍保留为直接字段缺项。反射元数据读取和强制发出 ldsfld 的结果应分别核对，
见 ../literal_access/README.txt。

dev.20261218.21 的同批主机重放见 summary21.json 和 pair21.json。编译后的
Inline.dll 和 cases.tsv 与 .20 逐字节相同。成员清单与完整字段身份的复核见
worklist21.json，其中 TASK-024、032、033 分别有 18、11、17 个公开常量
仍保留为直接字段缺项。反射元数据读取和强制发出 ldsfld 的结果应分别核对，
见 ../literal_access/README.txt。
