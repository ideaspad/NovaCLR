公开常量的字段引用与缺失字段异常

在工作区根目录复验。$hosts 为同版 priority_plain.exe 和 compat_priority.exe
的目录，$out 为新证据目录。需要 .NET SDK 10.0.403 和 .NET 运行时 10.0.14。

    python -B tests/compat/priority/missing_literal/verify.py "$hosts" --identity "$hosts/priority_literal_identity.exe" --output "$out"

省略 --output 时只在临时目录执行。生成器使用 System.Reflection.Metadata
按固定顺序创建 LoadNames.dll，不读取 NovaCLR 的目录、执行计划或输出。
每个 LoadNames 入口只捕获从被调方法传播过来的 MissingFieldException。
此异常可能在被调方法进入前就抛出。正常返回值与异常处理结果不同。

有效输入

在 .NET 10.0.14 上运行十五种入口，各用 0、1、-1、Int32.MinValue、
Int32.MaxValue 五个输入。Exact、Recovery 是正确签名。Underlying、
DifferentEnum、DifferentWidth 分别把枚举换成其底层整数、同宽和异宽的
另一种枚举。Float、Double 互换浮点宽度，Signedness 互换八位有符号与
无符号整数。DeclaredI4 用 Int32 引用 Double.NaN，直接把名义栈值返回
为 Int32，用于核对验证器使用了 MemberRef 声明类型。

.23 新增六个入口。EnumAsBoolean、NullAsBoolean、CharAsBoolean 分别把
枚举、空字符串常量和字符常量引用为 Boolean，并通过正常路径的 Int32
返回签名检查 I4 投影。EnumAsString、DoubleAsString 和 CharAsString
将枚举、双精度数和字符常量引用为 String，仅丢弃其名义栈值。以上输入
均应在读取时触发可捕获异常，没有一个成功读取静态存储。

拒绝输入

仅用 NovaCLR 检查拒绝。伪造公开成员的签名、域或类型引用不代表该字段
绑定成功。DeclaredR4、DeclaredI8 和 StringAsInt 分别把名义 Single、
Int64 和 String 栈值直接当 Int32 返回，预期状态 3。
其余十九项预期状态 5，覆盖因静态类冒充值类型、未知枚举、错误属主、
大小写、程序集版本、取址、存储、尾随或截断字节、缺少类型、Void、
非最短编码、空行号和错误元数据表而无法建立绑定的输入。特别核对
StringAddress、BooleanStore 不会触发错误签名读路径，StringTrailing、
BooleanTrailing 和 UnknownString 不会通过签名或名称验证。
denied.tsv 中的零只供宿主驱动，不作成功值。脚本核对所有输入、错误码、
保持不变的输出哨兵、失败进程退出码和空轨迹。重新调用 Recovery 时必须
再次捕获 MissingFieldException。恢复组是新的宿主进程。

两个宿主各 75 条捕获、110 条拒绝、5 条恢复。跟踪宿主另有 160 条逐行核对
的 call 和 ldsfld 记录。未覆盖一般字段搜索、未知程序集、通用类型签名、
泛型实例、任意取址或写入。验证通过不意味着常量拥有可读静态存储。

使用启用 NOVACLR_COMPAT_TESTS 的构建，编译 compat_priority、priority_plain
和 priority_literal_identity，执行 ctest --test-dir $build -R '^compat_priority_missing_literal$'
并检查退出码。上述 CTest 同时启用 --identity。该步骤读取生成的 LoadNames.dll
再编译方法计划。保持原名义返回类型不变，
替换同宽枚举的 TypeRef、把 Int32 标签换成 UInt32、互换 Boolean 和 String
标签，或把这四种非精确签名的身份清零。八次均须在原 ldsfld 位置以状态 3
拒绝，检查方法令牌、IL 偏移和诊断，原计划复验应通过。

复验安装消费者时，使用开发指南中的 x64 MSVC 联合构建目录 $build。
在仓库根目录指定新的安装目录 $prefix 和测试产物目录 $work。先执行主组、
literals/verify.py 和本目录的 verify.py，输出分别记为 $main、$inline 和 $out。
使用联合构建选项时，安装还需要两个扩展目标。运行以下命令。

    cmake --build $build --target novaclr novaclr_bcl novaclr_bcl_aot
    cmake --install $build --prefix $prefix
    New-Item -ItemType Directory -Path $work
    cl /nologo /TC /std:c11 /O2 /MD /W4 /WX /utf-8 "/I$prefix/include" tests/compat/priority/consumer.c "/Fo$work/client.obj" "/Fe$work/client.exe" /link /machine:x64 "$prefix/lib/novaclr.lib"
    $fx = "$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/10.0.14"
    $framework = @("--load", "$fx/System.Runtime.dll", "--load", "$fx/System.Private.CoreLib.dll")
    & "$work/client.exe" --load "$fx/Microsoft.VisualBasic.Core.dll" @framework "$main/Priority.dll" "$main/cases.tsv"
    & "$work/client.exe" @framework "$inline/Inline.dll" "$inline/cases.tsv"
    & "$work/client.exe" "$out/LoadNames.dll" "$out/valid.tsv"
    & "$work/client.exe" "$out/LoadNames.dll" "$out/denied.tsv"
    & "$work/client.exe" "$out/LoadNames.dll" "$out/recovery.tsv"

逐条检查退出码。denied 预期退出 1，状态 3 共 15 次，状态 5 共 95 次。
其余均退出 0。installed22.json、ctest22.txt 等 .22 文件仅对应旧版输入，
当时两端各 45 条捕获、80 条拒绝、5 条独立进程恢复、100 条有效轨迹和
4 次身份变异。重跑 .22 请使用 .22 源码及配对产物。不要混用两版文件。

覆盖前十项任务的全部字段（.24）

上述命令还将使用 literal_access/fields.tsv 的固定清单，在 inventory
子目录单独生成一份 DLL。对每个字段都按 Boolean、String 两种引用发射
ldsfld，分别直接返回名义 I4 或弹出名义引用。独立 .NET 进程须先实际
捕获 MissingFieldException。两套 NovaCLR 宿主各核对 92 个入口和
460 行捕获结果，跟踪宿主另核对 920 行调用与字段访问的精确位置。
不得将这些捕获作为直接读取成功。旧版的正例和拒绝矩阵保持单独计数。
