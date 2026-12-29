TASK-025 / TASK-029 · 非泛型类中的静态泛型方法

设计

由 C# 14 Release 生成两个独立 DLL。公开 i32(i32) 方法直接调用同模块
非泛型类型上的静态泛型方法。GenericExec.dll 只使用 Int32 作为类型实参，
覆盖恒等、struct 约束、条件分支、方法泛型局部和复用相同 MethodSpec 的多个
调用点。MixedExec.dll 再引入字符串、本地结构、数组、转发、default(T) 和受约束调用。
两组均不使用泛型类或泛型数学。

先在 .NET 10 独立核对方法签名、调用点、局部签名和各输入的行为，再将同一
份 DLL 和微软实测输出送入只依赖 novaclr.h 的 C11 进程。每个入口单次调用
和批次调用的每行均须一致。发生错误时保留该方法首次失败，继续验证其他入口。

GenericExec.dll 判据

1. Plain 调用 Identity<T>(T)。Restricted 在调用方先按位取反，调用
   Constrained<T>(T)。反射核对 struct 约束的标志及 System.ValueType。
2. Branch 在两个 T 值之间按键值符号选择。Repeat 将两个调用放在同一方法中，
   参数顺序和值不同，两次都须调用 Branch 所用的 Select<int>。
3. Local 调用带循环的 Walk<int>，将结果保存在 !!0 局部。循环从零到三次。
4. Second 调用 Pair<int,int>，第二个方法类型变量 !!1 同时出现在参数、局部
   和返回值中。Third 调用 Triple<int,int,int>，对 !!2 做相同验证。
5. 微软程序按指令宽度读取所有入口的 call 操作数，通过原模块解析闭合方法，
   核对方法定义、Int32 实参、同一 MethodSpec 复用和反射局部类型。要求
   MethodSpec 表正好六行、TypeSpec 表为空。每个入口测九个值，覆盖正数、
   负数、零和 Int32 两端，按未检查溢出的整型规则核对公式。

MixedExec.dll 判据

1. Text 和 Record 分别验证字符串与本模块单整数成员的 Tiny 值类型。
2. Combined 在一个入口中调用同一 Identity 方法定义，按 Int32、String、Tiny
   的顺序使用三种实例。Nested 以相反的顺序调用 Forward<T>，再通过同一枚
   带 !!0 实参的 MethodSpec 调用 Identity<T>。两者使用不同数值公式。
3. EmptyInt 和 EmptyTiny 验证同一 Empty<T> 方法的 default(T) 为零整数或
   零初始化结构。Both 在同一入口同时使用两者。反射检查 ldloca.s、initobj
   的 TypeSpec、ldloc.0 和 ret，并在真实方法实参环境中解析类型和调用目标。
4. Measure<T> 的约束为 struct 和 IMeasure。以 ImplicitSize、ExplicitSize
   两个只读取整数字段的结构实现接口。反射核验约束、完整调用体、受约束前缀
   的 !!0 类型与接口目标。显式实现另有返回 -999 的同名公开 Read，错误的
   按名称分派必须被发现。Implicit 和 Explicit 分别执行两种实例，Ordered
   和 Reversed 在同一入口中按相反顺序执行两者，并按不同权重组合返回值。
5. Bytes、Chars 与 References 将 byte[]、char[]、string[] 和 object[] 经带
   class、IEnumerable 约束的 Relay<T> 传给 Forward<T> 和 Identity<T>。检查
   数值截断、返回数组与原数组的写入可见性及元素引用身份。Elements 在同一
   方法中以四种不同元素类型调用 Project<T>(T[])，再转发整个数组给 Relay。
   反射核对元素实参次序。四个数组长度从输入的不同位取得。
6. Strings 调用 RequireStrings<string[]>，其 T 必须满足 IList<string>。
   微软反射拒绝 object[]。按原始调用点找到 MethodSpec 的签名 Blob，在 DLL
   副本中将实参元素从 String 改为 Object。方法参数和返回值仍为 Int32。
   单独加载副本，连续五轮验证拒绝返回 5，输出仍为哨兵，随后在同一映像中
   调用未受变异影响的 Bytes 应成功。
7. Signed16 与 Unsigned16 通过 Project<T>(T[]) 和 Relay<T>(T) 交替读写同一
   short[] 或 ushort[]，检查 16 位截断、符号扩展和零扩展。Length16 验证零长
   及非空数组，Null16 验证空引用及正常返回，Bounds16 核对负下标、零初始化和
   越界异常。另取原 DLL 副本，将 Length16 调用的 Project<short> 实参改为 char。
   数组宽度相同，形参和实参类型仍须严格区分。连续五轮核验状态 3、输出哨兵
   及同映像合法调用恢复。

复验

从仓库根的 x64 Developer PowerShell 执行。需要 Python 3.11+、.NET 10 SDK
和 Microsoft.NETCore.App 10.0.14，原生联测另需 CMake、Ninja、MSVC。

  python -B tests/compat/generic_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_generic_exec
  ctest --test-dir <build> -R "^compat_generic_exec$" --output-on-failure -V
  python -B tests/compat/generic_exec/verify.py --native <exe> --output <新目录>

--output 保留两份 DLL、变异副本 bad-bound.dll、bad-element.dll 和 generics.txt、mixed.txt。
每行依次为入口名、九对输入及微软实测值。
在输出目录重放时执行以下命令。

  <exe> bin/Oracle/release/GenericExec.dll generics.txt bin/Oracle/release/MixedExec.dll mixed.txt
  <exe> bad-bound.dll
  <exe> bad-element.dll --element

第一条命令的每组步骤 0 至 8 为单次，9 为九行批次。全部通过应执行 252 次单次
和 28 次批量调用，共 504 行。其余命令分别核验拒绝与恢复。此组不覆盖泛型类、
跨模块调度、泛型虚方法或开放泛型入口。
撤回本测试需同时撤回根 CMake 注册。

2026-12-18 作者自检，首版 14 个入口

Windows x64，基于 3b234c8a32865b00aeed15e7933c849a217d358e 的工作树，含并行
未提交修改。SDK 10.0.403 和运行时 10.0.14 的微软参照每组通过 63 项。
GenericExec.dll SHA256 为 5E7087069F5B48ED7FC0DF533D9D572214F1CCDC41987A7664AA7CCC1610762B。
MixedExec.dll SHA256 为 878B11C87D659C394B03DCC3758EEEB28C22AE162B4C52A14C3F4653E47276F3。
MSVC 19.44.35229 Release 默认解释库的旧版 SHA256 为
2F586CE7903EAB2D2C9BCBBE468AA1AF448F3D03A451BD922C583B17F77C9650。
该库在首个 DLL 通过五组，第二个 DLL 仅 EmptyInt 通过。输出保持哨兵，原始诊断如下。
  Second step=0 status=5 invoke: 0x0600000C IL_0008: unsupported call reference [GenericExec.dll!GenericCases.Second]
  Third step=0 status=5 invoke: 0x0600000D IL_0008: unsupported call reference [GenericExec.dll!GenericCases.Third]
  Text step=0 status=5 invoke: 0x06000004 IL_0010: only single Int32 instantiations supported [MixedExec.dll!MixedCases.Text]
  Record step=0 status=5 invoke: 0x06000005 IL_000C: only single Int32 instantiations supported [MixedExec.dll!MixedCases.Record]
  Combined step=0 status=5 invoke: 0x06000006 IL_0015: only single Int32 instantiations supported [MixedExec.dll!MixedCases.Combined]
  Nested step=0 status=5 invoke: 0x06000007 IL_000C: only single Int32 instantiations supported [MixedExec.dll!MixedCases.Nested]
  EmptyTiny step=0 status=5 invoke: 0x06000009 IL_0005: unsupported IL opcode [MixedExec.dll!MixedCases.EmptyTiny]
  Both step=0 status=5 invoke: 0x0600000A IL_0005: unsupported IL opcode [MixedExec.dll!MixedCases.Both]

首版根 CMake 单项 CTest 通过，默认解释库 SHA256 为
7DB084BBF987F9F69F3810E2738DDBFDB816210F2DBDA3024B1DF8294CE71946。
  GenericCases methods=7/7 single=63 batch=7
  MixedCases methods=7/7 single=63 batch=7
将 mixed.txt 副本中 Nested 的首项期望值加一，C11 进程报出差异并返回 1。
  Nested step=0 input=-2147483648 expected=2147483637 actual=2147483636
恢复原始参照后重新回放，两组均通过。

2026-12-18 作者自检，追加受约束调用后 18 个入口

使用相同的 SDK、运行时和编译器，C11 以 /W4 /WX /O2 /MD 直链默认解释库，
再运行 verify.py --native。GenericExec.dll 摘要不变。追加四个入口后的
MixedExec.dll SHA256 为 7BD308510CEB4E5E92CA73DA1570E2782A9A02359EEC887E371A4DEAC05D4BD7。
原生库 SHA256 为 BC5E185069E44FF87AECAF5860D524E37EFD8BFCECE7D885891744399D99DAED。
两个实例共享 Measure 的 IL，微软按实际结构类型解析到不同的接口实现。
  Measure<ImplicitSize> 0F00FE160100001B6F100000062A Read 0x06000011
  Measure<ExplicitSize> 0F00FE160100001B6F100000062A IMeasure.Read 0x06000012
  GenericCases methods=7/7 single=63 batch=7
  MixedCases methods=11/11 single=99 batch=11
