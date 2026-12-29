TASK-050 历史语言版本回归

设计边界
  固定 .NET 10 SDK、目标框架 net10.0 与 Microsoft .NET 10 参照进程，
  只改变 LangVersion 和 Debug/Release。每版保留所有前版的源文件，
  同一组方法必须在每个适用语言版本、两种优化设置都返回独立预期值。
  另以低一版的语言开关单独编译各新增文件，验证编译器确实拒绝新语法。
  C# 7.3 的拒绝对照为 7.2。这里不重建旧 SDK 或旧版 .NET 的行为。

  复用 ../csharp14/driver 与 ../language_host。Language14 是既有 C11
  宿主解析的全局类型名，所有历史程序集均名为 History.dll。
  入口是 public static int()，成对输入调用同一段实现，观察返回值、
  写回或异常处理。真实执行要求每项 invoke 0 且值相符、诊断为空。
  另查不存在的入口，要求仅在 resolve 拒绝且无返回值。任何缺项、
  重复、意外拒绝或错值均失败。没有已知拒绝清单或宽松模式。

固定输入与断言
  Common.cs 在每版执行数组读及负索引异常捕获、两次不同输入的方法组转换。
  读取 ConvertGroup 的 IL 元数据操作数，检查 ldftn 目标为 Adjust。7.3 至 10
  直接创建委托，11 至 14 生成 ldsfld 与 stsfld，要求二者指向同一字段。
  这是本 SDK 上该方法的实际降级形状。更换 SDK 若生成方式改变，需要复核。

  版本   新增用例                                      每配置入口数    低版拒绝
  7.3    ref 重新绑定数组元素，检查两个槽的写回          6             CS8320
  8.0    switch 表达式的命中和缺省分支                   8             CS8370
  9.0    关系模式与 and，覆盖上下界和负数               11             CS8400
  10.0   显式返回类型的 lambda 与用户定义委托           13             CS8773
  11.0   >>> 对负整数的无符号右移                       15             CS8936
  12.0   集合表达式创建数组并写回                       17             CS9058
  13.0   分部属性的多次累加写入和读取                   19             CS8703
  14.0   int 扩展属性                                   21             CS1513

复验
  在仓库根使用 Python 3.11+、.NET 10 SDK 与对应的引用包和运行时。
  C11 宿主的构建见 ../language_host/README.txt。输出需为新路径。

    python -B tests/compat/language_history/reference.py <new-reference>
    python -B tests/compat/language_history/test_history.py
    python -B tests/compat/language_history/verify.py <language_host.exe> <new-out>
    ctest --test-dir <build> -R "^csharp_(language_history|history_checks)$" --output-on-failure

  第一条只构建和执行独立参照。第二条检查源集覆盖、缓存字段、DLL 身份、
  重复或缺失行、错值、状态和输出污染。第三条完整重建并执行两个主体。
  CTest 通过 --new-run 在构建目录下建立独立子目录，多次执行保留原始记录。
  各脚本成功退出 0，任一断言、工具或进程失败均退出非零。

  reference.py 使用 SDK 的 Roslyn csc.dll 和 Microsoft.NETCore.App.Ref
  中的 net10.0 引用程序集。Release 为 -optimize+，Debug 为 -optimize-
  和便携 PDB。语言参数只影响受测源码，参照程序始终按 C# 14 构建。
  每个目标 DLL 使用独立 .NET 进程，逐项执行两次并比对手算值，核对摘要、
  MVID、方法签名、MethodDef 和方法组 IL。全部参照成功后，C11 再逐个加载
  相同 DLL，仅接收路径与入口名。每份 DLL 的入口共享一次原生上下文。

  build.json 记录源文件哈希、工具版本与各降级诊断。在 <语言>/<配置> 下查看
  compile.json、compile.log、History.dll、reference.json 与 host.tsv。
  低版诊断原文保留在 <语言>/downgrade.log。汇总见 summary.json、matrix.tsv。
  脚本在参照编译前把静态链接的 C11 宿主复制到独立目录，核对复制前后
  摘要，每份 DLL 跑完后再核对。git_head 只代表复验时仓库的 HEAD。
  这些用例限定于所列语法、类型及降级组合，未覆盖异步、动态绑定、
  表达式树或各历史语言版本的所有特性，不能据此关闭整项 TASK-050。

2026-12-18 Windows x64 作者隔离复验
  仓库 HEAD 3b234c8 加工作区改动，SDK 10.0.403、引用包与 .NET 运行时
  10.0.14。静态链接 C11 宿主的 SHA-256 为
  5fc0ad87ed2f90b9447f42a0eb3970cfe4367616677d5ae77caf766a8e6dcb38。
  首次直接使用共享构建目录的旧宿主时遇到并发重新链接，9.0 Release
  在输出首行前退出 3221225477。该次中断不计通过，原始记录在
  F:/nclr-build/history-10-verified。独立复制重新链接的宿主后，对相同
  9.0 Release DLL 的 11 次调用与缺名查询全部通过。随后独立重建全量输入。

  完整运行输出在 F:/nclr-build/history-10-isolated/runs/history-4c5103yv。
  本目录归档该次 summary.json 与 matrix.tsv，成功行空诊断显示为 -。
  16 份 DLL 的 220 次 NovaCLR 调用全部与手算及微软参照相符，其中每份
  都观察到索引异常捕获返回 -43，以及方法组先后返回 13 与 -19。
  16 次缺名查询都在 resolve 返回 4。8 个低版本编译负例均符合预期。
  verify.py 退出 0，test_history.py 五组检查及 csharp_history_checks 通过。

TASK-050 · 早期语言开关

此组独立于前述 7.3 至 14 的 16 份程序集。使用 .NET 10 SDK 的 csc.dll、
10.0.14 引用包和同版 Microsoft.NETCore.App。构建 NOVACLR_COMPAT_TESTS
后，在仓库根以新的输出目录运行以下命令。

    $p = "$b/tests/compat/priority"
    $out = Join-Path $env:TEMP ("nclr-early-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/language_history/early/verify_early.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output "$out"
    ctest --test-dir $b -R "^csharp_early_history$" --output-on-failure

Earlier.cs 使用累积条件编译。每个版本都保留旧入口，分别按优化开启和关闭
构建。Oracle.cs 由 .NET 10 读取每份映像并调用，Python 用独立的 32 位计算
核对 0、1、-1、Int32.MinValue、Int32.MaxValue，再交给两个原生宿主。逐一
核对顺序、例数、返回值、异常及哨兵。保存每份 DLL、early.tsv 和 summary.json，
并核对复跑期间的 DLL 与宿主摘要。失败后检查相应的版本、配置或 downgrade
目录。没有测试早期 SDK、早期 BCL 或全部语法。

    开关     新增行为                            上一开关预期拒绝
    1        数组访问和越界异常                   无
    2        委托方法组调用                       CS8022
    3        隐式数组和局部类型推断               CS8023
    4        命名参数调序                         CS8024
    5        CallerMemberName                    CS8025
    6        nameof 和表达式体                    CS8026
    7        out 变量声明和写回                   CS8059
    7.1      default 字面量                       CS8107
    7.2      非尾随命名参数                       CS1738

原始方法组和 CallerMemberName 在本 SDK 的 1 和 4 开关下也能编译。因此
第 2 和第 5 组分别以可空值类型和 async 方法作为单独编译对照。要求目标
版本编译成功，前一版本拒绝并且无 DLL。该对照不交给 NovaCLR 执行。其他组
对已有累积源使用前一开关。任何预期拒绝都不计入成功执行数。
