全部公开字面量的反射差分

在仓库根目录执行以下命令。$p 指向同版追踪宿主和未启用追踪的对照宿主，
$out 必须是尚不存在的目录。省略 --output 时脚本会创建临时目录并保留证据。
测试将两个宿主各复制到输出目录，记录 SHA-256，整个扫描使用同一对副本。
暂存的程序仅用于本地复验，不随 SDK 发布。

    $out = Join-Path $env:TEMP ("all-literals-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/all_literals/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

含 Single 或 Double 字段的批次在两宿主均显式装载 System.Runtime.dll 与
System.Private.CoreLib.dll，以执行原版 BitConverter 位转换方法。默认从 dotnet
所在目录的 shared/Microsoft.NETCore.App/10.0.14 读取。可通过 --runtime 指定
上述两份实现程序集所在目录。脚本依照 docs/evidence/bcl-phase3/inputs.sha256
核验两份文件，并将摘要写入 summary.json 的 dependencies。

可选参数 --pack 指向 Microsoft.NETCore.App.Ref/10.0.14 根目录。工具复用
tools/compat/surface/run.py 的参考包路径和完整性校验，离线使用 SDK 10.0.403
编译，显式指定 .NET 运行时 10.0.14。参考包来自
https://www.nuget.org/packages/Microsoft.NETCore.App.Ref/10.0.14 。
不读取 NovaCLR 生产常量表，不发布参考包或微软运行时二进制，许可信息见
THIRD_PARTY_NOTICES.txt。

分母与身份

Inventory.cs 遍历参考包的公开 TypeDef 和公开嵌套类型，只计入带 public、
static、literal 的 FieldDef。类型转发不重复计数。参数默认值、属性和
static readonly 字段不在此分母。inventory.tsv 按程序集身份、完整类型名
和字段名做序号排序，后四列为 Constant 类型、字段签名中的枚举类型名
（非枚举时为空）、字段特性整数和小端常量载荷十六进制。NullReference
与空字符串分开记录。规范化为 LF 的 SHA-256 应为
6a2e6fe3b897e762c93bd67517ee41b645e1f4057d344e38833fa96d488bd8d7。

共 5,577 个字段。枚举字段中包括 91 个枚举类型与声明类型不同的字段。
在参考运行时逐项检查字段可见性、标志、完整字段类型、底层类型、GetValue
和 GetRawConstantValue 的原始载荷与装箱类型。任何不一致使生成停止。

执行与证据

Emitter.cs 分成 59 个程序集，每个最多 96 个字段。清单从零开始的行号 i
对应 Fields{整除 i/96 的三位十进制结果} 中的 F{i 对 96 取余的三位十进制结果}。
每个独立方法使用 ldtoken、GetTypeFromHandle、GetField 和对应反射调用，
得到八项检查的位掩码，从最低有效位起依次为

    0  完整 FieldAttributes
    1  IsLiteral
    2  IsStatic
    3  IsInitOnly
    4  GetRawConstantValue() 的值
    5  GetRawConstantValue() 的原始类型身份
    6  GetValue(null) 的值
    7  GetValue(null) 的装箱类型身份

整数按存储宽度和符号比较，浮点数通过 BitConverter 比较完整位模式，
字符串逐值相等比较，空引用单独执行 null 比较且不调用 GetType。枚举装箱
类型应为字段签名中的枚举类型，原始值类型应为枚举的存储类型。

每项使用 0、1、-1、Int32.MinValue 和 Int32.MaxValue 作为输入。方法返回
检查结果掩码与输入的按位异或，全部八项匹配时掩码为 255。.NET 实际运行
生成的 DLL 并输出 *.oracle.tsv，包括入口、令牌、IL 和五次返回值。
两个宿主使用相同 DLL 和 *.tsv 向量，每端共 27,885 次调用。脚本解码 IL，
核对每个成功入口的 MemberRef 调用序列及追踪宿主 *.raw.tsv 中的真实轨迹。
每批保留原始标准输出和错误诊断。任一宿主发生不符时，missing.tsv 按字段
列出未通过入口、宿主和清单内容，脚本以非零退出码结束。summary.json 仅将
两端均成功的字段计为 verified_fields，并区分所有追踪行和通过核验的追踪行。
本检查不把反射成功计作直接字段访问，也不为其他成员增加直接覆盖计数。
