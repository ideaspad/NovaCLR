TASK-025、TASK-026 · 同模块闭合泛型类的静态方法和帧形状

设计

真实 C# 14 编译器生成 OwnerExec.dll。非泛型静态类 OwnerCases 仅提供
i32(i32) 入口，通过公开 C11 资格调用。Ops<T> 仅声明静态方法，无字段和
构造器。最初三种实参为 Int32、String 和本模块含一个整数字段的 Tiny。
补充的 Lane<T> 使用 Parcel<int>、Parcel<uint>、Parcel<long> 与它们的
一维向量，跨闭合实例传递对象和数组引用。

验证分四层。微软参照检查调用点的 MemberRef 和 MethodSpec、TypeSpec 声明
类型及目标签名，分别绑定类参数 !0 和方法参数 !!0。对照手工公式实际运行
各个闭合方法组合。C11 再加载同一份 DLL，分别提交单次和批量调用并检查
逐行结果及哨兵。最后由 C++ 检查帧图、错误拒绝和恢复。报告每个入口的
首个差异，任何遗漏、非预期状态或输出不符均失败。

判据

1. Word、Text 和 Record 各调用一种 Ops<T>.Identity(T)。Ordered 与 Reversed
   在同一入口中以相反顺序调用三种实例，并使用不同的权重和结果公式。
2. PickText、PickWord 和 PickRecord 调用 Ops<T>.Select<U>(T,U)。Exchange
   和 ReverseExchange 交换类型实参及调用顺序。每个 MethodSpec 必须引用
   挂在 TypeSpec 上的 MemberRef，并解析到预期的同模块闭合方法。
3. EmptyWord、EmptyText、EmptyRecord 分别读取 Ops<T>.Empty() 的默认值。
   Defaults 在同一入口内校验 Tiny 的零字段、整数零值和字符串空引用。通过
   反射核对 initobj 的 TypeSpec 在三个类实参环境中分别解析到实际类型。
4. RelayWord 和 RelayRecord 调用 Ops<T>.Forward<U>(T,U)。在方法内部，
   同一枚 MethodSpec 将目标换成 Ops<U>.Select<T>(U,T)。独立参照用各自的
   类参数与方法参数环境解析该调用，并核验最终返回值。
5. Clear 把非空字符串传给 Ops<string>.Reset(T)，通过参数地址初始化为空引用。
   Reinitialize 先传空引用，再重新赋予非空字符串，调用同一个方法清空。反射
   检查 Reset 的 ldarga.s 0、initobj !0、ldarg.0 和 ret，并核对该类型变量
   与 Empty 所用的相同。方法内的值参数取址与 Empty 的局部取址分开验证。
6. OwnerCases 中的私有嵌套异常 PrivateFailure 只有私有无参构造器。
   ExceptionWord 和 ExceptionText 通过 Exercise<T> 将 Int32 和 String
   分别转给 New<T>。ExceptionDirect 则从非泛型方法直接调用 New<string>。
   微软参照逐项检查目标方法、newobj 调用的实际构造器以及捕获子句中的精确
   异常类型。三条路径均应成功创建、抛出并捕获异常，泛型转发与直接调用分别
   返回输入加七和减五。不涉及带参数或有副作用的异常构造器。
7. Marks 两次调用同一闭合 Mark 方法，再交换 !0 和 !!0 调用相同
   MethodDef。Flipped 在两个 Flip 实例中将同一 MethodSpec 投射到相反
   的 Mark 目标。三次直接调用均为 i32(i32)，仅凭签名不能区分实际类型实参。
8. ParcelRelay、VectorRelay 和 MixedRelay 在 Relay 与 Bounce 间相互
   递归，分别传递对象、向量和两者组合。finally 中主动收集，再取回
   原有局部引用。检查引用别名、元素字段修改、入口参数和 finally
   局部槽的精确类型及对象根。不同实参分开建图，递归复用相同实例。
9. VectorDefault 经 Empty、Reset 和 Clear 分别对局部、值参数执行
   initobj。微软参照分别解析 !0 与 !!0，原始实参仍指向原有元素。
10. frames.cpp 在已编译计划中分别交换直接及投射调用、参数、返回值、
    局部、存储标签、帧图和 initobj 目标。每类都要求状态 3，恢复原值
    后重验并执行。另将 DLL 中第一次 VectorRelay 调用的 MethodSpec
    替换为第二次调用的实际令牌。公开 ABI 单次和批量都应拒绝，保留
    输出哨兵，同一映像后续 MixedRelay 仍须成功。

复验

从仓库根的 x64 Developer PowerShell 执行。需要 Python 3.11+、.NET 10 SDK
和 Microsoft.NETCore.App 10.0.14，原生联测另需 CMake、Ninja、MSVC。

  python -B tests/compat/generic_owner_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_generic_owner_exec -j1
  ctest --test-dir <build> -R "^compat_generic_owner_exec$" -j1 --output-on-failure -V
  python -B tests/compat/generic_owner_exec/verify.py --native <exe> --frames <frames> --output <新目录>

--output 将 DLL 和 owners.txt 保存在新目录。每行依次为入口名和九对输入及
微软实测值，覆盖正数、负数、零、Int32 上下界。可在输出目录重放。

  <exe> bin/Oracle/release/OwnerExec.dll owners.txt
  <frames> bin/Oracle/release/OwnerExec.dll

每个入口步骤 0 至 8 为单次，9 提交全部九行。应合计 243 次单次和 27 次批量
调用，共 486 行。内部测试另验 34 项计划拒绝及 2 项公开 ABI 拒绝。
此处仅覆盖本模块所列实参及具体调用，不证明跨映像、任意层数或开放泛型。
默认工作目录仅在成功后清理。失败时打印保留的输入路径。
撤回测试需同时撤回根 CMake 注册。

2026-12-18 作者自检，首版 16 个入口

基于 3b234c8a32865b00aeed15e7933c849a217d358e 的工作树，含并行未提交修改。
Windows x64、SDK 10.0.403、Microsoft.NETCore.App 10.0.14 实跑 144 项。
OwnerExec.dll SHA256 为 1B4E2DF27C1CFBC99A017B24DCB56EEA6FB696D460D2AE6687435BE203A9E550。
旧解释库 SHA256 为 7DB084BBF987F9F69F3810E2738DDBFDB816210F2DBDA3024B1DF8294CE71946。
MSVC 19.44.35229 Release 直链，16 个入口均在第一项拒绝并保留输出。
  Word step=0 status=5 invoke: 0x06000005 IL_0001: cannot resolve MemberRef call [OwnerExec.dll!OwnerCases.Word]
  OwnerCases methods=0/16 single=0 batch=0

首次根 CMake 单项联测，解释库 SHA256 为
E25749CF8C871411BD8EF6530C6743A8C0706525A3B92A6F69742C0F47B1A749。
两个使用 Ops<string>.Empty() 的入口仍被拒绝，其余通过。保留全部断言。
  EmptyText step=0 status=5 invoke: 0x06000010 IL_0000: cannot resolve MemberRef call [OwnerExec.dll!OwnerCases.EmptyText]
  Defaults step=0 status=5 invoke: 0x06000012 IL_0005: unsupported IL opcode [OwnerExec.dll!OwnerCases.Defaults]
  OwnerCases methods=14/16 single=126 batch=14

2026-12-18 作者自检，追加两个字符串参数取址入口

同一微软环境实跑全部 162 项，Reset 方法体为 0F00FE150100001B022A。
OwnerExec.dll SHA256 为 2BFC3EE95DF8C3F292617672A9AA88A4E12E7080568320288807E6F209EFF122。
根 CMake 单线程构建和 compat_generic_owner_exec 单项 CTest 均通过。
默认解释库 SHA256 为 DD280E8B4EEA3380F7C52629D1F20ECD6D136CC9490A60900D246E771C8F7F07。
  OwnerCases methods=18/18 single=162 batch=18
另将 owners.txt 临时副本的 Reinitialize 第一项期望值加一，C11 进程报出如下
差异并返回 1，恢复微软原始值重放后全部通过。
  Reinitialize step=0 input=-2147483648 expected=2147483642 actual=2147483641

2026-12-18 作者自检，追加三个私有异常入口

微软运行时实测 189 项。前两条泛型转发复用 0x2B00000B，直接调用 0x2B00000C，
均指向同一泛型工厂的闭合方法，工厂内 newobj 的目标为 0x0600001B。
OwnerExec.dll SHA256 为 231444BA2A1C7D922594298192DF8CCD876631EE00978E70B41298DAFF2613C9。
此前 18 入口的原生库在新增三项均返回 5。
  ExceptionWord step=0 status=5 invoke: 0x06000018 IL_0001: unsupported call reference [OwnerExec.dll!OwnerCases.ExceptionWord]
  ExceptionText step=0 status=5 invoke: 0x06000019 IL_0001: unsupported call reference [OwnerExec.dll!OwnerCases.ExceptionText]
  ExceptionDirect step=0 status=5 invoke: 0x0600001E IL_0000: unsupported method, sections or locals [OwnerExec.dll!OwnerCases+PrivateFailure.Direct]
用 MSVC C11 /W4 /WX /O2 /MD 直链更新后的 x64 Release 解释库，分别执行
verify.py --native 及原失败输入重放，两次均通过。此轮没有重建原生库。
原生库 SHA256 为 C3FBFA1467CDA183581D6684A8B8FD48395C8A99844CFFAEBA960FD65CC51485。
  OwnerCases methods=21/21 single=189 batch=21
