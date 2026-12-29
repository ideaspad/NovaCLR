TASK-026 空指针值的原生整数转换

要求 SDK 10 和 .NET 10.0.14。Windows x64 复验时，在仓库根把 $build 指向启用
NOVACLR_COMPAT_TESTS 的 Release 构建树，执行

$p = Join-Path $build "tests/compat/priority"
$out = Join-Path $env:TEMP ("native-null-" + [guid]::NewGuid())
python -B tests/compat/priority/native_null/verify.py --native "$p/priority_plain.exe" --trace-host "$p/compat_priority.exe" --output $out

只生成微软参照时使用 --reference-only。省略 --output 时在临时目录工作。
Program.cs 使用 System.Reflection.Metadata 确定性生成 NativeNull.dll，包含
IntPtr 和 UIntPtr 各两个静态 op_Explicit 引用。每个入口都通过 ldc.i4.0、conv.u
产生空值，仅转换这个值。使用者的 Int32 输入只在转换结束后参与计算。
微软参考进程经 ResolveMethod 核对四个 MemberRef 的声明类型、签名、公开性、
IL 偏移和调用形式，再执行每个入口的五个输入。sites.tsv 记录原始签名。

两个 C11 宿主必须分别命中 20 个预期结果。插桩宿主还写出 raw.tsv，脚本校验
四个站点各发生五次与元数据一致的调用，再写 trace.tsv 和 declarations.tsv。
工具 tools/compat/coverage/srm.py 单独验证声明映射与覆盖归档。

Rejected.dll 是独立的拒绝夹具，只交给 NovaCLR。每个宿主对两个类型的非零
构造、双向显式转换和 ToPointer 共检查 40 次拒绝。另 10 次尝试使用空转换的
数值结果作间接读取，必须在验证阶段拒绝。错误码或原始结果哨兵损坏均判失败。
不向宿主暴露任何 VM 地址，不处理任意非空指针和非托管读写。
