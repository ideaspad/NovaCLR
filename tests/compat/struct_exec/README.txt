TASK-028 · 可变结构体、嵌套值与内部地址

设计与范围
  C# 14 单独编译 StructExec.dll，微软 .NET 10.0.14 独立进程产生样本。
  公开 C11 宿主只传入和取回整数，不暴露托管值地址。基础组按构造、
  默认值、局部副本、实例修改、按值传参、按值返回和 ref 传参逐步核对。
  组合组再检查 ref 别名、整值读写、装箱快照、拆箱副本和类型身份。
  同布局的 Pair 与 Other 仍是两种类型。对错误类型和 null 拆箱必须失败，
  诊断与原始指令一致，结果区不变，后续正常输入必须恢复。
  嵌套组验证两个同类型字段之间的复制和独立性，别名组跨父值覆盖保存
  内部地址，并把同一位置作为实例接收者、值参数及 ref 参数分别传入。
  范围不含托管引用字段、可空值、枚举、显式布局及泛型。

从根目录复验，需 Python 3.11+、.NET 10 SDK 和 Windows x64 开发环境
  python -B tests/compat/struct_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_struct_exec
  ctest --test-dir <build> -R "^compat_struct_exec$" --output-on-failure -V
  python -B tests/compat/struct_exec/verify.py --native <exe>
  附加 --group basic、--group combined、--group nested 或 --group aliases
  可分别选择基础、组合、嵌套和别名组。--basic 等价于 --group basic。
  python -B tests/compat/struct_exec/verify.py --native <exe> --group aliases
  正式对照默认使用全部入口。微软进程只检查所选组的 IL 并录制所选结果。
  参考执行、原生编译和运行库实测分开记录。撤回涉及本目录和上级注册。

实际入口与验收
  外层均为 StructCases 的公开静态 i32(i32) 方法。Construct 对 newobj 的
  结果直接 ldfld。Default 使用 ldloca.s 和 initobj Pair。LocalCopy 使用
  ldloca.s 调用 Pair::.ctor(i32,i32)，按值复制后分别修改原件与副本。
  Instance 通过 &Pair 调用 Shift(i32) 与 Score()。ByValue 的 Modify(Pair)
  用 ldarga.s 取得参数地址并修改副本。Returned 调用返回 Pair 的 Make(i32)。
  ByRef 将局部地址传给 Update(ref Pair)，再由调用方读取修改后的值。

  Alias 把同一地址同时传给 Change(ref Pair,ref Pair)。WholeCopy 调用
  Transfer(ref Pair,ref Pair)，依次发出 ldobj、stobj 和 initobj。BoxRound
  覆盖装箱往返。BoxCopy 分别修改原值和第一次拆箱的副本，最后再次拆箱，
  三个结果分别计入返回值。Identity 用 isinst 检查 Pair、Other 和 null。
  Wrong 以 Other、null 和 Pair 调用 Unpack(object)，首错必须落在
  Unpack 的 unbox.any Pair，即 IL_0001。微软端校验上述关键操作码和令牌。

  嵌套组使用 Parcel，依次含 int Tag、Pair First 和 Pair Second。
  NestedCopy 在按值复制后分别修改两个根下的不同子字段。SiblingCopy
  经 ldfld 与 stfld 将 First 复制到 Second，再分别修改两者。
  NestedReplace 调用实例方法 Parcel.Replace(Pair)，返回覆盖前的 Pair，
  分别修改输入和返回值。NestedTransfer 通过两次 ldflda 将两个子字段
  的地址传给 Transfer，验证原位置清零、另一位置保留值。

  别名组保留 ldflda 产生的内部地址，随后从外层改写存储。
  KeepPair 保存 First 地址，stloc.0 替换整个 Parcel，再通过旧地址调用
  Shift。KeepInt 连续两次取址保存 First.Y，调用 Overwrite(ref Parcel,
  Parcel) 以 stobj 覆盖父值后，再通过 ldind.i4 与 stind.i4 读写旧地址。
  ResetAlias 保存 Second 地址，通过 initobj 清零父值，再写入该地址。
  MixedAlias 同时传递 First 的地址、快照和地址，调用实例方法
  Pair.Combine(Pair,ref Pair)，读取更新后的父值和独立返回副本。

  每个入口依次执行 12 个标量输入并重放一整批。Wrong 批次前两行成功，
  零基第 2 行传入同布局的 Other，要求 System.InvalidCastException、
  状态 6、整批输出哨兵不变。微软参照和宿主输出中的行数与异常数仅统计
  标量输入。每个方法额外的批次逐行断言，首个不符即退出。

2026-12-18 首轮语料作者自检（历史 13 个入口）
  基线 3b234c8 及工作区新增语料。SDK 10.0.403、Microsoft .NET 10.0.14、
  C# 14 Release。基础组 7 个入口 84 行全部正常。全量 13 个入口 156 行，
  149 个正常值、5 次 InvalidCastException、2 次 NullReferenceException。
  两次 StructExec.dll 的 SHA-256 均为
  5284928efb290f9631ba652a42470190b08b3323212f9576f957e395b3602fcf。
  MSVC x64 19.44.35229 /std:c11 /W4 /WX /Zs 通过。用 /O2 /MD 链接
  接入结构体前的 compat-first/novaclr.lib（SHA-256 为
  4b8c01a1f39e7dad64da1a4902187a32cf12fb5cdadd0e86824339a47b197df4）
  做反向检查。旧库在第一行被检测出尚未支持，原始失败如下。
  Construct count=1 row=0 x=7 first_error=-1 expected=7 actual=-2147483648 status=5 invoke: 0x06000004 IL_0002: unsupported IL opcode [StructExec.dll!StructCases.Construct]

2026-12-18 第二轮作者自检及公开宿主独立联测
  同一 SDK 和 CoreCLR 的 C# 14 Release，基础组 7 个入口、组合组 6 个，
  嵌套及别名组各 4 个。StructExec.dll SHA-256 为
  18e7050eeca2d700d2933bfae432081e55f81373d53f6a64410dc7d06c8b1e26。
  MSVC x64 19.44.35229 /std:c11 /W4 /WX /O2 /DNDEBUG /MD 独立链接
  F:/nclr-build/compat-first/novaclr.lib，库的 SHA-256 为
  ba10a38c12cfd5c9a27fb5f4c9ab8fe893d2e13afe62ecd191f2b679e4624e95。
  完整 21 个入口共 252 个标量输入与 21 个批次通过，标量正常返回 245 次，
  InvalidCastException 5 次、NullReferenceException 2 次。
  独立指定组复跑 basic、combined、nested、aliases，分别通过 84、72、
  48、48 行和对应批次。另在 compat-first 运行上述 CTest 命令，
  compat_struct_exec 通过 1/1。该证据限于本 DLL 的公开调用范围。
