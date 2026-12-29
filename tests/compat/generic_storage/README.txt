TASK-025 / TASK-026 · 同模块闭合标量的身份和存储

验证对象

Program.cs 使用 .NET 10 的 System.Reflection.Metadata 生成两份 Storage.dll。
两份样本各有 50 个相同的静态 i32(i32) 入口。微软 .NET 10.0.14 实际调用后，
C++17 测试解析对应 DLL，以公开 C ABI v1 在 NovaCLR 中执行并逐行对照。
Oracle 进程只负责构造样本和生成预期值，原生进程无需加载微软运行时。

1. 40 个入口对 Boolean、Char、I1、U1、I2、U2、I4、U4 分别检查 Enter、
   Return、Store、Local 和 Identity。直接发出原始 I4 栈值，避免 C# 编译器
   提前插入整数转换掩盖帧错误。Enter 只在传参处收窄，Return 只在返回处收窄，
   Store 经 starg.s 回写，Local 经 stloc.0 再读取，Identity 跨两个边界。
   这些 IL 仅按上述具体实例执行，不假定其他实参或开放泛型体可验证。
2. 6 个入口以 I8、U8、R4、R8、NativeInt、NativeUInt 实例化 Identity。
   64 位整数先将输入左移 32 位，返回后右移取高位，以检出被截成 I4 的情形。
   浮点输入先与 0x00ffffff 做按位与，确保 R4 往返不受溢出或舍入差异影响。
   C++ 检查全部 14 种原始标量的签名往返和错误的位宽、标记组合。
3. Forward 与 Reverse 交换 SByte 和 Byte 的闭合顺序。Relay<A,B> 调用
   Cell<B>.Select<A> 时复用相同调用点。C++ 另核对 !0、!!0 及收窄标记的顺序。
4. ForwardState 与 ReverseState 按相反顺序给 14 个 Cell<T>.State 静态
   Int32 字段分别写入 1 至 14，再求和。任意合并的同宽类型都会读到重复值。
   本例覆盖同模块静态方法和 Int32 字段，不覆盖泛型字段 T 的任意值布局、
   实例方法、跨程序集分派或反射调用。

直接父类的身份

第一份样本按 C# 14 编译器惯例引用 System.Runtime 10.0.0.0 门面。
第二份样本直接引用 System.Private.CoreLib 10.0.0.0。StorageCases 的
System.Object 父类使用完整公钥，Cell<T> 的同一父类使用公钥标记。
只在 TypeRef 直接指向正确程序集、版本、区域、公钥标记及标志时识别
System.Object，不把其他 CoreLib 父类当成门面声明。

另生成七份拒绝样本，分别改变程序集名、公钥标记、版本、标志、区域、
父类命名空间或父类名。这些样本仅用于验证 NovaCLR 的身份检查。
在同一个上下文内，先验证失败，再执行合法 CoreLib 样本，随后重放全部拒绝
并重新调用合法入口。拒绝时单次及两行批量调用均应返回 5，所有结果保留哨兵。

复验

在仓库根目录的 x64 Developer PowerShell 运行。需要 Python 3.11+、
.NET 10 SDK 和 Microsoft.NETCore.App 10.0.14。原生构建还需 MSVC、
CMake 和 Ninja。

  python -B tests/compat/generic_storage/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_generic_storage -j1
  ctest --test-dir <build> -R "^compat_generic_storage$" -V --output-on-failure
  python -B tests/compat/generic_storage/verify.py --native <exe> --output <新目录>

--output 在根目录保留门面样本，在 corelib 子目录保留直接引用样本。
--native 另生成 rejected 子目录。默认仅成功后清理临时目录。
每行依次为入口名和 15 对微软实测输入与结果，包含 Int32 极值、正负越界值、
零及非规范布尔存储。进入输出目录后可直接重放。

  <exe> Storage.dll cases.txt

  <exe> corelib/Storage.dll corelib/cases.txt

要额外复核拒绝和恢复，给第二条命令依次追加 rejected/{模式}/Storage.dll，
模式顺序为 assembly、key、version、flags、culture、namespace、parent。
两轮各要求 750 次单调用、50 批共 750 行全部一致，且写入未越过输出范围。
命令成功退出 0。身份或结果不符、缺项、编译失败与子进程超时均使测试失败。
生成的 MVID 可能随构建变化，应以当次日志中的 DLL 摘要核对重放输入。

2026-12-26 作者自检

基于 3b234c8a32865b00aeed15e7933c849a217d358e 及并行未提交修改。
Windows x64，SDK 10.0.403，Microsoft.NETCore.App 10.0.14，MSVC 19.44
Release。原生测试使用同批快照的头文件和解释库，在独立目录直链。

首版生成器 PersistedAssemblyBuilder 给 System.Object 生成了直接引用
System.Private.CoreLib 的类型引用。微软 750 行均可运行，原生闭合时返回
5 at 1666 unresolved constraint assembly。该 DLL 的 SHA256 为
1FBD87B4C79206616D7ECAAFC839B10ED0951F316DE1542824A0F127B353AB90。
第一轮改用 Oracle 本身引用的 System.Runtime 10.0.0.0 门面声明基类。
以下结果只证明使用该门面的样本，不推断直接引用 CoreLib 的行为。

  StorageCases methods=50/50 single=750 batch=50

Storage.dll SHA256 为 91626C20BE75C040716D458D038658B4375C4C0898BBCF063B1BD8EB1AE0AA63。
cases.txt SHA256 为 217304B2C1D47B6BB79F4BB281D3D924FC0A9FF4445381E0CC11198F51319B98。
解释库 SHA256 为 233EBF7868F09B693AABD12DC09CE7B5148F9DD0480FD6704A2C103D65033D03。
将副本中 EnterBoolean 的第一个期望值从 0 改为 1，原生进程报告
“EnterBoolean input -2147483648 expected 1 actual 0”并以 1 退出。
同一进程文件重放微软原始预期值，全部 50 个入口再次通过。

独立目录的 CMake 导入同版静态库，重新编译 generic_storage、generic_exec、
generic_owner_exec 和 generic_static_exec 四个宿主。串行 CTest 四项均通过。
此轮使用现有解释库，只重新构建测试目标。随后对 64 位输入补强高位检查，
以上 DLL 和 cases.txt 的摘要对应补强后的 verify.py --native 实跑。
同一独立目录重新执行 compat_generic_storage 单项 CTest，仍为 50/50。

2026-12-26 作者自检，直接引用 CoreLib 与拒绝恢复

后续快照的元数据已能闭合首版 DLL，但原生宿主仅通过静态字段两个入口。
其余 48 个需要经由非泛型声明类型调用静态泛型方法，其中 IdentityInt64 报
5 invoke: 0x0600002F IL_0008: unsupported TypeDef layout or hierarchy。
原因是 Module 在登记直接父类时只识别 System.Runtime 下的 System.Object。
修复复用现有 AssemblyRef 身份归一化和 CoreLib 完整标识，并按引用行缓存。

沿用同一 Windows x64 环境。在隔离 CMake 工程导入后续快照的静态库和同版
头文件，将修改后的 src/vm/typed/module.cpp 作为测试宿主的显式源重新编译。
未重新构建其余解释库对象。库摘要不能单独代表本次测试进程。
双套单项 CTest 通过，再用 verify.py --native --output 留存输入并重放。
两轮均为以下结果，合计每轮成功对照 3000 行、拒绝 28 次，最后恢复调用成功。

  StorageCases methods=50/50 single=750 batch=50
  StorageCases methods=50/50 single=750 batch=50
  Rejected owners=7 recovery=1

最后用同一原生宿主重放首版 PersistedAssemblyBuilder 的原始 DLL 和预期值，
由 2/50 提升到 50/50。早期门面样本也保持 50/50。

留存输入和测试产物的 SHA256

  门面 DLL    4A2A2A1CFCE02584B00B6326B837894A0549EE28186D6414764122E878D830A7
  CoreLib DLL 3450CB0791D854EE1D1E82E22E8F1D2B742B7227E100C91B00454D8A777F0E08
  共同预期值  217304B2C1D47B6BB79F4BB281D3D924FC0A9FF4445381E0CC11198F51319B98
  静态库      31FBF0B887B74568E2FD935CAB15297EBE2FC9687E44113278AC738E63789121
  module.cpp  7B7B7B7B416B85C8C37B0478E00ABCF6606A7F5499AB9D636BEE1301A4997A2F
  原生宿主    CF35672EEF5CEEE56DC24D1565E1D1DEF3277AA80938C0D1611D6483020B4837
