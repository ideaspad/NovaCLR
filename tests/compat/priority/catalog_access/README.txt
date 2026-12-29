公开常量的托管差分复验

从仓库根目录运行。$build 指启用兼容测试的 Windows x64 Release 构建目录。
$out 为独立输出目录，运行前不能存在。省略 --output 时会保留临时目录并打印位置。

    $p = "$build/tests/compat/priority"
    python -B tests/compat/priority/catalog_access/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

输入与边界

测试依赖 Python 3.11 以上版本、.NET 10 SDK 和 Microsoft.NETCore.App 10.0.14。
verify.py 校验 src/vm/typed/literal_catalog.inc 的规范化 SHA-256，再提取
61 个程序集、502 个声明类型、3,987 个 Int32 枚举字段和 10 个 Char 常量。
生成目录的来源和重建步骤见 tools/compat/literals/README.txt。
这里的目录只决定要验证的声明及用于交叉核对的位值。宿主输入来自
.NET 10.0.14 实际执行生成的程序集。未修改或更新 API 覆盖率归档。

测试方法

按程序集分组，每批至多 64 个字段。Program.cs 使用 System.Reflection.Metadata
构造独立 DLL，保留完整 AssemblyRef、嵌套 TypeRef、字段名及 FIELD 签名。
每个字段生成三个方法，数字后缀对应 fields.tsv 中的全局编号。

    R    ldtoken、Type.GetTypeFromHandle、Type.GetField、
         FieldInfo.GetRawConstantValue、unbox.any 和输入异或
    L    对精确 MemberRef 执行 ldsfld，再与输入异或
    F    调用 L，仅捕获 MissingFieldException，捕获标志与输入异或

.NET 先独立查找实际公开字段，检查声明类型、存储类型和常量值，再执行
R、L、F 的五个输入 0、1、-1、Int32.MinValue、Int32.MaxValue。
直接运行 L 的五次调用都必须抛出 MissingFieldException。只有调用方 F
捕获该异常才产生 1 与输入的异或值。IL 解码另行核对字段的声明类型、
名称和签名，以免引用错误的字段也因相同异常而通过。

两个宿主分别运行 R 和 F，后者会实际调用 L。这样能通过返回值区分具体
捕获结果和宿主报告的笼统异常状态。插桩宿主还逐行核对每条支持调用、
GetRawConstantValue、跨方法调用和 ldsfld 的调用者、IL 偏移、操作码、
令牌、入口与 MethodDef。每批运行前后核对 DLL 和输入摘要。

证据

fields.tsv 的列依次为批次、编号、程序集、声明类型、字段名、种类和原始位值。
每批子目录含同名 DLL、oracle.tsv、cases.tsv、sites.tsv、两个宿主的输出与
诊断、完整 raw.tsv 轨迹。summary.json 汇总各批摘要和执行计数，计数中的
reflection、uncaught、caught 均以通过五个输入的字段数为单位。
reference-errors.tsv 和 failures.tsv 以批次和编号定位失败，* 表示整批或全局。
遇到字段差异会保留其余批次并最终返回失败状态。构建失败、输入被篡改、
参考 IL 错误等前置条件不满足时会立即中止并保留已产生的证据。
