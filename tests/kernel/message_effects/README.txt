TASK-077 和 TEST-077 的用户异常读取副作用补充
==================================================

在仓库根启动 Windows x64 开发者 PowerShell。需要 MSVC x64 的 cl.exe、
SDK 10.0.403、Microsoft.NETCore.App 10.0.14 和支持 zip(strict=True) 的 Python。
下列目录分别表示待验 Debug、Release 安装前缀和一个尚不存在的输出路径。

python -B tests/kernel/message_effects/run.py out/effects-replay --debug out/install-Debug --release out/install-Release

测试编译独立 C# 14 用户 DLL 和微软参照程序。不得在运行库中调用微软观察器。
沿用 ../coverage/csharp 已有 host.c、observe.py、reference.py 及 ncr_query，
只向 C11 主机传入程序集、入口名和参数。每个输入新建进程。微软程序使用
原默认数据及 UI 文化，另以不变格式写数字。输出保存命令、参照、加载件摘要、
C11 构建输入、原始字节、事件、执行主体和完整判定。

Begin 清空计数，随后 Read 两次。每次显式 Read 只访问一次用户覆写的 Message。
State 为 getter 进入次数乘 100，加 finally 次数乘 10，再加外层捕获 ReadError
的次数。输入 0 的两个 State 依次为 110、220。输入 1 第一次读取抛出 ReadError，
长度 -1 仅作测试接口标记，HResult 为 0x80131500。此时 State 为 111，第二次为
221，Code 已清空。执行完只读状态查询，副作用次数不应再次改变。

trio 只使用 CoreLib、Runtime 和 Collections，检查长度、计数与嵌套错误。
snapshot 独立编译，额外使用 System.Memory，逐码元读取保存的 char[]。
第一个正常结果为 0041 0000 D800，后一个为 0042 0043 DC00 0000。
不得进行文本规范化、删除内嵌 NUL 或替换孤立代理。两个版本的观察范围分列。

微软参照另有提前读取负控。在实际测量前调用 Original.Message 一次，效果为
第一个读值也变成四码元，State 依次为 210、320。输入 1 的首个 ReadError
已在控制进程消耗。负控应与原轨迹不同，不能当作运行库正例。
若拒绝、值不同、托管优化或原生构建漂移，脚本返回非零。发生 ABI 异常时只用
首个失败定位，后续状态不能当作同一上下文已恢复的证明。
