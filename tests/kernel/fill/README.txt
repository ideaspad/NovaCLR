K09 范围版 Array.Fill<T> 的独立补充组

在 MSVC x64 开发者环境，从仓库根用 PowerShell 7、.NET SDK 10.0.403 和
Microsoft.NETCore.App 10.0.14 重放。$prefix 指向已安装头和静态库的目录，
$sourceRoot 是该库实际编译的源码树，含 src。输出目录每次必须新建。
Debug 与 Release 分开指定对应的库、源码树和输出路径，不合并快照。

    ./tests/kernel/fill/run.ps1 -Prefix $prefix -SourceRoot $sourceRoot -Configuration Release -OutDir $fresh -Dotnet $dn

此组补充 docs/development/kernel-validation.md K09。原版 KernelCases.Fill(41)
和两次写入轨迹仍分别由 framework/run.ps1 和 bcl/fill_path_test.cpp 验证。

输入

  Nested      6 个含嵌套引用、第二引用与标记的值类型。写第 2 到第 4 个零基槽位。
              修改源副本，交叉修改对象，主动 GC 后核对别名、数值和未填槽位。
  AtEnd       长度 2 的数组从尾后位置写 0 个值。已有标记不变。
  Empty       0 长数组从 0 写 0 个值。
  Zero        一个调用者两次调用同一闭合泛型，先尾后位置再空数组。
  BadStart    长度 2，起始位置为 -1、3、Int32.MaxValue，数量 0。
  BadCount    长度 2，起始位置 1，数量为 -1、2、Int32.MaxValue。
              两组都要求捕获 ArgumentOutOfRangeException 且数组原状保留。
  Covariant   object[] 指向 Record[]，写入兼容对象。两次受检存储后别名一致。
  Exact       同一 Array.Fill<object> 作用于真正的 object[]，要求走 SpanHelpers 并写两次。
  Mismatch    用相同视图写入不兼容对象。首次存储必须抛 ArrayTypeMismatchException，
              不得更改数组，第二次存储不能执行。
  Shadow      用户程序集自己声明 System.Array.Fill<T>(T[],T,int,int)，只写最后一个位置。
              同程序集通过 extern alias 明确引用平台 System.Array。核对实际进入用户
              方法，确认它不获得框架原语权限。

除两个范围错误组外，输入为 41、-9、Int32.MaxValue。所有 C# 程序以优化模式编译。
Oracle.cs 在 Microsoft .NET 独立运行，每次先同手算预期比较，再复调验证稳定性。
随后复制固定摘要的三个 .NET 实现程序集。原生进程逐方法隔离，每组连续调用三个输入。
每种模式每组遇到首错即失败，其他组仍继续，未触达输入不记成功也不推断其错误。

abi 模式复用 ../novel/novel.c，通过编译期夹具常量指定 DLL 与入口类型，只包含安装头。
normal、stress 模式在同一静态库上直接使用内部准备与调用接口，stress 在安全位置触发收集。
三种模式都读取同一业务 DLL，客户端只接收方法名和输入。内部跟踪按受信 CoreLib 身份、
固定版本的 MethodDef、IL 偏移和实际指令核对路径。数组、Span、SpanHelpers 的原版入口分别
是 0x060002bf、0x06001e85、0x06001ebc。值类型路径检查经过 ArrayData 与 AddNativeInt，
嵌套值要求三次间接存储，零长不得写入。协变路径只经过受检数组存储。范围错误核对
IL 000f 或 001c 的调用与捕获路径。更换 CoreLib 需重新审查跟踪断言及输入摘要。

results.csv 列出 10 组 × 3 模式的完整结果，Matched 只有整组输出一致且所有断言成功才为 True。
每一模式保留 .stdout、.stderr。压力收集次数、执行位置、服务编号见轨迹 stderr。
原始命令及退出码见 commands.jsonl，代码、程序集、工具和库的摘要见 hashes.csv。
任一组失败或快照变化均非零退出。本组不证明任意布局、SIMD 或全部异常路径已支持。
