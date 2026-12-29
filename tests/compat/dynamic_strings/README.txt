TASK-032 动态字符串

StringPool 的 0 表示 null，#US 按原始 UTF-16 码元
驻留，空串始终可用。非空拼接、非空的局部子串保留独立身份，即使内容与
字面量一致。拼接时若只有一个非空参数则复用它。ceq 比较 ID，String.Equals 和两个
运算符比较码元，不做转码或规范化。同映像多份 Plan 可通过 attach 在
同一池登记新字面量。池持有副本，释放 Plan 不影响字符串。相同 token
换内容报状态 3，重复登记或不同 token 指向相同内容可复用驻留 ID。
跨池的 ID 不可混用。是否共用池由 typed 执行器的映像状态决定。

每个 Plan 已限制字面量和初始化数据合计 4 MiB。每个池另给动态字符串
16 MiB 逻辑预算，每条新记录按 128 字节加有效载荷计费，分配前检查。
预算耗尽返回状态 7，不消耗失败请求的预算。此限额不表示进程内存上限。

分层验证
  pool_test.cpp 独立测 ID、无效引用、边界、预算和失败后的状态。
  String.IsNullOrEmpty、String.IsNullOrWhiteSpace 及 ArgumentException 的两个
  对应检查都要求登记框架。原有字符串池派发编号保留，直接调用应报状态 3。
  两条谓词的 null 和非空真值及原版 IL 调用见 ../bcl_audit/string_whitespace.py，
  上层检查与异常参数名、消息长度见 ../bcl_audit/string_argument_guards.py。
  fixture/ 是标准 net10.0 C# 14 DLL，reference/ 在 Microsoft .NET 10
  实际执行它并输出结果。consumer.c 使用公开 C ABI 对相同 DLL 逐行差分。
  不把参考运行时的结果单独计为 NovaCLR 通过。
  CompareOrdinal(string,string)、Contains(string) 和字符版 IndexOf、
  LastIndexOf 带起点或带起点和数量的四个重载需要实际登记的原版 IL。
  StringPool 只保留两个不带范围的单字符查找入口，额外的起点或数量参数
  应以状态 3 拒绝。原有十个范围断言移至 StringCharRange.cs 的 Pool 系列，
  通过 ../bcl_audit/string_char_range.py 对照 .NET 10.0.14 和实际 IL 派发。
  verify.py 在 Windows x64 核对 .NET 10.0.14 的两个实现映像，再向消费程序
  依次传入 DynamicStrings.dll、rows.txt、System.Runtime.dll 和
  System.Private.CoreLib.dll。Includes 的 null 实参由 CoreLib 的 ThrowHelper
  抛出异常，参照行保留调用位置，宿主核对真正的抛出点和批次行号。
  FindFrom、LastFrom、FindRange、LastRange 的范围异常也要保留各自调用点
  并检查 System.ThrowHelper.ThrowArgumentOutOfRangeException 的实际抛出点。
  缺件、错件和同句柄补载见 ../bcl_audit/string_search_cases.py 和
  ../bcl_audit/string_char_range.py。两个驱动共用 string_search_recovery.exe。

扩展设计
  StringPool::invoke 仅接收已绑定的操作、接收者和参数位，签名决定结果
  是数值位还是字符串 ID。多参数拼接一次分配目标串。Replace 从左到右
  非重叠匹配，在分配前检查结果长度。搜索与替换使用 KMP，前缀表为
  临时空间，不计入池内持久字符串预算。比较支持 Ordinal 和 OrdinalIgnoreCase。
  文化相关模式返回状态 5，非法枚举值抛 ArgumentException。索引按 UTF-16
  码元计。忽略大小写时使用 Char 的不变映射表，保留 U+017F，合法代理对
  按码点比较。首位为低代理的搜索串仍按原始码元核对该位。
  C# 14 将本夹具的字符串 ToString 编译为 System.Object::ToString。
  验证和绑定层须限定字符串接收者，不能据此接受其他对象。
  单码元查找按接收者、码元、起点和长度组合验证。正向起点位于区间
  左端，逆向起点位于区间右端，均返回原串中的位置。空串和极端下标
  的行为由真实 .NET 10 的重载分别确定。
  删除、插入、填充和裁剪先验证边界并确定结果长度，再申请目标空间。
  无参裁剪使用 .NET 10 的 UTF-16 空白字符集合，带参数的裁剪只匹配
  指定码元。通过真实 DLL 同时比较结果内容和输入引用是否被复用。
  LastIndexOf 字符串重载按原串位置返回最后一个匹配，保留重叠匹配。
  起点等于串长、空串和空目标的行为分别从 .NET 10 参照核对。复用
  原来的 ordinal 比较、四串拼接和正向查找入口扩大区间回归范围。

Windows x64 复跑（仓库根，VS x64 开发环境，CMake、Ninja、Python、.NET 10 SDK）

  $build = Join-Path $env:TEMP "nova-strings-$([guid]::NewGuid())"
  cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
  cmake --build $build --target dynamic_string_pool_test compat_dynamic_strings compat_typed_strings -j 1
  ctest --test-dir $build -R 'dynamic_string|typed_strings' --output-on-failure

仅生成参照及核对 MemberRef 签名（输出到新目录）

  $out = Join-Path $env:TEMP "nova-oracle-$([guid]::NewGuid())"
  python -B tests/compat/dynamic_strings/verify.py --reference-only --output $out

SDK 10.0.403、Microsoft .NET 10.0.14 实测，Release AnyCPU

  方法       结果行    异常行    主要检查
  Compare        81         0    静态 Equals、!=、IsNullOrEmpty
  Join          729         0    Concat、==、ceq、重复拼接、空串与 null
  Unit           96        69    拼接结果的 UTF-16 码元和索引越界
  Find           72         8    IndexOf(char)、嵌入 NUL、代理项、截断转换
  Tail          360       250    Substring(start) 内容与引用身份
  Slice         576       527    Substring(start,length)、INT32 极值、代理项切分
  JoinThree     125         0    三参数拼接，空值、代理项、单参数复用
  JoinFour      125         0    四参数拼接
  JoinFourTail  125         0    第四个参数与首参数分离，核对尾项复用
  Matches        81         9    实例 Equals(string)
  Includes       81        17    Contains(string) 的空参数与 null
  HasUnit        63         7    Contains(char) 与截断转换
  ReplaceText   504       161    非重叠替换、删除、长度变化、引用身份
  ReplaceUnit   252        28    相同码元替换、不匹配、NUL 和代理项
  Display         9         1    ToString 保持引用
  Prefix         81        17    StartsWith(string, StringComparison.Ordinal)
  Suffix         81        17    EndsWith(string, StringComparison.Ordinal)
  Ordinal       289         0    CompareOrdinal(string, string)
  Ordered       289         0    Compare(string, string, StringComparison.Ordinal)
  Search         81        17    IndexOf(string, StringComparison.Ordinal)
  SearchFrom    360       288    IndexOf 另给起点
  OrdinalPart   575       264    CompareOrdinal 五参数
  OrderedPart   575       264    Compare 六参数
  SearchPart    575       495    IndexOf 另给起点和长度
  FindFrom      441       294    IndexOf(char, int)
  FindRange     567       511    IndexOf(char, int, int)
  FindLast       49         7    LastIndexOf(char)
  LastFrom      441       273    LastIndexOf(char, int)
  LastRange     567       436    LastIndexOf(char, int, int)
  RemoveFrom     54        38    Remove(int)
  RemovePart    486       445    Remove(int, int)
  InsertAt      324       244    Insert(int, string)
  Left           48        18    PadLeft(int)
  Right          48        18    PadRight(int)
  LeftUnit      192        72    PadLeft(int, char)
  RightUnit     192        72    PadRight(int, char)
  Trim           11         1    Trim()
  TrimHead       11         1    TrimStart()
  TrimTail       11         1    TrimEnd()
  TrimUnit       77         7    Trim(char)
  HeadUnit       77         7    TrimStart(char)
  TailUnit       77         7    TrimEnd(char)
  Latest         56        14    LastIndexOf(string, StringComparison.Ordinal)
  LatestFrom    504       336    LastIndexOf 另给起点
  LatestPart   1288       805    LastIndexOf 另给起点和长度
  HasText        56        14    Contains(string, StringComparison.Ordinal)
  HasOrdinalChar 49         7    Contains(char, StringComparison.Ordinal)
  SameText       81         0    静态 Equals(string, string, StringComparison.Ordinal)
  SameInstance   81         9    实例 Equals(string, StringComparison.Ordinal)
  HeadChar       49         7    StartsWith(char)
  TailChar       49         7    EndsWith(char)
  Blank          11         0    IsNullOrWhiteSpace(string)

单码元逆向查找范围为 [start + 1 - count, start]。count 为零时区间为空，
接收者非空时 start 必须是有效下标。空串的 LastIndexOf(char, ...) 直接返回
-1，即使下标或长度为 Int32 极值。正向 IndexOf(char, ...) 仍检查空串下标
和长度，允许从串末尾起查零个码元。区间用例按接收者选择 NUL、字母、
高或低代理项，以便在三参数入口独立变化起点和长度。

字符串逆向查找可从 start == Length 开始，正数 count 相应少检查一个
码元。空串仅接受起点 0 或 -1，此时忽略 count，空目标返回 0，非空目标
返回 -1。空目标在有效区间内返回右侧开区间端点。"AAA" 中的 "AA" 应
返回 1，必须保留重叠匹配。静态 Equals 支持两个 null，实例 Equals
的 null 接收者抛异常。

Remove(Length)、删除零个码元和宽度不大于原长度的填充均复用输入。
Insert 在起点无效且插入参数为 null 时先报 ArgumentNullException。
参照程序遍历 65,536 个 UTF-16 码元，用 Char.IsWhiteSpace 校验夹具中的
25 个空白字符。另有 U+200B、U+FEFF、U+180E 和孤立代理项等反例。
四个填充重载另在 NovaCLR 中以 Int32.MaxValue 请求宽度，断言资源限制
状态 7、结果不变和同句柄恢复。参照 VM 不尝试分配这种超大字符串。
另用两次 Replace 得到引用不同的空串，并在 .NET 10.0.14 和池内分别
复核引用身份。向空串插入另一空串返回插入参数。对该接收者调用
Remove(0) 得到驻留空串，Remove(0, 0)、Trim() 和 PadLeft(0) 均返回接收者。

每个异常由 .NET 的实际异常类型和夹具 call 或 callvirt 的 IL 位置标识。
每行先单独调用，再放到两行批次的第二行，首行为相同方法的有效输入。
失败时检查状态 6、诊断、输出哨兵、批次行号与同句柄恢复。
Grow 另测 NovaCLR 自身的状态 7
和批次回滚（仅结果缓冲区）。前后缀、比较和搜索另测 CurrentCulture 返回状态 5
后成功调用 OrdinalIgnoreCase 及 Ordinal。以上附加检查不计入
12,082 行差分。比较按具体整数结果断言。例如完整字符串 "A\0B" 与空串
比较得到 65，取两边从零开始最多三个码元的子区间比较得到 3。
多参数拼接及替换同时对结果做逐码元哈希和引用身份检查。替换删除所有
内容时，.NET 10.0.14 返回与空字面量引用不同的空串。失败输入目录保留，
verify.py 输出 DLL 和参照文件的 SHA-256。

初版作者自检，3b234c8 加工作区变更，Windows x64、MSVC 19.44、
Ninja Release。首次联编遇到 value_layout.cpp 的 C4127 和重复注册
novaclr 目标。相应实现修复后，重新配置时显式启用 BUILD_TESTING，
以上三项 CTest 均通过。NovaCLR 公开 C11 入口实测动态字符串 1,914 行、
854 个异常、1,914 个批次，另通过 Grow 和池内边界测试。原有字面量
回归两份 DLL 各 588 行，伪造程序集身份的三次调用均按预期拒绝。

2026-12-18 扩展版作者自检，同一基线加工作区变更，Windows x64、MSVC
19.44、Ninja Release。独立编译参照并运行一次 C11 差分后，再用以上
三项 CTest 重建夹具并复验，全部通过。该版动态字符串经 NovaCLR 公开
入口实测 5,160 行、1,795 个异常、5,160 个批次，另有 8 个非 Ordinal
拒绝用例和 Grow 资源限制。两次参照生成内容一致。

  DynamicStrings.dll SHA-256  0e06814d573c748313c15534de7d1660b347cfbfee013c71abbcca524593358f
  rows.txt SHA-256            9851711d427c8048cbce6cbea92bfab92382210d1b3407abfde9dd30fa93ee61

单码元区间查找新增五个重载，沿用每行七列和单行消费者摘要。首次联测
FindLast(1, 0, 0) 返回状态 5、IL_0008 unknown typed builtin，原因是执行器
尚未转发 StringLastIndexOf。补齐后首次重配又遇到另一测试目标 wide_struct
引用的 consumer.c 尚未生成。根配置修正后，Windows x64、MSVC 19.44、
Ninja Release 在 3b234c8 加工作区变更上重编。直接调用公开 C11 入口及
上述三项 CTest 均通过。动态字符串合计 7,225 行、3,316 个异常、7,225
个批次，其中本轮新增 2,065 行，含 1,521 个异常。

  DynamicStrings.dll SHA-256  f62c971c65012a05f083a6f18a4521790487d255927af012829cc775028ee833
  rows.txt SHA-256            e4b35a83fe7d4c539c877152aefd1c40c92e7159bfdc3e4e3dc8a4e1e5492c2f

编辑和裁剪共新增 13 个重载，独立 .NET 10.0.14 参照新增 1,608 行，
其中 931 行异常。两次构建的 DLL 和行文件摘要一致。首次联编因执行器
局部变量重名触发 MSVC C4456，独立 MSVC /W4 /WX 字符串池自检通过。
修复后在 3b234c8 加工作区变更、Windows x64、MSVC 19.44、Ninja Release
下用 -j 1 重建上述三个目标。直接 C11 差分和三项 CTest 均通过。公开
入口合计验证 8,833 行、4,247 个异常、8,833 个批次，另通过四种填充
重载的预算拒绝、输出保护和同句柄恢复检查。

  DynamicStrings.dll SHA-256  71b6b6f0d66fbec2d70353a5fe262c0c2811951ffe0b4d8506303ff198c552f8
  rows.txt SHA-256            a00518c105d78ef093791238a59b806ebf6d94874618d52daacef4fcdeacffd8

逆向字符串查找、带比较参数的相等和包含、单码元前后缀和空白判定
合计新增 10 个重载。补充四串拼接的尾项引用和 12 种切片边界后，
参照程序新增 3,249 行，其中 1,843 行异常。52 个入口的结果和异常计数
已分别与参照行文件核对。当时的比较模式拒绝检查覆盖 9 个方法，分别以
CurrentCulture 和 OrdinalIgnoreCase 调用，再用 Ordinal 验证恢复。当前
OrdinalIgnoreCase 的成功调用另见 ../priority/Strings.cs 的 Fold 系列。
在 3b234c8 加工作区变更、Windows x64、MSVC 19.44、Ninja Release 下
以 -j 1 构建，直接公开 C11 重放与上述三项 CTest 均通过。NovaCLR 实测
12,082 行、6,090 个异常、12,082 个批次。独立两次 .NET 10.0.14 构建和
参照运行得到相同的 DLL 及行文件摘要。

  DynamicStrings.dll SHA-256  a3a6873d1e184baba8ba901eeae35b850bf10d01a8111d679d3bac3920e0705b
  rows.txt SHA-256            705c973de4f656e5c05d19b08b09fa425a9b0921dd9fe7b4f3c4c3d12bb4714c

本夹具未验证宿主跨调用的静态字段持久化、字符串跨 ABI、文化相关搜索、
其他重载或通用字符串 GC。池本身的跨 Plan 驻留由原生测试直接验证。
