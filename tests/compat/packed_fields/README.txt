TASK-027 / TASK-028  顺序布局和显式布局的标量字段

在源码根目录执行，环境为 Windows x64、.NET SDK 10、C# 14 和 Microsoft.NETCore.App
10.0.14。原生宿主为启用 NOVACLR_COMPAT_TESTS 后生成的 priority_plain。

python -B tests/compat/packed_fields/verify.py --reference-only
python -B tests/compat/packed_fields/verify.py --native <priority_plain.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^packed_value_fields$"

--output 为可选项。未指定时使用独立临时目录，成功后清理，失败时保留路径。
验证器记录两个分层编译配置、程序集 SHA-256、逐行参考输出和原生结果。微软
进程仅提供独立对照，NovaCLR 宿主通过公开标量 ABI 读取同一版本的调用方 DLL。

主组使用 0、1、-1、Int32.MinValue、Int32.MaxValue，每个入口五个输入。
Sizes 通过 sizeof 比较 Pack 分别为 1、2、4、8 时的结构体大小。源代码中的
unsafe 仅用于 sizeof，没有提供或接收指针。Offsets 在显式布局中将四个顺序
布局结构成员的 long 字段与独立声明的 long 重叠，交替写入并从另一个视图
读取，核对相对偏移 1、2、4、8。CopyPacked 验证数组步长、按值复制和清零。
SignedViews、WideAndNarrow 将 long、double 与有符号及无符号窄整数、char
和 uint 重叠，验证未对齐的宽字段、符号扩展和相邻字节保留。五组结果都是
输入异或 15。

ByteStore、WordStore 先初始化相邻字节，再写入有符号窄字段。返回重叠的
Int32 与窄字段读回值的异或。Python 由低位掩码和补码规则独立核对微软输出。
另生成 raw 副本，将这两处 stfld 前的 conv.i1 和 conv.i2 各替换为一条 nop，
让完整 I4 到达字段存储。要求匹配唯一指令序列并重新实测两种分层配置。
主组 35 次调用和 raw 的 10 次调用分别统计。

拒绝组每项同样验证五个输入。将托管对象引用与宽整数放在相同偏移，
微软应抛 TypeLoadException，NovaCLR 在布局检查时返回状态 3。另用仅交给
NovaCLR 的错误宽度副本请求从 sbyte 或 short 字段地址执行 ldind.i4。
当前不支持这两类字段取址，必须返回状态 5，不能把它们当作 Int32 引用。
每次拒绝均检查具体原因和未改动的 Int32.MinValue 结果哨兵。

本组只验证同模块非泛型值类型，未覆盖普通类的自动布局、静态字段、跨程序集
值类型、引用重叠的合法别名或其他目标架构。原有 managed_value_layout 套件
仍独立验证布局、值池、数组、预算与 GC。
