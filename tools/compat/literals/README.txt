公开常量目录的重建和使用

在仓库根目录执行以下命令。默认只校验，显式添加 --write 才会重建
src/vm/typed/ 下 literal_catalog.inc、literal_catalog_text.inc、
literal_catalog_enum.inc、literal_catalog_wide.inc、literal_catalog_integral.inc
和 literal_catalog_primitive.inc
中有差异的文件。
--pack 接受 Microsoft.NETCore.App.Ref
的 10.0.14 目录，目录中应有 data 和 ref 两个子目录。

    python -B tools/compat/literals/run.py
    python -B tools/compat/literals/run.py --write

输入和来源

使用 .NET SDK 10.0.403、.NET 运行时 10.0.14 和 Microsoft.NETCore.App.Ref
10.0.14。包的发布页为
https://www.nuget.org/packages/Microsoft.NETCore.App.Ref/10.0.14
上游为 .NET Foundation 及其贡献者维护的 https://github.com/dotnet/runtime 。
运行时源代码和参考包二进制文件不随本目录分发。生成物只记录公开契约的
程序集身份、类型和字段名、类型分类及标量或字符串常量值。第三方材料保留原有许可条件，
参见仓库 THIRD_PARTY_NOTICES.txt、参考包发布页和本地 SDK 附带的许可文件。
此目录的重建过程不改变上游许可，也不授权重新分发 SDK 或参考包。

run.py 复用 tools/compat/surface/run.py 的 SDK 版本、包清单和哈希校验。
逐份 DLL 计算 SHA-256，按文件名升序串联“文件名:小写十六进制摘要”和换行，
再计算 SHA-256，结果须为
bc0f6d6649266102de76bfdcd0cf08b38ffec316e5f0d4d73ba3ae7bdd34d42b。
工具在临时目录离线构建。Program.cs 通过 PEReader 读取元数据，不加载、
执行候选程序集。生成结果不依赖测试用例、覆盖率归档或参考运行结果。

收录规则

只收录公开类型和完整公开嵌套链中 public static literal 字段。枚举的基类
须为 System.Enum，既支持 System.Runtime 自身的 TypeDef，也支持其他程序集
使用的 TypeRef。value__ 存储签名必须是
SByte、Byte、Int16、UInt16、Int32、UInt32、Int64 或 UInt64。枚举自身声明的
常量须指向该枚举。其他公开类型也可以声明枚举常量，签名必须指向同一程序集中的
公开枚举。Constant 表项的类型和长度须与底层类型一致。负数按符号扩展，
无符号整数按零扩展，宽度小于 32 位的整数扩展到 32 位。32 位和 64 位整数
保留全部原始位。普通 Int64 和 UInt64 字段要求 FIELD I8（06 0A）或 FIELD U8
（06 0B）且 Constant 的类型和八字节载荷与之对应。Char 字段必须使用 Char 签名
和两字节 Char 常量。标量以原始位表示，Char 零扩展。字符串字段须为
FIELD String（06 0E），按小端逐一读取 UTF-16 码元。生成时显式写出长度，
保留内嵌 NUL、空字符串、未配对代理项和控制字符。四个零字节的 NullReference
单独标记为 Null，区分空引用与空字符串。转发器、私有成员和 static readonly
字段均不进入本目录。对公开字面量遇到未知签名时生成器报错。

按程序集完整身份和完整类型名做序号排序，再按字段名做序号排序。
10.0.14 的标量表包含 61 个程序集中的 502 个声明类型，含 3,987 个枚举字段和
10 个 Char 字段，共 3,997 项。生成文件的 UTF-8、无 BOM、LF 版本 SHA-256 为
d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434。

字符串表单独生成，以保持标量表和已有验证输入稳定。10.0.14 含 10 个程序集、
23 个字符串声明类型、194 个字符串值和 1 个空引用，共 195 个字段。
literal_catalog_text.inc 的 UTF-8、无 BOM、LF 版本 SHA-256 为
0115bc2401e951599c85de26be089c6790a0d0931b829e90e43f80c302826ca6。
两个目录的声明类型可以重合。Microsoft.VisualBasic.ControlChars 同时声明
8 个 Char 和 2 个 String 字段，枚举字段名时将两组合并排序。

扩展枚举表含 10 个程序集、42 个声明类型、1,123 个字段，其中 Byte 349、
Int16 93、UInt16 635、UInt32 46。该版本参考包没有公开 SByte 枚举字段，
也没有负的 Int16 枚举字段。
literal_catalog_enum.inc 的 UTF-8、无 BOM、LF 版本 SHA-256 为
437f891d2dd19836e5b67aff6eb1bcab8018ee9febf271e4db961b60d73afd72。

64 位表含 3 个程序集、5 个声明类型、69 个字段。EventKeywords 和 IOControlCode
分别声明 10 个和 34 个 Int64 枚举字段。普通 Int64 字段共 23 个，分别由
Int64 和 TimeSpan 声明。UInt64 声明了 2 个 UInt64 字段。此版本的参考包中
没有公开 UInt64 枚举字段。literal_catalog_wide.inc 的 UTF-8、无 BOM、LF
版本 SHA-256 为
d1dbfcb37338898bcb4a2258e6f406c76eebbddfc82595cb0465bd35a35123f4。

32 位非枚举整数字段表含 12 个程序集、42 个声明类型、63 个 Int32 字段和
2 个 UInt32 字段。字段签名分别为 FIELD I4（06 08）和 FIELD U4（06 09），
Constant 载荷必须恰为四字节。逐字段保存原始位与签名，按完整程序集身份、
类型名、字段名排序。TimeSpan 的 HoursPerDay 使用 Int32，另外 21 个常量
使用 Int64。查询同一类型时合并各表。literal_catalog_integral.inc 的
UTF-8、无 BOM、LF 版本 SHA-256 为
3980f17ea06ff4accf81f80ec80343ece89da0b4dad875794884ca6efa7360a9。

literal_catalog_primitive.inc 收录其余 128 项。其中 Byte 5 项，SByte、
Int16、UInt16 各 2 项，Single 和 Double 各 13 项。浮点字段要求 FIELD R4
（06 0C）或 FIELD R8（06 0D），从 4 或 8 字节的常量直接读取原始位，保留
正负零、无穷值和 NaN 载荷。另外 91 项由 Microsoft.VisualBasic.Constants
声明，实际类型为同一程序集里的公开枚举。85 项以 Int32 存储，6 项以 Int16
存储。生成表同时保存字段属主和枚举类型全名。GetRawConstantValue 使用底层
整数装箱，GetValue 使用枚举的身份装箱。这个文件的 UTF-8、无 BOM、LF 版本
SHA-256 为 790e70b6d473697b1b96ef708d6396897c53f58c1602c74fde72352411893843。

生成器验证每个入选字段的标志为 Public、Static、Literal 和 HasDefault
（0x8056）。若参考包不再满足该约束，生成器报错，须先扩展逐字段标志表示。
六个文件共 5,577 个字段，均为编译期常量表，按需二分查找，
启动时不扫描全部条目或构造索引。

执行边界

literal_catalog.cpp 使用本地常量表。literal_type 标识已收录的字段属主，
其中包含声明字符、字符串、整数、浮点或枚举字段的普通类型。literal_enum_type 仅标识原 Int32 枚举。
literal_enum_kind 返回所有已收录枚举的实际存储类型，literal_result 将其映射为
精确的装箱种类。
反射按 TypeRef 和区分大小写的字段名查找。字段指令还需检查 MemberRef
的 FIELD 签名和实际声明类型。嵌套类型按封闭 TypeRef 链匹配，禁止用带点或
加号的简单名称冒充限定名。版本、文化、公钥标记和 Flags 均须一致。
表项数仅表示收录范围，不能证明某个反射或字段访问入口已由宿主实际执行。
