TASK-024 / TASK-027 · C# 14 模块初始化与公开宿主调用

设计

同一份源码以成功和失败两种配置产生同名 ModuleCases.dll。每种映像分别
加载两次。首次调用无字段的标量入口 Plain，检查模块初始化先于普通方法生效。
初始化器调用普通静态方法更新状态，并触发嵌套的类型初始化器回调 Plain 和 Add。
两份加载交错执行不同变更，含批次与归零，以检查初始化次数、顺序和静态隔离。

失败变体仅第一次尝试除零，若未缓存失败，重试将成功。对同入口、不同入口、
单次及批次核对首次失败。由独立微软进程实跑并记录状态、值、实际异常方法
与除法 IL 位置。C11 只用公开 novaclr.h，不直接访问内部初始化状态。

判据

1. 反射确认编译器生成的 <Module>..cctor 依次调用 Init 和 Complete。Plain
   仅执行三倍加一。载入、解析后，缺参调用应先拒绝，微软抛出参数数量异常，
   公开 ABI 返回 2 并保持输出。void() 的模块构造器和 Init 均超出公开 i32
   签名范围，按 ABI 要求解析时返回 5 并保持句柄输出。
2. Init 调用 Entry.Add，并触发 Nested 的显式静态构造器反调 Entry.Plain 和
   Entry.Add。Complete 最后运行。History 返回运行次数乘以 10000 再加执行
   顺序，预期 11234。初值由 22 加 7、减 4、加 5 得到 30。两份映像分别经
   单次和批量 Plain 首次进入，后续交错修改并清零，History 必须保持不变。
3. 失败版在 Init 中调用 Bootstrap.Divide，以尝试次数减一作为除数。
   微软运行时抛出 TypeInitializationException，类型为 <Module>，内层为
   DivideByZeroException。检查异常首帧与原始方法最后的 div 和 ret，记录
   MethodDef 和 div 位置。跨入口重试仍在同一位置失败。公开调用应返回 6，
   批量的错误行必须为 0，所有输出仍为哨兵。
4. 四个独立载入的映像拥有相同程序集标识。原生侧在新上下文交换载入顺序
   再重放同一轨迹。两次共 38 次合法调用、提交 62 行，12 次预期失败。
   其中四个失败批次各有两行后缀，不计为已执行。预检调用不计入合计。

复验

从仓库根的 x64 Developer PowerShell 执行。需要 Python 3.11+、.NET 10 SDK
和 Microsoft.NETCore.App 10.0.14，原生联测另需 CMake、Ninja、MSVC。

  python -B tests/compat/module_init/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_module_init
  ctest --test-dir <build> -R "^compat_module_init$" --output-on-failure -V
  python -B tests/compat/module_init/verify.py --native <exe> --output <新目录>

--output 保留两个 DLL 和 modules.txt。每行依次为映像号、方法、行数、
输入和预期状态，后附正常返回值或失败的 Token 和 IL 偏移。0、1 对应成功版，
2、3 对应失败版。在输出目录可重放。

  <exe> healthy/bin/ModuleCases/release/ModuleCases.dll broken/bin/ModuleCases/release/ModuleCases.dll modules.txt

不覆盖多线程同步、跨程序集依赖或活动栈帧卸载。撤回测试需同时撤回上级
CMake 注册。

2026-12-18 作者自检

基于 3b234c8a32865b00aeed15e7933c849a217d358e 的工作树，含并行未提交修改。
旧解释库 35141200048364E3B756A1DC131E93CCFF0506C0C5EDE06D258CB94765855101
在第一组首次合法调用返回 5，原始诊断如下。
  invoke: 0x06000002 IL_0000: module initializer requires persistent state [ModuleCases.dll!Entry.Plain]
Windows x64、MSVC 19.44.35229 Release 默认解释后端、SDK 10.0.403、
Microsoft.NETCore.App 10.0.14，直链 C11 与根 CMake 单项 CTest 均通过。
失败版六次微软对照均定位于 Bootstrap.Divide 0x06000009 IL_0005。
  NovaCLR modules replays=2 calls=38 rows=62 failures=12
本次 SHA256 仅供追溯。
  正常版  abbea2d793f00cee2224f3da67ef03e22b0d2bef6f97da466981e0c5b8a1fd87
  失败版  f0a21a2c624f9a8051d9796bccff045f3274a9da61410c34aabb1d134b51e0e3
  原生库  2F586CE7903EAB2D2C9BCBBE468AA1AF448F3D03A451BD922C583B17F77C9650
