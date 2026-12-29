TASK-029 · 同一模块的普通类虚调用

设计
  仅在可达 callvirt 指向本地 MethodDef 时枚举。普通非虚方法返回空表，接收者的空引用检查
  由调用方处理。虚槽按声明类、方法名、完整原始签名识别。先验证声明类的基链，再自上而下
  传播当前实现。相同签名的 newslot 建立另一条槽链，后代覆盖新槽不能改动原槽。类或方法
  的封闭性、方法可见性及候选唯一性须在计划发布前检查。按实际接收者的 TypeDef token 查表。

验证
  C# 14 独立程序集包含重载、多级继承、继承未覆盖、封闭覆盖、同名新虚槽及其后续覆盖。
  .NET 10 参照通过反射 GetBaseDefinition 确认每个虚槽及实现，再直接执行同一 DLL 的
  静态 i32(i32) 入口。独立 C++17 测试按完整 token 核对内部映射并从公开 ABI 比对结果。
  损坏的元数据只交给 NovaCLR。失败保留原始输入与首差异。另验显式 MethodImpl 与同名
  公开虚槽的不同目标、没有具体接收者的抽象槽和默认接口槽。接口调用差分另见 ../interfaces。

复验
  从仓库根运行，使用 Python 3.11+、.NET SDK 10、CMake、Ninja、x64 MSVC Developer PowerShell。
  python -B tests/compat/typed_dispatch/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_typed_dispatch
  ctest --test-dir <build> -R "^compat_typed_dispatch$" --output-on-failure -V

  --reference-only 只生成 DLL 与 rows.txt 并运行微软参照，成功自动清理临时目录。
  --native <exe> 另验原生映射与 ABI 调用。失败退出 1 并保留临时副本。M 行给出
  MethodDef、数量及期望的具体类型和目标方法 token 对，非虚方法的数量为零。
  R 行给出待拒绝的泛型抽象类、泛型类、泛型方法、非公开方法和泛型接口，
  要求返回 5。X 行给出基类和派生类方法。分别给基方法设置 final、
  将覆盖方法从 public 改成 family，对两个槽入口均应返回 3。I 行为公开静态方法名、
  参数和 .NET 10 实测返回值，覆盖 12 个入口与 7 种输入，含 i32 两端。

  2026-12-18 首次参照使用 SDK 10.0.403、.NET 10.0.14。Dispatch.dll SHA-256
  814eb911ebdd69e873cd828c954a8a26e6f768cc6e871552694ea6cafc6d3e79。
  作者另用 MSVC x64 /O2 /W4 /WX 在临时目录复用了 dispatch_test.cpp 中的 check_map、
  reject 和 reject_mutations，仅测内部映射与拒绝逻辑。手工链接最初缺少宿主和异常处理依赖，
  改为只运行映射检查并补齐异常与 GC 依赖后得到 maps=10 rejections=6 mutations=2。
  84 项实际调用已生成微软参照。完整 ABI 执行结论以匹配修订的 CTest 联测为准。

  2026-12-18 接口派发接入后，新增 3 张映射表并更新相应的 3 个拒绝输入。新 Dispatch.dll
  SHA-256 为 fe7fd90a1505759d142741f67f253e7ef6ba7b1021d558517f34dfe60627e720。
  同版本 SDK 与 .NET 10 参照，作者使用 MSVC 19.44 x64 Release /W4 /WX 在独立目录
  运行 compat_typed_dispatch，13 张映射表、84 次 ABI 调用、6 个未支持形状及 2 个
  损坏输入均通过。构建期间问题与接口差分复验命令见 ../interfaces/README.txt。

  2026-12-18 默认接口方法接入后，Dispatch.dll 与上次摘要相同。无具体接收者的
  默认槽改验空表。同工具链重新运行 compat_typed_dispatch，14 张映射表、84 次
  ABI 调用、其余 5 种未支持形状和 2 个损坏输入全部通过。
