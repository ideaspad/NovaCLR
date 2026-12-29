TASK-025 / TASK-036  跨程序集的字段、属性和声明类型身份

在仓库根目录运行。用 Python 3.11+、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
以下命令的 $b 为已配置的 MSVC x64 单配置 Release 构建目录。多配置生成器需加
--config Release，并将 $p 对应到生成器实际的 Release 子目录。

cmake --build $b --target priority_plain compat_priority
$p = Join-Path $b "tests/compat/priority"
$check = "tests/compat/priority/member_imports/verify.py"
python -B $check --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe"

另可加入审核宿主并将三种宿主的结果保留在同一个新目录。

cmake --build $b --target bcl_audit_host
$fresh = Join-Path $env:TEMP ("nclr-member-imports-" + [guid]::NewGuid())
python -B $check --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe" --audit "$p/bcl_audit_host.exe" --output $fresh

来源与判定

Left.csproj 与 Right.csproj 从同一份 Library.cs 构建两个名称不同的用户程序集。
二者故意包含完整类型名、TypeDef、FieldDef、Property 和方法行号都相同的定义。
MemberClient.csproj 通过 extern alias 静态引用二者。Oracle.csproj 在 .NET 10.0.14
执行同一份 MemberClient.dll 的 21 个用户入口，按 0、1、-1、Int32.MinValue 和
Int32.MaxValue 的顺序给出独立参照值。verify.py 将其写入 cases.tsv，并使用实际
--load 参数加载两个 DLL。正序和反序都要逐项对齐，合计每个宿主 210 项。

成员查询覆盖默认与显式 BindingFlags、私有访问器、静态继承、保护成员、结果枚举、
闭合实参和重排后的跨库基类。ReflectedType 保留查询来源，DeclaringType 和
Module 指向声明所在作用域，MetadataToken 仍是该模块的原始标记。SeparateNames
要求两个签名字节相同且指向不同模块本地类型的同名属性抛出 AmbiguousMatchException。
SameName 要求引用同一类的 TypeRef 与 TypeDef 构成相同签名，保留派生类的隐藏属性。
Definitions 与 Views 分开检查 HasSameMetadataDefinitionAs 和 MemberInfo 的相等运算。
闭合实参不同的类型可共享元数据定义，成员的相等判断还需要区分查询来源。

反例与恢复

Oracle.cs 只在原始映像取值完成后生成三个单字节修改的独立副本。变体仅用于
NovaCLR 宿主。每组先发起 5 次失败调用，检查精确位置、错误、状态和原哨兵
-2147483648。随后在同一宿主和同一加载集合执行 5 次右库 Accessors 和 5 次本地
Healthy。四组共 20 次拒绝、40 次恢复。

WrongSlot 改变 Origin<T>.Item 的变量编号，Inherited 在 IL_0025 返回状态 3。
WrongVersion 将 Left 的主版本改为 7，Direct 在 IL_0007 返回状态 4。
Constrained 为 Origin<T> 加非空值类型约束，Hidden 的字符串实参在 IL_0007 返回状态 5。
Missing 保留目录中的 Left.dll 文件，仅登记 Right.dll。Direct 在 IL_0007 返回状态 5。

跟踪宿主必须记录每个入口的用户方法调用。给出 --audit 时，每个外部调用的审核
记录须紧邻相同入口、偏移和令牌。去除审核记录后须与原始 IL 调用流逐行一致。
失败时脚本保留并打印材料目录。成功时仅 --output 指定的目录保留。

边界

这里验证 NovaCLR 自主执行用户 IL 及现有元数据服务。范围限于已登记、可解析、
公开的应用类和受支持的标量闭合实参。未覆盖私有加载上下文、转发器、开放泛型、
任意复合或跨库嵌套签名、跨库对象布局与字段存储，不计入微软 BCL 方法体执行。
