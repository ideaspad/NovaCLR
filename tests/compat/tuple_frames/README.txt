TASK-025 / TASK-026 · 闭合 ValueTuple 跨程序集调用帧

要求 .NET 10 SDK、C# 14、Python 3.11 和已链接 NovaCLR 的 C11 消费者及 C++17 内部检查程序。
在启用兼容性测试的构建目录下使用 CTest 运行 typed_tuple_frames。也可在本目录执行

    python -B verify.py --native path/to/typed_tuple_frames_test.exe --frames path/to/typed_tuple_frames_check.exe --explicit --out path/to/new-directory

--out 必须指向新目录。省略时使用临时目录。--reference-only 只生成独立参照，不运行自研库。
--frames 运行内部闭合与帧归属断言。--explicit 单独验证声明中含 GenericInst 的参数和返回，
依赖具体签名投影实现。此目录的 CMake 测试同时启用这两组断言。任一步失败都返回非零。

验证范围
1. Caller 调用 Relay 和 Leaf。Relay 的开放变量不包含具体 ValueTuple TypeRef。
   只把 Leaf 的 Pick<T> 约束从 struct, ITuple 改成 struct, Enum 后重新编译 Leaf，
   Caller 和 Relay 保持原二进制。微软 .NET 10 的 14 个 VerificationException 与
   NovaCLR 在相应调用处的状态 5、generic type constraint failed 和 IL 偏移分别核对。
2. 原有 1 至 7 项全 Int32、不同变量作用域、同一方法多闭合、复制后改写和全零值继续覆盖。
   Same 与 Compare 同时要求 ITuple、IComparable<T>、IEquatable<T>。RestEdit 在调用方
   通过 Rest 和 Rest.Rest 修改 15 项本地元组的第 8、15 项，跨库的值只含两个 Int32。
3. LowHigh 和 HighLow 分别传递 (Int32,Int64) 与 (Int64,Int32)，输出同时取高低两半和
   窄字段。LeftNested、RightNested、BothNested、NestedRewrite 验证左右嵌套、双侧互换
   和替换整个内层元组后原副本不变。TwoOwners 经双声明变量中继到同一泛型方法的两个
   闭合。Rewrite 改写局部的两个字段。Across 在同一方法中反复切换顺序。Zero 传递全零
   元组与 Int64 最小值。
4. Unsigned、Impostor、Nested、Rest 仍是原先的四项拒绝，分别含 UInt32、伪造同名类型、
   内层全 Int32 和跨库 TRest。另有 UInt64、混合 UInt32、底层 Int64 枚举、双 Int64、
   假混合头、三层元组和假内层头。11 项在 .NET 合法，NovaCLR 的跨库闭合均应拒绝。
   内部探针直接验证每个 MethodSpec，避免只覆盖调用方局部解析失败。
5. 每个公开方法使用十个输入。C11 程序释放加载缓冲，核对单次与批量输出、末尾哨兵、
   失败前后数组不变和首错 row=0。丢失 Leaf 时先拒绝整组调用，补载后复用原方法句柄。
   严格约束和错误类型之后重试合法实例。两套依赖均验证未登记框架与登记同版
   System.Runtime.dll、System.Private.CoreLib.dll 的加载目录，输出所有 DLL 的摘要。
6. Explicit、ExplicitWide、ExplicitNested 检测声明中的 (T,U,T)、(T,T)、(T,U) 和
   ((T,U),T) 形参、局部和返回。初次缺失具体框架时必须以 missing identity 拒绝。
   两个微软 DLL 登记后在原上下文按原句柄重试，核对每组输出。

内部检查
八种 Through 闭合的两级帧分别验证参数、局部、返回、来源和帧图。交换同方法的目标及
帧图须逐对拒绝。Across 把两个相反顺序元组的同类型字段互换，在各自的 ldfld 偏移拒绝。
Reuse 改写 ldflda 的前缀、间接读写宽度也应定位原指令，原计划可重新通过验证。
内部存储标签不能借未验证 CLI 字节或原始泛型参数取得。NestedRewrite 还覆盖直接修改内层
Int64 和 Int32。对 ldflda 加非法前缀或将标量间接访问改成错误的整数宽度、Double、本机
整数，均应在对应 IL 偏移拒绝。

此验证沿用既有值元组构造和字段表示，微软 DLL 用于真实框架身份解析与独立参照。
未验证任意结构布局、含引用字段、跨库长元组、任意深度嵌套、通用 ref 逃逸或其他后端。
这些结果不计入框架普通方法原版 IL 的迁移数量。
