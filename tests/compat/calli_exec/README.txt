TASK-029 / TASK-051 托管静态间接调用

设计
  只生成同一模块的静态方法。ldftn 直接把本地 MethodDef 放上栈，紧接 calli，
  操作数为 StandAloneSig。无函数指针局部、原生地址、P/Invoke 和外部调用目标。
  .NET 10 实测正常返回或异常，纯 C11 程序用公开 i32(i32) 入口执行同一份 DLL。
  生成器回读每处 ldftn 和 calli 的实际指令、方法 token 和独立签名 token。

  同一方法里的两个调用点使用同一签名、不同目标。非交换运算检查参数顺序，
  保留栈上中间结果，另测嵌套间接调用、无参方法、void 返回、异常跨帧传播和捕获。
  void 方法会在输入为零时抛出除零异常，用于排除跳过调用的错误实现。

  错误签名另存 DLL，只交给 NovaCLR 验证。负例都使用本地托管方法 token，
  在无效指令前放置必定除零的运算。若提前执行将得到状态 6，测试必须失败。
  非托管调用约定须返回 5，参数数量和返回类型不符须返回 3。三者均须保留输出哨兵。

复验
  从仓库根使用 x64 MSVC Developer PowerShell、Python 3.11+、CMake、Ninja 和 .NET SDK 10。
  python -B tests/compat/calli_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target novaclr_calli_test --parallel 2
  ctest --test-dir <build> -R "^typed_calli_exec$" --output-on-failure -V

  --reference-only 在临时目录生成 DLL，CoreCLR 只加载 Indirect.dll。rows.txt 保存
  入口、一个十进制 i32 参数、实测返回值或占位 0、ok 或实际抛出除零异常的方法名。
  --native <exe> 再让纯 C11 消费者读取 Indirect.dll、Rejected.dll 和 rows.txt。
  退出 0 表示所选步骤通过。失败退出 1，保留临时目录及首个不符的输入和诊断。

判定
  LeftSite、RightSite 和 Both 共享 i32(i32,i32) 签名。Both 同时调用 Left 与 Right。
  Nested 间接调用 LeftSite，Divide 与 Catch 使用同一 i32(i32) 签名调用 Quotient。
  Guarded 跨 void(i32) 调用保留栈下的参数，NoArgs 依次调用 void() 和 i32()。
  共 8 个入口、10 个 calli 点，每个入口覆盖 i32 两端及 -37、-1、0、1、5。
  零输入使 Divide 和 Guarded 分别从 Quotient、Guard 的 IL_0003 传播除零异常，
  NovaCLR 应返回状态 6，保留哨兵并标明出错方法和位置。Catch 捕获后正常返回 -937。
  WrongArity 与 WrongReturn 均应定位到 calli 的 IL_000B，Cdecl 只检查状态与入口。

  测试不覆盖函数指针局部、实例方法、泛型方法、其他参数类型、非托管调用和跨模块解析。

作者自检
  2026-12-18，Windows x64、SDK 10.0.403、CoreCLR 10.0.14、MSVC 19.44 Release。
  首次配置兼容测试时并行开发的 wide_struct 尚缺 consumer.c。另建隔离目录，先通过
  BUILD_TESTING=OFF 构建静态库，用 /TC /std:c11 /MD /O2 /W4 /WX 独立链接本目录的
  consumer.c。NovaCLR 的 54 个返回值、2 次跨帧异常均与微软参照相符，3 个负例均拒绝。
  缺失的测试源补齐后在同目录开启 BUILD_TESTING 和 NOVACLR_COMPAT_TESTS，按上面的
  目标重新构建并运行 typed_calli_exec，1/1 通过。两次生成的 DLL 摘要一致。
  Indirect.dll SHA-256 为 57d86a7bfeb1bf0418bcb81811c1941ba8a6d0e2ad5cda90afa57c52d8e140f2。
  Rejected.dll SHA-256 为 2660b566418f0aec51625dd160838457150f1cea64374a8a073b826255862143。
