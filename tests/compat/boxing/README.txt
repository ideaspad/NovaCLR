TASK-028 · 装箱、引用恒等、日期类型与可空整数判断

独立 C# 14 Release DLL 以 public static i32(i32) 入口调用本模块的
NoInlining 辅助方法。object 只在托管调用内部传递。检查装箱再取值、
同一引用的两个别名、相同整数两次装箱得到不同引用，以及修改拆箱副本
不会改变原值。另以装箱整数、普通密封类实例和 null 核对 isinst int、
unbox.any int 和 castclass Marker。另覆盖可空 Int32 的类型判断，不涉及任意泛型或 EH。

边界对照使用真实 string.get_Chars 与 string.op_Equality。直接装箱 Char 和
Boolean 时，isinst int 为假。转为 int 后生成 box Int32。两条路径均需与
微软数值一致。把同一 0 或 1 分别装成 Int32、Char、Boolean 后，对另两种
类型拆箱必须抛错。Char 以 int 返回，Boolean 通过三元表达式转为 1 或 0。

八个 Identify 入口对各自的装箱对象执行全部八项 isinst，只有与实际类型
相同的一项可以命中。结果按 Boolean、Char、Int32、UInt32、SByte、Byte、
Int16、UInt16 顺序分别为 1、2、4、8、16、32、64、128。BoxUInt 直接
判断装箱的 UInt32 是否为 Int32，必须成功返回 0。新增的五个 RoundTrip
入口在 unchecked 下转换、装箱、按原类型 unbox.any，再以 int 返回。
输入覆盖 0、-1、Int32 极值以及 8 位和 16 位整数边界与越界相邻值。
全部入口只接受与微软相同的数值或指定异常。

日期组把 DateTime、DateTimeOffset、DateOnly 和 TimeOnly 分别装箱，传给
同一组四个 isinst 操作。命中掩码应依次为 1、2、4、8，普通类、整数及
null 均为 0。ReadDateTime 用 unbox.any 读回 DateTime，传入 DateTimeOffset
应抛 InvalidCastException，传入 null 应抛 NullReferenceException。随后
重用同一入口正常读出日期。AsNullable 对 object 执行 isinst int? 再以
unbox.any int? 读出。Int32 保留原值，UInt32、以 Int32 为底层类型的
枚举、普通类和 null 都走空值分支。

宽数值组检查 Nullable<Int64>、Nullable<Single>、Nullable<Double> 这三种
闭合实例。非空值装成底层类型的盒子，空值装成 null。OptionalLong 同时
观察高低 32 位，OptionalLongCast 在错误的 UInt64 盒、空引用和正常
Int64 盒之间切换。OptionalFloat 和 OptionalDouble 经 as 模式转换
后用除法区分正负零，用有序比较区分 NaN，OptionalMismatch 传入错误
的数值盒，核对两个独立的默认值。未覆盖任意用户值类型或 Decimal?。

UInt64 可空组把相同 64 位分别装成 Int64 与 UInt64 盒。CheckULong 同时
检查两种底层类型和两种 as 可空转换。Nullable<UInt64> 有值时应得到
掩码 5，Int64 盒为 10，空值为 0。OptionalULong 将输入放在高 32 位，
拆箱后把高低两半异或。OptionalULongCast 对错误 Int64 盒检查
ReadOptionalULong 的 IL_0001 及输出保护，随后复测 null 和正确 UInt64。

UInt32 可空组对 uint? 和 int? 同宽盒核对上述掩码，并用负输入从
Int32 盒拆成 uint?，预期在 ReadOptionalUInt 的 IL_0001 抛出
InvalidCastException。随后以空盒返回 97，再读 UInt32 盒。转换组对
uint? 拓宽到 ulong?、ulong? 非受检截断到 uint? 各比较一次，覆盖最高位、
高半部差异、最低位差异、双空和单空。两项相等的结果分别占位 1 和 2，
六组按每组两位累加，应得 59。范围为 C# 提升运算符，不含 Nullable.Equals<T>。

微软 .NET 10.0.14 独立运行，核对关键指令的实际操作码及类型，输出
每组输入的结果或异常。C11 程序只使用公开 novaclr.h，释放输入后调用。
托管异常须返回 6，保留输出，诊断准确定位到辅助方法及 IL_0001，区分
System.InvalidCastException 和 System.NullReferenceException。失败后仍需
正常返回。首个不符立即报告，不能据此子集宣称完整值类型能力。

从根目录使用 Python 3.11+、.NET 10 SDK 和 x64 开发环境复验：
  python -B tests/compat/boxing/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_boxing
  ctest --test-dir <build> -R "^compat_boxing$" --output-on-failure -V
  python -B tests/compat/boxing/verify.py --native <exe>
归档时分别记录参考执行、C11 编译及 NovaCLR 实跑。撤回只涉及本目录和上级注册。

2026-12-18 首轮作者自检（历史边界，尚未要求支持 Char 和 Boolean）
  SDK 10.0.403、Microsoft .NET 10.0.14、C# 14 Release，11 个方法 121 行。
  微软正常返回 110 行，9 次 InvalidCastException、2 次 NullReferenceException。
  110 行中有 22 行是 NovaCLR 的能力拒绝测试。其余 88 行比较实际返回值。
  Boxing.dll SHA-256 为
  053587d3f69445e790b94ce02c85e72ec99da950b2f3ba8f2e099bcfcb3adf91。
  MSVC x64 19.44.35229 /std:c11 /W4 /WX /Zs 编译期检查通过。
  初版脚本在 Windows 继承 Platform=x64 时遗漏大写键 PLATFORM，
  产生的 DLL 摘要为 fd81ba53d86ad741d5113ad76fcf8ec58df6aeaaae6f2dfdcf8e4449e2db70dc。
  改为忽略大小写过滤后，以同一独立 Release C11 程序运行 --native，
  分别设置和移除父进程 Platform=x64，均恢复上方 053587d3 开头的摘要。
  两轮 NovaCLR 均通过 88 个数值对照、11 个异常保护和 22 个状态 5 拒绝。

2026-12-18 第二轮作者自检（历史边界，尚未要求支持 UInt32）
  同一 SDK 和微软运行时执行 20 个入口共 220 行，30 次错误转换，6 次空引用。
  184 个微软正常值中有 11 个 UInt32 装箱用作 NovaCLR 状态 5 拒绝检查，
  剩余 173 行全部要求返回值一致，包括原有的 22 行 Char 和 Boolean 装箱。
  IdentifyInt、IdentifyChar 和 IdentifyBool 分别要求 100、10、1。六种
  类型不匹配的有向组合由 CrossInt、CrossChar、CrossBool 覆盖。
  MSVC 19.44.35229 x64 /std:c11 /W4 /WX /Zs 通过。主线联测通过 220 行。
  Boxing.dll SHA-256 为
  2a24170f1c37c2bcbe5e247287255b6bd99e61d5a33415e498108bae741c345d。

2026-12-18 第三轮作者自检和主线联测（当前八类型范围）
  SDK 10.0.403、Microsoft .NET 10.0.14、C# 14 Release，30 个入口各 23 行。
  微软正常返回 630 行，其中 184 行核对八种类型的身份。其余 60 行分别为
  54 次 InvalidCastException 和 6 次 NullReferenceException。
  MSVC x64 19.44.35229 /std:c11 /W4 /WX /Zs 编译期检查通过。
  主线以公开 C11 宿主运行 NovaCLR，690 行全部通过。BoxUInt 的 23 行均
  成功返回 0。作者另设父进程 Platform=x64 复跑微软参照，摘要一致。
  Boxing.dll SHA-256 为
  c7264f7368c8a994fc5f9189eec5839142e049a1d72611f47bdf82e891f35221。
