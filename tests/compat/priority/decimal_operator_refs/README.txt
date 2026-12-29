TASK-034  Decimal 运算符直调

在仓库根目录运行，$build 为双宿主所在的构建目录，$out 须不存在。

    $p = "$build/tests/compat/priority"
    python -B tests/compat/priority/decimal_operator_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

可加 --audit "$p/bcl_audit_host.exe" 对照实施 DLL 中的 MethodDef 和子帧。
原始跟踪、普通和审计宿主必须是相互独立的程序。CTest 保留前两个宿主。

Oracle 用 System.Reflection.Metadata 生成 DecimalOperatorRefs.dll，保留 C# 编译时
容易折叠或先提升参数的运算符调用。前八个入口在 IL_0002 直接调用 op_Implicit，
参数依次为 Byte、Char、Int16、Int64、SByte、UInt16、UInt32、UInt64，最后一个
入口在 IL_0006 直接调用 op_UnaryPlus。每个入口用 GetBits 获取四个结果字，
与输入合成 Int32。生成器按元数据核对返回、参数、声明类型和方法名，再以
0、1、-1、Int32.MinValue、Int32.MaxValue 在微软 .NET 10.0.14 上记录参考结果。

runtime.txt 由生成器写出实际实现所在目录。验证脚本先按
docs/evidence/bcl-phase3/inputs.sha256 检查 System.Runtime.dll 和
System.Private.CoreLib.dll，再用 --load 逐个传入。普通宿主与原始跟踪宿主
按相反顺序加载这两个依赖。整数隐式运算符需要经门面解析后执行 CoreLib IL。
去掉两个依赖、只给门面、只给 CoreLib、换成公钥标记错误的调用程序集时，
前八个入口各五行均须返回状态 5，不能写回结果，也不能留下已执行的调用轨迹。
UnaryPlus 另有可用路径，只用于正向对照。

双宿主与所有参考值逐个比较。sites.tsv 含九个目标站点，raw.tsv 含构造函数和
GetBits 在内共 95 条调用轨迹，target.tsv 按完整站点键过滤后仅保留 45 条
运算符调用。独立声明增量须与其他测试组按完整声明键合并去重后统计。
启用 --audit 时，frames.tsv 从实际实现中读出八个 op_Implicit 的方法标记及
newobj 引用。dispatch.tsv 逐项核对 95 对原始调用和路由，managed.tsv 核对
40 次原始运算符和 40 次原始构造函数的进入及返回，共 160 事件。另 55 次为
45 次 GetBits 观察、5 次用户构造和 5 次 UnaryPlus，保留其原生路由。
DecimalOperatorRefs.dll SHA-256
9097f5028d52ce22741149bdf9c8c93f08f562ed8d008204cee7b2eeb6bf38d9
