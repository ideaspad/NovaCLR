TASK-036  本地闭合类型的字段、属性与基类作用域

从仓库根目录运行。以下命令假定 $b 是已配置的 MSVC x64 单配置 Release 构建目录，
使用 Python 3.11+、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。
多配置生成器需补 --config Release，并把 $p 指向实际的 Release 子目录。

cmake --build $b --target priority_plain compat_priority
$p = Join-Path $b "tests/compat/priority"
$check = "tests/compat/priority/member_scopes/verify.py"
python -B $check --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe"

审核流是可选的。以下运行在新目录保留 DLL、参照表和每个宿主的日志与原始轨迹。

cmake --build $b --target bcl_audit_host
$fresh = Join-Path $env:TEMP ("nclr-member-scopes-" + [guid]::NewGuid())
python -B $check --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe" --audit "$p/bcl_audit_host.exe" --output $fresh

verify.py 单独编译 fixture/MemberScopes.csproj，Oracle.csproj 只负责独立取值和生成反例。
Oracle 在 .NET 10.0.14 执行未修改的 MemberScopes.dll，cases.tsv 中每个入口按
0、1、-1、Int32.MinValue、Int32.MaxValue 的顺序给出 5 个结果。每个 NovaCLR 宿主
自行加载同一份 DLL，执行 21 个用户 IL 入口并校验全部 105 个结果。脚本检查调用
轨迹覆盖以及用户方法 Mix 的实际调用。提供审核宿主时，每个外部调用的附加记录
须紧邻同一方法和位置，去掉审核记录后的调用轨迹须与跟踪宿主逐行一致。

用例分别校验 DeclaringType 和 ReflectedType、同一元数据标记的不同闭合实参、
多层普通类与泛型类继承、两个参数的重排、相同存储宽度的 bool 与 int、
本地命名类型、作为实参的数组和签名中的 T[]。覆盖默认及显式 BindingFlags、
继承静态成员的 FlattenHierarchy、DeclaredOnly、IgnoreCase、非公开访问器、
数组枚举和同名属性歧义。Unique 保留了参照运行中观察到的 AmbiguousMatchException，
即使 !0 代入后与同名属性的 Int32 相等，原始签名仍有区别。

仅原生宿主接收两个各改一字节的元数据副本。WrongSlot.dll 把 Box<T>.Item 的
变量号从 0 改为 1，Local 须在 IL_0030 拒绝。Cycle.dll 使 Route<U> 的基类指向
自身，InheritedField 须在 IL_0000 拒绝。每份副本都检查五次拒绝、状态 3、
原输出哨兵 -2147483648 和精确错误，接着在同一宿主、同一映像中执行五次 Healthy。
每个宿主总计 10 次拒绝和 10 次恢复。失败时保留目录，并在终端打印路径。

本组验证用户 IL 及现有运行时元数据服务。仅有类型句柄不赋予对象存储、字段读写
或 TypedReference 能力。此处未覆盖跨映像泛型继承、任意嵌套签名、开放泛型和
一般方法调用，也不计为微软 BCL 托管方法体的执行证据。
