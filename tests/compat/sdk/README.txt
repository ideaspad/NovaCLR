TASK-015 / TASK-016 · Windows x64 安装与开发包联合验证

设计与范围
  使用独立的 C# 14 / net10.0 库实现库存调整。0 入库，1 出库，2 按每箱
  12 件盘点，3 按件盘点，4 清空，5 补满。其余操作保持原值。先对运算
  做 checked 检查，再用 Math.Clamp 限制在 0 到容量之间。

  微软 .NET 只运行独立参照程序，检查编译器生成的 switch、checked 指令
  和 Math.Clamp 调用位置，生成待比较的输入、结果、异常类型和原始 IL 位置。
  外部 C11 宿主仅使用安装头和静态库编译。宿主在同一上下文内依次显式加载
  System.Runtime.dll、System.Private.CoreLib.dll 和与参考相同的 Stock.dll，
  释放输入后经 ABI v1 执行标量、批量和错误恢复。由 NovaCLR 自行解析
  Math.Clamp 的转发和实现。两端均不得改写另一端的预期值。

  无效容量必须触发 ArgumentException，算术先溢出时必须先得到
  OverflowException。批量调用应报告首个失败行的从零开始的行号，所有输出
  均应保留哨兵。修复输入后同一上下文仍可继续执行。结论仅限本例程在
  Windows x64 上的公开解释路径，不涉及 AOT、完整 BCL 或性能。

复验命令（在仓库根目录的 x64 Developer PowerShell 中执行）
  需要 Git、MSVC、CMake、Ninja、Python 3.11+ 和 .NET SDK 10。PATH 中的
  dotnet.exe 所在目录须含 shared/Microsoft.NETCore.App/10.0.14 两份
  Windows x64 依赖。run.py 沿用 tests/compat/bcl_audit/scalar_cases.py
  的 framework 检查，按 docs/evidence/bcl-054/loads.csv 核对这两份 DLL
  原件和隔离副本的 SHA-256。缺失或摘要不符即停止。参考端以
  --fx-version 10.0.14 运行。
  只使用可信、自建、无人并发写入的安装目录和格式 3 开发包。

  $work = Join-Path $env:TEMP ("NovaCLR-stock-" + [guid]::NewGuid())
  New-Item -ItemType Directory -Path $work
  cmake -S . -B "$work/native" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=OFF -DNOVACLR_COMPAT_TESTS=OFF
  cmake --build "$work/native" --target novaclr --parallel 3
  cmake --install "$work/native" --prefix "$work/install"
  python -B tests/compat/sdk/run.py --install "$work/install" --output "$work/check-install"
  python -B tests/compat/sdk/run.py --output "$work/check-package"

  每步检查退出码，非零时停止。第二条 Python 命令自动调用仓库中的
  tools/sdk/local_sdk.py build，并用构建进程打印的摘要复验整包。若已有
  可信开发包和单独保存的摘要，改用下列命令，无需重新构建静态库。

  python -B tests/compat/sdk/run.py --package $package --sha256 $pin

  --install 和 --package 可以同用。后者先验证原有标量、批量样例，再执行
  外部库存例程。两个模式都只将头、静态库和 consumer.c 复制到独立目录，
  用 cl /TC /std:c11 /MD /W4 /WX 编译。执行目录只有 consumer.exe、
  Stock.dll、System.Runtime.dll、System.Private.CoreLib.dll 和 reference.txt，
  PATH 仅含 Windows 系统目录。该过程不跟踪宿主的文件访问。标准开发包
  不包含这些托管 DLL 或参考程序，依赖由测试宿主另行提供。

判定与证据
  --output 必须指向仓库外的新目录。省略时，成功清理、失败保留现场。
  reference.txt 首行是方法 Token 和 switch 的十进制 IL 偏移。其余每行依次
  是四个实参、结果、异常类别和失败指令偏移。类别 0 表示成功，1 表示
  OverflowException，2 表示 ArgumentException。异常时结果列不参与比较。
  installed/output.txt 或 packaged/output.txt 记录原生宿主的诊断和结果。
  标量失败和批量失败都要返回 6，异常类型、调用者方法名、Token、IL 位置匹配。
  非法容量核对 Inventory.Adjust 中调用 Math.Clamp 的位置。缺少任意一份
  依赖时，直接在独立的 run 副本中运行 consumer.exe 应退出 1 并报告文件名。
  5 次批量失败均在第 2 行（row=1），末行也会失败，验证首错优先。
  最后 11 个成功结果逐项比对。末行须为
  NovaCLR Stock OK scalar=16 batch=11 rejected_batches=5

  每次保存控制台的工具版本和制品摘要。程序失败退出非零。若生成的 IL
  形状不符，先核对 C# 版本、优化开关和实际操作码。不从 NovaCLR 反推预期。

2026-12-18 作者隔离复验
  基线 3b234c8 加未提交实现，Windows x64，MSVC 19.44.35229，
  .NET SDK 10.0.403。旧开发包 local.2（清单摘要如下）首先
  报错 invoke: 0x06000001 IL_0001: unsupported IL opcode [Stock.dll!Inventory.Adjust]。
  按以上命令指定当前源码 CMake Release 安装后，验证退出 0。checked 加减乘
  分别报告 IL_0022、IL_0028、IL_002F，非法容量报告 IL_0044。加法与容量
  同时异常的输入先报告 IL_0022。5 个失败批次均报告 row=1，结果未变，
  原上下文的后续 11 行成功。以下 SHA-256 仅标识当次制品。
  旧包清单       e06a68a312e383af0cda3299c4ea444efad8a0ac2c7bed5df3a800f9de603f3a
  Stock.dll      91155a56da2a4457405be436a043addd805488fbeefcd7846cd93bae7da4568f
  安装静态库     662521c6e9922dd09f0dc70d4614f8d3947e2a6cb91b6f2edea7441e62c3e7b8
  开发包清单     2aabc513bc497630e08f9aa418b8404e1e02046fce5a739f27f51e7974609b62
  开发包输入     dad144382d075525e0f201539c58b20dc9cf629a6c605a29d63f60e89ef56274

  该次安装和开发包使用的 Stock.dll、reference.txt、原生输出均逐字节一致。
  负例只修改独立复制的 installed/run 目录。分别把 reference.txt 中首个结果
  13 改为 12、把加法溢出位置 34 改为 35，在各副本中运行 consumer.exe，
  两次都按预期退出 1，分别停在返回值不符和 IL 定位不符。

  同日调用缓存和程序集引用实现更新后，重新执行 cmake --build 和
  cmake --install，使用新的安装前缀及两个新的 --output 目录重复验证。
  两条路径再次退出 0，Stock.dll、返回值和异常位置与首轮一致。
  安装静态库     8b31a0cfbbe9dc45b1364712193c862e5d76da5214bf732ac3fd7564b2f5560a
  开发包清单     1ebc0ffb49c1149766b300888b03bc4ff4cba94eab3f03b3de26ab8aa270925f
  开发包输入     edbd411f064d51e9d45a9a63ab97a998049f0ad50ed4c36bbf815b69348737f5

打包依赖
  本验证从安装或开发包中仅消费 novaclr.h 和 novaclr.lib。tools/sdk/local_sdk.py 已复制
  src 内的 .cpp、.h、.hpp 和 .inc，tools/sdk/full_sdk.py 复用该快照。
  当前 NOVACLR_COMPAT_TESTS 默认关闭，本例程未给基础包新增运行时依赖。
  若将来要在完整包的隔离源码目录里打开全部兼容性测试，还需要明确复制
  测试所需 Python 脚本并核对其他夹具输入。
