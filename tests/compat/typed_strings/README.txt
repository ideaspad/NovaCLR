TASK-032 · typed 字符串子集的公共 C11 差分

设计
独立的 .NET 10 / C# 14 DLL 仅导出标量包装方法，内部通过私有 string
方法按运行时 i32 输入选择 ldstr 或 null。避免编译时折叠。参照进程检查
MemberRef 元数据及实际调用 IL，再直接调用 DLL 生成每组输入的结果或
异常。原生 C11 消费者只通过 novaclr.h 装载同一 DLL、按签名解析并执行。
先检查 UTF-16 码元长度、NUL 后内容、孤立代理项和代理对，再核对 ordinal
相等、引用恒等、null、索引越界，以及失败时输出和批量结果均不改写。

复验

仓库根、Python 3.11+ 与 .NET SDK 10 下运行

    python -B tests/compat/typed_strings/verify.py --reference-only
    python -B tests/compat/typed_strings/verify.py --native <compat_typed_strings 可执行文件>

需要保留样本时追加 --output <未创建目录>。未指定目录时使用独立临时
目录，失败保留样本并打印目录。CMake 由上层兼容性开关注册子目录，
构建目标与 CTest 均为 compat_typed_strings。独立构建 C11 程序只使用
公开头和 novaclr 静态库。可直接以 <StringCases.dll> <结果文本> 复跑。

每个 DLL 在独立进程中生成 588 行。Length 14 行、CharAt 168 行、
Equal 与 Same 各 196 行、SameLiteral 14 行。CharAt 覆盖 -1、极值、
0 到 8，预期 143 次异常，加上一次 null.Length 合计 144 次。命令中的
结果文本每行存方法名、两个整数、OK 或异常全名、期望值、原始 IL 偏移。
单参数方法的第二个整数为占位。每行在 C 宿主中同时执行单次与两行批量
调用。批次首行是同方法的正常对照，次行失败要求状态 6、两个输出均
保留哨兵、诊断含 row=1、方法名、异常名和 IL 偏移，随后重复正常调用。
失败输出仍为 0x4E6F7661。缺方法、数量变化、少行及多行均失败。

另生成 wrong-scope.dll，只改原始副本中 System.Runtime 的公钥标记。
以 <wrong-scope.dll> --wrong-scope 运行 C 宿主。Length、CharAt、Equal
均须拒绝执行，状态 5，输出保留哨兵。此副本不交给微软参考进程运行。

第二个 DLL 仅修改测试副本 #US 的 A-NUL-C 为等长 A-NUL-B。元数据
读取器先验证 Pick 的两个不同令牌确实指向同值。两份 DLL 的调用 IL
不变，Equal(1,2)、Same(1,2)、SameLiteral(2) 均从 0 变为 1。这个
用例可发现只按令牌驻留的实现。孤立高、低代理项和 U+FFFF 的码元
实测分别为 55296、56320、65535，代理对占两个码元。

2026-12-18 作者自检，3b234c8 加工作区变更，Windows x64，.NET SDK
10.0.403、Microsoft .NET 10.0.14，两份参照合计 1176 行、288 个异常。
PEReader 观察到 System.Runtime 10.0.0.0，公钥标记 B03F5F7F11D50A3A，
System.String 的目标调用如下。

    get_Length   callvirt  0A00000C  200008      IL_0006
    get_Chars    callvirt  0A00000D  20010308    IL_0007
    op_Equality  call      0A00000E  0002020E0E  IL_000C

私有 Pick 签名 00010E08。Equal 在 op_Equality 后执行 ldc.i4.0、cgt.un。
Same 和 SameLiteral 执行 ceq。令牌仅用于解释本次构建，断言按实际
元数据解析。DLL SHA-256 依次为
    0d102cabfff92d5e3c47f64aee2219a2f8010e32d2524a35d26cfd8e191992de
    4aeb68c5fc33447b444b6d5eef28f6c0368dd2b330d355b3086945f46be5fbc6

本目录覆盖字面量、引用相等与三个 String 入口。不会构造非驻留字符串，
不覆盖 StringBuilder、格式化、Rune、资源压力和跨模块共享。微软输出
只用作参照，NovaCLR 运行结果单独记录。

Windows x64 MSVC 19.44 的 C11 /O2 /MD /W4 /WX 宿主独立编译成功。
以此前的 sym.1 标量静态库链接时，第一条 Length(1) 期望 3，实际
状态 5、IL_0006 unsupported IL opcode，保留哨兵，宿主退出 1。
第一次带类型目标构建在 execute.cpp 第 465 行报 C4267，已交由实现方修复。
修复后从仓库根在 x64 开发终端按以下参数复跑，构建与 CTest 均退出 0。

    cmake -S . -B <新目录> -G Ninja -DNOVACLR_COMPAT_TESTS=ON -DCMAKE_BUILD_TYPE=Release
    cmake --build <新目录> --target compat_typed_strings -j 3
    ctest --test-dir <新目录> -R "^compat_typed_strings$" --output-on-failure

NovaCLR Windows x64 Release CTest 1/1 通过。LastTest.log 中两个输入各有
typed strings OK rows=588 exceptions=144 batches=588，另有
wrong System.Runtime key rejected=3。相同 DLL 与参照文本直接调用 C11
程序的两次输出也相同。记录为作者自检，尚未独立接手或跨平台验证。
