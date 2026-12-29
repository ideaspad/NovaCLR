TASK-034 · 独立向量运算与异常回放

在仓库根目录运行。需准备 Python 3.11 或以上、.NET SDK 10、Microsoft.NETCore.App 10.0.14，
以及同一修订构建的 Release 普通宿主和插桩宿主。先按 tests/compat/priority/README.txt
构建对应目标，待链接结束后将 $p 指向两个可执行文件所在目录。
下列 PowerShell 示例使用 Ninja 单配置构建。若使用其它布局，请改 $p。

    $p = "build/tests/compat/priority"
    $e = "tests/compat/priority/hardware/execution"
    python -B "$e/verify.py" --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe"
    python -B "$e/vector_edges.py" --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe"

每次运行都会打印独立证据目录，也可分别传入 --output 和尚未创建的目录名。
两组均为 C# 14 真实 DLL，使用 .NET 10.0.14 的软件路径作为独立参照。
脚本仅为生成参照的 dotnet 子进程设置 DOTNET_EnableHWIntrinsic=0。
相同 DLL 与 reference.out 分别交由 NovaCLR 两宿主执行，按每个入口的五个 Int32 输入
0、1、-1、最小值、最大值比对。检查退出码、plain.out、traced.out 与 raw.tsv。
成功时 summary.json 记录行数、调用次数以及 DLL、宿主、参照和轨迹的 SHA256。

vector_edges.py 在两宿主显式装载 System.Runtime.dll 与 System.Private.CoreLib.dll，
供浮点归约结果调用原版 BitConverter 位转换。默认使用 dotnet 所在目录下的
shared/Microsoft.NETCore.App/10.0.14，亦可传入 --runtime 指定实现程序集目录。
脚本按 docs/evidence/bcl-phase3/inputs.sha256 核验两份文件，并在 summary.json 的
sha256 中记录两项摘要。

默认项目使用 Program.cs 检查 9 个架构专用入口、45 行输入和 64 个实际调用，
核对硬件不可用时的可捕获异常、参数求值和分派顺序。
vector_edges.py 用 -p:VectorEdges=true 单独编译 VectorEdges.cs，验证 24 个入口、
120 行输入和 510 个实际调用。覆盖 Vector64 至 Vector512 的 NaN 位模式、正负零、
分组归约、移位计数掩码、整除异常、索引异常参数名、重排与宽度转换。
归约结果受浮点加法顺序影响。异常路径中部分调用不会到达 ToScalar，
而越界访问会额外进入 ParamName 与字符串比较。
此组单独保留，不能用于宣称硬件加速或扩充主组直接索引。
