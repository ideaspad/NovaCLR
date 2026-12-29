TASK-007 / BM-301  内部分派诊断 bm301-internal-v1

适用范围
  Windows x64、MSVC x64 Developer PowerShell、Python 3.11+、.NET 10 SDK、
  Microsoft.NETCore.App 10.0.10 win-x64。源码按 C# 14 Release 构建。
  从仓库根目录运行，报告保存在 tests/dispatch/bm301.json。
  仅重放已归档报告时使用 Python 标准库，无需安装 .NET 或编译器。

  python -B tests/dispatch/diagnose.py verify tests/dispatch/bm301.json

  重新采集时使用未占用的新路径。只编译目标依赖，不需要 CMake 全量构建。

  $out = Join-Path $env:TEMP ("bm301-" + [guid]::NewGuid().ToString("N") + ".json")
  python -B tests/dispatch/diagnose.py collect $out
  python -B tests/dispatch/diagnose.py verify $out

  常规 CTest 仍按原用法运行。可手动复验已生成的普通测试程序。

  python -B tests/dispatch/verify.py --native <dispatch_test.exe>

  成功退出 0。任何构建、参考结果、进程或样本校验失败均非零退出。
  失败保留临时构建目录，按打印位置查首错，修复后另开目录完整复采。
  verify 仅检查记录一致性，不能从哈希证明采集者身份或重建历史源码。

执行边界
  先让 .NET 10.0.10 运行 Dispatch.dll，独立核对五项结果和及替换接收者。
  普通测试程序随后使用 NovaCLR 重新读取该 DLL 与 CoreLib，验证失败路径、
  实参、目标及其实际进入次数。微软执行器不参与原生计时或分配探针。

  以下五项均走 Site::invoke。x = i - 131072，i 从 0 到 262143。
  每次检查状态、预期的 MethodDef、解释器进入目标次数 1 和标量返回值。
  虚、接口和委托包装器在绑定时解析受支持的 IL 形状。实际分派使用内部
  TypeDef 映射或单播静态目标，标量目标由 ir::compile 和 interp::execute
  执行。范围限无字段接收者，不构造完整托管接收者、委托或多播调用链。
  无通用槽布局、MethodImpl、泛型分派或跨模块查找。

  direct     实际解释 Sites.Direct 及 Targets.Plus，x + 17。
  virtual    按 Child 的覆盖槽选 Run，调用 Targets.Times，x * 3。
  interface  按 IWork 和 Child 的 InterfaceImpl 选 Run，调用 Targets.Times。
  delegate   核对 ldftn、MulticastDelegate 构造签名和 Invoke，调用 Toggle，x XOR 42。
  box        确认 box 和 unbox.any 指向同一 System.Int32 类型。
             每次以已激活布局分配实际 GC 负载，登记根，写入并读回 x。
             最后调用 Targets.Mask，x AND 255。

  另测 Base 和 Alternative 接收者，以及未激活、错误类型、重复接收者、
  委托目标改成实例方法、篡改拆箱类型和空接收者等拒绝路径。

原始记录
  顶层字段记录 SDK、编译工具集、构建开关、OS、CPU、源码及制品摘要。
  revision 是起点 Git HEAD，实际源码可含未提交变更。source_sha256 按
  Windows 路径排序，将 diagnose.py 中指定的运行库源、引用头文件、测试源、
  驱动和托管样例逐一以 仓库相对路径 UTF-8、NUL、文件原始字节、NUL 连接。
  报告使用独立格式，不进入标量基准或微软参考报告，不做跨后端排名。

  processes 前七项为七个独立计时进程，最后一项为单独的不计时分配进程。
  每个进程串行执行。Random(37) 按轮打乱五项顺序。每轮每项一个批次。
  计时进程首轮预热，随后三轮测量。分配进程首轮预热，随后一轮测量。
  各进程的 id 是采集器为每次启动生成的 UUID。
  每行依次保存路径、实际进入目标次数、装箱次数、有符号结果和、累计
  GC 负载请求字节，以及最后一列的批次耗时 ns 或普通 C++ new 请求字节。
  预热行一并保存和校验。报告中每项每批共 262144 次。

  计时从循环准备开始，到循环结束。包括取参、分派、解释、逐次结果和
  计数校验、累加及装箱组每 1024 次一次的强制全量回收，每批共 256 次。
  最后一次清场回收和核对回收总数在计时之外。DLL 加载、类库激活、绑定、
  IR 生成、进程启动和控制台输出均在计时之外。计时器为 steady_clock。
  先按进程取三批 ns/调用的中位数，再取七个中位数的中位数 M。
  rMAD 为七个进程中位数与 M 的绝对差中位数除以 M，不删慢样本。

  负载字节来自成功的 GC 分配请求。allocation_probe.h 仅链接到分配进程，
  记录当前线程普通 operator new/new[] 实际请求字节，含装箱负载、根帧
  和容器开销，不含分配器元数据、直接 malloc、过对齐分配或其他线程。
  两列存在重叠，不得相加。均以批次累计请求字节除以 262144 得 B/op。
  该单机诊断包含验证开销及主动回收。后台负载、温度和供电未锁定，
  不用于推断纯分派成本、单次延迟、线上吞吐或跨版本性能提升。
