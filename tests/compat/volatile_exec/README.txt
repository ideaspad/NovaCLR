静态 volatile int 单线程差分

fixture 编译为 C# 14、net10.0 标准 DLL。reference 先用 PEReader 核对
字段签名、IsVolatile 的真实来源和每条 ldsfld/stsfld 前紧邻的 volatile.
前缀，再用两个独立加载上下文按顺序调用。consumer.c 在同一 NovaCLR
上下文中加载两份 DLL，按相同顺序重放单次和批量调用。

检查同方法多次写后读、前一方法写入值的后续可见性、批次顺序、未处理
除零异常后已发生的字段写入、结果缓冲区保护，以及两份映像的隔离。
所有调用均为同一线程顺序执行。不检验线程间可见性、内存屏障、原子性
或竞争行为，也不据此推断这些能力。

复跑（仓库根，VS x64 开发环境，CMake、Ninja、Python、.NET 10 SDK）

  $build = Join-Path $env:TEMP "nova-volatile-$([guid]::NewGuid())"
  cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
  cmake --build $build --target compat_volatile_exec -j 2
  ctest --test-dir $build -R '^compat_volatile_exec$' --output-on-failure

仅生成独立参照和拒绝输入

  $out = Join-Path $env:TEMP "nova-volatile-input-$([guid]::NewGuid())"
  python -B tests/compat/volatile_exec/verify.py --reference-only --output $out

SDK 10.0.403 和 Microsoft .NET 10.0.14 实测，Release AnyCPU

  字段 Cell 的签名为 06 1F 39 08。39 是此 DLL 内的 TypeDefOrRef 编码，
  解析为 System.Runtime 10.0.0.0（公钥标记 B03F5F7F11D50A3A）内的
  System.Runtime.CompilerServices.IsVolatile，修饰静态 Int32。
  读写序列为 Read R、WriteAndRead WR、Cycle RWRWR 和 Fault RWR，
  每次访问都有 FE 13 前缀。除零位置在 Fault 的 IL_0018。

rows.txt 记录 20 次调用。每次首行依次为映像索引、入口、行数、失败行
（-1 表示成功）、异常 IL 位置。随后每行依次为输入和 .NET 返回值；
失败行及其后的返回值为占位。4 个三行批次加 16 次单独调用共 28 个输入，
除零发生两次，一次批次内失败使最后一行跳过，实际执行 27 行。
NovaCLR 失败必须返回状态 6，诊断包含异常类型和位置。失败批次所有
输出保留哨兵，后续读取可见失败前的字段写入。最终两份映像分别为 10 和 -20。

另由元数据偏移生成五份单字节变体，分别修改修饰类型名、命名空间、
程序集公钥标记、字段的静态标记或 I4 类型。仅在 NovaCLR 测试拒绝，
加载与解析入口后，调用 Read 应返回状态 5 且输出不变。脚本保留失败
目录并打印 DLL 和参照行文件的 SHA-256。

作者自检，2026-12-18，3b234c8 加工作区变更，Windows x64、MSVC 19.44、
Ninja Release。首次配置时根目标尚未注册，注册后重新配置并单独构建，
直接 ABI 重放及 CTest 1/1 均通过。两次 verify.py 生成的摘要相同。

  VolatileCases.dll   22b760bbd2fa760cd5c134f3c544d74247a7f13f997a0479bf4bbaa7caff630b
  rows.txt            0af4a1819b9b1fac1cdcb336c6f47f414c940860007afcd9bc967e5b4f234a74

另用 dotnet build 和外部 --artifacts-path 独立编译 fixture，所得 DLL 文件
摘要不同，字段签名和四个方法的 IL 一致。以该 DLL 再生成参照时 rows.txt
摘要相同，C11 入口重放和五项拒绝测试均通过。
