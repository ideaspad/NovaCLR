TASK-036  闭合类型继承视图上的 PropertyInfo 调用

在仓库根目录运行。需要 Python 3.11+、.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14，
以及包含跨程序集成员查询和属性调用的 MSVC x64 构建。$b 指向已配置的单配置 Release
构建目录。多配置生成器需加 --config Release 并把 $p 指向实际的 Release 子目录。

cmake --build $b --target priority_plain compat_priority bcl_audit_host
$p = Join-Path $b "tests/compat/priority"
$check = "tests/compat/priority/member_accessors/verify.py"
$fresh = Join-Path $env:TEMP ("nclr-member-accessors-" + [guid]::NewGuid())
python -B $check --plain "$p/priority_plain.exe" --native "$p/compat_priority.exe" --audit "$p/bcl_audit_host.exe" --output $fresh

省略 --audit 会跳过独立的程序集边和异常展开记录检查。省略 --output 会在临时目录运行并在
结束时清理。保留目录必须是新路径。生成的 DLL、原始流、诊断、运行库本机路径和宿主均留在
本机。不要将它们随源码提交。脚本从参照进程的实际运行库目录取得 System.Runtime.dll
和 System.Private.CoreLib.dll，两个文件都通过 --load 明确登记。

输入和执行

Oracle.csproj 串行构建用户程序集。Left 和 Right 使用同一份 Library.cs 和不同的条件编译符号。
两个程序集有相同的类型全名和访问器行号，索引器算式不同。MemberClient.dll 用 extern alias
引用二者。参照进程在 10.0.14 上直接运行同一份 MemberClient.dll，依次写出 0、1、-1、
Int32.MinValue、Int32.MaxValue 的结果，以及拒绝用例在参照环境下的异常类型或数值。
普通、跟踪和审计宿主通过独立的 NovaCLR 上下文执行用户 IL。参照进程不参与这些调用。

每个宿主执行 25 个入口、5 个输入和 2 种相反的注册顺序，共 250 次数值比较。其中 23 个入口
调用属性，Inspect 和 Direct 分别校验元数据与普通跨库调用。LocalHidden 在闭合的 LocalView<int>
上找到本地 Concrete 声明的索引器，又通过 View<string> 从外库 Branch 找到同名索引器。
两者交替修改同一个 Concrete 对象及其继承的 Cell 字段。Hidden 检查外库内部隐藏，
SameTokens 区分两个程序集相同的 MethodDef 行号。Pair 复用并修改双索引 object[]。
其余入口覆盖短重载、抽象槽、显式公有实例标志、空值和窄整数、错误赋值后恢复，以及
访问器内部抛出的异常经 TargetInvocationException 包装后保留 InnerException。

VirtualChecks.cs 中的九个入口继续通过 CoreLib 的 PropertyInfo 包装方法调用虚属性和索引器。
VirtualBase 和 VirtualRemote 从相同声明出发，分别传入基类与外库派生类。VirtualMixed 复用
同一 PropertyInfo，交替调用外库和本地派生对象，防止把第一次接收者的实现固定到属性对象。
VirtualLocal 和 VirtualLocalFinal 检查本地覆盖、跨库祖先和最终覆盖。VirtualHidden 在同一个
SealedGauge 上分别从 Gauge 与 Masked 的声明调用，前者必须进入 Shift 的旧槽，后者进入
SealedGauge 覆盖的新槽。VirtualTwin 区分两个程序集中同令牌的虚访问器。
AbstractRemote 和 AbstractLocal 从无方法体的 AbstractGauge 索引器声明出发，执行外库
RealGauge 与本地 LocalReal 两个不同的用户实现。审计检查每次实际进入的映像和方法。

验收和失败判定

cases.tsv 和 core.txt 保存参照结果与实际 CoreLib 包装方法的签名、方法令牌、IL 和运行库目录。
原始跟踪中的包装方法 callvirt 必须逐条对应这些 IL 的偏移和目标。审计流还校验映像摘要、
直接或间接进入的抽象服务槽、实际用户访问器及成对的进入和返回或展开。异常用例必须在
用户 getter 原始除法指令处记录 throw。注册顺序互换后，两种流均须逐条相同。

每个宿主另有 50 次异常类型比较、25 次边界或坏输入拒绝、50 次同上下文恢复。负测预期
宿主以 1 退出，并逐行校验状态、IL 位置、诊断、输出哨兵和恢复结果。负测中的 0 只为驱动
宿主检测异常，不作为数值参照。继承视图中不可见的私有 setter 与缺失 setter 都应产生
ArgumentException。派生类声明不能接收基类对象，抽象声明不能接收无关对象。这两种情况下
都必须在用户方法执行前得到 TargetException，同一上下文随后仍可运行虚槽和抽象槽。
声明类型上直接可见的私有 setter 和 OptionalParamBinding 在参照环境
可运行，当前 NovaCLR 边界要求明确拒绝。另有三种专用输入。

* WrongType.dll 把双索引属性签名最后一个类型由 Int32 改为 String，保留访问器 IL。
* WrongArity.dll 只将 Property 行签名索引改为有效的零索引属性签名。仍为两个索引的
  访问器与声明不匹配，要求状态 3。
* 省略两份框架程序集时，属性调用要求状态 5，普通用户调用与元数据查询仍须成功。

兼容边界

覆盖普通公有类中的公有实例 Int32 属性，索引和赋值参数为 Int32。支持非虚调用以及已有
应用类槽表能够验证的虚调用和抽象声明，具体用户实现必须通过原方法体与帧检查。闭合泛型
用于反射查询视图，实例是非泛型的外库类或其本地派生类。这里没有验证闭合泛型对象的布局、
泛型声明体的执行、任意绑定器或文化、静态属性、显式接口槽、私有加载域或任意类型转换。
方法图会预先验证可选访问器，仍受已有跨库实例 IL、预算和帧验证范围限制。
