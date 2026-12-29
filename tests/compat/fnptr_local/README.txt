TASK-026 / TASK-051 · 静态托管函数指针局部

输入
fixture/PointerCases.cs 用 C# 14 声明 delegate* managed<int,int>。Roslyn
Release 编译的 PointerLocals.dll 同时供 .NET 10 与独立 C11 宿主加载。
Oracle 通过反射回读实际 IL，按指令宽度解析，要求每个入口都有条件分支、
两个同模块静态方法目标、函数指针局部的存取和预期数量的 calli。
局部元素签名必须为 1B 00 01 08 08，ldftn 的 MethodDef 与 calli 的
StandAloneSig 必须同为 00 01 08 08。若编译器消除局部或改变这些形状，
生成参照即失败。C11 只通过 novaclr.h 传递 DLL 字节和 i32 标量。

Select 按正负分支选取 Left 或 Right。Reuse 先调 Left，再根据最低位决定
是否替换局部，并额外调用两次。Copy 交换两个局部后按次序嵌套调用。
Divide 对负数走 Right，其余走 Quotient。输入覆盖 i32 两端和七个小整数。
参照运行时调用原始方法，并与独立算式比较后写入 reference.tsv。
每行依次为方法名、输入、实测结果、期望状态。除零行以 0 占位，C11 验证
状态 6、结果未写入、Quotient 的方法令牌 0x06000003 与 IL_0006。

边界
Oracle/Rejected.cs 用 System.Reflection.Metadata 另建 Rejected.dll，
只交给 NovaCLR 验证。每个拒绝入口都以 1 / 0 开始。提前执行将产生
状态 6，测试要求下列签名、局部或调用点问题先被发现。

  WrongTarget    二元目标写入一元指针局部，状态 3，IL_000A
  ZeroInit       读取尚未指向方法的零初始化局部，状态 3，IL_0005
  MaybeAssigned  仅一条分支赋值，状态 3，IL_000F
  WrongCall      calli 使用二元签名，状态 3，IL_000E
  WrongSource    把普通 i32 写入函数指针局部，状态 3，IL_0005
  Unmanaged      非托管 Cdecl 局部，状态 5

每个拒绝入口都执行单次和批量验证，失败不得改写结果。MaybeAssigned
单次调用刻意选择有赋值的分支，仍要求验证器发现另一条路径的问题。
Divide 批次中第 5 行除零，按零起始索引报告 row=4，整批输出不变。
最后再次执行 Select，核对同一上下文可继续使用。范围限同模块托管静态
i32(i32) 局部，不推断非托管指针、实例、跨模块、字段或参数能力。

复验
从仓库根的 MSVC x64 Developer PowerShell 运行，使用 .NET 10 SDK、
Python 3.11 或更新版本、CMake 和 Ninja。命令在独立目录串行构建。

$work = Join-Path $env:TEMP ("NovaCLR-fnptr-" + [guid]::NewGuid().ToString("N"))
cmake -G Ninja -S . -B "$work/native" -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE) { throw "configure failed" }
cmake --build "$work/native" --target compat_fnptr_local -j1
if ($LASTEXITCODE) { throw "build failed" }
ctest --test-dir "$work/native" -R "^compat_fnptr_local$" -V -j1
if ($LASTEXITCODE) { throw "test failed" }

通过 --output 保留夹具和原始参照，输出目录必须尚未创建。
python -B tests/compat/fnptr_local/verify.py --native "$work/native/tests/compat/fnptr_local/compat_fnptr_local.exe" --output "$work/replay"
if ($LASTEXITCODE) { throw "replay failed" }

只需生成输入时省略 --native。此时只核验 .NET 参照。原始程序集在
replay/Oracle/bin/Release/net10.0/PointerLocals.dll，拒绝夹具在
replay/Rejected.dll。正常 CTest 自动使用临时目录。

2026-12-18 作者自检
基于 3b234c8 的开发工作区。Windows x64，MSVC 19.44，Ninja Release，
SDK 10.0.403，.NET 10.0.14。首次配置早于上级目录注册测试，Ninja 报
unknown target compat_fnptr_local。重配后串行构建和 CTest 1/1 通过。
Select、Reuse、Copy、Divide 分别含 2、2、4、2 个函数指针局部和
1、3、2、1 个 calli 点。四组九个输入共 35 个值及 1 个受控除零吻合，
批次首错、输出保护与恢复通过，六个负例的单次与批量拒绝均通过。
使用 --output 在另一个目录重建复跑，两份 DLL 的 SHA-256 各自一致。

PointerLocals.dll
bc8fc11613b005353c59fb5859df6d2e78527f4ad04c6995a48fb76a36138801
Rejected.dll
47ec10f2b59770fbbf0e1e780f11cbf6fe9320a65e10d49cca91b7e5a3b0bcc3
