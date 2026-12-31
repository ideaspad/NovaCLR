TASK-078 · byref 空地址回归 · Windows x64

本夹具在相同的三件 .NET 10.0.14 实现 DLL 上比较微软进程和两个独立安装的
NovaCLR C11 宿主。只在可信工作树和自己构建的 SDK 中运行。使用 Python 3.11、
x64 MSVC Developer PowerShell 7 和 .NET SDK 10.0.403。不改变平台或框架设置。

按 docs/tasks/077-r5-closure.md 准备 $source、$work、$dn、两个 build-$c 和 sdk-$c。
$archive 指向保留原件的 refcheck 目录。所有输出使用未存在的路径。复算时使用
相同绝对路径和编译器环境。历史重放须使用 --original，独立源码构建使用 --rebuild。

$s = "$source/tests/kernel/bcl/refcheck"
$options = @(
    '--source', $source, '--dotnet', $dn,
    '--debug', "$work/sdk-Debug", '--release', "$work/sdk-Release",
    '--debug-sha256', (Get-FileHash "$work/build-Debug/novaclr.lib").Hash,
    '--release-sha256', (Get-FileHash "$work/build-Release/novaclr.lib").Hash
)
python -B "$s/test_run.py"
if ($LASTEXITCODE) { throw 'evidence controls' }
python -B "$s/run.py" @options --original $archive --out "$work/refcheck-original"
if ($LASTEXITCODE) { throw 'archival replay' }
python -B "$s/run.py" @options --original $archive --out "$work/refcheck-original" --verify
if ($LASTEXITCODE) { throw 'archival audit' }
python -B "$s/run.py" @options --rebuild --out "$work/refcheck-rebuild"
if ($LASTEXITCODE) { throw 'source replay' }
python -B "$s/run.py" @options --rebuild --out "$work/refcheck-rebuild" --verify --require-all
$fullBehavior = $LASTEXITCODE

原件目录必须保留 Exercises.cs、Novel.dll、System.Private.CoreLib.dll、
System.Runtime.dll、System.Collections.dll、test.exe、DefaultCase.stderr。
后两份仅检查历史摘要，不会执行旧宿主。对新 SDK 复用 tests/kernel/novel/novel.c，
分别以 /MDd 和 /MD 重链。原 DLL 的 SHA-256 为
bd98388113faaca273b5b9cf10cb4c901d1274508f8e4057ab8fcb751a9c5f2a。
原源码只有文件末尾是 CRLF。仓库夹具使用 LF 并逐字比较归一化源码。
原件由非确定构建生成。源码重建独立使用确定构建，预期 SHA-256 为
8a3898c502007e037b543fc3b0578549b67427b4d122b7fca28999bf6bfea82e。
未保留原件的环境只能报告重建结果。两种构建均不改写 PE 时间戳或 MVID。

按每配置 10 个入口各 5 个输入单独运行，覆盖 13、-9、0 和 i32 两端。
DefaultCase、Default、Direct、Branch、Read、Objects、Forward 必须与微软逐项匹配。
另在这七个入口各自的同一个上下文中依次运行 13、-9、13，单列 21 次复用调用。
在 DefaultCase 中零初始化的 ref 字段允许通过参数传递，并在 ReadUnsafe
内按真实地址选路。输入 13 和 -9 的返回值必须分别为 14 和 -8。Objects 要
区分空地址和有效地址所指的空对象。Forward 在合法索引 0 时返回 0，越界时返回 1。

同一批头文件和静态库另编译 observe.cpp，对 DefaultCase、BadResult、WrongBranch
做普通回收与压力回收两次有类型观察。观察值、源位置、步骤须逐项一致。
被检查的 ldind.i4 位于 BadResult 的 IL_000c 或 WrongBranch 的 IL_0018。
两者输入 0 时均有合法地址，准备拒绝必须列为合法缺项。其余四个输入在微软进程
均抛出 NullReferenceException。不能用 C11 返回状态单独确认具体托管异常类型。

用 identity.json 核对源码、SDK、框架、宿主、输入模式和复用上下文的结果。
rows.csv 每行指向命令名。commands.jsonl 和同名 stdout、stderr 为原始证据。
--verify 仅读取已生成的证据并核对摘要、参数、次序、输入和值。
脚本默认校验指定的回归边界。0 表示上述七个入口与复用调用通过且其他请求符合
已记录的精确拒绝或观察到正确行为。2 表示输入、环境或记录不完整，3 表示
行为不符。增加 --require-all 时有任一行未真实匹配均返回 3。

match      真实返回的标量与微软及手算一致。
exception  C11 执行阶段、错误位置、步数与两种回收下的真实异常对象一致，未提交标量。
missing    合法输入在已记录的位置零步零效果拒绝，仍缺执行能力。
guard      微软在解引用处抛出 NullReferenceException，当前仅在准备期拒绝。
mismatch   响应、值、阶段、效果、退出状态、异常对象或诊断位置不符合预期。

准备拒绝只认可完整记录。Dict 的泛型激活缺口和两个未证空借用消费点分开计数。
内部观察与复用上下文不增加每配置 50 个输入的分母。独立 C11 标量宿主没有
检查失败后的输出哨兵，异常输出在内部类型驱动和单独 ABI 测试中复核。
不要把本组结果累加到默认 R5 的 232 个输入中。
