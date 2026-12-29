TASK-025 第一阶段 · TypeSpec 和 MethodSpec 有界解码

目标

本阶段只对照 .NET 10 元数据。TypeSpec 记录一个类型，MethodSpec 记录原始
MethodDef 或 MemberRef 和有序方法实参。保留模块 MVID、原始 Token 与文件
范围。只读表视图须来自同一不可变映像。返回结果自行持有类型树，节点内的
Token 只能回到来源模块使用。MVID 不能单独证明两个模块可共享缓存。

实施步骤

1. 用 C# 14 生成泛型、嵌套类型、数组、指针、函数指针和修饰符的真实 DLL。
   独立程序用 System.Reflection.Metadata 解码每一行，导出完整树和目标 Token。
2. 用已有 PeView、Tables 和 SignatureContext 建立安全边界，限制递归、总节点
   和数组形状。分开调用点的类型与方法变量，以及目标声明的泛型数量。
3. 比较全部行，注入截断、非法编码、跨模块表、错误实参数量及过深递归。
   映像损坏报 3，限制耗尽报 7。失败保留首错和已成功解码的结果。

阶段边界

不加载依赖模块、不求解任意类型约束、不解析虚表或调用目标实现，不执行
被测 DLL。语法验证和元数据对照通过不计入行为兼容，未完成 TEST-025。

使用接口

src/metadata/type_spec.h，命名空间 novaclr::metadata。
以同一只读映像构造 PeView 和 Tables。read_type_spec 接收 0x1Bxxxxxx，
read_method_spec 接收 0x2Bxxxxxx。最后一项 GenericScope 填写调用点所属类型
和所属方法各自的泛型参数总数，闭合且无变量时可以省略。开放签名中的
!n 为声明类型变量，!!n 为方法变量，序号均从 0 开始。使用者负责选择正确
的调用点。样本仅在 Outer<T>.Types<U> 和 Forward<U> 中构造开放情形，
因此对照程序为这一批记录提供上限 {1, 1}。

decode_type_spec 和 decode_method_spec 直接借用一个去掉压缩长度的 #Blob
负载，复用 SignatureContext 中的行数和泛型数量。在读表入口还对照本地
GenericParam 数量，调用已有 decode_method_signature 核对 MethodSpec 目标
为泛型方法及其参数数量。外部类型参数总数、MemberRef 真正绑定的定义、
基类与接口约束、未闭合参数的后续替换、类型转发和跨版本身份仍需绑定层处理。

每棵树保留元素在文件中的绝对偏移。GenericInst 子节点首项为带 class 或
valuetype 标记的定义，其余按实参顺序存放。函数指针子节点首项为返回值，
其余为形参。保留调用约定和哨兵前的必需形参数量。修饰符依原顺序嵌套。
多维数组保留秩、已声明各维大小和有符号下界。每次解码限制 64 层、
4096 个节点和累计 4096 个数组维度。层数包含修饰符。该预算不表示 VM
能分配相应形状的数组。拒绝在 class、valuetype 或修饰符位置指回 TypeSpec，
不从元数据触发递归加载或托管调用。

独立复验

从仓库根目录的 Windows x64 Developer PowerShell 运行。需要 MSVC 2022、
Ninja、CMake 3.20+、Python 3.11+ 与 .NET 10 SDK。每步退出 0 才继续。

    $work = Join-Path $env:TEMP ("nova-spec-" + [guid]::NewGuid().ToString("N"))
    cmake -S . -B $work -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $work --target type_spec_test -j 3
    ctest --test-dir $work -R '^managed_type_spec$' --output-on-failure -V

已有程序时可以单独运行下列命令。驱动在新目录分别生成 Shapes.dll 和
Oracle.dll。传给 dotnet 的唯一执行程序集为 Oracle.dll，它使用 PEReader 和
ISignatureTypeProvider 生成 expected.txt。失败时保留临时目录和诊断。

    python -B tests/compat/type_spec/verify.py --native "$work/tests/compat/type_spec/type_spec_test.exe"

验收与撤回

必须逐行核对有序树、MVID、Token 和方法目标。在每条记录的独立副本中
破坏第一个元素，检查准确报错位置。另改 GenericInst 的目标及各方法声明
的泛型参数数量，确认仅凭表索引有效无法通过。合成用例额外覆盖负数组
下界、可变参数哨兵、错误标签、超长整数、非法 byref、指针实参、递归
深度与节点预算。失败时停止接入后续类型绑定，保存测试输入和首错。
撤回限于本模块与其测试注册。未改变公开 ABI 和现有 MethodDef 解码器。

2026-12-18 作者自检，Windows x64，VS 2022 17.14.44。直接用 cl.exe
/std:c++17 /W4 /WX /EHsc /utf-8 编译 type_spec_test.cpp 与 src/metadata 下
type_spec.cpp、signature.cpp、tables.cpp 和 pe.cpp。Release /O2 /DNDEBUG 与
Debug /Od /MDd /RTC1 /Zi 均退出 0。SDK 10.0.403 和 .NET 10.0.14。驱动在
新目录重新编译取得相同的 Shapes.dll SHA-256
f1fb1d7d3caeeb8231d6d353e13e4a334562d09b637bcd3925f6d41a0415d514。
13 个 TypeSpec 和 6 个 MethodSpec 全部一致。19 条损坏记录和 7 个参数
数量错误均在预期文件位置拒绝。此记录为作者分项验证，未独立接手。

TASK-025、031  数组 TypeSpec 的元素身份、尺寸与下界

单独构建 matrix_spec_test 后运行 managed_matrix_type_spec。此项同时检查
元数据、受检计划和公开调用。上文的 managed_type_spec 仍只核对元数据。

    cmake --build $work --target matrix_spec_test
    ctest --test-dir $work -R '^managed_matrix_type_spec$' --no-tests=error --output-on-failure -V

直接运行时可指定一个尚未创建的输出目录，保留 DLL 与参照文本。

    python -B tests/compat/type_spec/matrix/verify.py --native "$work/tests/compat/type_spec/matrix_spec_test.exe" --output "$work/matrix-run"

驱动仅在新目录中改写夹具。每次替换须命中唯一的完整 #Blob 项，保留
后续堆索引和 IL。用 .NET 10 运行调整后的同一 DLL，确认秩 1 的 [*]、
秩 32 及带显式尺寸和负下界的 string[,] 身份。NovaCLR 通过公开单次
和批量入口核对九个方法。额外检查 Int32 与 Cell 矩阵实际绑定 Address，
数组实例的尺寸来自构造调用。TypeSpec 中的尺寸与有符号下界保留在
元数据树中，运行时类型按元素、秩与是否 SZARRAY 区分。

拒绝用例分别改变秩、尺寸个数、下界个数和有符号整数编码，预期状态 3。
元数据可表达的秩 33 超出当前投影范围，预期状态 5。超过解码预算的秩
预期状态 7。核对元数据错误的文件位置及计划错误的 IL 位置。另将计划中
的 double[,] 换成 double[]，要求验证器拒绝，恢复后应再次通过。

double[] 与 double[,] 仅检查类型句柄。这里没有新增浮点数组存储、通用
泛型数组分配或托管框架方法实现。普通方法签名与局部声明的既有边界
仍由 typed_signatures 核对。

TASK-025  泛型矩阵转型与跨程序集身份

    cmake --build $work --target matrix_cast_test
    ctest --test-dir $work -R '^managed_matrix_cast$' --no-tests=error --output-on-failure -V

只复验此组时也可直接指定一个尚未创建的目录，保留三个 DLL 及参照文本。

    python -B tests/compat/type_spec/matrix_cast/verify.py --native "$work/tests/compat/type_spec/matrix_cast_test.exe" --output "$work/matrix-cast-run"

驱动在独立目录生成 Left.dll、Right.dll 和 MatrixCast.dll。前两份程序集
都声明 Mirror.Entry，类型全名和 TypeDef 行号相同，MVID 不同。参考程序
先检查这些前提，再由 .NET 10 运行 MatrixCases 的十二个公开静态方法。
NovaCLR 分两次创建上下文，先后交换两份依赖的加载顺序。每次比对
84 个标量结果和 12 个批次。两个矩阵的 FullName 应一致，元素类型、矩阵
身份和赋值兼容性均须按实际定义区分，缺少所属程序集时不能借用另一个
同名元素。仅处理已注册、公开、非泛型、非 byref-like 的外部值类型。

同一条开放 TypeSpec 在不同泛型实例中分别绑定 !n 和 !!n。核对直接传递
矩阵作为泛型实参、T[,] 参数与返回、typeof(T)、typeof(T[,])、对象转型、
空引用和 InvalidCastException。带符号与无符号元素可按 CLI 规则兼容，
实际类型仍由对象决定。没有可用元素存储的投影只提供类型判断和转型
后已验证的 System.Array 操作，不引入新的元素读写路径。

负例改变变量作用域、序号、秩和下界编码。越界或损坏元数据报 3，
合法但超出投影范围的秩 33 报 5。再替换计划里的外部类型、ldtoken、
isinst 和 castclass 绑定，须在原始方法和 IL 偏移报 3，恢复后可重新验证。
Remaining.Instance 只用于 .NET 参照侧的 IsInstanceOfType 语义检查，
未计入 NovaCLR 的十二个方法。实际 RuntimeType 覆写仍需原版 IL 执行链。
