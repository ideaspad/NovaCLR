求值栈上的 TypedReference · 同一 CIL 的 CoreCLR 与公开宿主对照

设计与边界
  用 .NET 10 SDK 的 System.Reflection.Metadata 生成独立 PE/CLI DLL。
  直接生成 IL 是为了控制 mkrefany、refanyval、refanytype 的位置和操作数，
  禁止生成 TypedReference 局部。引用只在当前方法求值栈存在。取址对象
  包括 i32 参数、局部和经 ref int 传递的调用方参数。宿主只传递整数。
  微软运行时加载同一字节生成实际结果。C11 再逐个及成批对照。
  只观察 refanytype 产生的句柄可弹出，不承诺句柄可转换或跨调用持有。
  仅验证 System.Int32 的正确取址和 System.Int64 的错误提取。

入口与失败断言
  Read 经 ldarga.s、mkrefany、refanyval、ldind.i4 读回原值。
  Write 将参数复制到唯一的 int 局部，经 ldloca.s 取址，间接加 11 后读回局部。
  Alias 直接 dup 复制栈上的 TypedReference。经第一份地址减 3，以第二份
  地址和原参数分别读取，返回两者之和，预期按 i32 回绕得到 2*(x-3)。
  Handle 复制引用后运行 refanytype、pop，剩下的引用应仍可取地址读取。
  Cross 将调用方的参数地址交给签名为 int Edit(ref int) 的辅助方法，
  在辅助方法内生成和解开引用并加 7，两个帧读数之和应为 2*(x+7)。
  Wrong 仅在负输入时对 Int32 引用执行 refanyval Int64，虽然下一条是 pop，
  仍须在 IL_000B 抛 System.InvalidCastException。非负输入取回 Int32。
  每个入口 8 个标量、1 个完整批次和 1 个两行恢复批次。Wrong 的完整批次
  必须报告零基第 2 行、状态 6，整个输出区保持原值。

从仓库根运行，需 Python 3.11+、.NET 10 SDK 和 Windows x64 开发环境
  python -B tests/compat/typedref_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_typedref_exec --parallel 2
  ctest --test-dir <build> -R "^compat_typedref_exec$" --output-on-failure -V
  python -B tests/compat/typedref_exec/verify.py --native <exe>
微软参照、C11 编译及运行库实测分别记录。撤回涉及本目录和上级注册。

2026-12-18 语料作者自检
  基线 3b234c8 及工作区新增代码。SDK 10.0.403、C# 14 Release 构建
  生成器和参照程序。Microsoft .NET 10.0.14 执行生成的 TypedRefs.dll，
  6 个入口共 48 行，45 个正常值、3 次 InvalidCastException。DLL 的
  SHA-256 为 aa7ebdbbc5e93dec5fd8d81d202a9df614cb15a9828013cb8a4b0cfc5e75b4df。
  Windows x64 MSVC 19.44.35229 /std:c11 /W4 /WX /O2 /MD 编译并链接
  接入前的 novaclr.lib（SHA-256 为
  4a5c7605e7395fc3c39f843a653d01724538ba18f2eea9ff9c2521c224c0904a）。
  首次反向复验原始失败如下。
  Read count=1 row=0 x=7 expected=7 actual=-2147483648 status=5 invoke: 0x06000001 IL_0000: unsupported IL opcode [TypedRefs.dll!TypedCases.Read]

  接入后在 F:/nclr-build/calendar-1797561387281 以 Ninja Release 和
  并行度 2 重建 compat_typedref_exec。novaclr.lib 的 SHA-256 为
  f0168e9abade2307a08dc1b0deffee9ee43593167ec57a099a0270b87f6081e8。
  CTest 通过 1/1，微软端 DLL 摘要与前述一致。实测 NovaCLR C11
  methods=6 rows=48 invalid=3 OK。额外 12 个批次全部符合预期。
