TASK-028 / 029 · 盒装结构体、接口调用与默认接口方法

设计与范围
  以独立 C# 14 DLL 和 Microsoft .NET 10.0.14 比较真实 box、callvirt、
  isinst、castclass 与 unbox.any。结构体只含 int 字段，所有接口和实现
  都在本模块。赋给接口时应创建副本，默认方法再调用抽象接口成员时应
  继续修改同一盒子。通过原值、第二接口引用和拆箱后的局部副本分别观察。
  不使用受约束泛型调用。本目录不覆盖 constrained. 以及接口默认方法冲突。

  直接复用 ../struct_exec/consumer.c 的 StructCases 公开 C11 协议。
  参考进程产生两份独立输入。宿主程序分别启动两次，加载同一份 DLL，
  对每个 i32(i32) 入口运行 12 次标量及一批调用。失败时检查最先抛错
  的 Unpack 辅助方法及原 IL 位置、异常类型、状态 6 和输出保护。

观测方法
  dispatch 组的 Direct 通过接口直接修改结构体。Shared 将原值装箱一次，
  让两个接口变量引用同一盒子。ICounter.Step(7) 通过 callvirt 在 this 上
  调用 Add(7)、Add(3) 和 Read()，再由第二个别名调用 Add(5)。返回值
  同时编码 Step 结果、两个别名的最终读数和原始结构体的字段，按 i32
  回绕应为 22*x+160。Original 单独读取原值。Copy 用 unbox.any 拆出
  副本，修改副本后复读盒子。Independent 对相同值装箱两次，只改第一份。
  ClassDefault 的引用类型用减法实现 Add，以区分接口分派目标。
  RoundTrip 把盒子作为 object 传给辅助方法，转为接口后执行 Step，
  再经 unbox 和 ldfld 取值，检查引用转换并未复制盒子。

  casts 组以 isinst 分别测试 ICounter、Reference 和 Counter。装箱
  Counter 的掩码为 5，Reference 为 3，未实现接口的同布局 Other 及
  null 均为 0。castclass 的成功、错误类型及 null 输入分别核对，
  对值类型使用 unbox。三种错误路径分别在 InterfaceCast、ClassCast、
  ValueCast 的 Unpack 方法 IL_0001。微软端核对操作码和目标令牌，
  宿主沿用共享检查中的方法名、IL 和异常类型。每个失败批次在零基第
  2 行首次出错，不能发布前两行结果。

从仓库根运行，需 Python 3.11+、.NET 10 SDK 和 Windows x64 开发环境
  python -B tests/compat/boxed_dispatch/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_boxed_dispatch --parallel 2
  ctest --test-dir <build> -R "^compat_boxed_dispatch$" --output-on-failure -V
  python -B tests/compat/boxed_dispatch/verify.py --native <exe>
  仅排查一组时，在 --native 命令后附加 --group dispatch 或 --group casts。
  分别记录微软参照与运行库实测。撤回涉及本目录及上级注册。

2026-12-18 语料作者自检
  基线 3b234c8 及工作区新增代码。Microsoft .NET 10.0.14、SDK 10.0.403、
  C# 14 Release 生成 BoxedDispatch.dll，SHA-256 为
  b7c025ec5ce79fe2611205eaca2cbde33f1c9ca599a2d1828787a6367e8e1fd2。
  dispatch 组 7 个入口、84 行正常返回。casts 组 6 个入口、72 行，
  其中 65 行正常，5 次 InvalidCastException，2 次 NullReferenceException。
  在 F:/nclr-build/calendar-1797561387281 隔离目录用 Windows x64 MSVC
  19.44.35229、Ninja Release、并行度 2 构建 compat_boxed_dispatch。
  该次 novaclr.lib SHA-256 为
  4a5c7605e7395fc3c39f843a653d01724538ba18f2eea9ff9c2521c224c0904a。
  CTest 通过 1/1，公开 C11 宿主两组共 156 个标量输入和 13 个批次
  全部符合微软参照及 ABI 失败保护约定。
