TASK-015 · i32 标量 ABI 与 .NET 10 差分

目标与边界
  以 C# 14 Release 编译 Integer.dll。独立微软进程执行目标方法，导出
  i32 位模式、返回值或 OverflowException，并从同一方法体取原始 IL 偏移。
  纯 C11 消费者只包含 novaclr.h，加载相同文件，释放输入并按签名调用。
  所有公开参数与返回均为 i32。无符号运算只在托管方法内部解释位模式。
  不覆盖 i64、浮点、平台宽度、托管 catch、AOT 或性能。

输入与判定
  稠密 switch 含重复目标和表外默认分支。分别核对 signed / unsigned
  的 checked 加减乘，截断及 checked 的 8 / 16 位有符号和无符号转换，
  以及 i32 与 u32 的受检互转。边界集合覆盖各宽度上下界与相邻值。
  加法后转 short 的复合入口检验首先失败的是加法还是转换。
  C# 编译器会消去同类型转换。另造一份仅替换两处转换操作码的内存副本，
  用微软 CLR 重新加载、执行并核对 conv.ovf.i4 和 conv.ovf.u4.un。
  记录两个 DLL 的不同摘要。保留 Roslyn 原文件及独立参照，不修改源树输入。

  未来编译器若改变预期 IL 形状，先停止并重新核对，不得静默减少覆盖。
  成功时比较完整返回值。溢出须返回 6、保留哨兵，并报告 OverflowException、
  方法名和首错 IL 位置。首个不符打印方法、输入、期望与实际，退出非零。

从仓库根复验
  需要 Python 3.11+ 和 .NET 10 SDK，原生部分另需 CMake、Ninja 和 x64 开发环境。
  python -B tests/compat/integer/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_integer
  ctest --test-dir <build> -R "^compat_integer" --output-on-failure -V
  若已有独立链接的程序，可直接执行
  python -B tests/compat/integer/verify.py --native <exe>

交接
  只有微软参照不能据此判断 NovaCLR 支持。保留 SDK、运行时、构建修订、
  DLL 摘要与命令输出。失败时按首个差异重跑，检查调用资格、IL 解码与执行。
  撤回仅涉及本目录及上级 CMake 的注册，不替换其他语料或外部 SDK。

2026-12-18 作者自检
  Windows x64、MSVC 19.44.35229、Ninja Release、SDK 10.0.403、.NET 10.0.14。
  Git 基线 3b234c8 加当前未提交源码。只检出该提交无法复验。
  同一个 C11 程序先链接 TASK-010 时构建的旧静态库。Dispatch(int.MinValue)
  预期 1234，实际返回 5，IL_0001 不支持 switch，结果哨兵保持 int.MinValue。
  开启上述兼容测试选项后，独立目录构建 compat_integer 并通过 CTest 1/1。
  原始 DLL 的 22 个方法比较 12382 行，其中 4342 个溢出均保留哨兵且定位正确。
  改两字节的副本只复验两个恒等转换方法，82 行均通过。SHA-256 如下。
  Integer.dll  840d89e3a1f25dd60b5dad00e05f210e8500ad97389d133d2ab7f80d9c589681
  Identity.dll 9f5c2a1b8512092d80b385052b4b82dabf9574b69f7b1db2c3d1047d170c5397
  对照返回值和溢出类型取自微软执行。单受检操作的错误位置由指令形状确认。
  AddShort 按 i64 数学和判断是否已在加法溢出，未依赖 JIT 栈的行号信息。
