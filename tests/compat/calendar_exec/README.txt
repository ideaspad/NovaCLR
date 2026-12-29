TASK-042 · 公历与 ISO 周年静态方法

设计与范围
  C# 14 Release 编译 CalendarExec.dll，由 Microsoft .NET 10.0.14 单独
  执行生成期望值。用真实 MemberRef 核对程序集、声明类型和完整签名。
  公开 C11 宿主只加载同一份 DLL，输入和结果使用 i32。按批核对公历
  1 至 9999 年每年的闰年标志、十二个月的日数及 ISO 周年总周数。
  另逐行和成批核对合法端点、世纪闰年、越界年月、异常捕获与恢复。
  未捕获异常必须返回 6，定位到调用点并保留全部输出。首错行从 0 开始。
  范围不含 DateTime 实例表示、时间戳、时区、格式化、解析或其他日历。

程序集与入口
  所有目标外部调用均取自 System.Runtime，版本 10.0.0.0，Culture=neutral，
  PublicKeyToken=b03f5f7f11d50a3a，Flags=0。按实际编译的 MemberRef 断言。
  Leap       调用 System.DateTime.IsLeapYear             00010208    IL_0001
  Weeks      调用 System.Globalization.ISOWeek.GetWeeksInYear 00010808 IL_0001
  Days       调用 System.DateTime.DaysInMonth            0002080808  IL_0002
  CaughtDays 同 Days，捕获 ArgumentOutOfRangeException 后返回 -1。
  Leap 的目标签名返回 Boolean，包装方法用三元表达式返回 1 或 0。

  valid 是覆盖完整年份区间的 139986 个合法输入，按每批最多 1000 行
  共 140 批核对。其中闰年、周数各 9999 行，月份天数 119988 行。
  samples 额外统计每个方法 16 次独立标量调用。errors 只计其中未捕获
  的异常，闰年与周数各 5 次，天数 8 次。另有 CaughtDays 捕获 8 次。
  微软端核对异常参数名，年月都越界时先拒绝月份。C11 只核对异常类型、
  方法、原 IL 和输出保护，不要求公开诊断包含托管参数名或完整错误文本。
  每个方法再重放 16 行混合批次和 2 行恢复批次。三组未捕获异常的混合
  批次均在零基第 2 行失败。所有批次合计 148 次，不重计标量异常。

复验使用 Python 3.11+、.NET 10 SDK 和 Windows x64 开发环境，从仓库根执行
  python -B tests/compat/calendar_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_calendar_exec --parallel 2
  ctest --test-dir <build> -R "^compat_calendar_exec$" --output-on-failure -V
  python -B tests/compat/calendar_exec/verify.py --native <exe>
微软参照、C11 编译和运行库实测分别记录。撤回涉及本目录和上级注册。

2026-12-18 语料作者自检与隔离目录复跑
  基线 3b234c8 及工作区新增实现，Windows x64、SDK 10.0.403、
  Microsoft .NET 10.0.14、C# 14 Release。最初 SDK 将 Git 修订号写入
  AssemblyInformationalVersion，仓库内 DLL 摘要为
  62db4c9d7ada231bb29ea7dab2e1f97b92d3d84f73613585ab78bf598edb4577。
  目标项目关闭 IncludeSourceRevisionInInformationalVersion 后，仓库内
  与无 .git 目录的独立副本生成同一份 CalendarExec.dll，SHA-256 为
  e5d95c771fcb2705bfd0b052691e9086e41a21cf5e5279a2e5d794abf720387f。
  在 F:/nclr-build/calendar-1797561387281 以 Ninja Release 并行度 2
  构建 novaclr，MSVC x64 19.44.35229 /std:c11 /W4 /WX /O2 /MD 独立
  链接 consumer.c。该次 novaclr.lib 的 SHA-256 为
  5647951dda28b7b217f2c8a1742f8c37ffc40c84c34f8835f62071e0c13a7867。
  两份输入均实测 NovaCLR C11 methods=4 valid=139986 samples=64 errors=18 OK。
  同一隔离目录通过 CMake 构建 compat_calendar_exec 目标后，CTest 通过
  1/1，DLL 摘要和结果一致。此轮重新构建的 novaclr.lib 的 SHA-256 为
  53845103f964547e4d5b5925ee0c70b888628d39abc71be92da2861669a42ad4。
