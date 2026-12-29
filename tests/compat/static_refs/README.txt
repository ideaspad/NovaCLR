TASK-027 · 静态引用跨次调用

目标与边界

在同一受信的 C# 14 Release DLL 上，以微软 .NET 10 独立生成两条输入不同的
调用轨迹。每条轨迹由新进程从零状态开始，先核对人工预期和实际返回，再交给
只依赖公开 novaclr.h 的 C11 宿主。同一上下文对同一份字节独立加载两次，
各映像使用不同轨迹，逐次交替调用。销毁后重新创建，交换顺序再测。每个公开
入口均为静态 i32(i32)，宿主不传递对象地址，不直接访问 VM 存储。

按组定位

1. string 写入和读取分属两个入口。用长度和 UTF-16 码元区分两个字符串。
2. int[] 写入、读取、别名和替换分别调用，原引用清空后仍可通过别名修改。
3. 同一类的两个实例包含两个整数。先单独访问不同字段，再组合访问和替换实例，
   防止方法计划用自身的字段子集重排槽位。静态别名保留原实例。
4. 自定义委托在一个入口绑定静态目标，在另一入口调用，分别核对副作用。
5. 捕获变量由编译器生成的闭包保存，经单次、批量和重新绑定调用检查共享与重置。
6. mixed 从不同映像按 A → B、B → A 两种相反顺序调用纯整数方法，触发两个
   显式静态构造器。交替读取和修改构造器写入的整数、字符串、类实例、数组和
   静态委托。清零字段和清空字符串后重复进入，初始化顺序与次数必须保持不变。
7. twins 同时绑定三个 Step。微软进程用反射确认两个委托共用同一方法而捕获
   不同对象，第三个指向另一方法。交替调用并把捕获值改回零，再移动引用、清零
   调用计数和重新绑定，确认各自的副作用、身份和旧引用释放后的可见状态。
8. broken 的显式静态构造器先累加计数并发布一个类实例，然后整数除零。第一次
   经纯整数入口触发，随后修改已发布的实例并修正除数，再由另一入口读字段和
   原入口各试一次。失败必须持续可见，计数仍为 1，实例仍保留修改后的值。
   微软进程核对类型名、内部异常和构造器末尾的 div 指令。C11 三次核对状态 6、
   原始构造器 Token、IL 位置、异常类型、结果哨兵，以及批次中首错位于第 0 行。

正常结果必须逐项匹配，批次不得少写或越界。拒绝时普通输出仍为哨兵，打印
组名、步骤、方法、映像序号和首错诊断，并返回非零。各组在独立原生进程中
执行，使一组被拒后其余组仍能报告结果。此范围不覆盖线程静态、真实 GC 回收、
任意程序集卸载或任意托管引用的宿主传递。

复验

从仓库根的 x64 Developer PowerShell 执行。需要 Python 3.11+、.NET 10 SDK
和 Microsoft.NETCore.App 10.0.14，另需 CMake、Ninja、MSVC 用于原生联测。

  python -B tests/compat/static_refs/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_static_refs
  ctest --test-dir <build> -R "^compat_static_refs$" --output-on-failure -V
  python -B tests/compat/static_refs/verify.py --native <exe> --output <新目录>

可追加 --group strings、arrays、classes、delegates、closures、mixed、twins 或
broken 单独定位，省略时要求全部八组通过。--output 保留 DLL、微软期望值和输入，
不覆盖旧目录。每行依次为方法名、提交行数、预期状态、全部输入。成功后附全部
预期结果，失败后附 Token 和 IL 位置。此前五组旧格式的轨迹缺少状态列，只能
配套旧消费者重放。用例限定每次一个 i32 参数，一次提交 1 行或 3 行。给定
保存目录，可在其中手动指定两条轨迹复跑。

  <exe> bin/Oracle/release/StaticRefs.dll classes--7.txt classes-31.txt

两条轨迹的种子为 -7、31。每组各回放 4 条轨迹，包括交换顺序后再次执行。
全部通过时 NovaCLR 合计应提交 400 次调用、448 行。broken 中四个三行批次均在
首行失败，有 8 行后缀不得执行。撤回涉及本测试目录和
上级 CMake 注册。不得把仅微软参照通过当作 NovaCLR 通过。

2026-12-18 作者自检

基线 3b234c8 及未提交工作区。SDK 10.0.403、微软 .NET 10.0.14、C# 14、
Release。原始五组微软期望值全部通过，共 96 次调用、112 行。两次重建的
StaticRefs.dll SHA-256 同为
e756691005253d2de20281eac503f43c4efb2440c2ce0720c55c9b774189a835。

旧静态库的拒绝复现

MSVC x64 /std:c11 /O2 /W4 /WX /MD 实链兼容性基线库
4b8c01a1f39e7dad64da1a4902187a32cf12fb5cdadd0e86824339a47b197df4。
verify.py --native 按预期退出 1。SetText、MakeArray、MakePair 分别在
IL_0004、IL_0001、IL_0000 返回 5。BindStatic 后 IsBound 实际 0，预期 1。
BindClosure 后 Apply 在 IL_0006 返回 6、System.NullReferenceException。
更换静态库为 ba10a38c12cfd5c9a27fb5f4c9ab8fe893d2e13afe62ecd191f2b679e4624e95，
保持原始五组 DLL、轨迹和 C11 源码不变，再次独立链接复跑。五组均通过，
共 192 次原生调用、224 行。以上两轮只对应原始五组。

扩展八组实跑

2026-12-18 同一环境，独立 C11 消费者按 /std:c11 /O2 /W4 /WX /MD 编译，
仅链接现成的 NovaCLR 静态库。两次构建扩展语料的 DLL 摘要相同。先单测
mixed、twins、broken，再用 verify.py --native <exe> --output <新目录>
重建并联测全部八组，退出 0。作者独立链接复跑，未重建整个运行库。

StaticRefs.dll  0d069fa0aa4b25d0c337019035f52a7af77cdaf338df49c40ec09882df26f7a1
novaclr.lib     361e692044e6f02cbd4814c253bc577e45a48369dfc628e61f78824782c23adf
C11 宿主        9bd1f280020cd541b51fd5404092c3154f6a578151a234d5bf65ad5a5553f99d

微软进程共 200 次调用、224 行输入。NovaCLR 五组基础项合计 192 次、224 行，
mixed 为 68 次、76 行，twins 为 88 次、88 行，broken 为 52 次、60 行。
全部 12 次预期失败均为 System.TypeInitializationException，位置与本次
微软参照一致，BrokenRefs..cctor 的 0x06000036、IL_0028。四次批量失败均为
row=0，结果区未改动。计数按提交行统计，不以提交数推断每行实际执行次数。
