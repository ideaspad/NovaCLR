TASK-031、TASK-051 · 公开入口执行栈分配、间接访问和块操作

设计

用 .NET 10 的 System.Reflection.Metadata 生成固定 BlockExec.dll，所有方法为
全局类型 BlockCases 的静态 i32(i32)。仅生成下述合法、范围内的指令流。栈地址
在这份手工 IL 中只留在求值栈，不经过参数、局部、返回值或其他方法。所有读取先写入有效范围，
拷贝区间互不重叠，动态分配限于预设正数。ByRef 操作只读写 i32 内的字节。

按方法逐一反查所发 IL、在微软运行时实际调用、比对独立数值公式，产生固定
顺序的输入和实测值。C11 消费者只使用 novaclr.h，加载同一份 DLL 并在单次、
批次调用中分别比对。任何错误码、输出不符、尾部哨兵改写或漏项均为失败。
本测试不判定地址逃逸和无效 IL 的拒绝，也不从单线程结果推断跨线程内存序。

入口和预期

1. StackWord 分配 8 字节，dup 后用 stind.i4 和 ldind.i4 回读输入。
2. StackByte 用 i32 经 conv.u 分配，清零一个字，再向基址 + 3 - 1 写入一个字节。
   按小端回读原地址的四个字节，预期低八位左移 16 位。
3. StackWide 用 conv.i8 和 conv.u 分配，stind.i1 和 ldind.u1 检查 259 截断到
   3，129 零扩展后仍为 129。这两种动态分配限定 8、12、17、129、259 字节。
4. Fill 使用 initblk 将输入低八位铺满四字节，再通过 ldind.i4 读出。
5. CopyIn 使用 ldarga.s 和 cpblk 从参数复制四字节到栈块。
6. CopyStack 将栈块后半的四字节复制到前半，再从块首读回。
7. PrefixFill 对错位一字节的地址执行 volatile. unaligned. 1 initblk。
8. PrefixCopy 对错位一字节的地址执行 unaligned. 1 volatile. cpblk。
   两者都在随后的 ldind.i4 之前使用相反顺序的两个前缀。
9. LocalCopy 以两个 ldloca.s 在两个整数局部之间复制两字节，高位保留 0x7654。
10. LocalFill 在整数局部填充三字节，高位保留 0x76。

真实 C# 14 动态 stackalloc

另用 Roslyn 编译 stack/StackProbe.csproj 为 StackProbe.dll，公开入口均为
StackCases 的 i32(i32)。参照进程在 .NET 10.0.14 调用实际方法，检查数值公式，
记录 IL 和 stack.txt。C11 宿主在同一上下文另载这份 DLL。每个方法先执行
5 次单项，再执行同一组输入的批次。前四个方法输入为 0、1、2、7、257，
最后两个只访问非空块，输入为 1、2、7、32、257。

1. Dynamic 由 conv.u、ldc.i4.4、mul.ovf.un 和 localloc 计算并分配 n 个
   Int32，随后 newobj 调用 Span<int>(void*, int)。零长度返回 -1。单元素
   两次写入同一位置，返回 14。其余返回 8n + 5。
2. Nested 将父帧栈块的 Slice(1) 传给 Touch。子帧再分配 2 个元素，写回
   传入视图首尾。子帧退出后父帧再次读取，返回 512 + n。
3. ReadOnly 检查从 stackalloc 转为 ReadOnlySpan<int> 后长度为 n。
4. View 在构造只读视图之后写入原块，通过只读切片回读 11n。
5. Interior 先经原生宽度偏移写入 p[n]，再用 p + 1 构造 n 个元素的视图传给
   Last，返回 11n。只传递视图，未将裸指针作为形参或返回值。
6. Pointer 用 conv.i、mul、add 定位 p[n-1]，写入再读取 n + 5。

这些调用不覆盖任意指针局部、非托管地址、逃逸返回值或完整 ref 安全规则。
初次将 Interior 的指针和视图同时保存在局部时，Roslyn 发出了 int* 局部签名。
当前夹具直接将构造好的视图传给 Last，原指针仅在求值栈使用。

复验

从仓库根的 x64 Developer PowerShell 执行。需要 Python 3.11+、.NET 10 SDK
和 Microsoft.NETCore.App 10.0.14，原生联测另需 CMake、Ninja、MSVC。

  python -B tests/compat/block_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_block_exec --parallel 1
  ctest --test-dir <build> -R "^compat_block_exec$" --output-on-failure -V
  python -B tests/compat/block_exec/verify.py --native <exe> --output <新目录>

--output 保留生成器、BlockExec.dll、StackProbe.dll、blocks.txt 和 stack.txt。
两份文本每行依次为方法名和五对输入及微软实测输出。失败时保留输入目录，
连同首次错误和构建版本一并记录。在该目录中分别重放原手工 IL 或两份样本。

  <exe> BlockExec.dll blocks.txt
  <exe> BlockExec.dll blocks.txt bin/Oracle/release/StackProbe.dll stack.txt

每组先做五次单次调用，再一次性提交五行。首次错误打印所在方法、组内步骤和
诊断，继续核对其他方法并返回失败。步骤 0 到 4 为单次，5 为批次。全部通过
要求两份样本共 80 次单次和 16 次批量调用，共 160 行。
另在 NovaCLR 调用 Dynamic(4194305)，使元素字节数超出 16 MiB 预算。
单次及第二行超限的批次均须返回 7，单次诊断包含方法名和栈块预算原因，
输出哨兵不变。此后 Dynamic(2) 须恢复成功并返回 21。微软参照不执行超限分配。
撤回整个测试目录需同时撤回上级 CMake 注册。

2026-12-18 作者自检

基于 3b234c8a32865b00aeed15e7933c849a217d358e 的工作树，含并行未提交的修改。
Windows x64、SDK 10.0.403、Microsoft.NETCore.App 10.0.14 实跑全部 50 项，
BlockExec.dll SHA256 为 C918F7F2A707709EA7D2DDC352447785E5FD9E9463FADE01E64C0F8AC5E0F2DC。
旧版解释库 SHA256 为 034E03FDC5A66CDFD85600AC500978B0EC40724D4481F0240FD319F7731C825A。
该库直链时 10 个方法均在第一个输入返回 5，所有输出保持原值。前八项报告
IL_0001，LocalCopy 报告 IL_0008，LocalFill 报告 IL_0006，首次失败如下。
  StackWord step=0 status=5 invoke: 0x06000001 IL_0001: unsupported IL opcode [BlockExec.dll!BlockCases.StackWord]

MSVC 19.44.35229 x64 Release 的默认解释库 SHA256 为
E70484582B5CFE35FFBB3AE4A113583075119DD1D9746297E2A808CA2DD65239。
直链 C11 及从临时 CMake 工程单独导入该库执行的子目录 CTest 均通过。
  NovaCLR blocks methods=10/10 single=50 batch=10
另将 blocks.txt 副本第一对数据的期望值加一，程序整体返回 1，剩余九组仍通过。
  StackWord step=0 input=305419896 expected=305419897 actual=305419896
使用原始参考值重建后全部通过。
根 CMake 开启 NOVACLR_COMPAT_TESTS 重新构建后，compat_block_exec 也通过。
该次 novaclr.lib SHA256 为 35141200048364E3B756A1DC131E93CCFF0506C0C5EDE06D258CB94765855101。

动态 stackalloc 扩展自检

同一 Git 起点的后续工作树，Windows x64、SDK 10.0.403、.NET 10.0.14、C# 14
Release。MSVC x64 C11 /O2 /W4 /WX /MP1 宿主在独立临时目录链接主线库副本。
首次复跑发现临时编译目录会改变 StackProbe.dll 摘要。将 ArtifactsPath 写入
PathMap 后，在两个独立临时目录重建，StackProbe.dll SHA256 均为
219A39E0E2E8464C7EBA72ED9D31A0369FFC056BFCE5B511AAD1F3C81E3B40CA。
novaclr.lib SHA256 为 BCEC4F093137648F7776435E80FCF238AC816D8AB0C7E908A01B4012F2B26DBF。
两份样本与超预算检查均通过，退出 0。
  NovaCLR blocks methods=10/10 single=50 batch=10
  NovaCLR stackalloc methods=6/6 single=30 batch=6
