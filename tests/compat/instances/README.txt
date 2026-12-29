TASK-027 / 029 / 050 · 独立实例语料与 C11 差分

目标与边界
  在 C# 14、net10.0、Release 下单独编译 Instances.dll。目标 DLL 含同模块
  的五个具体类、一个抽象基类和静态入口。无 Language14 项目依赖，无虚覆盖、
  接口、数组、泛型、异常区域、静态字段或用户外部程序集。构造链最终调用
  System.Object::.ctor。只通过 novaclr_invoke_i32 调用静态 i32(i32) 入口；
  对象、引用和 void 返回留在托管调用链内。不据此推断完整任务通过。

用例和失败判据
  Cell 是密封类，含 i32 字段、参数构造、this(...) 链、非虚读写及常量方法。
  Envelope 是普通类，含 i32 和 Cell 引用。检查默认零初始化、同一对象经
  不同引用读写、静态 void 方法的可观测副作用，以及空引用和非空分支。
  分别触发 ldfld、stfld、callvirt 的空接收者。callvirt 目标返回常量，
  即使方法体无需解引用 this，调用点也必须抛 System.NullReferenceException。

  NativeCell 通过 this(...) 和 base(...) 初始化两个同名的本机整数字段。
  NativeBase.Value 为 nint，NativeCell.Value 为 nuint。Inherited 从同一实例
  取两个字段的托管地址交给 Update，检查别名写回、高位和只读初始值。
  ConstructorOrder 从 NativeLeaf 的公开构造器经 this(...) 进入私有重载，
  再依次调用 NativeLayer 和 NativeBase 的构造器。对照程序验证每次调用的
  指令位置和目标。构造器返回时对隐藏字段先留存只读快照，再乘 5，最后加 11。
  SeparateReceivers 将第一个实例的基类字段和第二个实例的派生字段地址传给
  同一次 Update，随后读取两个实例各自的两个字段，检查写回隔离和高位。
  NullAddress 对空接收者执行 ldflda 时应在 IL_000E 抛出异常。微软对照共
  13 个入口、156 行，含 8 次空引用。另生成两个仅供 NovaCLR 验证的副本，
  分别将第一个字段地址改取只读 Seed，将第二个地址改取基类的有符号字段。
  两者在 IL_0019 调用 Update 时均应返回 3，输出哨兵不变，后续调用恢复。
  以上不涵盖本机整数静态字段、原始指针、泛型类和显式布局。

  微软参考程序验证目标 IL 形状并分别记录实际值和异常，独立 C11 进程加载
  相同 DLL，释放输入字节后解析入口。异常要求状态 6、输出哨兵不变、
  异常类型及原始 IL 位置匹配，恢复输入必须成功。差异时退出非零并输出
  方法、参数、期望、实际和诊断，保留首个偏差。负数和 i32 两端都纳入。

复验和交接
  从仓库根运行。需要 Python 3.11+、.NET 10 SDK，原生验证另需 x64 开发环境。
  python -B tests/compat/instances/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_instances
  ctest --test-dir <build> -R "^compat_instances$" --output-on-failure -V
  也可使用 python -B tests/compat/instances/verify.py --native <exe>。
  微软参照、原生编译与 NovaCLR 执行分开判定。交接记录 SDK、运行时、
  DLL 摘要、输入数和首错。撤回范围为本目录与上级测试注册。

2026-12-18 语料作者自检
  SDK 10.0.403，微软 .NET 10.0.14，C# 14，Release。9 个入口共 108 行，
  102 次正常返回，6 次 NullReferenceException。按实际编译的指令及操作数，
  NullLoad、NullStore、NullCall 的错误指令分别在 IL_000C、IL_000E、IL_000C。
  Instances.dll 的 SHA-256 为
  f8868348e59b398ee3cc9fc65f5303ec554418b418ed3a06b4f63bf8827802b4。
  MSVC 19.44.35229 x64 /std:c11 /W4 /WX /Zs 通过。该语料自检只证明
  微软参考行为与 C11 编译，NovaCLR 执行以对应版本的 compat_instances 实跑为准。
